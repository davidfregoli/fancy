# Fold VirtualDesktopBindings.ahk into Fancy, byte for byte

Fancy can take over `VirtualDesktopBindings.ahk` without any change to the script. Append the whole 145-line file under a new `[autohotkey]` header, which must be the last section in `fancy.cfg`. `config_parse` stops its INI loop at that header and passes the rest of the file, untouched, to a new portable parser. That parser compiles a deliberately small AHK v2 subset, limited to boolean flags, into a fixed-size table stored inside `Config`. A typo in either part therefore still rejects the whole file, and Fancy keeps its last valid settings. A portable engine reproduces AutoHotkey's hook semantics. That includes the `#HotIf alt1F1Down` latch, which keeps F1 held and auto-repeating after Alt is released and lets go of it only when 1 is released. A thin Windows module drives that engine from a `WH_KEYBOARD_LL` hook on a dedicated, high-priority thread. It tags every event it injects with a private `dwExtraInfo` value and releases held keys whenever Fancy exits, suspends, locks or reloads. This is the same design AutoHotkey, PowerToys Keyboard Manager and kanata use. Fancy runs elevated, so the remaps will also reach elevated windows, which today's unelevated AutoHotkey probably cannot. Migration is mostly a matter of order: install the new build, then remove the Startup shortcut and exit AutoHotkey before adding the block, because two hooks acting on F1 would remap it twice. Three questions can only be settled on the PC: whether the hook still overrides Win+C on build 26300, whether vkE8 is still a harmless mask key there, and how the latch behaves across lock, UAC and sleep. FlowL2.ahk is retired and out of scope.

## One sentinel line hands the rest of fancy.cfg to an AHK parser

**Today's parser would break on the script.** `config_parse` cuts every line at the first `;` or `#` it finds, even inside a value ([src/config.c:101-102](/home/david/code/fancy/src/config.c)). That turns `#Requires`, every `#HotIf` and the `#c::` hotkey into silent comments. It also truncates `$F1::Send "#^{Left}"` to `$F1::Send "`. That line has no `=`, so parsing fails with "Expected key = value inside a section" ([src/config.c:112-113](/home/david/code/fancy/src/config.c)). Lines such as `alt1F1Down := false` would be read as a setting named `alt1F1Down :` and rejected. So the AHK text has to be kept away from the INI tokenizer entirely.

**A terminal `[autohotkey]` section does that at almost no cost.** The tokenizer writes NUL bytes only into the line it is currently processing ([src/config.c:99-102](/home/david/code/fancy/src/config.c)). When the loop reaches the header, everything after `next` is still the original text. The change has four parts:

- Treat `[autohotkey]` as a third section bit.
- End the loop there.
- Record the byte offset and the 1-based line number where the script starts.
- Call a new `ahk_parse(tail, size, first_line, &c.keys, error)`.

AHK errors then reuse the existing `"Line %u: %s"` format with real `fancy.cfg` line numbers, such as "Line 64: Unknown function ReleaseAlt5F5". Because the header must come last, INI comments and AHK's `#` directives can never be confused. The header contains neither `;` nor `#`, so it survives the comment strip, which runs before sections are detected. Inside the block, the parser applies AHK's own comment rule instead: `;` counts only at the start of a line or after whitespace. It also handles `/* */` comments, an optional BOM, and both LF and CRLF line endings ([AutoHotkey Language](https://www.autohotkey.com/docs/v2/Language.htm)). The script is LF today, but a Windows editor could save it as CRLF.

**Store the compiled program inside `Config`, not behind a pointer.** The config test fills a `Config` with 0x5a bytes and asserts that a failed parse leaves it byte-for-byte unchanged ([tests/config_test.c:7-14](/home/david/code/fancy/tests/config_test.c)). `reload_config` copies `Config` by value ([src/main.c:157-169](/home/david/code/fancy/src/main.c)). Fixed arrays for hotkeys, flags, functions and send steps keep both properties without adding any memory ownership rules. The 8 KB input cap keeps those arrays small. The installed `fancy.cfg` (880 bytes) plus the script (2,593 bytes) plus the header line comes to about **3,486 of 8,192 bytes**, so `CONFIG_LIMIT` can stay as it is.

**The section is optional.** A config without it loads exactly as today, and Fancy installs no hook at all. That follows Microsoft's advice to install a hook "only when necessary" ([Hooks Overview](https://learn.microsoft.com/en-us/windows/win32/winmsg/about-hooks)). Older Fancy builds, including the one installed now, reject the header as "Unknown section" and keep their last valid config ([src/config.c:108](/home/david/code/fancy/src/config.c)). `install.ps1` never overwrites an existing `fancy.cfg` ([tools/install.ps1:14](/home/david/code/fancy/tools/install.ps1)). The upgrade order therefore matches the `headset_sleep_minutes` precedent: install the new build first, then edit the installed file by hand.

**The cost of whole-file rejection.** A broken AHK line also blocks a preset edit until it is fixed. That is the README's existing "Invalid edits keep the last valid settings" rule ([README.md](/home/david/code/fancy/README.md)), and the line number makes such errors quick to find. A separate `.ahk` file would avoid the coupling, but it would abandon the single-config design you asked for.

Add one more reload-time check, worded like the existing "Hotkeys overlap" error ([src/main.c:125-143](/home/david/code/fancy/src/main.c)). It should reject a configured fan hotkey that an AHK hotkey would swallow, such as `increase = Alt+1` next to `!1::`. Without the check, the hook would consume that key before `RegisterHotKey` ever saw it.

## A boolean-only AHK subset reproduces the Alt+1..4 latch exactly

The hold-through pattern is the only part of the script that is not declarative. It relies on four boolean globals, `global` declarations, `:=` assignments, `if !flag` followed by `return`, user functions declared `Name(*)`, function calls used as hotkey bodies, `#HotIf <variable>` and `OnExit(Name)`.

There are three ways to support it:

- **Rewrite the four blocks as AHK remaps such as `!1::F1`.** This changes behaviour, not just syntax. AutoHotkey expands `!1::F1` to `*!1::` plus `*!1 up::` ([AutoHotkey Remapping](https://www.autohotkey.com/docs/v2/misc/Remap.htm)). Once Alt is released, repeats of 1 match no hotkey and are suppressed with nothing sent, so **F1 stays down but stops auto-repeating**. The implied `*` also lets Ctrl+Alt+1 fire Ctrl+F1, which today's `!1::` never does.
- **Recognise the four-hotkey idiom and map it onto a native "latched remap".** This needs less code, but any small edit to the idiom breaks it.
- **Support a whitelisted imperative subset that handles booleans only, with no general expression evaluator.** This keeps the file byte-for-byte compatible and stays robust to edits. It costs a few hundred lines of C.

**Choose the third.** It is the only option that meets "same file format" and also keeps today's behaviour.

| Construct (as used in the script) | Fancy's treatment |
| --- | --- |
| `#Requires AutoHotkey v2.0` | Check that the first word is `AutoHotkey`, then ignore it ([#Requires](https://www.autohotkey.com/docs/v2/lib/_Requires.htm)) |
| `#SingleInstance Force` | Ignore it. Fancy's `Global\Fancy.FanPresets.1` mutex already makes it single-instance. |
| `alt1F1Down := false` at top level; `global a, b` | Declare a boolean flag (true/false only); check that declared names exist |
| Labels `[~*$][<>#!^+]Key[ Up]::` with one-line, next-line `{}` or same-line `{` (OTB) bodies | One hotkey entry each. `$` is a no-op, because every Fancy hotkey runs on the hook and ignores Fancy's own sends ([Hotkeys](https://www.autohotkey.com/docs/v2/Hotkeys.htm)) |
| `#HotIf flag`, `#HotIf !flag`, bare `#HotIf` | A condition read directly in the hook callback |
| `Name(*) { … }`, `Name()` calls, `if !x` / `if x` with `return` or a block | Compiled into a short list of operations; forward references are resolved in a second pass |
| `Send`, `SendInput`, `SendEvent` with one string literal | One tagged `SendInput` batch. `^!+#`, `{Key}`, `{Key down/up}`, `{Key N}` and a leading `{Blind}` are supported ([Send](https://www.autohotkey.com/docs/v2/lib/Send.htm)) |
| `OnExit(Name)` | Run on module stop, suspend, lock, reload and exit |
| Hotstrings, `&` custom combos, continuation sections, `{Text}`/`{Raw}`/`{U+…}`/`{Click}`, `#HotIf WinActive(…)`, any other built-in, `#Include`, classes | Rejected with a line number |

**Evaluating `#HotIf` inside the hook is more robust than AutoHotkey's own approach.** AutoHotkey evaluates a variable-based `#HotIf` on its main thread while it buffers input, and it gives up after `#HotIfTimeout`, which defaults to 1000 ms ([#HotIf](https://www.autohotkey.com/docs/v2/lib/_HotIf.htm); [#HotIfTimeout](https://www.autohotkey.com/docs/v2/lib/_HotIfTimeout.htm)). Fancy's flags are plain bytes owned by the hook thread. Checking one is a memory load, with no cross-thread round trip and no timeout.

The table below shows what each binding should do under this design. The injected sequences are read from AutoHotkey's documented behaviour and source, not observed. Before AutoHotkey is removed, they should be compared on the PC against what the user actually sees.

| Script binding | Hook fires when | Suppressed | Injected as one tagged batch |
| --- | --- | --- | --- |
| `$F1::Send "#^{Left}"` | F1 goes down, including repeats, with no Ctrl, Alt, Shift or Win down | F1 down and its matching up | LWin↓ LCtrl↓ Left↓ Left↑ LCtrl↑ LWin↑; Left is sent as an extended key |
| `$F2::Send "#^{Right}"` | Same rule for F2 | Same | Same, using Right |
| `$F4::Send "{Media_Play_Pause}"` | F4 goes down with no modifiers, so Alt+F4 still closes windows | F4 down and up | Play/Pause↓↑, scan code E0 22, extended |
| `!1::{ … }` (and 2–4) | 1 goes down with Alt as the only modifier | 1 down | Sets `alt1F1Down`, then mask↓↑ LAlt↑ F1↓. If Alt is still physically held, also mask↓ LAlt↓ mask↑ |
| `#HotIf alt1F1Down` / `*1::` | 1 goes down with any modifiers while the flag is set, including repeats after Alt is released | 1 down | F1↓, with the same Alt release and restore only if Alt is logically down |
| `*1 Up::ReleaseAlt1F1()` | 1 goes up while the flag is set | 1 up | F1↑, then the flag is cleared |
| `#c::{ Send "{Blind}!d" }` | C goes down with Win as the only modifier | C down, its repeats and its up | LAlt↓ D↓ D↑ LAlt↑, then mask↓↑. Win is never touched |

**Default to AutoHotkey's non-Blind send semantics, not PowerToys'.** Both programs release modifiers before a send, but they differ on what happens afterwards:

- A non-Blind AutoHotkey `Send` releases modifiers the user is holding, sends the keys, and then presses the still-held ones again. It hides each Alt or Win transition behind a mask key so the menu bar or Start does not open ([keyboard_mouse.cpp](https://github.com/AutoHotkey/AutoHotkey/blob/v2.0/source/keyboard_mouse.cpp)).
- PowerToys deliberately never presses a modifier again, because doing so "risks leaving it stuck if the user let go during injection" ([PowerToys PR #48571](https://github.com/microsoft/PowerToys/pull/48571)).

Matching AutoHotkey keeps today's behaviour, including Alt+1 followed by Tab while Alt is still held. Fancy removes the stuck-modifier risk in two ways:

- It decides whether to restore Alt from **its own record of which keys are physically down, checked when the batch is built**, never from `GetAsyncKeyState`, which also reflects injected events ([PowerToys KeyboardEventHandlers.cpp](https://github.com/microsoft/PowerToys/blob/main/src/modules/keyboardmanager/KeyboardManagerEngineLibrary/KeyboardEventHandlers.cpp)).
- It follows AutoHotkey 2.0.19's change of not restoring modifiers that were released during the send ([v2 changelog](https://www.autohotkey.com/docs/v2/ChangeLog.htm)).

The safety rules for the Alt+4 latch are as follows:

- **F4 must never reach the app while Alt is logically down, because Alt+F4 closes the window.** This is the most important single assertion for the engine's unit tests.
- **Release order:** mask↓ mask↑ LAlt↑ F4↓. The mask tap stops the Alt release from opening the menu bar.
- **Restore order:** mask↓ LAlt↓ mask↑.

The design makes two deliberate changes from today. First, `SendEvent`'s **10 ms delay after each key is dropped**: every send becomes one atomic `SendInput` batch ([SetKeyDelay](https://www.autohotkey.com/docs/v2/lib/SetKeyDelay.htm)). Second, every hotkey behaves as if it had `$`. Repeats still fire exactly as today. Holding F1 switches desktops repeatedly, and holding F4 toggles play/pause on every repeat, because AutoHotkey fires a hotkey on each auto-repeat key-down that is not dropped by `#MaxThreadsPerHotkey` ([#MaxThreadsPerHotkey](https://www.autohotkey.com/docs/v2/lib/_MaxThreadsPerHotkey.htm)). Treat "faithful" as faithful to AutoHotkey's documented behaviour, not to one particular build: key-up and suppression handling changed in 2.0.12, 2.0.19 and 2.0.20–2.0.23 ([v2 changelog](https://www.autohotkey.com/docs/v2/ChangeLog.htm)).

## A dedicated hook thread decides, then injects tagged batches

### Detection runs on its own time-critical thread

**Every binding goes through one `WH_KEYBOARD_LL` hook, and none uses `RegisterHotKey`.** `RegisterHotKey` posts `WM_HOTKEY` on key-down only ([Keyboard Input Overview](https://learn.microsoft.com/en-us/windows/win32/inputdev/about-keyboard-input)). That rules it out here:

- It never reports a key-up, so it cannot detect the release of 1.
- It cannot tell physical keystrokes from Fancy's own injected F1.
- Microsoft reserves Win combinations for the operating system ([RegisterHotKey](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-registerhotkey)).

On current Windows 11, Win+C opens Copilot, or search when Copilot is unavailable ([Keyboard shortcuts in Windows](https://support.microsoft.com/en-us/windows/keyboard-shortcuts-in-windows-dcc61a57-8ff0-cffe-9796-cb9706c75eec)). KB5058502 restored that shortcut ([KB5058502](https://support.microsoft.com/help/5058502)). Low-level hooks run before the system updates input state ([The Old New Thing](https://devblogs.microsoft.com/oldnewthing/20140213-00/?p=1773)), so suppressing C while Win is held is the reliable way to override that meaning. Fancy's own Ctrl+Alt+Plus/Minus fan hotkeys can stay on `RegisterHotKey`. None of the script's hotkeys overlap them, and the hook passes those keys on with `CallNextHookEx`.

**The hook must not live on Fancy's main thread.** Windows calls a low-level hook by sending a message to the thread that installed it. The call must return within `LowLevelHooksTimeout`, which is capped at 1000 ms since Windows 10 1709. If it times out, the hook "is silently removed", with "no way for the application to know" ([LowLevelKeyboardProc](https://learn.microsoft.com/en-us/windows/win32/winmsg/lowlevelkeyboardproc)). A 2010 Microsoft support post puts the default at **300 ms**, with removal on the 11th timeout ([MSDN blog archive](https://learn.microsoft.com/en-us/archive/blogs/alejacma/global-hooks-getting-lost-on-windows-7)). This PC has no `LowLevelHooksTimeout` value, so the default applies.

Fancy's main thread regularly blocks for longer than that:

- `lock_bus` waits up to **1000 ms** for the ISA bus mutex ([src/hardware.c:27-31](/home/david/code/fancy/src/hardware.c)).
- `hs80_stop` and `deck_stop` wait indefinitely for their worker threads to finish ([src/hs80.c:155-165](/home/david/code/fancy/src/hs80.c)).

A hook on that thread would eventually vanish without any sign.

The new module should copy AutoHotkey's layout instead:

- **A dedicated thread at `THREAD_PRIORITY_TIME_CRITICAL`** ([AutoHotkey hook.cpp](https://github.com/AutoHotkey/AutoHotkey/blob/v2.0/source/hook.cpp)). AutoHotkey's source explains the priority: hooks "run only rarely and only for tiny bursts of time".
- **A `GetMessage` loop on that thread.**
- **A message-only window, `Fancy.Keys`, for posted commands,** like the existing `Fancy.HS80.Input`.

The callback's budget is microseconds. It does a lookup in a 256-entry table, updates a few branches of state, and returns. It never allocates memory, does I/O or takes a lock. It never writes `fancy-error.log` and never logs key contents. Fancy is now an elevated process that sees every keystroke on the desktop, so that last rule matters.

**Fancy needs its own key-state tables.** `KBDLLHOOKSTRUCT` has no repeat bit. The hook runs before `GetAsyncKeyState` reflects the current event ([KBDLLHOOKSTRUCT](https://learn.microsoft.com/en-us/windows/win32/api/winuser/ns-winuser-kbdllhookstruct); [LowLevelKeyboardProc](https://learn.microsoft.com/en-us/windows/win32/winmsg/lowlevelkeyboardproc)). The engine therefore keeps two tables:

- **Physical state:** updated only from events that were not injected, including events Fancy suppresses.
- **Logical state:** updated from every event that passes through, including Fancy's own tagged injections and keys injected by other tools.

Hotkeys match against logical modifiers, as AutoHotkey's do. Decisions about masking and restoring use the physical table. A repeat is simply a key-down for a key already marked down. While Alt is held, a digit arrives as `WM_SYSKEYDOWN`, not `WM_KEYDOWN`. PowerToys shipped a bug that silently dropped remaps because it checked only `WM_KEYDOWN` ([PowerToys PR #48571](https://github.com/microsoft/PowerToys/pull/48571)).

Suppression follows AutoHotkey's rule: suppress a key-up if and only if Fancy suppressed that key's key-down. That rule never leaves an app holding a key whose release it will not see ([AutoHotkey hook.cpp](https://github.com/AutoHotkey/AutoHotkey/blob/v2.0/source/hook.cpp)).

**Ignore only Fancy's own tag, not every injected event.** The first test in the callback is `(flags & LLKHF_INJECTED) && dwExtraInfo == FANCY_TAG`. A matching event updates logical state and passes straight through. That reproduces `$`: the F1 sent by Alt+1 cannot trigger the F1 → desktop remap.

Kanata takes the blunter route and ignores everything injected ([kanata llhook.rs](https://docs.rs/crate/kanata/1.11.0/source/src/oskbd/windows/llhook.rs)). That would also ignore the smoke test's `keybd_event` keys and keys sent by other tools. AutoHotkey does respond to other processes' injected keys. Use a distinctive pointer-sized constant such as `0x46414E43` ('FANC'). Avoid PowerToys' 0x1 bit and AutoHotkey's `0xFFC3D44F` ([PowerToys shared_constants.h](https://github.com/microsoft/PowerToys/blob/main/src/common/interop/shared_constants.h); [AutoHotkey keyboard_mouse.h](https://github.com/AutoHotkey/AutoHotkey/blob/v2.0/source/keyboard_mouse.h)).

Move the HS80 module's `media_key` into the same shared helper, so wheel clicks are tagged too. HS80 currently injects with `dwExtraInfo = 0` and `wScan = 0` ([src/hs80_input.c:55-63](/home/david/code/fancy/src/hs80_input.c)). No script hotkey matches a media key, so nothing breaks today. Tagging protects against a future `Media_Play_Pause::` line.

### Injection mirrors physical keys and signs every event

**Send each event with both a virtual-key code and a real scan code.** Fill each event as follows:

- **Scan code:** take `wScan` from `MapVirtualKeyExW(vk, MAPVK_VK_TO_VSC_EX, hkl)`.
- **Extended flag:** set `KEYEVENTF_EXTENDEDKEY` when the high byte of the result is 0xE0 ([MapVirtualKeyExW](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-mapvirtualkeyexw)).

The extended flag matters for the arrows in Win+Ctrl+Left. Without it, Windows can treat them as numpad keys. PowerToys documented that NumLock side effect in issue [#3478](https://github.com/microsoft/PowerToys/issues/3478). The real scan code matters because some apps ignore input whose scan code is 0. PowerToys cites Windows Terminal ([PowerToys Helpers.cpp](https://github.com/microsoft/PowerToys/blob/main/src/modules/keyboardmanager/common/Helpers.cpp)). Fancy's existing `media_key` sends a scan code of 0, so the shared helper fixes HS80's Play/Pause in passing.

**Send each logical action as one `SendInput` call.** Windows inserts such a batch without interleaving any other input ([SendInput](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-sendinput)).

**Use vkE8 as the mask key.** AutoHotkey's default mask key is left Ctrl (`vk11sc01D`). Its own documentation recommends vkE8, which Microsoft lists as "unassigned", as having fewer side effects. It also warns that Microsoft can assign a meaning to such codes later, as happened when vk07 started opening the Game Bar in Windows 10 1909 ([A_MenuMaskKey](https://www.autohotkey.com/docs/v2/lib/A_MenuMaskKey.htm)). PowerToys uses 0xFF for the same job ([KeyboardManagerConstants.h](https://github.com/microsoft/PowerToys/blob/main/src/modules/keyboardmanager/common/KeyboardManagerConstants.h)).

**Mask at the right moments.** Within a send:

- An Alt release is masked unless Ctrl is down.
- A Win release is masked unless Ctrl, Shift or Alt is down.
- A restored Alt is wrapped as mask↓ Alt↓ mask↑.

After a hotkey that required Alt or Win fires and is suppressed, AutoHotkey's hook also masks the *next* Alt-up or Win-up, provided no unsuppressed key came in between. In Fancy that becomes suppress-and-replay: the hook swallows the physical Alt-up and queues a tagged batch of mask↓↑ LAlt↑. For Win+C it is simpler still: appending mask↓↑ to the Alt+D batch while Win is held means Win has "modified" a key, and Start stays closed.

**Inject from the hook thread's message loop, never from inside the callback.** The callback decides, updates the flags, chooses whether to suppress, queues the action and posts to `Fancy.Keys`. `SendInput` runs only after the callback has returned. This follows Microsoft's advice to hand work off "and then immediately return" ([LowLevelKeyboardProc](https://learn.microsoft.com/en-us/windows/win32/winmsg/lowlevelkeyboardproc)). It also avoids re-entering the hook, which is how PowerToys ended up releasing a mutex before calling `SendInput` ([PR #1789](https://github.com/microsoft/PowerToys/pull/1789#issuecomment-607555837)).

Because Windows delivers pending hook calls before posted messages, any later physical event has already updated the tables by the time the batch is built. That is why the restore decision is correct. The cost is that Fancy loses PowerToys' fallback of passing the original key through when `SendInput` returns 0 ([PowerToys Input.h](https://github.com/microsoft/PowerToys/blob/main/src/modules/keyboardmanager/common/Input.h)): the original has already been swallowed. To make up for it, keep a key-up batch in a pending list until Windows has inserted it, and retry on the next event or reset. `media_key` already resends a key-up after a partial insert. Injecting inside the callback, as PowerToys does, remains the fallback if testing shows ordering problems.

Under UIPI, elevated Fancy can inject into any window on the user's desktop, including elevated ones. It cannot reach the secure desktop, and `SendInput` does not report UIPI blocks at all ([SendInput](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-sendinput)).

## Every held key needs a release path, because Windows remembers

Windows treats a key as down until it sees that key's key-up. Every mature remapper has shipped stuck-key bugs from missing a release. PowerToys alone has 15 Keyboard Manager issues with "stuck" in the title from 2020 to 2026 ([GitHub search](https://github.com/microsoft/PowerToys/issues?q=label%3A%22Product-Keyboard+Shortcut+Manager%22+stuck+in%3Atitle)). Examples include Ctrl stuck during CPU-heavy freezes ([#14815](https://github.com/microsoft/PowerToys/issues/14815)) and Win and Shift stuck after sleep ([#39705](https://github.com/microsoft/PowerToys/issues/39705)).

Fancy should keep two independent safety nets:

- **The script's own `OnExit` functions.** Running them releases any F-key whose flag is still set, exactly as the script does today.
- **A ledger that ignores the script.** It records every key Fancy has injected down but not yet up, and sends one tagged batch of key-ups for anything outstanding.

Both nets run on these paths:

- `keys_stop`, called from `WM_DESTROY` and from `suspend_hardware`. That function already handles `PBT_APMSUSPEND` and `WM_QUERYENDSESSION` ([src/main.c:203-209, 241-263](/home/david/code/fancy/src/main.c)).
- A config reload that actually changes the program. If the compiled table is byte-identical, skip the swap, as `change_bindings` already does. Otherwise, saving a fan edit would cut off an Alt+1 hold.
- Session lock and desktop switch.

**Lock and the secure desktop are where the hook goes blind.** A low-level hook sees only its own desktop ([SetWindowsHookExW](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setwindowshookexw)). While the lock screen, Ctrl+Alt+Del or a UAC prompt is showing, Fancy sees no keys. UAC prompts use the secure desktop on this PC (`PromptOnSecureDesktop=1`).

Win+L is the classic trap. The hook sees Win go down and never sees it come up. Emacs shipped a 2024 fix for exactly this: Win "down" from the hook's point of view after a lock ([emacs-diffs e7b1743b798](https://lists.libreplanet.org/archive/html/emacs-diffs/2024-03/msg00184.html)). Kanata documents the same case ([kanata PR #531](https://github.com/jtroo/kanata/pull/531)). For Fancy, that stale Win entry has a concrete failure: after unlocking, **a plain C press would match `#c` and open the date flyout**.

The fix has three parts:

- Register `WTSRegisterSessionNotification` on main.c's existing hidden window and call a new `keys_reset()` on `WTS_SESSION_LOCK`, `WTS_SESSION_UNLOCK` and console connect or disconnect.
- Watch `EVENT_SYSTEM_DESKTOPSWITCH` with `SetWinEventHook` on the hook thread ([Event Constants](https://learn.microsoft.com/en-us/windows/win32/winauto/event-constants)).
- On each of these events, release the ledger, clear both state tables and the flags, and reinstall the hook.

**Reinstall the hook on events, not on a timer.** Windows gives no way to detect a silently removed hook. AutoHotkey's own advice is that re-registering "can *usually*" restore one ([#HotIfTimeout](https://www.autohotkey.com/docs/v2/lib/_HotIfTimeout.htm)). Reinstalling also moves Fancy to the front of the hook chain ([Hooks Overview](https://learn.microsoft.com/en-us/windows/win32/winmsg/about-hooks)). Doing it on resume, unlock and desktop switch keeps Fancy's idle CPU at zero, which the README records today ([README.md](/home/david/code/fancy/README.md)). If a hook loss shows up in practice, a slow periodic reinstall would cost microseconds.

Two exit paths are left:

- **Crash:** an unhandled-exception filter can attempt the same ledger release.
- **Hard kill:** a forced termination cannot be handled at all. This matches AutoHotkey, whose `OnExit` callbacks do not run on End Task either ([OnExit](https://www.autohotkey.com/docs/v2/lib/OnExit.htm)). A stuck F-key clears the next time it is physically pressed and released ([PowerToys #17035](https://github.com/microsoft/PowerToys/issues/17035)).

**Keep the remaps independent of fan hardware.** `reload_config` commits only after `change_bindings` and `apply_preset` both succeed, and `hardware_fault` clears `app.ready` ([src/main.c:149-169](/home/david/code/fancy/src/main.c)). If the remap module read `app.config`, or started after the hardware step, a running FanControl would also kill the keyboard remaps.

The module should instead be wired in as follows:

- Call `keys_set_program()` after `change_bindings` succeeds and before `apply_preset`.
- Call `keys_start()` in `wWinMain`, before the first `reload_config()`.
- Keep `keys_start()` out of `start_devices()`. That function returns early in dry run ([src/main.c:198-202](/home/david/code/fancy/src/main.c)), which would leave the module untested by the smoke test.

## Two portable modules carry the logic and the tests

The elegant split puts all decision logic into portable C that needs no `windows.h`. Fancy already does this: it copies `MOD_*` values numerically and keeps characters as abstract keys until main.c resolves them with `VkKeyScanW` ([src/config.h:9-11](/home/david/code/fancy/src/config.h); [src/main.c:92-109](/home/david/code/fancy/src/main.c)). The new code has four parts:

- **`ahk.c`** is the parser. It turns text into a fixed `KeyProgram`, with key names built from AutoHotkey's Key List and mapped to Microsoft's VK numbers.
- **`keymap.c`** is the engine: a pure step function that takes the program, the current state and one event, and returns a suppress decision plus output batches.
- **`keys.c`** is the Windows shell. It owns the hook thread, the message-only window, WinEvent and session hooks, `VkKeyScanW` resolution of `1`–`4`, `c` and `d` at apply time, and the start/stop/reset lifecycle.
- **`inject.c`** is the shared tagged `SendInput` builder. `hs80_input.c` calls it as well.

The public interface mirrors `hs80.h`: idempotent `keys_start()` and `keys_stop()`, `keys_set_program()` documented as "safe to call at any time", and `keys_reset()`. `keys_set_program()` hands over an immutable copy by posting a pointer, as `hs80_input` does with route changes. `WM_INPUTLANGCHANGE` should re-resolve character keys, with the same caveat the README already gives for fan hotkeys.

CMake changes are small:

- Extend `foreach(module config deck_strip usage_math)` to include `ahk` and `keymap` ([CMakeLists.txt:13](/home/david/code/fancy/CMakeLists.txt)). That gives both modules an automatic `ctest` target built with `-UNDEBUG`.
- Link `fancy_config` to `fancy_ahk`.
- Add `fancy_keys` (`keys.c`, `inject.c`; linking `user32` and `wtsapi32`) inside `if(WIN32)`, and add it to `fancy`'s link line.
- `_WIN32_WINNT=0x0601` already covers every API involved.

**This split is what makes the risky part testable without sending a single real keystroke.** That fits the "no input-affecting code during development" constraint. It also matches the `MockedInput` approach PowerToys uses for its own tests ([PowerToys dev doc](https://github.com/microsoft/PowerToys/blob/main/doc/devdocs/modules/keyboardmanager/keyboardeventhandlers.md)).

`tests/ahk_test.c` should cover:

- Parsing the exact script text and checking the resulting table.
- Rejections with correct line numbers: a hotstring, `&`, an unknown function, an unclosed brace, `{Text}`, an unknown key name and `#HotIf WinActive(…)`.
- Correct handling of a `;` inside a string, following AutoHotkey's quote-blind comment rule.

`tests/keymap_test.c` replays event sequences and asserts the outputs. Its key cases:

- Alt↓ 1↓ 1↓ Alt↑ 1↓ 1↑ produces F1 down, two repeats with no Alt flicker after Alt is released, then exactly one F1 up.
- Alt+4 never emits F4 while Alt is logically down.
- Shift+F1 and Alt+F4 pass through untouched.
- Fancy-tagged events pass through.
- Win+C emits Alt+D and a mask.
- A reset releases everything in the ledger.

`config_test.c` gains these cases:

- A valid config with an `[autohotkey]` tail.
- An invalid AHK line, which must leave `Config` byte-identical (the existing atomicity check).
- An INI line after the header, which must be rejected because the header must come last.
- A config without the section, which must still load.

**README and smoke-test changes follow existing conventions.**

- **Intro and `## Use`:** mention the feature in the intro paragraph. In `## Use`, add bullets for F1/F2 desktops, F4 play/pause, Alt+1–4 as the original F-keys, and Win+C for the date flyout.
- **New `##` section:** it should cover:
  - the supported subset and the "last section" rule;
  - the hook-thread design and the tag;
  - the deliberate deviations: no SendEvent delays, and vkE8 as the mask key;
  - what the hook cannot do: Win+L, Ctrl+Alt+Del, the secure desktop, and any game that reads input below the hook.
- **Dated "Verified on this PC" subsection:** keep the README's habit of saying plainly what was not tested.
- **`## Config and hardware`:** add the upgrade order. Older builds reject the new section.
- **Footprint:** record one extra thread and confirm idle CPU stays at zero.
- **Smoke test:** it asserts the tray menu is exactly "Edit,Exit" ([tools/smoke-test.ps1](/home/david/code/fancy/tools/smoke-test.ps1)). Don't add a "Suspend remaps" item. Deleting the block and saving already turns remapping off within the 400 ms reload debounce. The smoke test should not press F1 either, because that would really switch desktops. Coverage of the remaps belongs in `keymap_test` plus the manual on-PC checks below.

**Licensing is straightforward if the code is a clean reimplementation.** AutoHotkey is GPL-2.0. That licence covers copying, distribution and modification, not running the program or reading its source ([AutoHotkey license](https://www.autohotkey.com/docs/v2/license.htm)). Implementing its documented syntax and observable behaviour in original C copies none of its code. In the EU, *SAS Institute v World Programming* held that a program's functionality, programming language and file formats are not protected by copyright ([Wikipedia summary](https://en.wikipedia.org/wiki/SAS_Institute_Inc_v_World_Programming_Ltd)). The same ruling warns that reproducing manual text can infringe. In practice:

- **Allowed:** consulting `hook.cpp` or `keyboard_mouse.cpp` to confirm behaviour, and describing that behaviour in your own words while linking to the AutoHotkey docs.
- **Avoid:** transcribing AutoHotkey functions or its source tables, such as the key-name-to-VK array, and pasting its documentation prose.

Fancy is personal and not distributed. The GPL also permits private modification and private combinations ([GPL FAQ](https://www.gnu.org/licenses/gpl-faq.en.html#GPLRequireSourcePostedPublic)), which narrows exposure further.

Embedding the AutoHotkey interpreter is a different matter, and it is not worth doing. That means either the experimental `AutoHotkeyLib` DLL build or the GPL-2.0 AutoHotkey_H fork ([README-LIB.md](https://github.com/AutoHotkey/AutoHotkey/blob/v2.0/README-LIB.md); [AutoHotkey_H](https://github.com/thqby/AutoHotkey_H)). Either would make Fancy a GPL combined work if it were ever shared. It would also bring a second hook, an MSVC build dependency and an `ExitApp` that kills the whole process.

New files need no licence header and no `NOTICE.txt` entry. Only `hardware.c` carries a header today, because it adapts MPL-2.0 code ([third_party/NOTICE.txt](/home/david/code/fancy/third_party/NOTICE.txt)). This is not legal advice, and the position outside the EU and UK was not researched.

## Retire AutoHotkey in a fixed order, then verify on the PC

The one hard rule is **never run both hooks with remaps live**. If AutoHotkey and Fancy both act on F1, the most recently installed hook sees each key first, and the two remaps stack. AutoHotkey also notices only AutoHotkey-style hooks, so it would not switch `SendInput` to SendEvent for Fancy's ([SendMode](https://www.autohotkey.com/docs/v2/lib/SendMode.htm)).

On 14 November, `AutoHotkey64.exe` was running alongside `fancy.exe`, launched by `AutoHotkey Virtual Desktop Bindings.lnk` in the Startup folder. Run the migration in this order:

| Step | Action | Rollback |
| --- | --- | --- |
| 1 | Build with `tools\build.ps1`. ctest must pass for the existing tests plus `ahk`, `keymap` and the new config cases. Before AutoHotkey goes away, observe how the script actually behaves (Alt+1 hold, Alt release, F-key repeat, Win+C) as the reference. | None needed |
| 2 | Exit Fancy from the tray, then run `tools\install.ps1`. The installer refuses while Fancy is running, and it keeps the existing `fancy.cfg`. Relaunch with `Start-ScheduledTask -TaskName Fancy`. Fan behaviour must be unchanged, and with no `[autohotkey]` section no hook is installed. | Reinstall the previous `fancy.exe` |
| 3 | Move `%APPDATA%\Microsoft\Windows\Start Menu\Programs\Startup\AutoHotkey Virtual Desktop Bindings.lnk` to a backup folder (don't delete it), then exit AutoHotkey from its tray icon. | Restore the shortcut and run the `.ahk` |
| 4 | Append a line `[autohotkey]` to `%LOCALAPPDATA%\Fancy\fancy.cfg`, then paste the full contents of `VirtualDesktopBindings.ahk` beneath it, unchanged. Save; Fancy reloads within about 400 ms. Check the tooltip and `fancy-error.log` for errors. | Delete the block and save. Fancy then uninstalls the hook |
| 5 | Run the verification table below, and record the results in the README's dated "Verified on this PC" subsection. | Same as step 4 |
| 6 | Copy the block into the repo's `fancy.cfg`, which matches the installed file today, so new installs carry it. | Revert the repo file |
| 7 | After about a week with no problems, archive `VirtualDesktopBindings.ahk` and its shortcut. Uninstall AutoHotkey if nothing else uses it; FlowL2.ahk is also retired. | Reinstall AutoHotkey v2 |

These open questions can only be answered on the PC. The research did not run any input-affecting code.

| Open question | Why it matters | How to check |
| --- | --- | --- |
| Does suppressing C in the hook still override Win+C (Copilot/search) on build 26300? | AutoHotkey probably used `RegisterHotKey` for `#c`, so today's working Win+C does not prove a hook can pre-empt the shell | Press Win+C: only the date flyout should appear, with no Copilot and no Start menu on Win release |
| Is vkE8 still inert, and does masking stop the menu bar and Start? | Microsoft can assign "unassigned" codes at any time | After Alt+1 in a menu-bar app (Notepad), releasing Alt must not focus the menu. After Win+C, releasing Win must not open Start |
| Does the hold-through match today's behaviour? | It is the only stateful binding | Hold Alt+1, release Alt, keep holding 1: F1 should keep repeating. Release 1: nothing should stay stuck. Repeat for 4 and confirm no window closes |
| Is anything left stuck after lock, UAC or sleep during a hold? | The secure desktop hides key-ups | Hold Alt+1, then press Win+L, trigger a UAC prompt, and sleep. After each, check that F1, Alt and Win are released and that a plain C does not trigger `#c` |
| Do the remaps now reach elevated windows and games? | Elevation widens reach, which is probably a change from today | Try the remaps in Task Manager and an admin terminal. Check any game that uses F1, F2 or F4 |
| Does a same-process hook pre-empt Fancy's own `RegisterHotKey`? | Only matters if a fan hotkey overlaps a remap | Covered by the overlap check. Optionally test a deliberately overlapping config |
| Do Win+Ctrl+arrow switches behave under full-screen Remote Desktop, and do taskbar buttons flash? | mstsc captures Win combinations in full-screen mode by default ([KeyboardHookMode](https://learn.microsoft.com/en-us/windows/win32/termserv/imsrdpclientsecuredsettings-keyboardhookmode)) | Only if you use RDP |
| Footprint and idle CPU | README convention | Measure as before: one extra thread, idle CPU zero |

## Conclusion

The cleanest form of this module is not really an "AutoHotkey module". It is a small, pure keyboard state machine that happens to read AutoHotkey syntax, inside a thin hook layer that copies the shape of the HS80 and Deck modules. Keeping the state machine portable makes the riskiest behaviour testable on the build machine. That behaviour includes the latch, modifier masking, suppression pairing and cleanup. It also turns the user's own `OnExit` cleanup into something Fancy runs on every lifecycle event, not only on exit. Remaining risk then sits almost entirely in Windows behaviour Fancy cannot control: how the shell handles Win+C, the secure desktop, and silent hook removal. Those call for event-driven resets and a short, dated on-PC checklist, not more code.

The main danger after the migration is scope creep. Each AHK feature added to the subset, such as `WinActive` conditions for per-game bypass or `{Text}` sends, is cheap to build and legally safe, but every one adds state to a component that holds keys down for the whole system. A good rule is to extend the subset only when a real binding needs it, and to keep rejecting everything else with a line number.
