#include <windows.h>
#include <hidsdi.h>
#include <stdlib.h>
#include <string.h>
#include "deck.h"
#include "deck_jpeg.h"
#include "deck_strip.h"
#include "hid_device.h"
#include "usage.h"

/* Stream Deck+. Only the touch strip is written; keys and dials stay untouched. */
enum { VENDOR = 0x0fd9, PRODUCT = 0x0084, UPDATE_MS = 5000, JPEG_LIMIT = 65536 };
typedef struct {
    BYTE pixels[STRIP_PIXEL_BYTES];
    BYTE jpeg[JPEG_LIMIT];
    BYTE report[STRIP_REPORT_SIZE];
} Frame;
static HANDLE stopping, changed, worker;
static volatile LONG fan_step;

static void find_deck(const wchar_t *path, DEVINST parent, void *context) {
    (void)parent;
    HANDLE *deck = context;
    if (*deck != INVALID_HANDLE_VALUE) return;
    /* Zero access reads the identity of any collection without claiming it. */
    HANDLE file = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return;
    HIDD_ATTRIBUTES id = {0};
    id.Size = sizeof id;
    PHIDP_PREPARSED_DATA data;
    HIDP_CAPS caps = {0};
    if (HidD_GetAttributes(file, &id) && id.VendorID == VENDOR && id.ProductID == PRODUCT &&
        HidD_GetPreparsedData(file, &data)) {
        HidP_GetCaps(data, &caps);
        HidD_FreePreparsedData(data);
    }
    CloseHandle(file);
    if (caps.OutputReportByteLength == STRIP_REPORT_SIZE)
        *deck = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
}

static BOOL show(HANDLE deck, Frame *frame) {
    DWORD size = deck_jpeg_encode(frame->pixels, frame->jpeg, sizeof frame->jpeg);
    if (!size) return FALSE;
    for (unsigned i = 0; strip_report(frame->jpeg, size, i, frame->report); ++i)
        if (!hid_transfer(deck, TRUE, frame->report, sizeof frame->report)) return FALSE;
    return TRUE;
}

/* Returns when stopping, when any device changes, or when the Deck stops accepting frames. */
static void update(HANDLE deck, Frame *frame, StripHistory *history, HANDLE signals[2]) {
    usage_open();
    while (WaitForMultipleObjects(2, signals, FALSE, UPDATE_MS) == WAIT_TIMEOUT) {
        StripLevels now = {0};
        now.fan = (unsigned)InterlockedCompareExchange(&fan_step, 0, 0);
        usage_read(&now.gpu, &now.vram, &now.ram);
        strip_history_add(history, &now);
        strip_render(history, frame->pixels);
        if (!show(deck, frame)) break;
    }
    usage_close();
    if (WaitForSingleObject(stopping, 0) == WAIT_OBJECT_0) {
        memset(frame->pixels, 0, sizeof frame->pixels);
        show(deck, frame);
    }
}

static DWORD WINAPI run(void *unused) {
    (void)unused;
    HANDLE signals[] = {stopping, changed};
    /* Outlives reconnection, so an unrelated device change does not wipe the charts. */
    StripHistory history = {0};
    while (WaitForSingleObject(stopping, 0) == WAIT_TIMEOUT) {
        ResetEvent(changed);
        HANDLE deck = INVALID_HANDLE_VALUE;
        hid_each_interface(find_deck, &deck);
        DWORD retry = INFINITE;
        if (deck != INVALID_HANDLE_VALUE) {
            Frame *frame = malloc(sizeof *frame);
            if (frame && deck_jpeg_open()) {
                update(deck, frame, &history, signals);
                deck_jpeg_close();
            }
            free(frame);
            CloseHandle(deck);
            retry = UPDATE_MS;
        }
        WaitForMultipleObjects(2, signals, FALSE, retry);
    }
    return 0;
}

int deck_start(void) {
    if (worker) return 1;
    stopping = CreateEventW(NULL, TRUE, FALSE, NULL);
    changed = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (stopping && changed) worker = CreateThread(NULL, 0, run, NULL, 0, NULL);
    if (!worker) deck_stop();
    return worker != NULL;
}
void deck_set_fan(unsigned preset, unsigned count) {
    InterlockedExchange(&fan_step, (LONG)strip_fan_step(preset, count));
}
void deck_devices_changed(void) {
    if (changed) SetEvent(changed);
}
void deck_stop(void) {
    if (worker) {
        SetEvent(stopping);
        WaitForSingleObject(worker, INFINITE);
        CloseHandle(worker);
        worker = NULL;
    }
    if (changed) CloseHandle(changed);
    if (stopping) CloseHandle(stopping);
    changed = stopping = NULL;
}
