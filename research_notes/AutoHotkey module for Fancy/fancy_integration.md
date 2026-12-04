# Fancy integration constraints for a keyboard-remap (AutoHotkey-replacement) module

Scope: how a new input module, configured by the AHK v2 text of `VirtualDesktopBindings.ahk` appended to `fancy.cfg`, must fit Fancy's current code. FlowL2.ahk is **out of scope** (coordinator scope change). All sources are local files read on 2026-11-14. Citations use `path:line` relative to `/home/david/code/fancy` unless an absolute path is given. There is no git repo, so line numbers refer to the files as they stand today. Two Microsoft Learn pages were fetched to check hook behaviour.

---

## 1. Config grammar, load/reload, and appending an AHK v2 block to fancy.cfg

### Takeaway
`config_parse` is a strict, all-or-nothing INI parser. It accepts exactly two sections (`[app]`, `[presets]`), rejects anything unknown, and strips everything from the first `;` or `#` on every line. If VirtualDesktopBindings.ahk were appended today, every `#` directive and the `#c::` hotkey would be silently swallowed as comments. The first real hotkey line would then fail with "Expected key = value inside a section".

The cleanest change is a sentinel section (for example `[autohotkey]`) that must come last. When the parser reaches it, INI parsing stops and the untouched remainder of the buffer goes to a separate AHK parser. The current config plus the script total 3,473 bytes, which fits under the 8 KB cap with about 4.7 KB to spare.

### Cited Findings
**Limits and types**
- `CONFIG_LIMIT 8192`, `PRESET_LIMIT 16`, `NAME_LIMIT 48`, `ERROR_LIMIT 256`. — [src/config.h:4-7](/home/david/code/fancy/src/config.h)
- `Config` holds `Hotkey increase, decrease`, `Preset presets[16]`, `count`, `initial`, and `headset_sleep_minutes` ("1..90, or 0 when fancy.cfg does not set it"). — [src/config.h:12-17](/home/david/code/fancy/src/config.h)
- Modifier bits copy the Win32 `MOD_*` values without including windows.h. The key is an ASCII character, `KEY_PLUS=0x100`, `KEY_MINUS`, or `KEY_F1=0x110`+n. — [src/config.h:9-11](/home/david/code/fancy/src/config.h). The bits are Alt=1, Ctrl=2, Shift=4, Win=8 ([src/config.c:30-31](/home/david/code/fancy/src/config.c)).

**Grammar as implemented** ([src/config.c:88-154](/home/david/code/fancy/src/config.c))
- Input larger than `CONFIG_LIMIT`, or containing any NUL byte, is rejected with "Config is too large or contains NUL bytes". — config.c:93
- The text is copied into a stack buffer `char buffer[CONFIG_LIMIT + 1]` and tokenised in place. — config.c:90, 94
- A UTF-8 BOM is skipped. — config.c:96
- Lines split on `\n`. `trim()` (`isspace`) removes `\r`, so CRLF works. — config.c:7-12, 99-100, 103. BOM plus CRLF is tested at [tests/config_test.c:25-26](/home/david/code/fancy/tests/config_test.c).
- **Comments:** `strpbrk(line, ";#")` cuts the line at the first `;` or `#` anywhere, including inside a value. — config.c:101-102. Inline comments are therefore legal; `"60 ; one hour"` is tested at config_test.c:36.
- Blank lines are skipped. — config.c:104
- **Sections:** a trimmed line starting with `[` must equal `[app]` or `[presets]` exactly. The match is a case-sensitive `strcmp`, so inner spaces are not allowed. Anything else fails with "Unknown section". A repeated section fails with "Duplicate section", tracked in a bitmask where app=1 and presets=2. — config.c:105-110
- **Keys:** every other line must contain `=` and sit inside a section, or it fails with "Expected key = value inside a section". The line splits at the first `=`, and key and value are trimmed. — config.c:112-115
- `[app]` keys use case-sensitive `strcmp`. The allowed keys are `increase`, `decrease`, `initial` and `headset_sleep_minutes`. Anything else fails with "Unknown or duplicate app setting". — config.c:116-120
- **Hotkeys** are `+`-separated tokens. — config.c:24-53
  - Modifiers are `Ctrl`, `Alt`, `Shift` and `Win`, matched case-insensitively by `same()`.
  - The key is `Plus`, `Minus`, one alphanumeric character, or F1–F24 except F12 ("F12 reserved by Windows").
  - At least one modifier is required, and duplicate modifiers are rejected.
- `headset_sleep_minutes` must be a whole number from 1 to 90. — config.c:68-75, 121-122
- **Presets:**
  - Names are 1–47 characters drawn from letters, digits, `_` and `-`. — config.c:17-23
  - Each value is two whole numbers from 0 to 100. — config.c:54-67
  - There can be at most 16 presets, with unique names, and neither fan's percentage may decrease from one preset to the next. — config.c:129-138
- **Required content:** `increase`, `decrease` and `initial` must all appear, with at least one preset (config.c:144). The two hotkeys must differ (config.c:145). `initial` must name an existing preset (config.c:146-147).
- **Atomic output:** the parser fills a local `Config c` and copies it to `*out` only on success. — config.c:89, 149
- **Error format:** `"Line %u: %s"`. — config.c:151-153. Failures found after the loop report the file's last line number.

**How main.c loads and reloads** ([src/main.c](/home/david/code/fancy/src/main.c))
- `load_config` reads into `char buffer[CONFIG_LIMIT + 1]` and rejects `size > CONFIG_LIMIT` with the hard-coded text "Cannot read config, or it exceeds 8 KB". — main.c:74-82
- **Watcher:** `FindFirstChangeNotificationW` watches the exe directory for last-write, file-name and size changes. — main.c:304
  - On a signal, main.c compares fancy.cfg's `ftLastWriteTime` with the saved value and arms a 400 ms `RELOAD_TIMER` to debounce. — main.c:316-320
  - The timer calls `reload_config()`. — main.c:227
- **`reload_config`** runs these steps in order. — main.c:157-170
  1. Parse. On failure, `report_error` and return, keeping the old config.
  2. Pick the preset index, keeping the current preset by name or falling back to `initial`.
  3. Call `change_bindings`. On failure, report and return.
  4. Call `apply_preset`. On failure, call `hardware_fault()` and return.
  5. Commit `app.config`, `app.current` and `app.ready = 1`.
  6. Call `hs80_set_sleep_minutes`.
  7. Call `update_status()`.
- The initial load also goes through `reload_config()`, which runs before `start_devices()`. — main.c:310-311
- README says that saving "reloads it automatically. Invalid edits keep the last valid settings. Reload preserves the selected preset by name…" — [README.md:259-261](/home/david/code/fancy/README.md). fancy.cfg's own header says the same. — [fancy.cfg:7](/home/david/code/fancy/fancy.cfg)

**Test coverage** ([tests/config_test.c](/home/david/code/fancy/tests/config_test.c))
- `reject()` fills a `Config` with 0x5a bytes and asserts that a failed parse leaves it byte-identical ("Invalid reloads must be atomic"). — config_test.c:7-14
- The tests cover:
  - a valid base config;
  - BOM, CRLF and a comment line;
  - empty text and an unknown key;
  - the F12 rule and malformed hotkeys;
  - bad preset names and values, out-of-order presets, and a duplicate `[presets]`;
  - a missing `initial`;
  - oversize input and an embedded NUL;
  - optional, valid, invalid (14 forms) and duplicate `headset_sleep_minutes`.

  — config_test.c:17-46

**The script (measured)**
- `/mnt/c/Users/david/Documents/AutoHotkey/VirtualDesktopBindings.ahk` is 2,593 bytes and 145 lines of ASCII, with LF line endings only and no BOM. fancy.cfg is 880 bytes, LF only, and identical to the installed `%LOCALAPPDATA%\Fancy\fancy.cfg` (checked with `cmp`). Together they are **3,473 bytes**, leaving **4,719 bytes (≈58%)** of the 8,192 cap before the sentinel line. (Measured with `wc -c` and `tr -cd '\r' | wc -c`.)
- 19 of the script's lines (122-140) are a commented-out F3 remap, and 11 lines (4-14) are a header comment. — VirtualDesktopBindings.ahk:4-14, 122-140

**How today's parser would treat VirtualDesktopBindings.ahk** (traced against config.c)
- These lines are reduced to nothing by config.c:101 and **silently ignored** as comments:
  - `#Requires AutoHotkey v2.0` and `#SingleInstance Force` (lines 1-2);
  - every `#HotIf alt1F1Down` and `#HotIf` (lines 38, 41, 61, 64, 84, 87, 107, 110);
  - the Win+C hotkey `#c::` (line 142).
- `$F1::Send "#^{Left}"` is cut at the `#` inside the string to `$F1::Send "`. That line has no `=`, so parsing fails with "Expected key = value inside a section". — VirtualDesktopBindings.ahk:26; config.c:101, 112-113
- `!1::`, `{`, `}`, `SendEvent "{F1 down}"`, `*1 Up::ReleaseAlt1F1()` and `ReleaseAlt1F1(*)` contain no `=` and fail the same way. — VirtualDesktopBindings.ahk:30-51
- `alt1F1Down := false` and `alt1F1Down := true` are read as key/value pairs with key `alt1F1Down :`. They then fail name validation under `[presets]`, or as an unknown setting under `[app]`. — VirtualDesktopBindings.ahk:16, 33; config.c:119, 130
- `;` comment lines would be stripped harmlessly. — VirtualDesktopBindings.ahk:4-14, 25, 37, 122-140
- No line starts with `[` after trimming (checked by reading the file).

### Inferences
- **A sentinel fits the parser almost for free.** Tokenising only writes NULs into the current line (config.c:100, 102). When a header such as `[autohotkey]` is reached, the bytes from `next` to the end are still the original text. A minimal change has four parts:
  1. Recognise the header as section bit 4.
  2. End the loop immediately.
  3. Record the byte offset and 1-based line number where the script starts, so AHK errors can be reported as fancy.cfg line numbers in the existing `"Line %u: %s"` form.
  4. Return the tail, or a parsed program.

  The header must be the last section. AHK text after it would never pass through config.c:101, so `#` and `;` inside strings, `::` and `:=` cannot be misread as INI.
- Old builds, including the one installed today, reject the new section as "Unknown section" (config.c:108) and keep the last valid config. This matches the README precedent "Install the new build first, because older builds reject the setting as unknown" ([README.md:80-82](/home/david/code/fancy/README.md)). `tools/install.ps1` never overwrites an existing fancy.cfg ([tools/install.ps1:14](/home/david/code/fancy/tools/install.ps1)), so the block must be appended to the installed file by hand.
- **Atomicity.** The `reject()` contract (config_test.c:13) means any new `Config` field must be filled from the local `c`. `Config` is copied by value at config.c:149 and main.c:167. A parsed remap table of a few dozen entries can live in `Config` without pointers. The other option keeps `Config` small, returns `{script_offset, script_line}`, and has main.c pass the tail to the AHK parser.
- **Whole-file rejection.** An invalid AHK part should reject the whole reload, keeping the fans and remaps in their last valid state. That matches README.md:259-261.
- **8 KB is sufficient** for this script, with about 4.7 KB spare. Raising `CONFIG_LIMIT` is optional. If it were raised, the change would touch config.h:4, the hard-coded "exceeds 8 KB" text at main.c:80, the stack buffers at config.c:90 and main.c:77 (these scale automatically), and the oversize test at config_test.c:16 and 33.
- **AHK subset the script uses.** This is enumerated from the file. Interpreting it as AHK is AHK-semantics work, outside this note.
  - Directives:
    - `#Requires AutoHotkey v2.0` and `#SingleInstance Force`, which are meaningless inside Fancy and could be accepted and ignored;
    - `#HotIf <variable>` and a bare `#HotIf`.
  - Hotkey prefixes `$`, `*`, `!` and `#`, keys `F1`, `F2`, `F4`, `1`–`4` and `c`, and the `Up` suffix.
  - Single-line actions (`X::Send "…"`) and block actions (`X::` followed by `{ … }`).
  - `Send` and `SendEvent` with:
    - `#^{Left}` and `#^{Right}`;
    - `{Media_Play_Pause}`;
    - `{F1 down}` and `{F1 up}`;
    - `{Blind}!d`.
  - Global booleans with `:=`, `global` declarations, and `if !x` followed by `return`.
  - Functions defined as `Name(*)` and called as `Name()`, plus `OnExit(Name)`.

  — VirtualDesktopBindings.ahk:1-145
- **The script describes a state machine.** Alt+N presses F*N* down. While the flag is set, repeats of N re-send F*N* down and releasing N sends F*N* up, even if Alt was released first (VirtualDesktopBindings.ahk:37-41). A design can either interpret this general form or recognise the "hold-remap" pattern declaratively. Either way, the C module must keep per-key held state.

### Gaps
- Nothing in the repo says whether an invalid AHK block should also block valid INI changes. The README's whole-file wording implies it should.
- Whether AHK-style comments (`;` at line start or after whitespace) apply inside the sentinel block is an AHK-semantics decision.

---

## 2. main.c lifecycle: hotkeys, message loop, tray, errors, power, exit, dry run, mutex, elevation

### Takeaway
A single main thread with a hidden top-level window owns:
- the RegisterHotKey bindings;
- file-watch reloads;
- the tray menu;
- power and session messages;
- all fan-hardware I/O, including blocking waits of up to 1 s.

Errors go to a one-record log plus the tray tooltip. Suspend, end-session and exit stop the device modules through a small fixed set of calls (`hs80_*` and `deck_*`). A new module should hook into those same places.

### Cited Findings
**Window, mutex, elevation, dry run**
- The window class is `L"Fancy.FanPresets.1"`. — main.c:19. The window is a hidden `WS_EX_TOOLWINDOW` / `WS_POPUP` window that "receives Explorer restart, power and session messages". — main.c:294-296
- Fancy accepts either no arguments or exactly `--dry-run`. Anything else exits with code 2. — main.c:269-274
- **Elevation.** If not in dry run and `!IsUserAnAdmin()`, Fancy relaunches itself with `ShellExecuteW(…"runas"…)` and exits. — main.c:278-281
  - The manifest is `asInvoker` with `uiAccess="false"`. — [src/fancy.manifest:5](/home/david/code/fancy/src/fancy.manifest)
  - At sign-in, a scheduled task starts Fancy with `-RunLevel Highest`, a 10 s delay and `IgnoreNew`. — [tools/startup.ps1:17-26](/home/david/code/fancy/tools/startup.ps1)
- **Single instance.** Fancy creates `CreateMutexW(NULL, TRUE, L"Global\\Fancy.FanPresets.1")`. A second instance exits with 0, so the first instance wins. This is not AHK's `#SingleInstance Force` replace behaviour. — main.c:282-283. Dry run takes the same mutex.
- **Dry run.**
  - It skips elevation (main.c:278).
  - `apply_preset` does nothing (main.c:145).
  - `start_devices()` returns early (main.c:198-202), so the HS80 and Deck modules do not run. README confirms this. — [README.md:67-68, 211-212](/home/david/code/fancy/README.md)
- The config file, LpcIO.bin and `fancy-error.log` all sit beside the exe. — main.c:284-290

**Hotkeys**
- `HOTKEY_BASE 100`, `BINDING_LIMIT 10`, and `Binding {modifiers, key, direction}`. — main.c:16-18
- `append_bindings` adds `MOD_NOREPEAT` to every binding. — main.c:90-111
  - For Plus and Minus it calls `VkKeyScanW('+'/'-')` to find the physical key for the current layout.
  - It registers the physical key with the configured modifiers, with +Shift, and with the "character-producing" modifiers. It also registers `VK_ADD` / `VK_SUBTRACT`, with and without Shift.
  - Duplicates are removed at main.c:83-89.
  - F-keys map to `VK_F1+n`.
- `change_bindings` builds the new list and rejects overlaps ("Hotkeys overlap on this keyboard layout"). — main.c:125-143
  - If the list is unchanged, it does nothing.
  - Otherwise it unregisters the old list and registers the new one.
  - If registration fails, it re-registers the old list and reports "A hotkey is already in use…".
  - Each registration is all-or-nothing with rollback. — main.c:116-124
- `WM_HOTKEY` leads to `step(direction)` (main.c:222-225). `step` does nothing while `!app.ready || app.suspended` (main.c:171-172).
- `WM_INPUTLANGCHANGE` re-runs `change_bindings`. — main.c:230-234. README still says "Restart after a keyboard-layout change if the shortcuts need remapping." — [README.md:267-268](/home/david/code/fancy/README.md)
- `hardware_fault()` sets `app.ready = 0` and **unregisters all hotkeys**. — main.c:149-156
- README says all eight main/numpad combinations, with and without Shift, were checked. — README.md:358-359

**Message loop**
- The loop calls `MsgWaitForMultipleObjects(count, &watcher, FALSE, INFINITE, QS_ALLINPUT)`, then drains with `PeekMessageW`. — main.c:312-327
- There are no periodic timers when idle. The only timers are the 400 ms reload debounce (main.c:319) and a 2 s tray retry (main.c:70).

**Tray and status**
- The tray menu has exactly two items, "Edit" and "Exit". — main.c:187-197. Edit opens fancy.cfg with `ShellExecuteExW`, using `lpClass = L".txt"`. — main.c:178-186
- The tooltip and the hidden window's title share one string: `"Fancy[ (dry run)]: <preset> | Fan #1 x% | Fan #2 y%[ (suspended)]"`. When inactive it reads `"Fancy: inactive - check fancy-error.log"`. — main.c:49-60

**Errors**
- `log_error` opens `fancy-error.log` in mode `"w"`, keeping a single timestamped record ("One bounded error record, no polling log or unbounded accumulation"). — main.c:33-37
- `report_error` = `log_error` plus the tooltip `"Fancy: error - see fancy-error.log"`. — main.c:44-48
- Device start failures use `log_error` only. — main.c:200-201
- README: "**No system notifications.** Errors appear in the tray tooltip and `fancy-error.log`, which keeps only the latest error." — [README.md:28-29](/home/david/code/fancy/README.md)

**Suspend, resume, session end, exit**
- `suspend_hardware` runs `hs80_stop(); deck_stop(); app.suspended = 1;` and then `hardware_close`. — main.c:203-209
- `resume_hardware` clears `suspended`, calls `start_devices()` and reapplies the preset. — main.c:210-215
- `PBT_APMSUSPEND` suspends. `PBT_APMRESUMEAUTOMATIC` resumes only if Fancy is suspended. — main.c:241-246
- `WM_QUERYENDSESSION` suspends. `WM_ENDSESSION(FALSE)` resumes, and `WM_ENDSESSION(TRUE)` destroys the window. — main.c:247-254
- `WM_CLOSE` calls `hardware_close` and then `DestroyWindow`. — main.c:255-257
- `WM_DESTROY` runs `hs80_stop(); deck_stop(); unregister_bindings(); NIM_DELETE; PostQuitMessage`. — main.c:258-263
- After the loop, `hardware_close` runs again and the mutex is closed. — main.c:328-331
- `WM_DEVICECHANGE` with `DBT_DEVNODES_CHANGED` calls `hs80_devices_changed(); deck_devices_changed();`. — main.c:235-240

**Blocking on the main thread**
- Fan I/O runs on the main thread, from `reload_config`, `step` and `resume`. — main.c:144-148, 166, 175, 213
- `lock_bus` waits up to **1000 ms** for `Global\Access_ISABUS.HTP.Method`. — [src/hardware.c:27-31, 171](/home/david/code/fancy/src/hardware.c)
- The hardware code also takes a Toolhelp process snapshot to detect FanControl. — hardware.c:111-119, 167, 218
- `hs80_stop` and `deck_stop` join their workers with `WaitForSingleObject(worker, INFINITE)`. — [src/hs80.c:155-165](/home/david/code/fancy/src/hs80.c), [src/deck.c:107-117](/home/david/code/fancy/src/deck.c)
  - A worker may be inside `hid_transfer`, which waits up to 600 ms per report. — [src/hid_device.c:40-54](/home/david/code/fancy/src/hid_device.c)
  - An HS80 `command()` is one write plus up to 8 reads. — hs80.c:62-73

### Inferences
- The new module's integration points:
  - start in, or alongside, `start_devices` (see §6 on dry run);
  - stop in `suspend_hardware` and `WM_DESTROY`;
  - restart in `resume_hardware`;
  - receive new settings in `reload_config`, next to `hs80_set_sleep_minutes`.
- **Coupling hazard.** `reload_config` commits only after `change_bindings` and `apply_preset` succeed (main.c:165-167). If the fan hardware fails at startup, for example because FanControl is running (hardware.c:167), `app.config` is never committed and `hardware_fault` unregisters the hotkeys (main.c:153). A remap module applied after `apply_preset`, or reading `app.config`, would then **never start when the fans fail**. Its apply step should be independent of `app.ready` and hardware success: an all-or-nothing step like `change_bindings`, placed before the hardware step.
- The main thread can block for 1 s or more. That rules out a `WH_KEYBOARD_LL` hook there (see §3).

### Gaps
- Nothing read here shows whether this hidden window actually receives `WM_INPUTLANGCHANGE` when the user switches layout in another app. README.md:267-268 implies it does not reliably. This matters if AHK's `1`–`4` and `c` keys are resolved to virtual keys through the current layout.

---

## 3. Worker-module patterns and which one an input-hook module should follow

### Takeaway
Every Fancy module follows the same shape:
- A tiny header with idempotent `x_start()` and `x_stop()`.
- An optional `x_devices_changed()` that sets an event.
- A setter described as "safe to call at any time", backed by an `Interlocked` `volatile LONG`.
- A worker thread blocked in `WaitForMultipleObjects`.
- Input taken through a message-only window.

A low-level keyboard hook should copy hs80.c's start/stop and event structure, but run on its own dedicated thread with its own message loop. Today hs80_input's window lives on the main thread, and Microsoft's hook timeout rule makes that placement unsafe for a hook.

### Cited Findings
- `hs80.h` declares:
  - `hs80_start`;
  - `hs80_set_sleep_minutes` ("Safe to call at any time; 0 leaves the headset's own timer unchanged");
  - `hs80_devices_changed`;
  - `hs80_stop`.

  — [src/hs80.h:4-8](/home/david/code/fancy/src/hs80.h)
- `deck.h` declares `deck_start`, `deck_set_fan` ("Safe to call at any time"), `deck_devices_changed` and `deck_stop`. — [src/deck.h:4-9](/home/david/code/fancy/src/deck.h)
- **Start** returns 1 if a worker already exists. Otherwise it creates the manual-reset events `stopping` and `changed`, then calls `CreateThread`. — hs80.c:140-148, deck.c:93-100
- **Stop** sets `stopping`, joins the thread with no timeout, and closes the handles. — hs80.c:155-165, deck.c:107-117
- **Worker loop:** `while (WaitForSingleObject(stopping, 0) == WAIT_TIMEOUT) { ResetEvent(changed); scan; …; WaitForMultipleObjects(2, signals, FALSE, retry); }`. When no device is present the wait is `INFINITE`. — hs80.c:107-138, deck.c:68-91. README: "Without a Deck, the worker waits for a device change and samples nothing." — [README.md:300](/home/david/code/fancy/README.md)
- **Settings** cross threads through `InterlockedExchange` on a `static volatile LONG`, read back with `InterlockedCompareExchange(&x, 0, 0)`. — hs80.c:20, 103, 149-151; deck.c:19, 55, 101-103
- **Worker to input window:** the worker calls `PostMessageW` to the message-only window, carrying handles in `wParam` and `lParam`. — [src/hs80_input.c:134-142, 184-186](/home/david/code/fancy/src/hs80_input.c). The header notes: "Start and stop on the tray thread. The device worker posts route changes." — [src/hs80_input.h:5](/home/david/code/fancy/src/hs80_input.h)
- **The input window:**
  - It uses class `L"Fancy.HS80.Input"` and is created with `CreateWindowExW(…, HWND_MESSAGE, …)`. — hs80_input.c:12, 188-196
  - `RegisterClassW` tolerates `ERROR_CLASS_ALREADY_EXISTS`, because start and stop repeat across suspend.
  - It registers Raw Input with `RIDEV_INPUTSINK` for usages 0xff42:2 and 0x0c:1, and removes them on stop. — hs80_input.c:197-202, 213-214
  - It is started by `hs80_start()` (hs80.c:142), which `start_devices()` calls on the main thread (main.c:198-200).
  - It calls `CoInitializeEx(NULL, COINIT_APARTMENTTHREADED)` on that thread. — hs80_input.c:203-206
- Gesture timing uses `GetMessageTime()` (hs80_input.c:72, 76) and a `SetTimer` restore timer (hs80_input.c:94).
- Slow work goes to a thread-pool item: `CreateThreadpoolWork` and `SubmitThreadpoolWork`, joined on stop with `WaitForThreadpoolWorkCallbacks(work, TRUE)`. — [src/media_seek.c:115-135](/home/david/code/fancy/src/media_seek.c)
- **Media-key injection today.** The only injection in Fancy is `media_key`, which leaves `wScan = 0` and `dwExtraInfo = 0` (untagged) and retries the key-up if only the key-down was inserted:

  ```c
  keys[0].type = INPUT_KEYBOARD; keys[0].ki.wVk = key; keys[0].ki.dwFlags = KEYEVENTF_EXTENDEDKEY;
  keys[1] = keys[0]; keys[1].ki.dwFlags |= KEYEVENTF_KEYUP;
  if (SendInput(2, keys, sizeof(INPUT)) == 1) SendInput(1, &keys[1], sizeof(INPUT));
  ```

  — hs80_input.c:55-63. It is called for `VK_MEDIA_PLAY_PAUSE` (hs80_input.c:78) and for next/previous track (hs80_input.c:100).
- No `keybd_event` or `SetWindowsHookEx` exists in `src/`. `keybd_event` appears only in the smoke test. — [tools/smoke-test.ps1:11, 28-38](/home/david/code/fancy/tools/smoke-test.ps1)
- **Microsoft's rules for low-level keyboard hooks** ([LowLevelKeyboardProc, Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/winmsg/lowlevelkeyboardproc)):
  - "This hook is called in the context of the thread that installed it. The call is made by sending a message to the thread that installed the hook. Therefore, the thread that installed the hook must have a message loop."
  - "If the hook procedure times out… on Windows 7 and later, the hook is silently removed without being called. There is no way for the application to know whether the hook is removed."
  - From Windows 10 1709, "the maximum timeout value the system allows is 1000 milliseconds."
  - "If the application must use low level hooks, it should run the hooks on a dedicated thread that passes the work off to a worker thread and then immediately returns."
  - Returning nonzero "prevent[s] the system from passing the message to the rest of the hook chain or the target window procedure."

### Inferences
- **Recommended shape** for a module such as `keys.c` / `keys.h`:
  - `keys_start()` and `keys_stop()` copy hs80.c's idempotent start/stop.
  - One dedicated thread calls `SetWindowsHookExW(WH_KEYBOARD_LL, …)` and runs `GetMessage`. It owns a message-only window, like `Fancy.HS80.Input`, for posted commands.
  - `keys_set_program(…)` is "safe to call at any time". It hands over a new immutable remap table, either by posting a pointer (the hs80_input `ROUTE` pattern) or through an `Interlocked` pointer exchange. The hook thread frees the old table.
  - On stop, it releases any held synthetic keys, unhooks and joins.
- Keeping the hook on the main thread risks silent removal. `lock_bus` alone can take 1000 ms (hardware.c:28), and worker joins can take longer (hs80.c:158).
- **Injection placement.** The script's actions are short `SendInput` bursts, so sending from the hook thread right after the hook returns is low-risk. Microsoft's recommendation is to hand work off and return immediately. Posting a message to the module's own window and calling `SendInput` from there satisfies it.

### Gaps
- No source here confirms whether calling `SendInput` from inside the hook callback, rather than after it returns, delays the system's own input queue.

---

## 4. Build structure: portable parser plus Windows-only hook and injection

### Takeaway
CMake already separates portable modules, which get an automatic unit test through a `foreach`, from Windows-only libraries linked into `fancy`. A portable AHK parser with `tests/ahk_test.c` slots into the `foreach` list. A Windows-only hook/injection library gets its own `add_library` inside `if(WIN32)` and is linked into `fancy`.

### Cited Findings
- The project is C11 with `-Wall -Wextra -Werror`. — [CMakeLists.txt:3-10](/home/david/code/fancy/CMakeLists.txt)
- `foreach(module config deck_strip usage_math)` creates `fancy_${module}` from `src/${module}.c`, and `${module}_test` from `tests/${module}_test.c`. The test is built with `-UNDEBUG` so asserts stay active, and registered with `add_test`. The comment reads "Portable modules, each with a test that also runs on the build machine". — CMakeLists.txt:12-24
- The `if(WIN32)` block contains:
  - a pinned SHA-256 check of LpcIO.bin;
  - `UNICODE`, `_UNICODE`, `WIN32_LEAN_AND_MEAN` and `_WIN32_WINNT=0x0601`, which targets the Windows 7 API level;
  - the libraries `fancy_hardware` (linked to `fancy_config`), `fancy_hid`, `fancy_hs80` (`hs80.c hs80_input.c media_seek.c`, linking user32, ole32, runtimeobject and uuid) and `fancy_deck`;
  - `fancy`, linking `fancy_hardware fancy_hs80 fancy_deck user32 shell32`;
  - MinGW link options `-municode -static -s`;
  - `configure_file(fancy.cfg …)`.

  — CMakeLists.txt:25-51
- The portable sources include no windows.h. config.c uses only `ctype`, `stdio`, `stdlib` and `string` (config.c:1-5). usage_math.h uses `wchar.h` (usage_math.h:3).
- Tests use plain `assert` inside `main` or small `static void test_*()` helpers and print a single success line with `puts`. — [tests/config_test.c:7-48](/home/david/code/fancy/tests/config_test.c), [tests/usage_math_test.c:1-25](/home/david/code/fancy/tests/usage_math_test.c)
- `tools/build.ps1` configures with Ninja, builds, then runs `ctest --output-on-failure`, failing the build on any test failure. — [tools/build.ps1:19-24](/home/david/code/fancy/tools/build.ps1). README describes the portable code as having "no Windows dependency, so `ctest` covers them on the build machine". — README.md:230-233
- `install.ps1` copies `src`, `cmake`, `tests`, `CMakeLists.txt`, `fancy.cfg` and `third_party` into `%LOCALAPPDATA%\Fancy\source`. — [tools/install.ps1:17-25](/home/david/code/fancy/tools/install.ps1)

### Inferences
- **Slotting the new code into CMake:**
  - Add the parser to the loop: `foreach(module config deck_strip usage_math ahk)`, which creates `fancy_ahk` and `ahk_test`.
  - If `config_parse` calls the parser itself, add `target_link_libraries(fancy_config PUBLIC fancy_ahk)` after the loop.
  - Inside `if(WIN32)`, add `add_library(fancy_keys src/keys.c)`, link it to `fancy_ahk` and `user32`, and add it to `fancy`'s link line (CMakeLists.txt:42).
- **Keep the parser free of windows.h,** following config.h:9-10:
  - Represent modifiers as numeric `MOD_*` bits.
  - Encode layout-independent keys numerically: `F1`–`F4`, `Left`, `Right`, `Media_Play_Pause`.
  - Mark character keys (`1`–`4`, `c`, `d`) as abstract keys, as `KEY_PLUS` and `KEY_MINUS` already are.
  - Let the Windows module resolve character keys with `VkKeyScanW`, as main.c:92-106 does. The parser then stays testable on the build machine.
- `_WIN32_WINNT=0x0601` (CMakeLists.txt:31) is sufficient for `SetWindowsHookExW`, `KBDLLHOOKSTRUCT` and `SendInput`, which all predate Windows 7.

### Gaps
- None for the keyboard-only scope.

---

## 5. Conventions: README, no notifications, footprint, smoke test, licences

### Takeaway
Each feature has a README section that explains use plainly, documents the mechanism with primary-source links, includes a dated "Verified on this PC" subsection that is candid about what was not tested, and gives measured footprint figures. Errors are never shown as system notifications. The smoke test drives the dry-run app with `keybd_event`, reads state from the hidden window's title, and asserts a two-item tray menu. Only hardware.c has a licence header, because it adapts MPL-2.0 code.

### Cited Findings
- **README layout** ([README.md](/home/david/code/fancy/README.md)):
  - an intro paragraph that lists every feature (1-8);
  - `## Use`, with one bullet per binding plus "No system notifications" (10-29);
  - per-feature sections: `## HS80 RGB Wireless` (41-193), with subsections for troubleshooting, the auto-off timer, mechanism and "Verified on this PC", then `## Stream Deck+` (195-255);
  - `## Config and hardware` (257-283);
  - `## Dependencies and footprint` (285-300);
  - `## Build and install` (302-340);
  - `## Checks` (342-359).
- **README tone:**
  - Dated verification, for example "On 7 November 2026, the installed build moved…" (167-170).
  - Explicit about gaps: "has not been observed" (170); "The smoke test has not been rerun on this build" (255).
  - Records user confirmation: "David confirmed…" (159-160, 188, 253-254).
  - Links primary sources (105, 114, 146, 227).
  - A new setting is documented with its range, its invalid-edit behaviour, upgrade order and install behaviour, following the `headset_sleep_minutes` precedent (73-88).
- **No notifications:** "No system notifications. Errors appear in the tray tooltip and `fancy-error.log`, which keeps only the latest error." — README.md:28-29
- **Footprint:**
  - About 2.9 MiB private committed memory and 15 MiB working set, with "Idle CPU was zero". — README.md:292-294
  - With the Deck connected, about 7.9 MiB private committed memory and 20 MiB working set. — README.md:296-298
  - "Fan control is event-driven." — README.md:288
- **Smoke test** ([tools/smoke-test.ps1](/home/david/code/fancy/tools/smoke-test.ps1)):
  - It runs `fancy.exe --dry-run` unless `-Hardware` is passed (41-43).
  - It finds the window by class `Fancy.FanPresets.1` and reads its title (18-27, 47).
  - `Key()` sends Ctrl+Alt[+Shift]+VK with `keybd_event(vk, 0, flags, 0)` and waits 150 ms (28-38).
  - It checks main-row and numpad Plus/Minus, with and without Shift (53-78).
  - It makes a valid reload, then an invalid one, and expects the valid settings to persist (79-86).
  - It asserts the tray menu is **exactly "Edit,Exit"** (87-100).
  - It reports working set, private bytes, thread count and idle CPU over 2 s (103-106).
  - It closes the app with `WM_CLOSE` and requires exit within 10 s (110-113).
- README tells the user to exit the running app before the smoke test. — README.md:348-350
- The Deck change was verified with "A dry-run copy of `main.c`, differing only in its window class and mutex and in starting the Deck during a dry run." — README.md:248-250
- **Licences:**
  - hardware.c begins "This Source Code Form is subject to the Mozilla Public License, v. 2.0. Register protocol adapted from LibreHardwareMonitor (MPL-2.0)…" — [src/hardware.c:1-7](/home/david/code/fancy/src/hardware.c)
  - Every other `src/*.c` and `tests/*.c` file starts directly with `#include` (checked with `head -n 3`).
  - NOTICE.txt lists the PawnIO LpcIO module (LGPL-2.1-or-later), LibreHardwareMonitor (MPL-2.0, for hardware.c) and the PawnIO driver (GPL-2.0, not linked). — [third_party/NOTICE.txt:1-32](/home/david/code/fancy/third_party/NOTICE.txt)

### Inferences
- **README changes for the new feature:**
  - Add the remaps to the intro and to `## Use`. The bullets would cover F1/F2 for desktops, F4 for play/pause, Alt+1–4 for the original F-keys, and Win+C for the calendar.
  - Add a new `##` section covering the supported AHK subset, the rule that the sentinel must come last, the hook-thread mechanism and injection tagging, and a dated "Verified on this PC" record.
  - Add a footprint note confirming that idle CPU stays at zero. A hook is event-driven, so it should.
- **Smoke-test impact:**
  - A new tray item would break the "exactly two items" assertion (smoke-test.ps1:93, 100).
  - Starting the module only inside `start_devices` would leave it untested in dry run (main.c:199).
  - A hook that ignores *all* injected input would ignore the smoke test's `keybd_event` keys (smoke-test.ps1:28-38).
- **Licence:** a clean-room C implementation needs no licence header, matching every file except hardware.c. Adapting AutoHotkey's own source would need a NOTICE.txt entry.

### Gaps
- AutoHotkey's own licence was not checked. It only matters if code is adapted rather than reimplemented.

---

## 6. Conflicts and interactions a design must handle

### Takeaway
The design must handle five interactions:
1. Fancy's own RegisterHotKey bindings, which an LL hook in the same process sees first.
2. HS80's untagged `SendInput` media keys, which the hook would see as injected input.
3. The script's reliance on `$` so that a sent key never retriggers its own hotkey: Alt+1 sends F1, which must not fire the F1 to Win+Ctrl+Left remap.
4. Held synthetic F-keys, which must be released on suspend, reload and exit.
5. The smoke test injecting keys from another, unelevated process.

Tagging Fancy's own injections with a unique `dwExtraInfo`, and filtering only on that tag, resolves most of these.

### Cited Findings
- **Fancy's hotkeys** are Ctrl+Alt plus the layout's Plus/Minus key or numpad Add/Subtract, with optional Shift, registered with `MOD_NOREPEAT`. — main.c:90-111; fancy.cfg:10-11. A user may configure letters, digits or F1–F24 (except F12) instead. — config.c:24-53; README.md:265-267
- **The script's remaps:**
  - `$F1` sends `#^{Left}`, `$F2` sends `#^{Right}`, and `$F4` sends `{Media_Play_Pause}`. — VirtualDesktopBindings.ahk:26-28
  - `!1` to `!4` send `{F1 down}` to `{F4 down}`. Under `#HotIf altNFNDown`, `*N::` re-sends the down event and `*N Up::` sends the up. — VirtualDesktopBindings.ahk:30-120
  - `#c` sends `{Blind}!d`, so Win stays held and the result is Win+Alt+D. — VirtualDesktopBindings.ahk:142-145
  - The script's own comment: "Hook these hotkeys so the original-key shortcuts do not trigger them." — VirtualDesktopBindings.ahk:25
  - It uses "Keep repeats and release tied to 1 even if Alt is released first." — VirtualDesktopBindings.ahk:37
- **Release on exit:** the script calls `OnExit(ReleaseAlt1F1)` through `OnExit(ReleaseAlt4F4)`, and each releases its F-key only if it is held. — VirtualDesktopBindings.ahk:16-23, 43-51
- **The script's header** says it "Mirrors the PowerToys Keyboard Manager remaps". — VirtualDesktopBindings.ahk:4
- **Startup today:** the Startup folder (`%APPDATA%\Microsoft\Windows\Start Menu\Programs\Startup`) contains `AutoHotkey Virtual Desktop Bindings.lnk` (directory listing, 2026-11-14).
- **HS80 injection:** HS80 injects `VK_MEDIA_PLAY_PAUSE` and next/previous track with `SendInput` and `dwExtraInfo = 0`. — hs80_input.c:55-63, 78, 100
- **What the hook sees** ([KBDLLHOOKSTRUCT, Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/winuser/ns-winuser-kbdllhookstruct)):
  - `dwExtraInfo` holds "Additional information associated with the message".
  - `LLKHF_INJECTED` (0x10) means "the event was injected".
  - `LLKHF_LOWER_IL_INJECTED` (0x02) means "injected from a process running at lower integrity level", and "bit 4 is also set whenever bit 1 is set".
- **Where input comes from:** "The keyboard input can come from the local keyboard driver or from calls to the keybd_event function. If the input comes from a call to keybd_event, the input was 'injected'." — [LowLevelKeyboardProc, Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/winmsg/lowlevelkeyboardproc)
- **Smoke-test integrity levels:** the smoke test injects from PowerShell with `keybd_event(…, 0)` (smoke-test.ps1:28-38). The dry-run instance is not elevated (main.c:278). Production is elevated (startup.ps1:21; main.c:278-281).
- **Prior hook experiment:** README records that "A second test using a low-level keyboard hook also let a confirmed held notch move the endpoint". A hook was tried during HS80 work and did not suppress the native volume step. — README.md:175-177
- **Force-kill:** README already notes that force-killing leaves state behind, both the last frame on the strip and the last fan speed. — README.md:212-213, 282-283
- **UIPI:** SendInput "is subject to UIPI. Applications are permitted to inject input only into applications that are at an equal or lesser integrity level." — [SendInput, Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-sendinput) (quoted from that page's remarks; not re-fetched in this session)

### Inferences
- **Self-retrigger and HS80.** Give every Fancy injection a fixed `dwExtraInfo` signature through a shared helper, and switch `media_key` (hs80_input.c:55-63) to that helper. The hook then passes signed events straight through. This reproduces AHK's `$` behaviour: F1 sent by Alt+1 does not fire the `$F1` remap. It also stops the F4 remap's own `Media_Play_Pause` output, and HS80's wheel clicks, from being re-processed.
- **Filter only Fancy's tag, not all injected input.** Dropping every `LLKHF_INJECTED` event would stop the smoke test from exercising the remaps. It would also diverge from AHK, which by default responds to other processes' injected keys.
- **Fan hotkeys vs the hook.** None of the script's hotkeys overlap Ctrl+Alt+Plus/Minus or numpad Add/Subtract, so the hook must pass those keystrokes on with `CallNextHookEx`.
  - A user-configured fan hotkey could overlap a remap. Examples are `Ctrl+Alt+F1`, which involves the same F1 key, or `Alt+1`, which `!1` claims. A reload-time overlap check, worded like main.c:130-131's "Hotkeys overlap", would keep errors in the existing style.
  - Whether `$F1::` fires with extra modifiers held depends on AHK semantics, because it has no `*`. The parser will need to define that.
- **Held keys.** Track which synthetic F*N* downs are outstanding, plus any modifiers held for `{Blind}`, and release them in these places:
  - suspend (`suspend_hardware`, main.c:203);
  - end-session (`WM_QUERYENDSESSION`, main.c:247-248);
  - exit (`WM_DESTROY`, main.c:258);
  - a config reload that swaps the table mid-hold.

  This is the C equivalent of the script's `OnExit(Release…)` calls.
- **Dry run.** Start the remap module in dry run too, outside `start_devices` or behind an explicit flag, so the smoke test can cover it. It touches no hardware. The dry-run instance is not elevated, so in tests it cannot inject into elevated windows.
- **Elevation benefit.** Production Fancy is elevated, so its remaps can reach elevated windows (UIPI allows equal or lower integrity). The AHK script, started from a Startup-folder `.lnk`, presumably runs unelevated and cannot.
- **Win+C → `{Blind}!d`.** The Win key is physically held when Fancy injects Alt+D. The injection must not add its own Win press or release. It must also avoid a stray Win-up that opens the Start menu, which AHK masks internally. The design should test this explicitly.
- **Decommissioning.** Remove the Startup `.lnk`. If both the AHK script and Fancy's module run, F1, F2 and F4 would be remapped twice.

### Gaps
- No source read here confirms whether a same-process `WH_KEYBOARD_LL` hook runs before RegisterHotKey matching, so that swallowing a key would suppress Fancy's own `WM_HOTKEY`.
- It was not tested whether the unelevated AHK script fails in elevated windows today. The claim rests on the SendInput UIPI rule.

---

## 7. Other code that constrains or eases the design

### Takeaway
For a keyboard-only module, the useful existing pieces are:
- the `VkKeyScanW` layout handling in main.c;
- the abstract-key and numeric-`MOD_*` convention in config.h;
- message-only window and per-window message/timer ID conventions;
- the `Interlocked` setter pattern;
- the one `SendInput` helper in hs80_input.c, which is a candidate for sharing.

No hook code exists yet.

### Cited Findings
- **Layout handling:** `VkKeyScanW` maps a character to the layout's physical key and the modifiers needed to produce it. Both are used to register "a shortcut names a key, not a character to type". — main.c:92-106 (comment at 96-98)
- **Abstract keys:** `KEY_PLUS`, `KEY_MINUS` and `KEY_F1` in the portable header, resolved to virtual keys only in main.c. — config.h:10; main.c:92-109
- **Message and timer IDs** are scoped per window:
  - the main window uses `TRAY_MESSAGE = WM_APP + 1`, `RELOAD_TIMER 1` and `TRAY_RETRY_TIMER 2` (main.c:11-13);
  - the HS80 input window reuses `WM_APP + 1` and timer 1 on its own window (hs80_input.c:11).
- **Single injection helper:** `SendInput` appears exactly once in `src/` (hs80_input.c:62). No `SetWindowsHookEx`, `keybd_event` or `KEYEVENTF_UNICODE` exists (grep).
- **F12:** the config parser rejects F12 because it is "reserved by Windows" for RegisterHotKey. — config.c:43

### Inferences
- Moving `media_key` into a small shared "inject" helper would give one place to stamp the `dwExtraInfo` signature for both HS80 and the remap module. It would also handle partial-insert retries, as hs80_input.c:62 already does for key-up.
- Resolving `1`–`4`, `c` and `d` through `VkKeyScanW` at apply time keeps the remaps correct on non-US layouts. This has the same layout-change caveat as README.md:267-268.

### Gaps
- None beyond those listed in earlier sections.
