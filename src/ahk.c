#include <windows.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ahk.h"
#include "ahk_error.h"

/* AutoHotkey_H's NewThread starts an interpreter thread, then creates a named event that
 * the thread sets once its script has loaded, and waits up to two seconds for it. It
 * returns the thread ID, or 0 if loading failed or the wait ran out. Dialogs, the usual
 * cause of a slow load, are kept from appearing (see start_thread). Two races remain,
 * most likely while Windows is busy signing in:
 * - If the thread looks for the event before it exists, it never sets it, so NewThread
 *   returns 0 two seconds later while the script runs.
 * - If loading outlasts the wait, the thread later reads and writes NewThread's stack
 *   frame, and reads the script text.
 * So NewThread runs on a loader thread that keeps both untouched until the script's
 * thread is done with them, and once NewThread gives up, Fancy finds the script by its
 * main window. */
typedef DWORD (*NewThreadProc)(LPWSTR script, LPWSTR command_line, LPWSTR title);
enum {
    STOP_MS = 3000, PIPE_BYTES = 65536,
    /* NewThread returns sooner unless its two-second wait ran out. */
    QUICK_MS = 1900,
    /* After NewThread gives up, how long from the start of a load to look for the script. */
    LOAD_MS = 10000, POLL_MS = 20,
    /* Keeps NewThread's frame below anything the loader thread runs afterwards. */
    PADDING_BYTES = 16384
};
#ifdef _MSC_VER
#define NOINLINE __declspec(noinline)
#else
#define NOINLINE __attribute__((noinline))
#endif
typedef struct {
    wchar_t *text;
    HANDLE returned, release, thread;
    DWORD id;
} Load;
static HMODULE library;
static NewThreadProc new_thread;
static HANDLE thread;
static DWORD thread_id;
/* The running script's loader if NewThread gave up on it, released once the script exits. */
static Load *held;
/* The script that last loaded, kept to detect changes and to restore after a bad edit. */
static char *running;
static size_t running_size;
static unsigned running_line;
static char running_warning[ERROR_LIMIT];

static NOINLINE DWORD call_new_thread(Load *load) {
    volatile char *padding = _alloca(PADDING_BYTES);
    padding[0] = 0;
    DWORD id = new_thread(load->text, NULL, L"Fancy");
    padding[PADDING_BYTES - 1] = 0; /* Keeps the padding in place until NewThread returns. */
    return id;
}
static DWORD WINAPI load_thread(void *argument) {
    Load *load = argument;
    load->id = call_new_thread(load);
    /* Waits in this shallower frame, leaving NewThread's as it was. */
    SignalObjectAndWait(load->returned, load->release, INFINITE, FALSE);
    return 0;
}
static void release_load(Load *load) {
    if (load->thread) {
        SetEvent(load->release);
        WaitForSingleObject(load->thread, INFINITE);
        CloseHandle(load->thread);
    }
    if (load->release) CloseHandle(load->release);
    if (load->returned) CloseHandle(load->returned);
    free(load->text);
    free(load);
}

static BOOL CALLBACK find_main_window(HWND window, LPARAM found) {
    wchar_t name[16];
    if (GetClassNameW(window, name, 16) && !wcscmp(name, L"AutoHotkey")) {
        *(HWND *)found = window;
        return FALSE;
    }
    return TRUE;
}
static BOOL CALLBACK find_own_main_window(HWND window, LPARAM found) {
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    return process != GetCurrentProcessId() || find_main_window(window, found);
}
/* A script creates its main window once loaded. Only one script runs at a time, so a
 * main window in Fancy's process belongs to the script being loaded. */
static DWORD find_loaded_script(ULONGLONG deadline) {
    for (;;) {
        HWND main = NULL;
        EnumWindows(find_own_main_window, (LPARAM)&main);
        if (main) return GetWindowThreadProcessId(main, NULL);
        if (GetTickCount64() >= deadline) return 0;
        Sleep(POLL_MS);
    }
}

/* Closing the script's main window runs ExitApp on its own thread, including OnExit. */
static int stop_thread(void) {
    if (thread) {
        if (WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) {
            HWND main = NULL;
            EnumThreadWindows(thread_id, find_main_window, (LPARAM)&main);
            if (!main || !PostMessageW(main, WM_CLOSE, 0, 0) || WaitForSingleObject(thread, STOP_MS) != WAIT_OBJECT_0) return 0;
        }
        CloseHandle(thread);
        thread = NULL;
        thread_id = 0;
    }
    /* The script's thread has exited, so it no longer uses its loader's frame. */
    if (held) release_load(held);
    held = NULL;
    return 1;
}

/* Returns 0 with the load error, or 1 with any load warning (empty if none). */
static int start_thread(const char *script, size_t size, unsigned first_line, char message[ERROR_LIMIT]) {
    static const wchar_t prologue[] = L"" AHK_PROLOGUE, epilogue[] = L"" AHK_EPILOGUE;
    message[0] = 0;
    int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, script, (int)size, NULL, 0);
    if (length <= 0) {
        snprintf(message, ERROR_LIMIT, "Line %u: The [autohotkey] block is not valid UTF-8", first_line - 1);
        return 0;
    }
    size_t before = wcslen(prologue), after = wcslen(epilogue);
    Load *load = calloc(1, sizeof *load);
    wchar_t *text = malloc((before + (size_t)length + after + 1) * sizeof *text);
    if (!load || !text) {
        free(load);
        free(text);
        strcpy(message, "Out of memory starting the AutoHotkey script");
        return 0;
    }
    wcscpy(text, prologue);
    MultiByteToWideChar(CP_UTF8, 0, script, (int)size, text + before, length);
    wcscpy(text + before + (size_t)length, epilogue);
    load->text = text;

    /* Errors go to stderr and warnings to stdout, read while the script loads. */
    HANDLE read = NULL, write = NULL, old_error = GetStdHandle(STD_ERROR_HANDLE), old_output = GetStdHandle(STD_OUTPUT_HANDLE);
    if (CreatePipe(&read, &write, NULL, PIPE_BYTES)) {
        SetStdHandle(STD_ERROR_HANDLE, write);
        SetStdHandle(STD_OUTPUT_HANDLE, write);
    } else read = write = NULL;
    ULONGLONG start = GetTickCount64();
    load->returned = CreateEventW(NULL, FALSE, FALSE, NULL);
    load->release = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (load->returned && load->release) load->thread = CreateThread(NULL, 0, load_thread, load, 0, NULL);
    DWORD failure = GetLastError();
    int started = load->thread != NULL;
    if (started) WaitForSingleObject(load->returned, INFINITE);
    DWORD id = load->id;
    int gave_up = started && !id && GetTickCount64() - start >= QUICK_MS;
    if (gave_up) id = find_loaded_script(start + LOAD_MS);
    if (write) {
        SetStdHandle(STD_ERROR_HANDLE, old_error);
        SetStdHandle(STD_OUTPUT_HANDLE, old_output);
        CloseHandle(write);
    }
    char report[2048];
    DWORD total = 0, got;
    while (read && total < sizeof report - 1 && ReadFile(read, report + total, sizeof report - 1 - total, &got, NULL) && got) total += got;
    if (read) CloseHandle(read);
    if (!gave_up) release_load(load);
    else if (id) held = load;
    /* Otherwise a slow script that failed may still use the loader's frame, which is
     * therefore never freed. */
    if (!started) {
        snprintf(message, ERROR_LIMIT, "Cannot start the AutoHotkey script (Windows error %lu)", (unsigned long)failure);
        return 0;
    }
    if (!id || total) ahk_error_describe(report, total, first_line, message);
    if (!id) return 0;
    /* A script with no hotkeys may already have finished, which is not an error. */
    thread = OpenThread(SYNCHRONIZE, FALSE, id);
    thread_id = thread ? id : 0;
    return 1;
}

int ahk_apply(const wchar_t *dll_path, const char *script, size_t size, unsigned first_line, char error[ERROR_LIMIT]) {
    error[0] = 0;
    if (running ? size == running_size && !memcmp(script, running, size) : !size) {
        running_line = first_line;
        strcpy(error, running_warning);
        return 1;
    }
    if (size && !library) {
        /* Search only Fancy's folder and System32, so no other DLL can stand in. */
        library = LoadLibraryExW(dll_path, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        FARPROC entry = library ? GetProcAddress(library, "NewThread") : NULL;
        if (!entry) {
            snprintf(error, ERROR_LIMIT, "Cannot load AutoHotkey64.dll beside Fancy (Windows error %lu)", (unsigned long)GetLastError());
            if (library) FreeLibrary(library);
            library = NULL;
            return 0;
        }
        memcpy(&new_thread, &entry, sizeof new_thread);
    }
    if (!stop_thread()) {
        strcpy(error, "The running AutoHotkey script did not exit; restart Fancy to load the new one");
        return 0;
    }
    char *previous = running, *copy = size ? malloc(size) : NULL, previous_warning[ERROR_LIMIT];
    size_t previous_size = running_size;
    unsigned previous_line = running_line;
    strcpy(previous_warning, running_warning);
    running = NULL;
    running_size = 0;
    running_warning[0] = 0;
    if (size && !copy) {
        strcpy(error, "Out of memory loading the AutoHotkey script");
    } else if (!size || start_thread(script, size, first_line, error)) {
        if (copy) memcpy(copy, script, size);
        running = copy;
        running_size = size;
        running_line = first_line;
        strcpy(running_warning, error);
        free(previous);
        return 1;
    }
    free(copy);
    /* Keep the last script that loaded, as with any other invalid edit. */
    char ignored[ERROR_LIMIT];
    if (previous && start_thread(previous, previous_size, previous_line, ignored)) {
        running = previous;
        running_size = previous_size;
        running_line = previous_line;
        strcpy(running_warning, previous_warning);
    } else {
        free(previous);
    }
    return 0;
}

void ahk_stop(void) {
    stop_thread();
    free(running);
    running = NULL;
    running_size = 0;
    running_warning[0] = 0;
}
