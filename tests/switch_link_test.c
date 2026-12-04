#include "switch_worker.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#define EVENTS 640

// In child mode this executable stands in for the HTTPS helper. It checks the
// frames delivered over the real pipe without sending input to either desktop.
static int child_mode(wchar_t **args) {
    HANDLE pipe = (HANDLE)(uintptr_t)wcstoull(args[1], NULL, 16);
    HANDLE ack = (HANDLE)(uintptr_t)wcstoull(args[2], NULL, 16);
    FILE *pid = _wfopen(L"pid", L"w");
    if (!pid) return 10;
    fprintf(pid, "%lu", (unsigned long)GetCurrentProcessId());
    fclose(pid);
    int received = 0;
    for (;;) {
        if (!SetEvent(ack)) return 11;
        SwitchFrame frame;
        DWORD got;
        if (!ReadFile(pipe, &frame.count, sizeof frame.count, &got, NULL)) break;
        if (got != sizeof frame.count || frame.count > SWITCH_BATCH_LIMIT) return 12;
        DWORD bytes = frame.count * sizeof *frame.events;
        if (bytes && (!ReadFile(pipe, frame.events, bytes, &got, NULL) || got != bytes)) return 13;
        for (unsigned i = 0; i < frame.count; ++i) {
            SwitchEvent event = frame.events[i];
            if (event.kind != SWITCH_KEY || event.a != received || event.b != -received) return 14;
            ++received;
        }
        if (received == EVENTS) {
            HANDLE delivered = CreateFileW(L"delivered", GENERIC_WRITE, FILE_SHARE_READ, NULL,
                                           OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
            if (delivered == INVALID_HANDLE_VALUE) return 15;
            CloseHandle(delivered);
        }
    }
    if (GetFileAttributesW(L"stall") != INVALID_FILE_ATTRIBUTES) Sleep(20000);
    return received == EVENTS ? 0 : 16;
}

static void wait_done(SwitchLink *link) {
    ULONGLONG limit = GetTickCount64() + 6000;
    while (!switch_link_done(link) && GetTickCount64() < limit) Sleep(5);
    assert(switch_link_done(link));
}
static void failed_open(const wchar_t *dir, const char *message) {
    char error[ERROR_LIMIT];
    SwitchLink *link = switch_link_open(dir);
    assert(link);
    wait_done(link);
    switch_link_free(link, error);
    assert(strstr(error, message));
}

static void round_trip(const wchar_t *dir, int stall) {
    if (stall) {
        FILE *flag = _wfopen(L"stall", L"w");
        assert(flag); fclose(flag);
    }
    SwitchLink *link = switch_link_open(dir);
    assert(link);
    ULONGLONG limit = GetTickCount64() + 5000;
    while (!switch_link_ready(link) && !switch_link_done(link) && GetTickCount64() < limit) Sleep(5);
    assert(switch_link_ready(link));
    FILE *file = _wfopen(L"pid", L"r");
    unsigned long pid;
    assert(file && fscanf(file, "%lu", &pid) == 1);
    fclose(file);
    HANDLE worker = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    assert(worker);
    for (int i = 0; i < EVENTS; ++i)
        assert(switch_link_push(link, (SwitchEvent){SWITCH_KEY, i, -i}));
    while (GetFileAttributesW(L"delivered") == INVALID_FILE_ATTRIBUTES && GetTickCount64() < limit) Sleep(5);
    assert(GetFileAttributesW(L"delivered") != INVALID_FILE_ATTRIBUTES);
    switch_link_cancel(link);
    wait_done(link);
    char error[ERROR_LIMIT];
    switch_link_free(link, error);
    assert(!*error);
    DWORD code;
    assert(WaitForSingleObject(worker, 0) == WAIT_OBJECT_0 && GetExitCodeProcess(worker, &code));
    assert(code == (stall ? WORKER_NETWORK : 0));
    CloseHandle(worker);
    assert(DeleteFileW(L"delivered") && DeleteFileW(L"pid"));
    if (stall) assert(DeleteFileW(L"stall"));
}

int wmain(int argc, wchar_t **argv) {
    if (argc == 3) return child_mode(argv);
    assert(argc == 2);
    wchar_t temp[MAX_PATH], dir[MAX_PATH], self[32768];
    assert(GetModuleFileNameW(NULL, self, 32768));
    assert(GetTempPathW(MAX_PATH, temp) && GetTempFileNameW(temp, L"fsw", 0, dir));
    assert(DeleteFileW(dir) && CreateDirectoryW(dir, NULL) && SetCurrentDirectoryW(dir));
    failed_open(dir, "could not start");
    assert(CopyFileW(argv[1], SWITCH_WORKER_NAME, TRUE));
    failed_open(dir, "paired key");
    assert(CopyFileW(self, SWITCH_WORKER_NAME, FALSE));
    round_trip(dir, 0);
    round_trip(dir, 0);
    round_trip(dir, 1);
    assert(DeleteFileW(SWITCH_WORKER_NAME) && SetCurrentDirectoryW(temp) && RemoveDirectoryW(dir));
    puts("Helper startup, pairing failure, ordered frames, repeated EOF shutdown and stalled shutdown passed.");
    return 0;
}
