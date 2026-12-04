#include <windows.h>
#include <hidsdi.h>
#include "hid_device.h"
#include "hs80.h"
#include "hs80_input.h"

/* HS80 RGB Wireless, including its direct USB audio mode. The charge-only
 * PID 0a6a has no button channel. Both active transports use Bragi reports. */
enum { WIRED = 0x0a69, RECEIVER = 0x0a6b, REPORT_SIZE = 64, CHECK_MS = 10000 };
typedef struct {
    HANDLE command;
    HANDLE buttons, wheel; /* Borrowed Raw Input source handles. */
    DEVINST parent;
    BYTE channel; /* 0 = local USB device, 1 = headset paired to this receiver */
    BOOL restore[2];
} Headset;
enum { GET_PROPERTY = 2, SET_PROPERTY = 1, MODE = 3, PRODUCT_ID = 0x12,
       HARDWARE_MODE = 1, SOFTWARE_MODE = 2, SLEEP_ENABLED = 0x0d, SLEEP_DURATION = 0x0e };
static HANDLE stopping, changed, worker;
static volatile LONG sleep_minutes;

static void close_handles(Headset *hs) {
    if (hs->command) CloseHandle(hs->command);
    hs->command = NULL;
}

static void open_collection(const wchar_t *path, DEVINST parent, void *context) {
    Headset *devices = context;
    HANDLE file = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return;
    HIDD_ATTRIBUTES id = {0};
    id.Size = sizeof id;
    if (!HidD_GetAttributes(file, &id) || id.VendorID != 0x1b1c ||
        (id.ProductID != WIRED && id.ProductID != RECEIVER)) {
        CloseHandle(file);
        return;
    }
    Headset *hs = &devices[id.ProductID == RECEIVER];
    PHIDP_PREPARSED_DATA data;
    HIDP_CAPS caps = {0};
    if (HidD_GetPreparsedData(file, &data)) {
        HidP_GetCaps(data, &caps);
        HidD_FreePreparsedData(data);
    }
    CloseHandle(file);
    if ((hs->command || hs->buttons || hs->wheel) && hs->parent != parent) return;
    if (caps.UsagePage == 0xff42 && caps.InputReportByteLength == REPORT_SIZE) {
        if (caps.Usage == 1 && caps.OutputReportByteLength == REPORT_SIZE && !hs->command) {
            file = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
            if (file != INVALID_HANDLE_VALUE) hs->command = file;
        } else if (caps.Usage == 2 && !hs->buttons) {
            hs->buttons = hs80_input_device(path);
        }
    } else if (caps.UsagePage == 0x0c && caps.Usage == 1 && caps.InputReportByteLength == 2 && !hs->wheel) {
        hs->wheel = hs80_input_device(path);
    }
    hs->parent = parent;
}

static BOOL command(Headset *hs, BYTE channel, BYTE op, BYTE property, DWORD value, DWORD *result) {
    BYTE packet[REPORT_SIZE] = {2, (BYTE)(8 + channel), op, property, 0, (BYTE)value,
                                (BYTE)(value >> 8), (BYTE)(value >> 16), (BYTE)(value >> 24)};
    if (!hid_transfer(hs->command, TRUE, packet, REPORT_SIZE)) return FALSE;
    /* Ignore stale replies, including those addressed to the other device. */
    for (int i = 0; i < 8 && hid_transfer(hs->command, FALSE, packet, REPORT_SIZE); ++i) {
        if (packet[0] != 1 || packet[1] != channel || packet[2] != op) continue;
        if (result) *result = packet[4] | packet[5] << 8 | packet[6] << 16 | (DWORD)packet[7] << 24;
        return packet[3] == 0;
    }
    return FALSE;
}
static BOOL is_headset(Headset *hs) {
    DWORD product;
    return command(hs, hs->channel, GET_PROPERTY, PRODUCT_ID, 0, &product) &&
           ((WORD)product == WIRED || (WORD)product == 0x0a71);
}
static BOOL enable_buttons(Headset *hs) {
    for (BYTE channel = 0; channel <= hs->channel; ++channel) {
        DWORD mode;
        if (!command(hs, channel, GET_PROPERTY, MODE, 0, &mode)) return FALSE;
        if ((BYTE)mode == SOFTWARE_MODE) continue;
        if ((BYTE)mode != HARDWARE_MODE) return FALSE;
        hs->restore[channel] = TRUE;
        if (!command(hs, channel, SET_PROPERTY, MODE, SOFTWARE_MODE, NULL)) return FALSE;
    }
    return TRUE;
}
static void restore_modes(Headset *hs) {
    for (int channel = hs->channel; channel >= 0; --channel)
        if (hs->restore[channel]) command(hs, (BYTE)channel, SET_PROPERTY, MODE, HARDWARE_MODE, NULL);
}

/* The headset keeps the timer across power cycles, so write only on a difference. */
static BOOL sync_property(Headset *hs, BYTE property, DWORD value) {
    DWORD current;
    return command(hs, hs->channel, GET_PROPERTY, property, 0, &current) &&
           (current == value || command(hs, hs->channel, SET_PROPERTY, property, value, NULL));
}
/* Best effort: a failure must not cost the wheel, and the next check retries. */
static void apply_sleep_timer(Headset *hs) {
    DWORD minutes = (DWORD)InterlockedCompareExchange(&sleep_minutes, 0, 0);
    if (minutes && sync_property(hs, SLEEP_ENABLED, 1)) sync_property(hs, SLEEP_DURATION, minutes * 60000);
}

static DWORD WINAPI run(void *unused) {
    (void)unused;
    HANDLE signals[] = {stopping, changed};
    while (WaitForSingleObject(stopping, 0) == WAIT_TIMEOUT) {
        ResetEvent(changed);
        Headset devices[2] = {0};
        devices[1].channel = 1;
        hid_each_interface(open_collection, devices);
        DWORD retry = INFINITE;
        for (int i = 0; i < 2; ++i) {
            Headset *hs = &devices[i];
            if (!hs->command || !hs->buttons) continue;
            retry = CHECK_MS; /* Wireless headset can wake without USB re-enumeration. */
            if (!is_headset(hs)) continue;
            if (!enable_buttons(hs)) {
                restore_modes(hs);
                continue;
            }
            hs80_input_select(hs->buttons, hs->wheel, hs->channel);
            apply_sleep_timer(hs);
            while (WaitForMultipleObjects(2, signals, FALSE, CHECK_MS) == WAIT_TIMEOUT && enable_buttons(hs))
                apply_sleep_timer(hs);
            hs80_input_select(NULL, NULL, 0);
            restore_modes(hs);
            break;
        }
        close_handles(&devices[0]);
        close_handles(&devices[1]);
        WaitForMultipleObjects(2, signals, FALSE, retry);
    }
    return 0;
}

int hs80_start(void) {
    if (worker) return 1;
    if (!hs80_input_start()) return 0;
    stopping = CreateEventW(NULL, TRUE, FALSE, NULL);
    changed = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (stopping && changed) worker = CreateThread(NULL, 0, run, NULL, 0, NULL);
    if (!worker) hs80_stop();
    return worker != NULL;
}
void hs80_set_sleep_minutes(unsigned minutes) {
    InterlockedExchange(&sleep_minutes, (LONG)minutes);
}
void hs80_devices_changed(void) {
    if (changed) SetEvent(changed);
}
void hs80_stop(void) {
    if (worker) {
        SetEvent(stopping);
        WaitForSingleObject(worker, INFINITE);
        CloseHandle(worker);
        worker = NULL;
    }
    if (changed) CloseHandle(changed);
    if (stopping) CloseHandle(stopping);
    changed = stopping = NULL;
    hs80_input_stop();
}
