#include <windows.h>
#include <shellapi.h>
#include <dbt.h>
#include <wtsapi32.h>
#include <shlobj.h>
#include <stdio.h>
#include <wchar.h>
#include "ahk.h"
#include "deck.h"
#include "hardware.h"
#include "hs80.h"
#include "input_switch.h"

#define TRAY_MESSAGE (WM_APP + 1)
#define RELOAD_TIMER 1
#define TRAY_RETRY_TIMER 2
#define MENU_EDIT 1
#define MENU_EXIT 2
#define HOTKEY_BASE 100
#define BINDING_LIMIT 10
typedef struct { UINT modifiers, key; int direction; } Binding;
static const wchar_t *class_name = L"Fancy.FanPresets.1";
static struct {
    HWND window;
    NOTIFYICONDATAW tray;
    UINT taskbar_created;
    Config config;
    Hardware hardware;
    Hotkey switch_input;
    int session_locked;
    Binding bindings[BINDING_LIMIT];
    unsigned binding_count, current;
    int dry_run, ready, suspended, quitting, registered, icon_added, script_problem, tap_shortcut;
    HICON icons[2];
    wchar_t directory[32768], config_path[32768], module_path[32768], log_path[32768], ahk_path[32768];
    FILETIME config_time;
} app;

static void log_error(const char *text) {
    /* One bounded error record, no polling log or unbounded accumulation. */
    FILE *f = _wfopen(app.log_path, L"w");
    if (f) { SYSTEMTIME t; GetLocalTime(&t); fprintf(f, "%04u-%02u-%02u %02u:%02u:%02u %s\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, text); fclose(f); }
}
static void refresh_tray_tip(void) {
    if (app.icon_added) {
        app.tray.uFlags = NIF_TIP | NIF_SHOWTIP;
        Shell_NotifyIconW(NIM_MODIFY, &app.tray);
    }
}
static void report_error(const char *text) {
    log_error(text);
    wcscpy(app.tray.szTip, L"Fancy: error - see fancy-error.log");
    refresh_tray_tip();
}
static void update_status(void) {
    int mode = input_switch_status(NULL);
    const wchar_t *remote = mode == INPUT_REMOTE ? L" | Input: 5800x3d" : mode == INPUT_CONNECTING ? L" | Input: connecting" : L"";
    if (app.ready) {
        const Preset *p = &app.config.presets[app.current];
        wchar_t name[NAME_LIMIT];
        MultiByteToWideChar(CP_UTF8, 0, p->name, -1, name, NAME_LIMIT);
        swprintf(app.tray.szTip, 128, L"Fancy%ls%ls: %ls | Fan #1 %u%% | Fan #2 %u%%%ls%ls%ls",
                 app.dry_run ? L" (dry run)" : L"", remote, name, p->percent[0], p->percent[1], app.suspended ? L" (suspended)" : L"",
                 app.tap_shortcut ? L" | HS80 click: Ctrl+`" : L"", app.script_problem ? L" | AutoHotkey: see log" : L"");
    } else swprintf(app.tray.szTip, 128, L"Fancy%ls: inactive - check fancy-error.log", remote);
    deck_set_fan(app.current, app.ready ? app.config.count : 0);
    SetWindowTextW(app.window, app.tray.szTip);
    refresh_tray_tip();
}
static void register_tray_icon(void) {
    app.tray.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    /* Explorer can still have the icon when it broadcasts TaskbarCreated. */
    app.icon_added = Shell_NotifyIconW(NIM_ADD, &app.tray) ||
                     Shell_NotifyIconW(NIM_MODIFY, &app.tray);
    if (app.icon_added) {
        KillTimer(app.window, TRAY_RETRY_TIMER);
        app.tray.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &app.tray);
    } else if (!SetTimer(app.window, TRAY_RETRY_TIMER, 2000, NULL)) {
        log_error("Could not schedule tray icon retry");
    }
}
static int load_config(Config *c, char error[ERROR_LIMIT]) {
    HANDLE file = CreateFileW(app.config_path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) { snprintf(error, ERROR_LIMIT, "Cannot open fancy.cfg (Windows error %lu)", (unsigned long)GetLastError()); return 0; }
    char buffer[CONFIG_LIMIT + 1]; DWORD size = 0;
    int ok = ReadFile(file, buffer, sizeof buffer, &size, NULL) && size <= CONFIG_LIMIT;
    CloseHandle(file);
    if (!ok) { strcpy(error, "Cannot read config, or it exceeds 8 KB"); return 0; }
    return config_parse(buffer, size, c, error);
}
static int append_binding(Binding *b, unsigned *count, UINT modifiers, UINT key, int direction) {
    for (unsigned i = 0; i < *count; ++i)
        if (b[i].modifiers == modifiers && b[i].key == key && b[i].direction == direction) return 1;
    if (*count == BINDING_LIMIT) return 0;
    b[(*count)++] = (Binding){modifiers, key, direction};
    return 1;
}
static int append_bindings(Hotkey hotkey, int direction, Binding *b, unsigned *count) {
    UINT modifiers = hotkey.modifiers | MOD_NOREPEAT, key = hotkey.key;
    if (key == KEY_PLUS || key == KEY_MINUS) {
        SHORT mapping = VkKeyScanW(key == KEY_PLUS ? L'+' : L'-');
        if (mapping == -1) return 0;
        UINT physical_key = (UINT)(mapping & 255);
        /* A shortcut names a key, not a character to type. On US keyboards
         * Ctrl+Alt+the +/= key must work without an extra Shift modifier.
         * Also accept the character-producing modifiers for either habit. */
        UINT extra = (UINT)((mapping >> 8) & 7);
        UINT character_modifiers = modifiers | (extra & 1 ? MOD_SHIFT : 0) | (extra & 2 ? MOD_CONTROL : 0) | (extra & 4 ? MOD_ALT : 0);
        UINT numpad_key = key == KEY_PLUS ? VK_ADD : VK_SUBTRACT;
        return append_binding(b, count, modifiers, physical_key, direction) &&
               append_binding(b, count, modifiers | MOD_SHIFT, physical_key, direction) &&
               append_binding(b, count, character_modifiers, physical_key, direction) &&
               append_binding(b, count, modifiers, numpad_key, direction) &&
               append_binding(b, count, modifiers | MOD_SHIFT, numpad_key, direction);
    } else {
        if (key >= KEY_F1) key = VK_F1 + key - KEY_F1;
        return append_binding(b, count, modifiers, key, direction);
    }
}
static void unregister_bindings(void) {
    if (app.registered) for (unsigned i = 0; i < app.binding_count; ++i) UnregisterHotKey(app.window, HOTKEY_BASE + (int)i);
    app.registered = 0;
}
static int register_list(const Binding *b, unsigned count) {
    for (unsigned i = 0; i < count; ++i) {
        if (!RegisterHotKey(app.window, HOTKEY_BASE + (int)i, b[i].modifiers, b[i].key)) {
            for (unsigned j = 0; j < i; ++j) UnregisterHotKey(app.window, HOTKEY_BASE + (int)j);
            return 0;
        }
    }
    return 1;
}
static int change_bindings(const Config *c, char error[ERROR_LIMIT]) {
    Binding next[BINDING_LIMIT] = {0}; unsigned count = 0;
    if (!append_bindings(c->increase, 1, next, &count) || !append_bindings(c->decrease, -1, next, &count)) {
        strcpy(error, "Keyboard layout has no Plus or Minus mapping"); return 0;
    }
    for (unsigned i = 0; i < count; ++i) for (unsigned j = 0; j < i; ++j)
        if (next[i].key == next[j].key && next[i].modifiers == next[j].modifiers) { strcpy(error, "Hotkeys overlap on this keyboard layout"); return 0; }
    if (app.registered && count == app.binding_count && !memcmp(next, app.bindings, count * sizeof *next)) return 1;
    int had_bindings = app.registered;
    unregister_bindings();
    if (!register_list(next, count)) {
        strcpy(error, "A hotkey is already in use. Change increase/decrease in fancy.cfg");
        if (had_bindings) app.registered = register_list(app.bindings, app.binding_count);
        if (had_bindings && !app.registered) strcpy(error, "New and previous hotkeys could not be registered; restart Fancy");
        return 0;
    }
    memcpy(app.bindings, next, sizeof next); app.binding_count = count; app.registered = 1;
    return 1;
}
static int apply_preset(const Config *c, unsigned index) {
    if (app.dry_run || app.suspended) return 1;
    if (!app.hardware.saved && !hardware_open(&app.hardware, app.module_path)) return 0;
    return hardware_apply(&app.hardware, c->presets[index].percent);
}
static void hardware_fault(void) {
    char error[ERROR_LIMIT]; strcpy(error, app.hardware.error);
    if (!hardware_close(&app.hardware)) strcpy(error, app.hardware.error);
    app.ready = 0;
    unregister_bindings();
    update_status();
    report_error(error);
}
/* Independent of the fans, so FanControl or a hardware fault cannot stop the remaps. */
static void apply_script(const Config *c) {
    if (app.dry_run) return;
    char error[ERROR_LIMIT];
    /* A script that fails to load leaves the previous one running; warnings do not stop it. */
    int loaded = ahk_apply(app.ahk_path, c->script, c->script_size, c->script_line, error);
    app.script_problem = !loaded || *error;
    if (*error) report_error(error);
}
static void reload_config(void) {
    Config next; char error[ERROR_LIMIT];
    if (!load_config(&next, error)) { report_error(error); return; }
    apply_script(&next);
    app.switch_input = next.switch_input;
    if (!app.dry_run && !app.suspended && !app.session_locked &&
        !input_switch_configure(app.window, app.directory, app.switch_input))
        report_error("Could not start the input switch");
    unsigned index = next.initial;
    if (app.ready) {
        int found = preset_find(&next, app.config.presets[app.current].name);
        if (found >= 0) index = (unsigned)found;
    }
    if (!change_bindings(&next, error)) { report_error(error); return; }
    if (!apply_preset(&next, index)) { hardware_fault(); return; }
    app.config = next; app.current = index; app.ready = 1;
    hs80_set_sleep_minutes(next.headset_sleep_minutes);
    update_status();
}
static void step(int direction) {
    if (!app.ready || app.suspended) return;
    unsigned index = preset_step(app.current, app.config.count, direction);
    if (index == app.current) return;
    if (!apply_preset(&app.config, index)) { hardware_fault(); return; }
    app.current = index; update_status();
}
static void edit_config(void) {
    /* Use the user's text editor association even when .cfg has no association. */
    SHELLEXECUTEINFOW info = {0};
    info.cbSize = sizeof info; info.hwnd = app.window;
    info.fMask = SEE_MASK_CLASSNAME | SEE_MASK_FLAG_NO_UI;
    info.lpVerb = L"open"; info.lpClass = L".txt";
    info.lpFile = app.config_path; info.lpDirectory = app.directory; info.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&info)) report_error("Windows could not open fancy.cfg with the default text editor");
}
/* Double-clicking the tray icon switches the headset's short click between play/pause
 * and Ctrl+`, shown by a white icon. */
static void toggle_tap_shortcut(void) {
    app.tap_shortcut = !app.tap_shortcut;
    hs80_set_tap_shortcut(app.tap_shortcut);
    app.tray.hIcon = app.icons[app.tap_shortcut];
    if (app.icon_added) {
        app.tray.uFlags = NIF_ICON;
        Shell_NotifyIconW(NIM_MODIFY, &app.tray);
    }
    update_status();
}
static void menu(void) {
    HMENU m = CreatePopupMenu();
    if (!m) return;
    AppendMenuW(m, MF_STRING, MENU_EDIT, L"Edit");
    AppendMenuW(m, MF_STRING, MENU_EXIT, L"Exit");
    POINT p; GetCursorPos(&p); SetForegroundWindow(app.window);
    UINT selected = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, p.x, p.y, 0, app.window, NULL);
    DestroyMenu(m); PostMessageW(app.window, WM_NULL, 0, 0);
    if (selected == MENU_EDIT) edit_config();
    if (selected == MENU_EXIT) PostMessageW(app.window, WM_CLOSE, 0, 0);
}
static void start_devices(void) {
    if (app.dry_run) return;
    if (!hs80_start()) log_error("Could not start HS80 headset listener");
    if (!deck_start()) log_error("Could not start Stream Deck worker");
}
static void suspend_hardware(void) {
    input_switch_suspend();
    hs80_stop();
    deck_stop();
    app.suspended = 1;
    if (!app.dry_run && !hardware_close(&app.hardware)) { hardware_fault(); return; }
    update_status();
}
static void resume_hardware(void) {
    if (!app.dry_run && !app.session_locked) input_switch_configure(app.window, app.directory, app.switch_input);
    app.suspended = 0;
    start_devices();
    if (app.ready && !apply_preset(&app.config, app.current)) hardware_fault();
    else update_status();
}
static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (app.taskbar_created && message == app.taskbar_created && app.tray.hWnd) { register_tray_icon(); return 0; }
    switch (message) {
    case TRAY_MESSAGE:
        if (LOWORD(lparam) == WM_CONTEXTMENU || LOWORD(lparam) == WM_RBUTTONUP) menu();
        if (LOWORD(lparam) == WM_LBUTTONDBLCLK) toggle_tap_shortcut();
        return 0;
    case WM_SWITCH_STATUS: {
        char error[ERROR_LIMIT];
        input_switch_status(error);
        update_status();
        if (*error) report_error(error);
        return 0;
    }
    case WM_WTSSESSION_CHANGE:
        if (wparam == WTS_SESSION_LOCK || wparam == WTS_CONSOLE_DISCONNECT) {
            app.session_locked = 1;
            input_switch_suspend();
        } else if (wparam == WTS_SESSION_UNLOCK || wparam == WTS_CONSOLE_CONNECT) {
            app.session_locked = 0;
            if (!app.dry_run && !app.suspended) input_switch_configure(window, app.directory, app.switch_input);
        }
        return 0;
    case WM_HOTKEY:
        if (wparam >= HOTKEY_BASE && wparam < HOTKEY_BASE + app.binding_count)
            step(app.bindings[wparam - HOTKEY_BASE].direction);
        return 0;
    case WM_TIMER:
        if (wparam == RELOAD_TIMER) { KillTimer(window, RELOAD_TIMER); reload_config(); }
        if (wparam == TRAY_RETRY_TIMER && !app.icon_added) register_tray_icon();
        return 0;
    case WM_INPUTLANGCHANGE: {
        char error[ERROR_LIMIT];
        if (app.ready && !change_bindings(&app.config, error)) report_error(error);
        return 0;
    }
    case WM_DEVICECHANGE:
        if (wparam == DBT_DEVNODES_CHANGED) {
            hs80_devices_changed();
            deck_devices_changed();
        }
        break;
    case WM_POWERBROADCAST:
        if (wparam == PBT_APMSUSPEND) suspend_hardware();
        else if (wparam == PBT_APMRESUMEAUTOMATIC && app.suspended) {
            resume_hardware();
        }
        return TRUE;
    case WM_QUERYENDSESSION:
        suspend_hardware(); return TRUE;
    case WM_ENDSESSION:
        if (wparam) DestroyWindow(window);
        else if (app.suspended) {
            resume_hardware();
        }
        return 0;
    case WM_CLOSE:
        if (!app.dry_run && !hardware_close(&app.hardware)) log_error(app.hardware.error);
        DestroyWindow(window); return 0;
    case WM_DESTROY:
        WTSUnRegisterSessionNotification(window);
        input_switch_stop();
        ahk_stop();
        hs80_stop();
        deck_stop();
        unregister_bindings();
        Shell_NotifyIconW(NIM_DELETE, &app.tray);
        app.quitting = 1; PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, wchar_t *command, int show) {
    (void)previous; (void)show; (void)command;
    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return 2;
    app.dry_run = argc == 2 && !wcscmp(argv[1], L"--dry-run");
    LocalFree(argv);
    if (argc != 1 && !app.dry_run) return 2;
    wchar_t exe[32768];
    DWORD length = GetModuleFileNameW(NULL, exe, 32768);
    if (!length || length >= 32768 - 64) return 1;
    if (!app.dry_run && !IsUserAnAdmin()) {
        HINSTANCE result = ShellExecuteW(NULL, L"runas", exe, NULL, NULL, SW_SHOWNORMAL);
        return (INT_PTR)result > 32 ? 0 : 1;
    }
    HANDLE single = CreateMutexW(NULL, TRUE, L"Global\\Fancy.FanPresets.1");
    if (!single || GetLastError() == ERROR_ALREADY_EXISTS) { if (single) CloseHandle(single); return 0; }
    wcscpy(app.directory, exe);
    wchar_t *slash = wcsrchr(app.directory, L'\\');
    if (!slash) { CloseHandle(single); return 1; }
    *slash = 0;
    swprintf(app.config_path, 32768, L"%ls\\fancy.cfg", app.directory);
    swprintf(app.module_path, 32768, L"%ls\\LpcIO.bin", app.directory);
    swprintf(app.log_path, 32768, L"%ls\\fancy-error.log", app.directory);
    swprintf(app.ahk_path, 32768, L"%ls\\AutoHotkey64.dll", app.directory);
    WNDCLASSW wc = {0}; wc.hInstance = instance; wc.lpfnWndProc = window_proc; wc.lpszClassName = class_name;
    if (!RegisterClassW(&wc)) { CloseHandle(single); return 1; }
    app.taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    /* Hidden top-level window receives Explorer restart, power and session messages. */
    app.window = CreateWindowExW(WS_EX_TOOLWINDOW, class_name, L"Fancy", WS_POPUP, 0, 0, 0, 0, NULL, NULL, instance, NULL);
    if (!app.window) { CloseHandle(single); return 1; }
    WTSRegisterSessionNotification(app.window, NOTIFY_FOR_THIS_SESSION);
    ChangeWindowMessageFilterEx(app.window, app.taskbar_created, MSGFLT_ALLOW, NULL);
    app.tray.cbSize = sizeof app.tray; app.tray.hWnd = app.window; app.tray.uID = 1;
    app.tray.uCallbackMessage = TRAY_MESSAGE;
    app.icons[0] = LoadIconW(instance, MAKEINTRESOURCEW(101));
    app.icons[1] = LoadIconW(instance, MAKEINTRESOURCEW(102));
    app.tray.hIcon = app.icons[0];
    wcscpy(app.tray.szTip, L"Fancy: starting");
    register_tray_icon();
    update_status();
    HANDLE watcher = FindFirstChangeNotificationW(app.directory, FALSE, FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_SIZE);
    if (watcher == INVALID_HANDLE_VALUE) {
        report_error("Could not watch config directory; restart Fancy to load changes");
    }
    WIN32_FILE_ATTRIBUTE_DATA info;
    if (GetFileAttributesExW(app.config_path, GetFileExInfoStandard, &info)) app.config_time = info.ftLastWriteTime;
    reload_config();
    start_devices();
    while (!app.quitting) {
        DWORD count = watcher != INVALID_HANDLE_VALUE ? 1 : 0;
        DWORD wait = MsgWaitForMultipleObjects(count, count ? &watcher : NULL, FALSE, INFINITE, QS_ALLINPUT);
        if (wait == WAIT_FAILED) { log_error("Windows message wait failed"); SendMessageW(app.window, WM_CLOSE, 0, 0); break; }
        if (count && wait == WAIT_OBJECT_0) {
            if (!FindNextChangeNotification(watcher)) { FindCloseChangeNotification(watcher); watcher = INVALID_HANDLE_VALUE; report_error("Config watcher stopped; restart Fancy to reload changes"); }
            if (GetFileAttributesExW(app.config_path, GetFileExInfoStandard, &info) && CompareFileTime(&info.ftLastWriteTime, &app.config_time)) {
                app.config_time = info.ftLastWriteTime; SetTimer(app.window, RELOAD_TIMER, 400, NULL);
            }
        }
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) { app.quitting = 1; break; }
            TranslateMessage(&msg); DispatchMessageW(&msg);
        }
    }
    if (watcher != INVALID_HANDLE_VALUE) FindCloseChangeNotification(watcher);
    if (!app.dry_run && !hardware_close(&app.hardware)) log_error(app.hardware.error);
    CloseHandle(single);
    return 0;
}
