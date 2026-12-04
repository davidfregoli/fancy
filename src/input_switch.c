#include "input_switch.h"
#include "switch_link.h"
#include <wchar.h>
#include <stdio.h>

#define CONFIGURE (WM_APP + 1)
#define SUSPEND   (WM_APP + 2)
typedef HANDLE (WINAPI *SetThreadDpi)(HANDLE);
static struct {
    HWND owner;
    HANDLE thread, started;
    DWORD tid;
    const wchar_t *directory;
    // Only the hook thread touches the following fields.
    HHOOK keyboard, mouse;
    UINT key, mods, toggle_down;
    SwitchLink *link;
    int phase, reconnect;
    BYTE owned[256], local_held[256];
    SetThreadDpi set_dpi;
    POINT restore, anchor;
    int parked;
    UINT_PTR timer;
} capture;

static SRWLOCK status_lock = SRWLOCK_INIT;
static int status;
static char last_error[ERROR_LIMIT];

static void publish(int phase, const char *error) {
    capture.phase = phase;
    AcquireSRWLockExclusive(&status_lock);
    status = phase;
    snprintf(last_error, sizeof last_error, "%s", error ? error : "");
    ReleaseSRWLockExclusive(&status_lock);
    PostMessageW(capture.owner, WM_SWITCH_STATUS, 0, 0);
}
int input_switch_status(char error[ERROR_LIMIT]) {
    AcquireSRWLockShared(&status_lock);
    int phase = status;
    if (error) strcpy(error, last_error);
    ReleaseSRWLockShared(&status_lock);
    return phase;
}

static void return_local(const char *error) {
    capture.reconnect = 0;
    if (capture.link) switch_link_cancel(capture.link);
    publish(INPUT_LOCAL, error);
    if (capture.parked) {
        // Windows invokes low-level hooks in the process's original DPI context.
        HANDLE previous = capture.set_dpi ? capture.set_dpi((HANDLE)(INT_PTR)-4) : NULL;
        SetCursorPos(capture.restore.x, capture.restore.y);
        if (previous) capture.set_dpi(previous);
    }
    capture.parked = 0;
}
static void connect_remote(void) {
    if (!capture.timer) capture.timer = SetTimer(NULL, 0, 25, NULL);
    if (capture.link) capture.reconnect = 1;
    else if (capture.timer) capture.link = switch_link_open(capture.directory);
    if (!capture.link || !capture.timer) return_local("Input switch: could not start the connection worker.");
    else publish(INPUT_CONNECTING, NULL);
}
static void forward(SwitchEvent event) {
    if (!switch_link_push(capture.link, event))
        return_local("Input switch: input queue filled. Control returned to this computer.");
}
static UINT modifiers(void) {
    static const struct { int left, right; UINT flag; } mods[] = {
        {VK_LSHIFT, VK_RSHIFT, MOD_SHIFT}, {VK_LCONTROL, VK_RCONTROL, MOD_CONTROL},
        {VK_LMENU, VK_RMENU, MOD_ALT}, {VK_LWIN, VK_RWIN, MOD_WIN}
    };
    UINT flags = 0;
    for (unsigned i = 0; i < sizeof mods / sizeof *mods; ++i) {
        int l = mods[i].left, r = mods[i].right;
        if (capture.owned[l] || capture.owned[r] || ((GetAsyncKeyState(l) | GetAsyncKeyState(r)) & 0x8000))
            flags |= mods[i].flag;
    }
    return flags;
}
// A press and its release belong to the same computer, including across a switch.
static int take_event(UINT vk, int up) {
    if (capture.local_held[vk]) {
        if (up) capture.local_held[vk] = 0;
        return 0;
    }
    if (capture.phase != INPUT_REMOTE) {
        int swallow = capture.owned[vk];
        if (up) capture.owned[vk] = 0;
        return swallow;
    }
    capture.owned[vk] = !up;
    return 1;
}
static LRESULT CALLBACK key_hook(int code, WPARAM message, LPARAM data) {
    if (code == HC_ACTION) {
        KBDLLHOOKSTRUCT *k = (KBDLLHOOKSTRUCT *)data;
        UINT vk = k->vkCode;
        int up = !!(k->flags & LLKHF_UP);
        if (vk && vk < 256) {
            // AHK marks its own SendEvent output. Alt+3 can still send an ordinary F3.
            int shortcut = !(k->flags & LLKHF_INJECTED) || !k->dwExtraInfo;
            if (shortcut && vk == capture.toggle_down) {
                if (up) capture.toggle_down = 0;
                return 1;
            }
            if (shortcut && !up && vk == capture.key &&
                ((!capture.mods && capture.phase != INPUT_LOCAL) || modifiers() == capture.mods)) {
                capture.toggle_down = vk;
                if (capture.phase == INPUT_LOCAL) connect_remote();
                else return_local(NULL);
                return 1;
            }
            if (take_event(vk, up)) {
                if (capture.phase == INPUT_REMOTE)
                    forward((SwitchEvent){SWITCH_KEY, (int)vk, (int)(k->scanCode & 255) |
                            ((k->flags & LLKHF_EXTENDED) ? 256 : 0) | (up ? 512 : 0)});
                return 1;
            }
        }
    }
    return CallNextHookEx(NULL, code, message, data);
}
static LRESULT CALLBACK mouse_hook(int code, WPARAM message, LPARAM data) {
    if (code != HC_ACTION) return CallNextHookEx(NULL, code, message, data);
    MSLLHOOKSTRUCT *m = (MSLLHOOKSTRUCT *)data;
    unsigned button = 0, vk = 0;
    int up = 0;
    switch (message) {
    case WM_MOUSEMOVE:
        if (capture.phase == INPUT_REMOTE) {
            // Suppressing this event leaves the physical pointer at the anchor.
            int dx = m->pt.x - capture.anchor.x, dy = m->pt.y - capture.anchor.y;
            if (dx || dy) forward((SwitchEvent){SWITCH_MOVE, dx, dy});
            return 1;
        }
        break;
    case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL:
        if (capture.phase == INPUT_REMOTE) {
            forward((SwitchEvent){message == WM_MOUSEWHEEL ? SWITCH_WHEEL : SWITCH_HWHEEL,
                                  (SHORT)HIWORD(m->mouseData), 0});
            return 1;
        }
        break;
    case WM_LBUTTONUP: case WM_LBUTTONDOWN: button = 1; vk = VK_LBUTTON; up = message == WM_LBUTTONUP; break;
    case WM_RBUTTONUP: case WM_RBUTTONDOWN: button = 2; vk = VK_RBUTTON; up = message == WM_RBUTTONUP; break;
    case WM_MBUTTONUP: case WM_MBUTTONDOWN: button = 3; vk = VK_MBUTTON; up = message == WM_MBUTTONUP; break;
    case WM_XBUTTONUP: case WM_XBUTTONDOWN:
        button = HIWORD(m->mouseData) == XBUTTON1 ? 4 : 5;
        vk = button == 4 ? VK_XBUTTON1 : VK_XBUTTON2; up = message == WM_XBUTTONUP; break;
    }
    if (button && take_event(vk, up)) {
        if (capture.phase == INPUT_REMOTE) forward((SwitchEvent){SWITCH_BUTTON, (int)button, up});
        return 1;
    }
    return CallNextHookEx(NULL, code, message, data);
}

static int hook_keyboard(void) {
    HHOOK hook = SetWindowsHookExW(WH_KEYBOARD_LL, key_hook, GetModuleHandleW(NULL), 0);
    if (!hook) return 0;
    if (capture.keyboard) UnhookWindowsHookEx(capture.keyboard);
    capture.keyboard = hook;
    return 1;
}
static void begin_capture(void) {
    // Precede the embedded AutoHotkey hooks while forwarding physical input.
    if (!capture.mouse) capture.mouse = SetWindowsHookExW(WH_MOUSE_LL, mouse_hook, GetModuleHandleW(NULL), 0);
    if (!capture.mouse || !hook_keyboard()) { return_local("Input switch: Windows could not install the input hooks."); return; }
    for (unsigned vk = 1; vk < 256; ++vk)
        capture.local_held[vk] = !capture.owned[vk] && vk != capture.toggle_down && !!(GetAsyncKeyState(vk) & 0x8000);
    MONITORINFO monitor = { .cbSize = sizeof monitor };
    if (!GetCursorPos(&capture.restore) ||
        !GetMonitorInfoW(MonitorFromPoint(capture.restore, MONITOR_DEFAULTTONEAREST), &monitor)) {
        return_local("Input switch: Windows could not locate the mouse."); return;
    }
    capture.anchor.x = (monitor.rcMonitor.left + monitor.rcMonitor.right) / 2;
    capture.anchor.y = (monitor.rcMonitor.top + monitor.rcMonitor.bottom) / 2;
    if (!SetCursorPos(capture.anchor.x, capture.anchor.y) || !GetCursorPos(&capture.anchor)) {
        return_local("Input switch: Windows could not position the mouse."); return;
    }
    capture.parked = 1;
    publish(INPUT_REMOTE, NULL);
}
static void check_link(void) {
    if (capture.link && switch_link_done(capture.link)) {
        char error[ERROR_LIMIT];
        int again = capture.reconnect;
        switch_link_free(capture.link, error);
        capture.link = NULL;
        if (capture.phase != INPUT_LOCAL || *error) return_local(error);
        if (again) connect_remote();
    } else if (capture.link && !capture.reconnect) {
        int ready = switch_link_ready(capture.link);
        if (capture.phase == INPUT_CONNECTING && ready) begin_capture();
        if (capture.phase == INPUT_REMOTE && !ready) return_local("Input switch: connection lost. Control returned to this computer.");
    }
    if (!capture.link && !capture.owned[VK_LBUTTON] && !capture.owned[VK_RBUTTON] &&
        !capture.owned[VK_MBUTTON] && !capture.owned[VK_XBUTTON1] && !capture.owned[VK_XBUTTON2]) {
        if (capture.mouse) UnhookWindowsHookEx(capture.mouse);
        capture.mouse = NULL;
        KillTimer(NULL, capture.timer); capture.timer = 0;
    }
}

static DWORD WINAPI listen_keys(void *unused) {
    (void)unused;
    // Low-level mouse hook coordinates are physical pixels, including on scaled monitors.
    FARPROC entry = GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetThreadDpiAwarenessContext");
    memcpy(&capture.set_dpi, &entry, sizeof capture.set_dpi);
    if (capture.set_dpi) capture.set_dpi((HANDLE)(INT_PTR)-4); // PER_MONITOR_AWARE_V2
    MSG msg;
    PeekMessageW(&msg, NULL, 0, 0, PM_NOREMOVE);
    SetEvent(capture.started);
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (msg.message == CONFIGURE) {
            capture.mods = (UINT)msg.wParam; capture.key = (UINT)msg.lParam;
            if (capture.phase != INPUT_LOCAL) return_local(NULL);
            if (capture.key) {
                if (!hook_keyboard()) publish(INPUT_LOCAL, "Input switch: could not register the keyboard hook.");
            } else if (capture.keyboard) {
                UnhookWindowsHookEx(capture.keyboard); capture.keyboard = NULL;
                memset(capture.owned, 0, sizeof capture.owned);
                memset(capture.local_held, 0, sizeof capture.local_held);
                capture.toggle_down = 0;
            }
        } else if (msg.message == SUSPEND) {
            return_local(NULL);
            capture.key = 0;
        } else if (msg.message == WM_TIMER) check_link();
    }
    return_local(NULL);
    if (capture.keyboard) UnhookWindowsHookEx(capture.keyboard);
    if (capture.mouse) UnhookWindowsHookEx(capture.mouse);
    if (capture.timer) KillTimer(NULL, capture.timer);
    if (capture.link) { char ignored[ERROR_LIMIT]; switch_link_free(capture.link, ignored); }
    return 0;
}
int input_switch_configure(HWND owner, const wchar_t *directory, Hotkey hotkey) {
    if (!capture.thread) {
        if (!hotkey.key) return 1;
        capture.owner = owner;
        capture.directory = directory;
        capture.started = CreateEventW(NULL, TRUE, FALSE, NULL);
        if (!capture.started) return 0;
        capture.thread = CreateThread(NULL, 0, listen_keys, NULL, 0, &capture.tid);
        if (capture.thread) WaitForSingleObject(capture.started, INFINITE);
        CloseHandle(capture.started);
        if (!capture.thread) return 0;
    }
    UINT vk = hotkey.key >= KEY_F1 ? VK_F1 + hotkey.key - KEY_F1 : hotkey.key;
    return PostThreadMessageW(capture.tid, CONFIGURE, hotkey.modifiers, vk);
}
void input_switch_suspend(void) {
    if (capture.thread) PostThreadMessageW(capture.tid, SUSPEND, 0, 0);
}
void input_switch_stop(void) {
    if (!capture.thread) return;
    PostThreadMessageW(capture.tid, WM_QUIT, 0, 0);
    WaitForSingleObject(capture.thread, INFINITE);
    CloseHandle(capture.thread);
    memset(&capture, 0, sizeof capture);
}
