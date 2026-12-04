#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <stdlib.h>
#include <wchar.h>
#include "hs80.h"
#include "hs80_input.h"
#include "media_seek.h"

enum { ROUTE = WM_APP + 1, RESTORE_TIMER = 1, RESTORE_WINDOW_MS = 180, HOLD_MS = 700 };
static const wchar_t window_class[] = L"Fancy.HS80.Input";
static HWND window;
static BOOL com_initialized;
static IMMDeviceEnumerator *devices;
static HANDLE button_source, wheel_source;
static BYTE channel;
static BOOL down, turned;
static DWORD pressed_at;
static int tap_shortcut;

/* Owned by the input thread, pinned to the output selected at press time. */
static IAudioEndpointVolume *endpoint;
static float saved_level;
static BOOL saved_mute;
static ULONGLONG restore_until;

static void forget_volume(void) {
    KillTimer(window, RESTORE_TIMER);
    restore_until = 0;
    if (endpoint) IAudioEndpointVolume_Release(endpoint);
    endpoint = NULL;
}

static void capture_volume(void) {
    if (!devices) return;
    IMMDevice *output;
    if (FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(devices, eRender, eMultimedia, &output))) return;
    HRESULT hr = IMMDevice_Activate(output, &IID_IAudioEndpointVolume, CLSCTX_ALL, NULL, (void **)&endpoint);
    IMMDevice_Release(output);
    if (FAILED(hr)) return;
    if (FAILED(IAudioEndpointVolume_GetMasterVolumeLevelScalar(endpoint, &saved_level)) ||
        FAILED(IAudioEndpointVolume_GetMute(endpoint, &saved_mute))) forget_volume();
}

static void restore_volume(void) {
    if (!endpoint || !restore_until) return;
    float level;
    BOOL mute;
    if (SUCCEEDED(IAudioEndpointVolume_GetMasterVolumeLevelScalar(endpoint, &level)) && level != saved_level)
        IAudioEndpointVolume_SetMasterVolumeLevelScalar(endpoint, saved_level, NULL);
    if (SUCCEEDED(IAudioEndpointVolume_GetMute(endpoint, &mute)) && mute != saved_mute)
        IAudioEndpointVolume_SetMute(endpoint, saved_mute, NULL);
}

/* Presses the keys in order and releases them in reverse. If Windows inserts only part
 * of the sequence, the keys it left down are released. */
static void tap_keys(const WORD *keys, const WORD *scans, DWORD flags, UINT count) {
    INPUT events[4] = {0};
    UINT total = 2 * count;
    for (UINT i = 0; i < count; ++i) {
        INPUT *press = &events[i], *release = &events[total - 1 - i];
        press->type = INPUT_KEYBOARD;
        press->ki.wVk = keys[i];
        press->ki.wScan = scans ? scans[i] : 0;
        press->ki.dwFlags = flags;
        *release = *press;
        release->ki.dwFlags |= KEYEVENTF_KEYUP;
    }
    UINT sent = SendInput(total, events, sizeof(INPUT));
    if (sent && sent < total) {
        UINT first = sent <= count ? total - sent : sent;
        SendInput(total - first, events + first, sizeof(INPUT));
    }
}
static void media_key(WORD key) {
    tap_keys(&key, NULL, KEYEVENTF_EXTENDEDKEY, 1);
}
/* Ctrl and the key left of 1, which is ` on a US layout (vkC0sc029 in AutoHotkey). */
static void shortcut_key(void) {
    static const WORD keys[] = {VK_LCONTROL, VK_OEM_3}, scans[] = {0x1d, 0x29};
    tap_keys(keys, scans, 0, 2);
}

static void button_change(BOOL pressed) {
    if (pressed == down) return;
    down = pressed;
    if (pressed) {
        restore_volume();
        forget_volume();
        turned = FALSE;
        pressed_at = (DWORD)GetMessageTime();
        if (wheel_source) capture_volume();
    } else {
        if (!turned) {
            DWORD duration = (DWORD)GetMessageTime() - pressed_at;
            if (duration >= HOLD_MS) media_seek_back();
            else if (tap_shortcut) shortcut_key();
            else media_key(VK_MEDIA_PLAY_PAUSE);
        }
        if (!restore_until) forget_volume();
    }
}

static void wheel_turn(BYTE direction) {
    if (!down) {
        /* An ordinary notch owns its native volume change, even immediately after release. */
        forget_volume();
        return;
    }
    turned = TRUE;
    if (!endpoint) return;
    /* Core Audio can apply the native notch on either side of WM_INPUT. */
    restore_until = GetTickCount64() + RESTORE_WINDOW_MS;
    if (!SetTimer(window, RESTORE_TIMER, USER_TIMER_MINIMUM, NULL)) {
        restore_volume();
        restore_until = 0;
        return;
    }
    restore_volume();
    media_key(direction == 1 ? VK_MEDIA_NEXT_TRACK : VK_MEDIA_PREV_TRACK);
}

static void raw_input(HRAWINPUT handle) {
    /* Windows can batch HID reports. Size from the header before allocating. */
    RAWINPUTHEADER header;
    UINT size = sizeof header;
    if (GetRawInputData(handle, RID_HEADER, &header, &size, sizeof header) != sizeof header ||
        header.dwType != RIM_TYPEHID || !header.hDevice ||
        (header.hDevice != button_source && header.hDevice != wheel_source)) return;
    union { RAWINPUT aligned; BYTE bytes[256]; } local;
    RAWINPUT *raw = header.dwSize <= sizeof local ? &local.aligned : malloc(header.dwSize);
    if (!raw) return;
    size = header.dwSize;
    if (GetRawInputData(handle, RID_INPUT, raw, &size, sizeof header) == header.dwSize &&
        size >= offsetof(RAWINPUT, data.hid.bRawData)) {
        const RAWHID *hid = &raw->data.hid;
        UINT stride = header.hDevice == button_source ? 64 : 2;
        if (hid->dwSizeHid == stride && hid->dwCount <= (size - offsetof(RAWINPUT, data.hid.bRawData)) / stride) {
            for (DWORD i = 0; i < hid->dwCount; ++i) {
                const BYTE *p = hid->bRawData + i * stride;
                if (header.hDevice == button_source) {
                    if (p[0] == 3 && p[1] == channel && p[2] == 2) button_change((p[3] & 1) != 0);
                } else if (p[0] == 0x0e && (p[1] == 1 || p[1] == 2)) {
                    wheel_turn(p[1]);
                }
            }
        }
    }
    if (raw != &local.aligned) free(raw);
}

static LRESULT CALLBACK input_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case ROUTE:
    case ROUTE + 1:
        restore_volume();
        forget_volume();
        down = turned = FALSE;
        button_source = (HANDLE)wparam;
        wheel_source = (HANDLE)lparam;
        channel = (BYTE)(message - ROUTE);
        return 0;
    case WM_INPUT:
        raw_input((HRAWINPUT)lparam);
        break;
    case WM_TIMER:
        if (wparam == RESTORE_TIMER && restore_until) {
            restore_volume();
            if (GetTickCount64() >= restore_until) {
                KillTimer(hwnd, RESTORE_TIMER);
                restore_until = 0;
                if (!down) forget_volume();
            }
        }
        return 0;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

HANDLE hs80_input_device(const wchar_t *interface_path) {
    UINT count = 0;
    if (GetRawInputDeviceList(NULL, &count, sizeof(RAWINPUTDEVICELIST)) != 0 || !count) return NULL;
    RAWINPUTDEVICELIST *list = calloc(count, sizeof *list);
    UINT capacity = (UINT)wcslen(interface_path) + 1;
    wchar_t *path = calloc(capacity, sizeof *path);
    HANDLE match = NULL;
    if (list && path) {
        UINT n = GetRawInputDeviceList(list, &count, sizeof *list);
        for (UINT i = 0; n != (UINT)-1 && i < n; ++i) {
            UINT length = capacity;
            if (list[i].dwType == RIM_TYPEHID &&
                GetRawInputDeviceInfoW(list[i].hDevice, RIDI_DEVICENAME, path, &length) != (UINT)-1 &&
                !_wcsicmp(path, interface_path)) {
                match = list[i].hDevice;
                break;
            }
        }
    }
    free(path);
    free(list);
    return match;
}

void hs80_set_tap_shortcut(int enabled) {
    tap_shortcut = enabled;
}

void hs80_input_select(HANDLE button, HANDLE wheel, BYTE route_channel) {
    PostMessageW(window, ROUTE + route_channel, (WPARAM)button, (LPARAM)wheel);
}

int hs80_input_start(void) {
    HINSTANCE instance = GetModuleHandleW(NULL);
    WNDCLASSW wc = {0};
    wc.hInstance = instance;
    wc.lpfnWndProc = input_proc;
    wc.lpszClassName = window_class;
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return 0;
    window = CreateWindowExW(0, window_class, NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, instance, NULL);
    if (!window) return 0;
    RAWINPUTDEVICE inputs[] = {{0xff42, 2, RIDEV_INPUTSINK, window}, {0x0c, 1, RIDEV_INPUTSINK, window}};
    if (!RegisterRawInputDevices(inputs, 2, sizeof *inputs)) {
        DestroyWindow(window);
        window = NULL;
        return 0;
    }
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    com_initialized = SUCCEEDED(hr);
    if (com_initialized || hr == RPC_E_CHANGED_MODE)
        CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&devices);
    return 1;
}

void hs80_input_stop(void) {
    if (!window) return;
    media_seek_stop();
    RAWINPUTDEVICE inputs[] = {{0xff42, 2, RIDEV_REMOVE, NULL}, {0x0c, 1, RIDEV_REMOVE, NULL}};
    RegisterRawInputDevices(inputs, 2, sizeof *inputs);
    restore_volume();
    forget_volume();
    down = turned = FALSE;
    button_source = wheel_source = NULL;
    DestroyWindow(window);
    window = NULL;
    if (devices) IMMDeviceEnumerator_Release(devices);
    devices = NULL;
    if (com_initialized) CoUninitialize();
    com_initialized = FALSE;
}
