/* Drives the real AutoHotkey64.dll. The scripts register no hotkeys and send no
 * keys; each records its OnExit call by appending a digit to a temporary file. */
#include <windows.h>
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "ahk.h"

static char log_path[MAX_PATH];
static wchar_t dll_path[MAX_PATH];

/* NewThread starts the interpreter thread, then creates the "ahk<thread ID>" event the
 * thread sets once loaded, and waits two seconds for it. Delaying the DLL's own event
 * calls forces both races: the thread looking for the event before it exists, and a
 * load that outlasts the wait. */
typedef HANDLE (WINAPI *CreateEventProc)(LPSECURITY_ATTRIBUTES, BOOL, BOOL, LPCWSTR);
typedef HANDLE (WINAPI *OpenEventProc)(DWORD, BOOL, LPCWSTR);
static enum { NO_RACE, LATE_EVENT, SLOW_LOAD } race;
static CreateEventProc real_create_event;
static OpenEventProc real_open_event;

static int is_load_event(LPCWSTR name) { return name && !wcsncmp(name, L"ahk", 3); }
static HANDLE WINAPI late_create_event(LPSECURITY_ATTRIBUTES security, BOOL manual, BOOL initial, LPCWSTR name) {
    if (race == LATE_EVENT && is_load_event(name)) Sleep(300);
    return real_create_event(security, manual, initial, name);
}
static HANDLE WINAPI slow_open_event(DWORD access, BOOL inherit, LPCWSTR name) {
    HANDLE event = real_open_event(access, inherit, name);
    if (race == SLOW_LOAD && is_load_event(name)) Sleep(2500);
    return event;
}
/* Points the DLL's import of a KERNEL32 function at a replacement; returns the original. */
static uintptr_t patch_import(HMODULE module, const char *name, uintptr_t replacement) {
    BYTE *base = (BYTE *)module;
    IMAGE_NT_HEADERS *headers = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_IMPORT_DESCRIPTOR *library = (IMAGE_IMPORT_DESCRIPTOR *)(base + headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
    for (; library->Name; ++library) {
        if (_stricmp((char *)(base + library->Name), "KERNEL32.dll")) continue;
        IMAGE_THUNK_DATA *names = (IMAGE_THUNK_DATA *)(base + library->OriginalFirstThunk), *slots = (IMAGE_THUNK_DATA *)(base + library->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++slots) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal) || strcmp((char *)((IMAGE_IMPORT_BY_NAME *)(base + names->u1.AddressOfData))->Name, name)) continue;
            uintptr_t original = slots->u1.Function;
            DWORD protection;
            VirtualProtect(&slots->u1.Function, sizeof slots->u1.Function, PAGE_READWRITE, &protection);
            slots->u1.Function = replacement;
            VirtualProtect(&slots->u1.Function, sizeof slots->u1.Function, protection, &protection);
            return original;
        }
    }
    return 0;
}

static void script(char *out, size_t size, char digit, const char *extra) {
    snprintf(out, size, "Persistent\nOnExit((*) => FileAppend(\"%c\", \"%s\"))\n%s", digit, log_path, extra);
}
static void expect_log(const char *text) {
    char buffer[64] = "";
    FILE *f = fopen(log_path, "rb");
    if (f) { buffer[fread(buffer, 1, sizeof buffer - 1, f)] = 0; fclose(f); }
    if (strcmp(buffer, text)) { fprintf(stderr, "OnExit log is \"%s\", expected \"%s\"\n", buffer, text); assert(0); }
}
/* Without a race, a dialog during a load would hold NewThread for its full two seconds. */
static int apply_within(const wchar_t *dll, const char *text, char error[ERROR_LIMIT], ULONGLONG least, ULONGLONG most) {
    ULONGLONG start = GetTickCount64();
    int result = ahk_apply(dll, text, strlen(text), 10, error);
    ULONGLONG elapsed = GetTickCount64() - start;
    if (*error) printf("%s\n", error);
    if (elapsed < least || elapsed > most) { fprintf(stderr, "Applying a script took %llu ms, expected %llu to %llu\n", elapsed, least, most); assert(0); }
    return result;
}
static int apply(const wchar_t *dll, const char *text, char error[ERROR_LIMIT]) { return apply_within(dll, text, error, 0, 1500); }

int main(void) {
    char error[ERROR_LIMIT], one[512], two[512], broken[512], warned[512];
    setvbuf(stdout, NULL, _IONBF, 0); /* Keep the messages before a failed assertion. */
    GetModuleFileNameW(NULL, dll_path, MAX_PATH);
    wcscpy(wcsrchr(dll_path, L'\\') + 1, L"AutoHotkey64.dll");
    GetTempPathA(MAX_PATH, log_path);
    snprintf(log_path + strlen(log_path), MAX_PATH - strlen(log_path), "fancy-ahk-test-%lu.txt", GetCurrentProcessId());
    DeleteFileA(log_path);
    script(one, sizeof one, '1', "");
    script(two, sizeof two, '2', "");
    script(broken, sizeof broken, '3', "x := 1\n}\n");
    script(warned, sizeof warned, '4', "F() {\n    Sned \"x\"\n}\n");
    /* Fancy loads the same module, already patched. */
    HMODULE module = LoadLibraryW(dll_path);
    assert(module);
    real_create_event = (CreateEventProc)patch_import(module, "CreateEventW", (uintptr_t)late_create_event);
    real_open_event = (OpenEventProc)patch_import(module, "OpenEventW", (uintptr_t)slow_open_event);
    assert(real_create_event && real_open_event);

    assert(!apply(L"C:\\nonexistent\\AutoHotkey64.dll", one, error) && strstr(error, "Cannot load AutoHotkey64.dll"));
    assert(apply(dll_path, one, error) && !*error);
    assert(apply(dll_path, one, error) && !*error); /* Unchanged text keeps the same thread running. */
    expect_log("");
    /* Block line 4 is fancy.cfg line 13. Script 1 stops, script 3 fails to load, and 1 is restored. */
    assert(!apply(dll_path, broken, error) && !strncmp(error, "Line 13: AutoHotkey: ", 21));
    expect_log("1");
    assert(apply(dll_path, two, error) && !*error);
    expect_log("11");
    /* A warning is reported without a dialog, and the script still runs. */
    assert(apply(dll_path, warned, error) && !strncmp(error, "Line 13: AutoHotkey: Warning: ", 30));
    expect_log("112");
    assert(apply(dll_path, warned, error) && !strncmp(error, "Line 13: AutoHotkey: Warning: ", 30));
    assert(apply(dll_path, "", error) && !*error);
    expect_log("1124");
    assert(apply(dll_path, one, error) && !*error);
    ahk_stop();
    expect_log("11241");
    ahk_stop(); /* Safe to repeat. */

    /* NewThread gives up after two seconds in both races, yet the script loads, and
     * Fancy still tracks it: the next apply stops it and runs its OnExit. */
    race = LATE_EVENT;
    assert(apply_within(dll_path, two, error, 1900, 4000) && !*error);
    race = SLOW_LOAD;
    assert(apply_within(dll_path, one, error, 2400, 5000) && !*error);
    expect_log("112412");
    race = NO_RACE;
    assert(apply(dll_path, two, error) && !*error);
    expect_log("1124121");
    ahk_stop();
    expect_log("11241212");
    /* A slow load that fails is reported once Fancy stops waiting for the script. */
    race = SLOW_LOAD;
    assert(!apply_within(dll_path, broken, error, 2400, 12000) && !strncmp(error, "Line 13: AutoHotkey: ", 21));
    race = NO_RACE;
    assert(apply(dll_path, one, error) && !*error);
    ahk_stop();
    expect_log("112412121");
    DeleteFileA(log_path);
    puts("AutoHotkey_H scripts start, reload, report errors and warnings, survive NewThread's races, and run OnExit when stopped.");
    return 0;
}
