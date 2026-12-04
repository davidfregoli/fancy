// The job-list creation attribute is available on Windows 10 and newer.
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0a00
#include "switch_worker.h"
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#define QUEUE_LIMIT 1024
struct SwitchLink {
    const wchar_t *directory;
    HANDLE wake, stop, thread;
    CRITICAL_SECTION lock;
    SwitchEvent queue[QUEUE_LIMIT];
    unsigned head, count;
    volatile LONG ready, last_ack;
    char error[ERROR_LIMIT];
};

typedef struct { HANDLE job, process, pipe, ack; } Worker;

static DWORD start_worker(Worker *worker, const wchar_t *directory) {
    SECURITY_ATTRIBUTES inherit = {sizeof inherit, NULL, TRUE};
    HANDLE read_pipe = NULL;
    PROCESS_INFORMATION child = {0};
    STARTUPINFOEXW startup = {0};
    startup.StartupInfo.cb = sizeof startup;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {0};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    DWORD error = 0;
    SIZE_T bytes = 0;
    int initialized = 0;
    // This runs on the relay thread so starting a process cannot block either input hook.
    wchar_t path[32768], args[96];
    if (swprintf(path, 32768, L"%ls\\%ls", directory, SWITCH_WORKER_NAME) < 0)
        return ERROR_FILENAME_EXCED_RANGE;
    worker->job = CreateJobObjectW(NULL, NULL);
    worker->ack = CreateEventW(&inherit, FALSE, FALSE, NULL);
    if (!worker->job || !worker->ack ||
        !SetInformationJobObject(worker->job, JobObjectExtendedLimitInformation, &limits, sizeof limits) ||
        !CreatePipe(&read_pipe, &worker->pipe, &inherit, sizeof(SwitchFrame) * 2) ||
        !SetHandleInformation(worker->pipe, HANDLE_FLAG_INHERIT, 0)) goto failed;

    HANDLE pass[] = {read_pipe, worker->ack};
    swprintf(args, 96, L"%ls %llx %llx", SWITCH_WORKER_NAME,
             (unsigned long long)(uintptr_t)read_pipe, (unsigned long long)(uintptr_t)worker->ack);
    InitializeProcThreadAttributeList(NULL, 2, 0, &bytes);
    startup.lpAttributeList = malloc(bytes);
    if (!startup.lpAttributeList) { error = ERROR_OUTOFMEMORY; goto finish; }
    if (!InitializeProcThreadAttributeList(startup.lpAttributeList, 2, 0, &bytes)) goto failed;
    initialized = 1;
    if (!UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                   pass, sizeof pass, NULL, NULL) ||
        !UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST,
                                   &worker->job, sizeof worker->job, NULL, NULL) ||
        !CreateProcessW(path, args, NULL, NULL, TRUE, EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW,
                        NULL, directory, &startup.StartupInfo, &child)) goto failed;
    CloseHandle(child.hThread);
    worker->process = child.hProcess;
    goto finish;
failed:
    error = GetLastError();
finish:
    if (initialized) DeleteProcThreadAttributeList(startup.lpAttributeList);
    free(startup.lpAttributeList);
    if (read_pipe) CloseHandle(read_pipe);
    return error;
}

static void fill_frame(SwitchLink *link, SwitchFrame *frame) {
    EnterCriticalSection(&link->lock);
    frame->count = link->count < SWITCH_BATCH_LIMIT ? link->count : SWITCH_BATCH_LIMIT;
    for (unsigned i = 0; i < frame->count; ++i) frame->events[i] = link->queue[(link->head + i) % QUEUE_LIMIT];
    link->head = (link->head + frame->count) % QUEUE_LIMIT;
    link->count -= frame->count;
    if (link->count) SetEvent(link->wake);
    LeaveCriticalSection(&link->lock);
}

static void relay(SwitchLink *link, const Worker *worker) {
    HANDLE ack[] = {link->stop, worker->process, worker->ack};
    HANDLE input[] = {link->stop, worker->process, link->wake};
    SwitchFrame frame;
    DWORD timeout = 8000;
    while (WaitForMultipleObjects(3, ack, FALSE, timeout) == WAIT_OBJECT_0 + 2) {
        InterlockedExchange(&link->last_ack, (LONG)GetTickCount());
        InterlockedExchange(&link->ready, 1);
        DWORD wait = WaitForMultipleObjects(3, input, FALSE, 300);
        if (wait != WAIT_OBJECT_0 + 2 && wait != WAIT_TIMEOUT) break;
        fill_frame(link, &frame);
        DWORD size = sizeof frame.count + frame.count * sizeof *frame.events, wrote;
        if (!WriteFile(worker->pipe, &frame, size, &wrote, NULL) || wrote != size) break;
        timeout = 1800;
    }
    InterlockedExchange(&link->ready, 0);
}

static void worker_error(SwitchLink *link, DWORD code) {
    if (code >= WORKER_HTTP_BASE + 100 && code <= WORKER_HTTP_BASE + 599)
        snprintf(link->error, ERROR_LIMIT, "Input switch: receiver returned HTTP %lu (401 pairing, 409 busy, 503 desktop unavailable).",
                 (unsigned long)(code - WORKER_HTTP_BASE));
    else if (code == WORKER_PAIRING)
        strcpy(link->error, "Input switch: could not read the paired key. Run tools/pair-switch.ps1.");
    else if (code == WORKER_NETWORK || !code)
        strcpy(link->error, "Input switch: 5800x3d did not acknowledge the HTTPS request.");
    else
        strcpy(link->error, "Input switch: the connection helper stopped unexpectedly.");
}

static DWORD WINAPI supervise(void *context) {
    SwitchLink *link = context;
    Worker worker = {0};
    if (WaitForSingleObject(link->stop, 0) == WAIT_OBJECT_0) return 0;
    DWORD error = start_worker(&worker, link->directory);
    if (error)
        snprintf(link->error, ERROR_LIMIT, "Input switch: could not start fancy-switch.exe (Windows error %lu).", (unsigned long)error);
    else
        relay(link, &worker);
    // EOF requests /close. A stalled network operation gets a bounded grace period.
    if (worker.pipe) CloseHandle(worker.pipe);
    if (worker.process) {
        if (WaitForSingleObject(worker.process, 1800) != WAIT_OBJECT_0) {
            TerminateJobObject(worker.job, WORKER_NETWORK);
            WaitForSingleObject(worker.process, INFINITE);
        }
        if (WaitForSingleObject(link->stop, 0) != WAIT_OBJECT_0) {
            DWORD code = WORKER_IPC;
            GetExitCodeProcess(worker.process, &code);
            worker_error(link, code);
        }
        CloseHandle(worker.process);
    }
    if (worker.ack) CloseHandle(worker.ack);
    if (worker.job) CloseHandle(worker.job);
    return 0;
}

SwitchLink *switch_link_open(const wchar_t *directory) {
    // Release the queue pages back to Windows with the session.
    SwitchLink *link = VirtualAlloc(NULL, sizeof *link, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!link) return NULL;
    link->directory = directory;
    InitializeCriticalSection(&link->lock);
    link->wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    link->stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (link->wake && link->stop) link->thread = CreateThread(NULL, 0, supervise, link, 0, NULL);
    if (link->thread) return link;
    if (link->wake) CloseHandle(link->wake);
    if (link->stop) CloseHandle(link->stop);
    DeleteCriticalSection(&link->lock);
    VirtualFree(link, 0, MEM_RELEASE);
    return NULL;
}

int switch_link_ready(SwitchLink *link) {
    return InterlockedCompareExchange(&link->ready, 0, 0) &&
           GetTickCount() - (DWORD)InterlockedCompareExchange(&link->last_ack, 0, 0) < 1800;
}
int switch_link_push(SwitchLink *link, SwitchEvent event) {
    EnterCriticalSection(&link->lock);
    unsigned tail = (link->head + link->count) % QUEUE_LIMIT;
    int ok = 1;
    if (event.kind == SWITCH_MOVE && link->count && link->queue[(tail + QUEUE_LIMIT - 1) % QUEUE_LIMIT].kind == SWITCH_MOVE) {
        SwitchEvent *last = &link->queue[(tail + QUEUE_LIMIT - 1) % QUEUE_LIMIT];
        last->a += event.a; last->b += event.b;
    } else if (link->count == QUEUE_LIMIT) ok = 0;
    else { link->queue[tail] = event; ++link->count; }
    LeaveCriticalSection(&link->lock);
    SetEvent(link->wake);
    return ok;
}
void switch_link_cancel(SwitchLink *link) { SetEvent(link->stop); }
int switch_link_done(SwitchLink *link) { return WaitForSingleObject(link->thread, 0) == WAIT_OBJECT_0; }
void switch_link_free(SwitchLink *link, char error[ERROR_LIMIT]) {
    WaitForSingleObject(link->thread, INFINITE);
    strcpy(error, link->error);
    CloseHandle(link->thread); CloseHandle(link->wake); CloseHandle(link->stop);
    DeleteCriticalSection(&link->lock);
    SecureZeroMemory(link, sizeof *link);
    VirtualFree(link, 0, MEM_RELEASE);
}
