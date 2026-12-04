# Win32 keystroke injection for a C remapper on Windows 11, and what PowerToys, AutoHotkey and kanata learned

Scope: the output side of a new Fancy module, an elevated C11/Win32 tray app with a `WH_KEYBOARD_LL` hook, that replaces `VirtualDesktopBindings.ahk`. The module must produce:
- F1 → Win+Ctrl+Left; F2 → Win+Ctrl+Right; F4 → Media_Play_Pause.
- Alt+1..4 → plain F1..F4. The F-key is held while the digit is held, auto-repeats, and is released when the digit is released, even if Alt was released first. Alt must not reach the app with the F-key.
- Win+C → Win+Alt+D (Blind, while Win is physically held).

Primary sources were read directly: Microsoft SDK docs (raw markdown from the MicrosoftDocs repos), AutoHotkey v2 docs and the `alpha` branch source, PowerToys `main` source and dev docs, kanata `main` source and docs, and GitHub issue and PR bodies through the GitHub API. Today's date is 2026-11-14.

Observations about the current AHK script and Fancy code, used in the inferences below:
- The script uses `$F1::Send "#^{Left}"`, `$F4::Send "{Media_Play_Pause}"`, and `!1:: SendEvent "{F1 down}"` with `#HotIf alt1F1Down` / `*1::SendEvent "{F1 down}"` (repeats) / `*1 Up::` (release). It uses `OnExit` handlers that send `{F1 up}`, and `#c:: Send "{Blind}!d"`.
- In Fancy, `src/hs80_input.c` `media_key()` already sends VK down and up with `KEYEVENTF_EXTENDEDKEY` and `wScan = 0` in one `SendInput(2,…)`. If only 1 event was inserted, it re-sends the key-up.

---

## SendInput details: VK vs scan code, KEYEVENTF_EXTENDEDKEY, MapVirtualKeyExW, KEYEVENTF_UNICODE, VK_MEDIA_PLAY_PAUSE, dwExtraInfo tagging, batching, failure modes

### Takeaway
Build every event with both `wVk` and a real `wScan` from `MapVirtualKeyExW(vk, MAPVK_VK_TO_VSC_EX, hkl)`. Set `KEYEVENTF_EXTENDEDKEY` whenever the high byte is 0xE0; this covers the arrows, Win keys, right Ctrl and Alt, and media keys. Tag every event with a private `dwExtraInfo` value so your own hook can skip it. Send each logical action, such as a whole Win+Ctrl+Left chord, in one `SendInput` call, which Windows inserts as one uninterrupted run. Treat a return of 0 as "nothing injected" and pass the original key through. A UIPI block cannot be detected from the return value or `GetLastError`.

### Cited Findings
**KEYBDINPUT and the flags**
- `wVk` must be 1–254. With `KEYEVENTF_UNICODE`, `wVk` must be 0 and `wScan` carries the UTF-16 character. `KEYEVENTF_SCANCODE` (0x0008) means "`wScan` identifies the key and `wVk` is ignored". `KEYEVENTF_EXTENDEDKEY` (0x0001) means the scan code is a two-byte sequence whose first byte is 0xE0. — [KEYBDINPUT](https://learn.microsoft.com/en-us/windows/win32/api/winuser/ns-winuser-keybdinput)
- MS on scan-code input: "useful for simulating a physical keystroke regardless of which keyboard is currently being used… The virtual key value of a key can change depending on the current keyboard layout or what other keys were pressed, but the scan code will always be the same." — [KEYBDINPUT remarks](https://learn.microsoft.com/en-us/windows/win32/api/winuser/ns-winuser-keybdinput)
- `KEYEVENTF_UNICODE` synthesizes a `VK_PACKET` keystroke. `TranslateMessage` then posts `WM_CHAR` with the character. The flag can only be combined with `KEYEVENTF_KEYUP`. — [KEYBDINPUT](https://learn.microsoft.com/en-us/windows/win32/api/winuser/ns-winuser-keybdinput)
- The `time` field is a timestamp; 0 lets the system supply it. `dwExtraInfo` is an arbitrary `ULONG_PTR` that is retrievable via `GetMessageExtraInfo`, and low-level hooks see it in `KBDLLHOOKSTRUCT.dwExtraInfo`. — [KEYBDINPUT](https://learn.microsoft.com/en-us/windows/win32/api/winuser/ns-winuser-keybdinput); [KBDLLHOOKSTRUCT](https://learn.microsoft.com/en-us/windows/win32/api/winuser/ns-winuser-kbdllhookstruct)

**Which keys are extended**
- MS lists the extended keys: right Alt and Ctrl; Insert, Delete, Home, End, Page Up, Page Down and the arrow keys in the cluster left of the numpad; Num Lock; Break (Ctrl+Pause); Print Screen; numpad Divide and Enter. "The right-hand Shift key is not considered an extended-key, it has a separate scan code instead." — [About Keyboard Input § Extended-Key Flag](https://learn.microsoft.com/en-us/windows/win32/inputdev/about-keyboard-input#extended-key-flag)
- The MS scan-code table gives Left GUI (LWin) as `0xE05B`, Right GUI as `0xE05C`, Play/Pause (HID consumer 0x00CD) as `0xE022`, and Next Track as `0xE019`. "Keypad 4 and Left Arrow" is `0x004B`, so the dedicated Left Arrow is `0xE04B`. F1 is `0x003B` and is not extended. These Win and media keys are extended even though the prose list above omits them. — [About Keyboard Input § Scan codes](https://learn.microsoft.com/en-us/windows/win32/inputdev/about-keyboard-input#scan-codes)
- `VK_MEDIA_PLAY_PAUSE` is 0xB3. `VK_PACKET` is 0xE7. 0xE8 is "Unassigned", and 0x07, 0x0A–0B and 0xE0 are "Reserved". — [Virtual-Key Codes](https://learn.microsoft.com/en-us/windows/win32/inputdev/virtual-key-codes)
- PowerToys hard-codes this extended list for `SendInput`: `VK_RCONTROL, VK_RMENU, VK_NUMLOCK, VK_SNAPSHOT, VK_CANCEL, VK_INSERT, VK_HOME, VK_PRIOR, VK_DELETE, VK_END, VK_NEXT, VK_LEFT, VK_DOWN, VK_RIGHT, VK_UP, VK_SLEEP`, all media, volume and browser keys including `VK_MEDIA_PLAY_PAUSE`, and the launch keys. Its source comment reads: "If the extended flag is not set for the following keys, their NumPad versions are sent. This causes weird behavior when NumLock is on (more information at …/issues/3478)". The PowerToys list does **not** include `VK_LWIN`/`VK_RWIN`. — [PowerToys Helpers.cpp `IsExtendedKey`](https://github.com/microsoft/PowerToys/blob/main/src/modules/keyboardmanager/common/Helpers.cpp)
- Issue #3478: with PgUp/Home and PgDn/End remapped, Shift+Home moved the cursor without selecting, and only Shift was affected (Ctrl+Home worked). This is the NumLock/numpad side effect of a missing extended flag. — [PowerToys #3478](https://github.com/microsoft/PowerToys/issues/3478)
- kanata's extended-VK table for scan-code output includes 0x5B, 0x5C and 0x5D (LWin, RWin, Apps) plus the arrows, Home/End/PgUp/PgDn/Ins/Del, the media and volume keys, and others. For those keys it ORs `0xE0 << 8` into `wScan` and sets `KEYEVENTF_EXTENDEDKEY`. — [kanata src/oskbd/windows/mod.rs `send_key_sendinput`](https://github.com/jtroo/kanata/blob/main/src/oskbd/windows/mod.rs)
- kanata's Windows known issues list "NumLock state can mess with arrow keys in unexpected ways" and "using arrow keys without also having the shift keys in defsrc will break shift highlighting". Both are marked "Does not affect winiov2 variant", which reads scan codes in the hook. — [kanata platform-known-issues](https://github.com/jtroo/kanata/blob/main/docs/platform-known-issues.adoc)

**MapVirtualKeyExW**
- `MAPVK_VK_TO_VSC_EX` (4): "If the scan code is an extended scan code, the high byte of the returned value will contain either 0xe0 or 0xe1". For a VK that does not distinguish left from right, the left-hand scan code is returned, and 0 means no translation. — [MapVirtualKeyExW](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-mapvirtualkeyexw)
- AutoHotkey's `vk_to_sc()` calls `MapVirtualKey(vk, MAPVK_VK_TO_VSC_EX)` and converts an E0/E1 prefix to its own 0x100 flag. `KeyEvent()` then sets `KEYEVENTF_EXTENDEDKEY` iff `HIBYTE(sc)` is non-zero. AHK hard-codes three exceptions: `VK_PAUSE` (MapVirtualKey returns 0xE11D, but the hook reports sc045), `VK_SNAPSHOT` (MapVirtualKey returns 0x54 SysReq; AHK uses sc137) and `VK_NUMLOCK`. — [AHK keyboard_mouse.cpp `vk_to_sc`, `KeyEvent`](https://github.com/AutoHotkey/AutoHotkey/blob/alpha/source/keyboard_mouse.cpp)
- AHK fills in the scan code even when sending by VK: "In spite of what the MSDN docs say, the scan code parameter *is* used, as evidenced by the fact that the hook receives the proper scan code… for full compatibility with any apps that may rely on scan code (… also for some games maybe)." — [AHK keyboard_mouse.cpp `KeyEvent`](https://github.com/AutoHotkey/AutoHotkey/blob/alpha/source/keyboard_mouse.cpp)
- PowerToys sets `wScan = MapVirtualKey(vk, MAPVK_VK_TO_VSC)` on every injected event, "as some applications may use the scan code for handling input, for instance, Windows Terminal ignores non-character input which has scancode set to 0". Its source cites PR #7143 for this. — [PowerToys Helpers.cpp `SetKeyEvent`](https://github.com/microsoft/PowerToys/blob/main/src/modules/keyboardmanager/common/Helpers.cpp)
- kanata's default Windows build (Cargo default features include `win_sendinput_send_scancodes`) sends `KEYEVENTF_SCANCODE`. It gets the scan code from `MapVirtualKeyA(vk, 0)` "to translate back to the proper scancode… based on the user's OS layout". If that returns 0, it falls back to a VK-only event. A code comment records a bug: `VK_SNAPSHOT` maps to 0x54, and adding 0xE000 produced 0xE054, "which doesn't do anything". — [kanata src/oskbd/windows/mod.rs](https://github.com/jtroo/kanata/blob/main/src/oskbd/windows/mod.rs); [kanata Cargo.toml](https://github.com/jtroo/kanata/blob/main/Cargo.toml)

**KEYEVENTF_UNICODE and surrogates**
- AHK sends each UTF-16 code unit as its own `KEYEVENTF_UNICODE` down and up pair (`SendUnicodeChar(wchar_t)`), so a surrogate pair becomes four events. In SendInput mode they are appended to the batch "to avoid characters appearing out of sequence". AHK releases modifiers first because "All modifiers are known to interfere in some applications". It tags the events with its ignore value, "otherwise it may trigger a SCxxx hotkey (where xxx is u_code)". In other words, a low-level hook sees `VK_PACKET` with the UTF-16 unit in `scanCode`. — [AHK keyboard_mouse.cpp `SendUnicodeChar`](https://github.com/AutoHotkey/AutoHotkey/blob/alpha/source/keyboard_mouse.cpp)
- SendInput docs: the touch keyboard uses the surrogate macros, so "a listener on the keyboard event hook must decode input originating from the touch keyboard". — [SendInput remarks](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-sendinput)
- PowerToys key-to-text releases held modifiers before injecting text, and since PR #48571 (merged 2026-06-25) it inserts a dummy key first. — [PowerToys KeyboardEventHandlers.cpp `HandleSingleKeyToTextRemapEvent`](https://github.com/microsoft/PowerToys/blob/main/src/modules/keyboardmanager/KeyboardManagerEngineLibrary/KeyboardEventHandlers.cpp); [PR #48571](https://github.com/microsoft/PowerToys/pull/48571)

**Tagging own events (dwExtraInfo) vs LLKHF_INJECTED**
- `KBDLLHOOKSTRUCT.flags`: `LLKHF_INJECTED` (bit 4) is set for any injected event. `LLKHF_LOWER_IL_INJECTED` (bit 1) is set when the injector runs at a lower integrity level, and bit 4 is always set with it. — [KBDLLHOOKSTRUCT](https://learn.microsoft.com/en-us/windows/win32/api/winuser/ns-winuser-kbdllhookstruct)
- AHK tags its events with magic values: `KEY_IGNORE 0xFFC3D44F`, `KEY_PHYS_IGNORE` (KEY_IGNORE−1, "marked as physical for other instances of the hook"), `KEY_IGNORE_ALL_EXCEPT_MODIFIER` (KEY_IGNORE−2), a range of `KEY_IGNORE_LEVEL(n)` values for SendLevel, and `KEY_BLOCK_THIS` (KEY_IGNORE+1). — [AHK keyboard_mouse.h](https://github.com/AutoHotkey/AutoHotkey/blob/alpha/source/keyboard_mouse.h)
- PowerToys flags: `KEYBOARDMANAGER_SINGLEKEY_FLAG = 0x11`, `KEYBOARDMANAGER_SHORTCUT_FLAG = 0x101`, `KEYBOARDMANAGER_SUPPRESS_FLAG = 0x111`. `GeneratedByKBM()` tests `dwExtraInfo & KEYBOARDMANAGER_INJECTED_FLAG`. The single-key handler ignores all KBM-injected events. The shortcut handlers ignore only `SHORTCUT_FLAG`, so a key remap can feed a shortcut remap. — [KeyboardManagerConstants.h](https://github.com/microsoft/PowerToys/blob/main/src/modules/keyboardmanager/common/KeyboardManagerConstants.h); [PowerToys dev doc: keyboard event handlers](https://github.com/microsoft/PowerToys/blob/main/doc/devdocs/modules/keyboardmanager/keyboardeventhandlers.md)
- kanata instead ignores every event with `LLKHF_INJECTED`: "`SendInput()` internally calls the hook function. Filter out injected events to prevent infinite recursion." It therefore never remaps keys injected by other software. — [kanata src/oskbd/windows/llhook.rs `hook_proc`](https://github.com/jtroo/kanata/blob/main/src/oskbd/windows/llhook.rs)

**Batching, atomicity and reentrancy**
- SendInput "inserts the events… serially into the keyboard or mouse input stream. These events are not interspersed with other keyboard or mouse input events inserted either by the user… or by calls to keybd_event, mouse_event, or other calls to SendInput." — [SendInput remarks](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-sendinput)
- AHK: "If the script has a low-level keyboard hook installed, SendInput automatically uninstalls it prior to executing and reinstalls it afterward… its presence would otherwise disable all of SendInput's advantages." If another program has a low-level hook, AHK falls back to SendEvent "because the presence of an external hook disables all of SendInput's advantages". SendInput normally buffers physical keystrokes typed during the send and plays them afterward. — [AHK SendMode](https://www.autohotkey.com/docs/v2/lib/SendMode.htm); [AHK Send § BlockInput compared](https://www.autohotkey.com/docs/v2/lib/Send.htm)
- PowerToys builds a `std::vector<INPUT>` per remap action, for example dummy key + modifier ups + target modifiers + action key, and makes one `SendInput` call (`SendVirtualInput`). kanata makes one `SendInput(1, …)` call per key event. AHK in SendInput mode collects the whole string into one array. When the hook thread itself calls `KeyEvent`, AHK bypasses the array: "don't let those events get interspersed with the script's explicit use of SendInput". — [PowerToys Input.h](https://github.com/microsoft/PowerToys/blob/main/src/modules/keyboardmanager/common/Input.h); [kanata mod.rs](https://github.com/jtroo/kanata/blob/main/src/oskbd/windows/mod.rs); [AHK keyboard_mouse.cpp](https://github.com/AutoHotkey/AutoHotkey/blob/alpha/source/keyboard_mouse.cpp)
- PowerToys calls SendInput from inside its hook callback. Its dev doc models the behaviour as "as soon as SendInput is called, the low level hook is called for the new input event, and only after those are processed it returns back to the current event", and cites Raymond Chen. Its source unlocks a mutex before calling SendInput "to avoid re-entry into the same mutex" (PR #1789). — [PowerToys dev doc](https://github.com/microsoft/PowerToys/blob/main/doc/devdocs/modules/keyboardmanager/keyboardeventhandlers.md); [KeyboardEventHandlers.cpp ~L591](https://github.com/microsoft/PowerToys/blob/main/src/modules/keyboardmanager/KeyboardManagerEngineLibrary/KeyboardEventHandlers.cpp)
- Raymond Chen describes SendInput as putting "input packets into the system hardware input queue". The Raw Input Thread dequeues them and must call each low-level hook. "Only after all the low-level hooks sign off on the input is the Raw Input Thread allowed to modify the input state", so `GetAsyncKeyState` called right after `SendInput` may not yet show the key. — [The Old New Thing, 2014-02-13](https://devblogs.microsoft.com/oldnewthing/20140213-00/?p=1773)

**Failure modes**
- Return value: "the number of events that it successfully inserted… If the function returns zero, the input was already blocked by another thread." "This function fails when it is blocked by UIPI. Note that neither GetLastError nor the return value will indicate the failure was caused by UIPI blocking." Injection is allowed only into applications "at an equal or lesser integrity level". — [SendInput](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-sendinput)
- "This function does not reset the keyboard's current state. Any keys that are already pressed when the function is called might interfere with the events that this function generates… check the keyboard's state with GetAsyncKeyState and correct as necessary." — [SendInput remarks](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-sendinput)
- PowerToys policy: if `SendInput` returns 0, log, return false, and pass the original key through so "the user is never left with a dead key". It records the failure per key so the matching key-up also passes through: "preventing a key stranded DOWN". A partial count is treated as success "so the caller suppresses the original event rather than layering it on top of a half-applied remap, which could strand a key or modifier down". — [PowerToys Input.h `SendVirtualInput`](https://github.com/microsoft/PowerToys/blob/main/src/modules/keyboardmanager/common/Input.h); [KeyboardEventHandlers.cpp ~L519](https://github.com/microsoft/PowerToys/blob/main/src/modules/keyboardmanager/KeyboardManagerEngineLibrary/KeyboardEventHandlers.cpp)
- Secure desktop and lock screen (community sources, not MS docs): the Winlogon secure desktop has a restrictive security descriptor, so only SYSTEM code can drive the UAC consent UI. While the machine is locked, only that desktop processes input. — [Microsoft Q&A: windows locked sending virtual mouse and keyboard](https://learn.microsoft.com/en-us/answers/questions/451992/windows-locked-sending-virtual-mouse-and-keyboard); [SO mirror: SendInput fails on UAC prompt](https://kiwix.lema.org/stackoverflow.com_en_all_2023-11/questions/56595640/sendinput-fails-on-uac-prompt)
- Remapping cannot reach password screens: PowerToys "doesn't work on any password screen". Win+L and Ctrl+Alt+Del cannot be remapped. — [PowerToys Keyboard Manager docs](https://learn.microsoft.com/en-us/windows/powertoys/keyboard-manager); [AHK Send remarks](https://www.autohotkey.com/docs/v2/lib/Send.htm)

### Inferences
- Fancy's existing `media_key()` matches PowerToys' flags but sends `wScan = 0`. Filling `wScan` = 0x22 for Play/Pause, via `MapVirtualKeyExW(VK_MEDIA_PLAY_PAUSE, MAPVK_VK_TO_VSC_EX)`, would match what physical media keys produce. That fixes it for apps that, like Windows Terminal per PowerToys, ignore input with scancode 0. Its partial-insert retry, which re-sends the key-up when only 1 of 2 events went in, follows the same "never strand a key down" rule as PowerToys.
- Recommended event builder: `wVk = vk`; `sc = MapVirtualKeyExW(vk, MAPVK_VK_TO_VSC_EX, GetKeyboardLayout(0))`; `wScan = LOBYTE(sc)`; set `KEYEVENTF_EXTENDEDKEY` if `HIBYTE(sc) == 0xE0`. Hard-code overrides for keys known to map badly, as AHK does for Pause, PrintScreen and NumLock. Keep the VK path rather than `KEYEVENTF_SCANCODE`: Fancy's outputs are fixed VKs (F-keys, arrows, Win, Ctrl, Alt, media) and the mask key vkE8 has no scan code. VK + scan code + extended flag gives apps both views of the key.
- For LWin, the MS scan table says E0 5B, so set the extended flag, as kanata and AHK do through MAPVK_VK_TO_VSC_EX. PowerToys omits LWin from its list and evidently still works, so this is about matching physical input rather than a known breakage.
- Use one private tag value, for example a constant like `0x46414E43` ('FANC'), and test equality in the hook. Do not use `LLKHF_INJECTED`, so Fancy can still see input injected by other tools such as Stream Deck software or a still-running AHK. Kanata's "ignore everything injected" is simpler and avoids loops between remappers, but ignores other tools' keys.
- Whether SendInput re-enters the hook synchronously when called from inside the hook callback is described differently by sources; see Gaps. The safe design for C is to keep the hook proc reentrancy-safe. It should not hold a lock across `SendInput` and should treat its own tagged events as pass-through at the very top of the callback. Alternatively, post the work to the hook thread's message loop and inject after the callback returns, at the cost of the suppressed key and the injected key not being atomically ordered.

### Gaps
- No official MS documentation found on whether `SendInput` called from within a `WH_KEYBOARD_LL` callback on the hooking thread recursively invokes the same hook before returning. PowerToys and kanata both assert recursion in comments; Chen's post describes the asynchronous queue. The two are not necessarily contradictory, but no authoritative statement was found.
- No MS-documented `GetLastError` value for secure-desktop, lock-screen or UIPI failures; the SendInput doc explicitly says UIPI is not indicated. A Wine bug report found in search claims `ERROR_ACCESS_DENIED` can be stale; it was not verified.
- The ordering rule for surrogate pairs (high down/up, then low down/up vs. both downs then both ups) is not documented by MS. AHK's per-code-unit down/up pairs are the de facto practice. This does not affect the current Fancy outputs.

---

## Modifier management: releasing held modifiers, restoring them, the mask/dummy key, AHK {Blind} and DownR

### Takeaway
To make the app see plain F1 while Alt is physically held, inject a mask key down/up first, then Alt up, then F1 down, all in one batch. The mask key is an unassigned VK (vkE8 is what AHK recommends) or PowerToys' 0xFF dummy; it stops the Alt release from activating the menu bar. Keep your own record of which modifiers are physically held. `GetAsyncKeyState` reports the logical state after your injections, so it cannot tell you whether the user still holds Alt. AHK re-presses Alt after a Send if the user still holds it physically. PowerToys deliberately never re-presses, to avoid stuck modifiers. AHK's default `A_MenuMaskKey` is **LCtrl (vk11sc01D)**, not vkE8. vkE8 is the documented recommendation for a mask key "with fewer side effects".

### Cited Findings
**Mask and dummy key**
- `A_MenuMaskKey` "controls which key is used to mask Win or Alt keyup events… The default setting is vk11sc01D (the left Ctrl key)." Good alternatives are "vkE8, which Microsoft documents as 'unassigned', or vkFF, which is reserved to mean 'no mapping'". "Some values, such as zero VK with non-zero SC, may fail to suppress the Start menu." "Microsoft can assign an effect to an unassigned key code at any time. For example, vk07 was once undefined and safe to use, but since Windows 10 1909 it is reserved for opening the game bar." — [AHK A_MenuMaskKey](https://www.autohotkey.com/docs/v2/lib/A_MenuMaskKey.htm)
- The AHK source confirms the default: `BYTE g_MenuMaskKeyVK = VK_CONTROL; USHORT g_MenuMaskKeySC = SC_LCONTROL;`. — [AHK globaldata.cpp](https://github.com/AutoHotkey/AutoHotkey/blob/alpha/source/globaldata.cpp)
- AHK's hook masks the next Alt or Win key-up after a suppressed hook hotkey when all of the following hold:
  - The hotkey is suppressed (no `~`).
  - Alt or Win is logically down.
  - The modifier is physically down or is required by the hotkey.
  - For Alt: Ctrl was not down ("Ctrl+Alt does not activate the menu bar").
  - For Win: the most recent Win keydown was not itself modified with Ctrl, Shift or Alt ("since the Start Menu does not normally activate in those cases").
  - There have been no other unsuppressed key events since the last Alt or Win keydown.

  AHK adds that "key-repeat occurs even for modifier keys… but only for the last physically pressed key". — [AHK A_MenuMaskKey § Hotkeys](https://www.autohotkey.com/docs/v2/lib/A_MenuMaskKey.htm)
- "The Start Menu (or the active window's menu bar) can be suppressed by sending any keystroke", for example `~LWin::Send "{Blind}{vkE8}"`. — [AHK A_MenuMaskKey](https://www.autohotkey.com/docs/v2/lib/A_MenuMaskKey.htm)
- AHK source comments on `SetModifierLRState` explain why the release order matters:
  - Win and Alt "are the problem keys, because if either is released without having modified something (even another modifier), the WIN key will cause the Start Menu to appear, and the ALT key will activate the menu bar".
  - Alt release is disguised "unless a CTRL key is currently down… CTRL always seems to avoid the activation of the menu bar".
  - Shift is not used as the disguise because "the OS uses LAlt+Shift as a hotkey to switch languages".
  - Example: for `!a::Send Test`, AHK releases Alt "sandwich[ed] between a CTRL-down and a CTRL-up". After the send, it restores Alt to down "if the user is still physically holding ALT down… which allows the same hotkey to be fired twice in a row without the user having to release and press down the ALT key physically".

  — [AHK keyboard_mouse.cpp `SetModifierLRState`](https://github.com/AutoHotkey/AutoHotkey/blob/alpha/source/keyboard_mouse.cpp)
- PowerToys uses `DUMMY_KEY = 0xFF`, sent as a down/up pair with its tag flag, "to prevent certain global events from happening" (Win → Start, Alt → menu bar). In shortcut remaps it is placed before modifier releases (for example, for Win+A → Ctrl+V, "since Win will be released here we need to send a dummy event before it"). It is placed after modifier re-presses when restoring the original modifiers (for example, "since Win will be pressed here we need to send a dummy event after it"). It is deliberately omitted where the user's next key should behave normally, such as letting a later lone Win press open Start. — [KeyboardManagerConstants.h](https://github.com/microsoft/PowerToys/blob/main/src/modules/keyboardmanager/common/KeyboardManagerConstants.h); [Helpers.cpp `SetDummyKeyEvent`](https://github.com/microsoft/PowerToys/blob/main/src/modules/keyboardmanager/common/Helpers.cpp); [KeyboardEventHandlers.cpp comments ~L849–1380](https://github.com/microsoft/PowerToys/blob/main/src/modules/keyboardmanager/KeyboardManagerEngineLibrary/KeyboardEventHandlers.cpp)

**Restoring modifiers, and why GetAsyncKeyState is the wrong source**
- PowerToys (PR #48571) states: "Never re-press released modifiers. Once a modifier key-up is injected, GetAsyncKeyState reports it as up, so re-pressing risks leaving it stuck if the user let go during injection. Leaving it released is always safe." The code comment adds: "the user taps it again to re-engage." — [PowerToys PR #48571](https://github.com/microsoft/PowerToys/pull/48571); [KeyboardEventHandlers.cpp `HandleSingleKeyToTextRemapEvent`](https://github.com/microsoft/PowerToys/blob/main/src/modules/keyboardmanager/KeyboardManagerEngineLibrary/KeyboardEventHandlers.cpp)
- AHK instead tracks the physical state in its own hook (`g_modifiersLR_physical`) separately from the logical state. When it decides what to restore after a Send, it uses `mods_down_physically_but_not_logically`. — [AHK keyboard_mouse.cpp `SendKeys`](https://github.com/AutoHotkey/AutoHotkey/blob/alpha/source/keyboard_mouse.cpp)
- The same PR fixed a "silently dropped" remap: "While Alt is held the system delivers WM_SYSKEYDOWN, so the previous WM_KEYDOWN-only guard silently dropped the remap whenever Alt was down." — [PowerToys PR #48571](https://github.com/microsoft/PowerToys/pull/48571)

**AHK {Blind}, DownR and DownTemp**
- Blind mode:
  - It does not release modifiers that started out down, unless they are excluded.
  - It "allows a Send to turn off a hotkey's modifiers even if the user is still physically holding them down": `^space::Send "{Blind}{Ctrl up}"` leaves Ctrl logically up, whereas without Blind AHK pushes Ctrl back down.
  - It disables Send's own menu masking, but "does not prevent masking performed by the keyboard hook following activation of a hook hotkey".
  - It skips the wait-for-Win-release that normally guards against Win+L.
  - `{Blind^}` etc. let specified modifiers be released.

  — [AHK Send § Blind mode](https://www.autohotkey.com/docs/v2/lib/Send.htm)
- DownR ("R" for remapping) "tells subsequent sends that if the key is automatically released, it should be pressed down again when send is finished… has an effect similar to physically pressing the key." DownTemp marks a key that "may be released whenever a keystroke calls for it". — [AHK Send § DownR](https://www.autohotkey.com/docs/v2/lib/Send.htm)
- Remapping `a::b` compiles to `*a:: Send "{Blind}{b DownR}"` and `*a up:: Send "{Blind}{b Up}"` with `SetKeyDelay -1`. When the source is Ctrl and the target is Alt, a `{LCtrl up}` is inserted. — [AHK Remap](https://www.autohotkey.com/docs/v2/misc/Remap.htm)

**AltGr**
- PowerToys known issue: "AltGr and Ctrl+Alt gives issues, since AltGr behaves as (L)Ctrl + (R)Alt and remapping one of these keys can break the function." — [PowerToys Keyboard Manager § Known issues](https://learn.microsoft.com/en-us/windows/powertoys/keyboard-manager)
- kanata offers `windows-altgr cancel-lctl-press | add-lctl-release` because of the fake LCtrl that comes with RAlt. — [kanata config § windows-altgr](https://github.com/jtroo/kanata/blob/main/docs/config.adoc#windows-only-windows-altgr)
- PowerToys #46693 (2026): Ctrl became permanently stuck after pressing AltGr when a shortcut remap used LCtrl. — [PowerToys #46693](https://github.com/microsoft/PowerToys/issues/46693)

### Inferences
- **Alt+1 → F1, recommended sequence.** On the physical `1` down while Alt is physically held (it arrives as `WM_SYSKEYDOWN`), suppress it. Inject one batch: `vkE8 down, vkE8 up, <held Alt VK> up, VK_F1 down`, all tagged. Record "Alt logically up, physically down; F1 held by digit 1".
- **Repeats.** Physical `1` repeats then arrive as `WM_KEYDOWN`, because Alt is now logically up. Suppress each and inject `VK_F1 down`.
- **Digit release.** On `1` up, suppress it and inject `VK_F1 up`.
- **Alt released first.** If the physical Alt goes up while the remap is active, suppress that Alt-up: the system already has Alt up, and a second up is at best noise. F1 stays held until the digit is released, as the spec requires.
- **Plain AHK Send does not do this.** The current script's `!1:: SendEvent "{F1 down}"` is non-Blind, so AHK releases Alt with a mask, sends F1 down, then re-presses Alt if it is still held physically. The app then sees Alt go down again while F1 is held. Each repeat hotkey `*1::SendEvent "{F1 down}"` can toggle Alt again. A native implementation can avoid this Alt chatter by keeping Alt logically up for the duration.
- **Restoring Alt.** After the digit is released with Alt still physically held, there are two choices:
  - Follow PowerToys: never re-press, and accept that Alt+Tab needs a fresh Alt press.
  - Follow AHK: re-inject Alt down, tagged and followed by a mask on its eventual release, based on Fancy's *own* physical-state tracking from non-injected hook events, never `GetAsyncKeyState`. A lazy compromise re-presses Alt only when the next non-remapped key goes down while Alt is still physically held.

  The project must also detect Alt+2 while Alt is logically up but physically down. That requires its own physical-state table, which is the core lesson of both projects.
- **F1 → Win+Ctrl+Left.** One batch: `LWin down, LCtrl down, Left down (ext), Left up (ext), LCtrl up, LWin up`. No mask is needed, because Win was combined with Ctrl and an arrow, and AHK's docs say Start does not activate when Win is modified. If the user is physically holding Shift, Ctrl or Alt when pressing F1, the injected chord combines with them; Shift+Win+Ctrl+Left is a different shortcut. A non-Blind AHK `Send` releases held modifiers first and restores them after, and Fancy may want to do the same.
- **Win+C → Win+Alt+D.** Win is physically and logically down. Suppress `C` down, its repeats and `C` up. Inject `LAlt down, D down, D up, LAlt up` without touching Win; this is AHK's `{Blind}!d`. The Alt release follows a D press, so the menu bar should not activate. AHK's hook would still mask the eventual Win key-up because a suppressed hotkey fired with Win physically down. Fancy can copy that cheaply by injecting `vkE8 down/up` when it sees the physical Win key-up, before letting it through, or right after the Alt+D batch.
- **AltGr.** If the held Alt is RAlt on an AltGr layout, releasing it while LCtrl stays down would leave the fake LCtrl logically down. Restrict the remap to LAlt, or also release LCtrl when RAlt is the held Alt.

### Gaps
- No MS documentation was found that defines exactly when Explorer opens Start on Win release, or when an app enters menu mode on Alt release. All guidance on this is empirical, from AHK and PowerToys.
- No source confirms whether vkE8 still has no side effect on Windows 11 build 26300 specifically. MS still lists 0xE8 as "Unassigned" in the current VK table, and AHK warns this can change, citing vk07 and the Game Bar.

---

## Virtual desktops: Win+Ctrl+Left/Right, IVirtualDesktopManagerInternal, Win+Alt+D, Win+C on current Windows 11

### Takeaway
Sending Win+Ctrl+Left/Right is the documented, build-independent way to switch desktops. The undocumented `IVirtualDesktopManagerInternal` COM route needs build-specific interface GUIDs. Its best-maintained wrapper currently targets 24H2 26100.2605+, is tested on 26200.8117, and is not validated for Insider build 26300. Win+Alt+D toggles the taskbar date/time flyout. Win+C natively opens Copilot, or search if Copilot is unavailable, and is user-configurable. A hook that suppresses `C` while Win is held overrides it.

### Cited Findings
- Microsoft's shortcut list for Windows 11:
  - Win+Ctrl+Left: "Switch between other desktops you've created on the left".
  - Win+Ctrl+Right: "…on the right".
  - Win+Ctrl+D: "Create another desktop".
  - Win+Alt+D: "Display and hide the date and time on the desktop".
  - Win+N: "Open notification center and calendar".
  - Win+C: "Open Microsoft Copilot or Microsoft 365 Copilot".

  The page says Win+C opens search when Copilot is unavailable or disabled. It can be changed in Settings > Personalization > Text input > "Customize Copilot key on keyboard". — [Keyboard shortcuts in Windows (Microsoft Support)](https://support.microsoft.com/en-us/windows/keyboard-shortcuts-in-windows-dcc61a57-8ff0-cffe-9796-cb9706c75eec)
- Win+C history: Microsoft retired Win+C for Copilot in mid-2024 as Copilot became an app. Win+C returned in 2025 to launch Copilot "or other apps". — [Windows Latest 2024-06-22](https://windowslatest.com/2024/06/22/microsoft-is-killing-off-windows-11s-win-c-shortcut-as-copilot-becomes-a-web-app); [Windows Latest 2025-03-24](https://windowslatest.com/2025/03/24/microsoft-is-bringing-back-winc-to-launch-copilot-or-other-apps-on-windows-11)
- The PowerToys docs note that some keyboard keys "actually send a shortcut", for example the Copilot key as "Win + C or Left-Shift + Windows key + F23". Win+G "often opens the Xbox Game Bar, even when reassigned". Win+L and Ctrl+Alt+Del cannot be remapped. — [PowerToys Keyboard Manager](https://learn.microsoft.com/en-us/windows/powertoys/keyboard-manager)
- kanata (LLHOOK) known issue: "Some input key combinations (e.g. Win+L) cannot be intercepted before running their default action." — [kanata platform-known-issues](https://github.com/jtroo/kanata/blob/main/docs/platform-known-issues.adoc)
- VirtualDesktopAccessor (Ciantic, MIT; also the `winvd` Rust crate) "requires at least 24H2 26100.2605, tested with 25H2 OS Build 26200.8117". It exposes `GoToDesktopNumber`, `GetCurrentDesktopNumber`, `MoveWindowToDesktopNumber`, pin APIs and others. — [VirtualDesktopAccessor README](https://github.com/Ciantic/VirtualDesktopAccessor)
- The internal interface GUIDs change between Windows builds. MScholtes/VirtualDesktop issue #67 shows 23H2 using different internal GUIDs, and older winvd releases targeted 22621/22631 minimums. This comes from search-result summaries of the [winvd crate](https://lib.rs/crates/winvd) and [MScholtes/VirtualDesktop #67](https://github.com/MScholtes/VirtualDesktop/issues/67); the individual GUID diffs were not verified.
- The documented `IVirtualDesktopManager` (shobjidl_core.h) is the only public COM API. It covers per-window queries and moves, not switching the current desktop. — [IVirtualDesktopManager](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nn-shobjidl_core-ivirtualdesktopmanager)
- Community reports (not verified on current builds): switching desktops from AutoHotkey, including plain `Send ^#{Right}` per one Stack Overflow asker, can leave taskbar buttons flashing orange. Workarounds activate the taskbar (`Shell_TrayWnd`) before switching, or select the flashing window afterwards. — [SO #65556884 (mirror)](https://dev.library.kiwix.org/content/stackoverflow_en_nopic_2021-08/questions/65556884/why-does-switching-desktops-with-autohotkey-make-my-taskbar-icons-highlight-or); [FuPeiJiang/VD.ahk](https://github.com/FuPeiJiang/VD.ahk)

### Inferences
- Keep the keystroke approach for F1/F2. It relies only on documented shortcuts and has no per-build GUID maintenance. That suits an Insider/Dev build like 26300, which VirtualDesktopAccessor does not list as tested. COM would only pay off for "go to desktop N" or move-window features, which the AHK script does not use.
- Set `KEYEVENTF_EXTENDEDKEY` (scan E0 4B / E0 4D) on the arrows in the Win+Ctrl+arrow chord. The shell likely keys on the VK anyway, but the extended flag avoids the NumLock/numpad ambiguity documented by PowerToys (#3478) and kanata.
- Win+Alt+D is a toggle, so pressing Win+C twice opens and then closes the flyout, matching the current AHK behaviour.

### Gaps
- No primary source was found confirming that the shell processes Win+C through a path that a `WH_KEYBOARD_LL` hook can pre-empt on build 26300. Win+L is known to be unblockable and Win+G sometimes fires anyway. The existing AHK `#c::` hook working on this machine is the best evidence. Verify empirically.
- Whether the orange taskbar flash happens with keystroke-based switching (as opposed to COM-based switching) on current Windows 11 is not established; the only evidence is one community post.
- No source documents an animation or debounce limit for rapid repeated Win+Ctrl+Arrow presses, for example when F1 auto-repeats.

---

## Held remaps and auto-repeat

### Takeaway
Windows auto-repeat is a series of key-downs followed by one key-up, generated by the keyboard and driver. An injected key held down does **not** auto-repeat. A remapper that wants the target to repeat must forward each repeated source key-down as another target key-down and send one key-up at the end. AHK remaps, PowerToys key and shortcut remaps, and kanata on Windows all effectively pass repeats through.

### Cited Findings
- "if the user holds down a key long enough to start the keyboard's automatic repeat feature, the system generates a number of WM_KEYDOWN or WM_SYSKEYDOWN messages in a row. It then generates a single WM_KEYUP or WM_SYSKEYUP message when the user releases the key." The previous key-state flag (`KF_REPEAT`) is 1 for repeat-generated key-downs. — [About Keyboard Input](https://learn.microsoft.com/en-us/windows/win32/inputdev/about-keyboard-input#previous-key-state-flag)
- AHK: "When a key is held down via the method above, it does not begin auto-repeating like it would if you were physically holding it down (this is because auto-repeat is a driver/hardware feature)… Auto-repeat consists of consecutive down-events (with no up-events)." — [AHK Send § Repeating or Holding Down a Key](https://www.autohotkey.com/docs/v2/lib/Send.htm)
- AHK remaps: "Remapped keys will auto-repeat while being held down (except keys remapped to become mouse buttons)". This works because each OS repeat of the source re-triggers `*a:: Send "{Blind}{b DownR}"`. — [AHK Remap](https://www.autohotkey.com/docs/v2/misc/Remap.htm)
- PowerToys shortcut remaps, Case 2: "The user keeps the shortcut pressed - the shortcut is repeated (for example you could hold down Ctrl+V and it will keep pasting)". The target's action key is re-sent on each repeated source key-down while the target modifiers stay held. For "alone" remaps, auto-repeats are suppressed. — [KeyboardEventHandlers.cpp ~L986, L1079, L255, L319](https://github.com/microsoft/PowerToys/blob/main/src/modules/keyboardmanager/KeyboardManagerEngineLibrary/KeyboardEventHandlers.cpp)
- PowerToys: "Pause will only send a single key-down event. So mapping it against the backspace key… pressing and holding will only delete a single character." — [PowerToys Keyboard Manager](https://learn.microsoft.com/en-us/windows/powertoys/keyboard-manager)
- kanata: `allow-hardware-repeat` (drop OS repeats) "is not implemented on Windows, and will be silently ignored", so repeats pass through. Unicode output "will not be repeatedly typed if you hold the key down". Mapping `tab` to `A-tab` "results in repeated press+release of the two keys". — [kanata config](https://github.com/jtroo/kanata/blob/main/docs/config.adoc)
- kanata raises itself to `REALTIME_PRIORITY_CLASS` on Windows. The equivalent macOS comment explains why: "Without this, delayed key-release processing causes the OS to autorepeat keys that the user has already released physically." — [kanata src/kanata/mod.rs](https://github.com/jtroo/kanata/blob/main/src/kanata/mod.rs)

### Inferences
- **Alt+N → F-key.** Forward every physical digit repeat as a tagged `VK_Fn down`, exactly like the current AHK `*1::SendEvent "{F1 down}"`, and send a single `VK_Fn up` on digit release. Apps then see the same pattern as a physically held F-key; the system should set the previous-state flag on the repeats because the key is already logically down.
- **F1/F2 → desktop switch.** Native Windows would fire Win+Ctrl+Left once per repeat, and the current AHK `$F1::Send "#^{Left}"` fires on each repeat. A deliberate choice is needed between keeping that behaviour, which moves several desktops while held, and ignoring repeats (`KBDLLHOOKSTRUCT` has no repeat flag, so Fancy must track "already down" itself).
- **F4 → Play/Pause.** Toggling on every repeat would chatter, so firing only on the initial down is likely preferable. The current AHK script does fire on each repeat.
- Keep the hook thread responsive, for example at elevated thread priority. A delayed key-up turns into extra OS repeats or a stuck key, as kanata notes.

### Gaps
- Whether Windows sets `KF_REPEAT` / `LLKHF` repeat-like state on *injected* consecutive key-downs is inferred from the definition of the previous-state flag, not directly documented. Note that `KBDLLHOOKSTRUCT` itself exposes no repeat bit.
- No source found on how PowerToys handles repeats for single *key → key* remaps specifically. The code inspected covered the shortcut and alone paths; key → key appears to map each down event 1:1, but this was not confirmed line by line.

---

## Stuck keys and cleanup: exit, crash, suspension, hook timeout, Win+L and sleep

### Takeaway
Every mature remapper has stuck-key bugs. The root causes are:
- missed events, because the hook was timed out and removed, or because the lock screen or secure desktop took the input;
- the process stalling;
- exiting while it holds keys down.

The fixes are:
- release everything Fancy pressed on every exit path;
- keep the hook proc fast, on a dedicated high-priority thread;
- reset internal state on session lock and resume;
- reconcile against `GetAsyncKeyState` with care, since it reflects logical state;
- when injection fails, pass the original key through so no key is stranded down.

A key Windows believes is down stays down until a real press and release of that key.

### Cited Findings
- **Hook timeout and silent removal.** "The hook procedure should process a message in less time than… LowLevelHooksTimeout… If the hook procedure times out, the system passes the message to the next hook. However, on Windows 7 and later, the hook is silently removed without being called. There is no way for the application to know whether the hook is removed." "Windows 10 version 1709 and later: The maximum timeout value the system allows is 1000 milliseconds". MS advises running low-level hooks "on a dedicated thread that passes the work off to a worker thread and then immediately returns". — [LowLevelKeyboardProc](https://learn.microsoft.com/en-us/windows/win32/winmsg/lowlevelkeyboardproc)
- The low-level hook is called in the installing thread's context, so that thread must pump messages. — [LowLevelKeyboardProc](https://learn.microsoft.com/en-us/windows/win32/winmsg/lowlevelkeyboardproc); [SetWindowsHookExW remarks](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setwindowshookexw)
- **PowerToys stuck-key reports.** All of these are closed issues:
  - #14815: "some keys (especially left ctrl) just get stuck… mostly when the computer is freezing (for example during CPU intense task, like file indexing)".
  - #45897 (2026): a remapped Ctrl got stuck when the foreground app became unresponsive.
  - #39705: stuck Win and Shift after sleep or hibernate with the Copilot key (Win+Shift+F23) remapped.
  - #17035: Ctrl stuck "until left ctrl was pressed and released" after a shortcut remap defined on neutral Ctrl was triggered with right Ctrl.
  - #46693: AltGr plus an LCtrl shortcut left Ctrl permanently stuck.

  — [#14815](https://github.com/microsoft/PowerToys/issues/14815); [#45897](https://github.com/microsoft/PowerToys/issues/45897); [#39705](https://github.com/microsoft/PowerToys/issues/39705); [#17035](https://github.com/microsoft/PowerToys/issues/17035); [#46693](https://github.com/microsoft/PowerToys/issues/46693)
- **PowerToys fixes in code:**
  - When injection fails, pass the original key through and remember it for the key-up.
  - Treat partial injection as success.
  - Put a dummy key before modifier releases.
  - Never re-press modifiers.
  - Reset NumLock when a NumLock keydown is suppressed, "since Num Lock key state change occurs before it is intercepted by low level hooks".
  - When another key intervenes, or a source modifier is released, "reset the keyboard back to the state of the keys actually being pressed down".

  — [Input.h](https://github.com/microsoft/PowerToys/blob/main/src/modules/keyboardmanager/common/Input.h); [KeyboardManager.cpp](https://github.com/microsoft/PowerToys/blob/main/src/modules/keyboardmanager/KeyboardManagerEngineLibrary/KeyboardManager.cpp); [PR #48571](https://github.com/microsoft/PowerToys/pull/48571); [dev doc](https://github.com/microsoft/PowerToys/blob/main/doc/devdocs/modules/keyboardmanager/keyboardeventhandlers.md)
- **PowerToys user-facing advice.** "Keyboard Manager intercepts keyboard hooks… Some apps that also do this can interfere… disable and re-enable Keyboard Manager." Re-enabling re-installs the hook. — [PowerToys Keyboard Manager § Troubleshooting](https://learn.microsoft.com/en-us/windows/powertoys/keyboard-manager)
- **kanata on missed events.**
  - In its own words: "Kanata does not have as much control over the full system's keystates… Sometimes Kanata can miss events; e.g. a release is missed and a keystate remains pressed within Kanata (1), or a press is missed in Kanata but the release is caught, and thus the keystate remains pressed within the Windows system (2)… There does not appear to be any 'raw input' mechanism to see the snapshot of the current state of physical keyboard keys."
  - Its fix, `win_synchronize_keystates`, compares its state with `GetAsyncKeyState`. It clears internal state for keys Windows says are up and sends `SendInput` releases for mapped keys Windows says are down but kanata does not.
  - The option `windows-sync-keystates` takes `none`, `clear-kanata-states` (the default) or `clear-kanata-and-os-states`. The docs say "even this sync mechanism is not perfect".

  — [kanata src/kanata/windows/llhook.rs](https://github.com/jtroo/kanata/blob/main/src/kanata/windows/llhook.rs); [kanata config § windows-sync-keystates](https://github.com/jtroo/kanata/blob/main/docs/config.adoc#windows-only-windows-sync-keystates)
- **kanata on Win+L.** PR #531: "Win+L to lock the screen… The release of Win and L keys will not be caught by the kanata process when on the lock screen. However, the OS knows that these keys have released - only the kanata state is wrong." The fix clears kanata states after about 65.5 s with no input while keys are still held, and forces live-reload after about 1 s. — [kanata PR #531](https://github.com/jtroo/kanata/pull/531)
- **kanata's maintainer on modifier stuck reports.** "others have encountered a similar issue without using kanata… when using only AHK… it's something to do with the hook mechanism and/or SendInput." — [kanata #188](https://github.com/jtroo/kanata/issues/188)
- **AHK.** The current script registers `OnExit(ReleaseAlt1F1)` and so on to send F-key ups on exit. AHK docs: an "Up" hotkey without a down counterpart "will completely take over that key to prevent it from getting stuck down". — [AHK Hotkeys](https://www.autohotkey.com/docs/v2/Hotkeys.htm)
- **Interaction between hooks.** kanata: "if you use other LLHOOK-using programs such as PowerToys Keyboard Manager or AutoHotKey (AHK), you can still experience issues", and "Certain applications that also use the LLHOOK mechanism may not behave correctly". — [kanata config § windows-altgr](https://github.com/jtroo/kanata/blob/main/docs/config.adoc#windows-only-windows-altgr); [kanata known issues](https://github.com/jtroo/kanata/blob/main/docs/platform-known-issues.adoc)

### Inferences
**Cleanup list for Fancy**
- Keep a table of every key Fancy has injected down and not yet up: the F1..F4 holds, and Alt or Win if it ever re-presses them.
- Release that table, with one tagged batch of key-ups, on every exit path: tray Exit, `WM_ENDSESSION`, console or Ctrl handlers, and the existing restore-on-exit path. Also release it when the module is disabled or the config is reloaded.
- For crashes, install an unhandled-exception filter that does the same best-effort release. A hard kill (TerminateProcess) cannot be covered. In that case the user's next physical press and release of the stuck key clears it, as PowerToys #17035 shows.

**Lock, unlock and sleep**
- Register for session notifications (`WTSRegisterSessionNotification`). On lock, drop all remap state and release the held outputs before the secure desktop takes over; injection is likely to fail after that point.
- On unlock and on resume from sleep (`WM_POWERBROADCAST`), reconcile again.
- Win+L itself cannot be intercepted. The hook will see Win down and maybe L down, but not the releases. This is exactly kanata's PR #531 scenario, so Fancy's physical-state table must be cleared on lock and unlock.

**Reconciliation**
- `GetAsyncKeyState` reflects the logical state, which includes Fancy's own injections, and lags behind injection (Chen).
- Use it only for the kanata-style check "Fancy thinks key X is physically down, but Windows says X is up", and only for keys Fancy did not itself hold logically up or down.
- Never use it to decide whether to re-press a modifier; this is the PowerToys rule.

**Hook health**
- Run the hook on its own thread with a minimal callback and elevated priority, separate from Fancy's fan, HID and Stream Deck work. Fancy's tray thread already does hardware I/O, and any stall over 1 s silently kills the hook.
- Since removal cannot be detected, consider re-installing the hook periodically or after resume, or using a watchdog. AHK checks `ERROR_INVALID_HOOK_HANDLE` when unhooking "in case the OS has already removed the hook" ([AHK hook.cpp](https://github.com/AutoHotkey/AutoHotkey/blob/alpha/source/hook.cpp)).

**Suspension or pause**
- If the module can be paused, pausing must first release held outputs and clear remap state, then stop suppressing. Otherwise a held digit's key-up would reach the app without its suppressed key-down, and F1 would stay held.

### Gaps
- No primary source was found for how AHK handles session lock or resume internally. The grep of hook.cpp found no WTS or lock-specific handling, so AHK may simply rely on physical re-presses.
- No documented, reliable way was found to detect that Windows silently removed a low-level hook. kanata and PowerToys rely on idle timeouts, re-enabling, or reconciliation.
- No source quantifies how often hook removal happens on Windows 11 under load.

---

## Prior-art catalogue: PowerToys Keyboard Manager, AutoHotkey, kanata, Scancode Map/SharpKeys

### Takeaway
All three dynamic remappers use a `WH_KEYBOARD_LL` hook plus `SendInput`, tag or skip their own events, and fight the same pitfalls:
- Start-menu and menu-bar activation, solved with a mask or dummy key;
- NumLock and extended keys, solved with the extended flag or scan-code output;
- stuck modifiers, solved with physical-state tracking, pass-through on failure and sync heuristics;
- elevated windows, solved by running elevated or with UIAccess;
- AltGr's fake LCtrl;
- interference between multiple hook-based tools.

Static Scancode Map remapping is cleaner but cannot produce chords such as Win+Ctrl+Left, so it cannot replace this script.

### Cited Findings
**PowerToys Keyboard Manager (MIT)**
- **Architecture.**
  - A separate engine (`KeyboardManagerEngine`) installs a low-level keyboard hook on a thread with its own message loop. "SetWindowsHookEx must run on the hook thread".
  - A companion mouse hook is added only when "alone" remaps exist.
  - Handlers run in order: alone, then single-key, then app-specific shortcut, then OS-level shortcut.
  - Key → key sends the target key down/up. Key → shortcut sends the modifiers then the action key on down, and the reverse on up.
  - Shortcut → shortcut keeps only one remap active at a time, using `isShortcutInvoked`. It has a six-case state machine covering modifier release, repeat, action-key release, other keys, and so on. It prefers longer shortcuts first.

  — [KeyboardManager.cpp](https://github.com/microsoft/PowerToys/blob/main/src/modules/keyboardmanager/KeyboardManagerEngineLibrary/KeyboardManager.cpp); [dev doc](https://github.com/microsoft/PowerToys/blob/main/doc/devdocs/modules/keyboardmanager/keyboardeventhandlers.md)
- **App-specific remaps and Win key tracking.** App-specific remaps keep the "activated app" until the shortcut is fully released, "otherwise, the user could end up in a state where some keys do not get released" (for example, a remap to Alt+Tab steals focus). Which Win key was pressed is remembered so that the same one is released. — [dev doc](https://github.com/microsoft/PowerToys/blob/main/doc/devdocs/modules/keyboardmanager/keyboardeventhandlers.md); [KeyboardEventHandlers.cpp ~L738](https://github.com/microsoft/PowerToys/blob/main/src/modules/keyboardmanager/KeyboardManagerEngineLibrary/KeyboardEventHandlers.cpp)
- **Known issues in the docs.**
  - Not for games: "interception of key presses currently will impact the FPS", and "Certain keyboard APIs do not work with Keyboard Manager".
  - Remapping Win, Ctrl, Alt or Shift "may break gestures and some special keys" (#3703).
  - AltGr and Ctrl+Alt issues.
  - Some keys send shortcuts, such as the Office and Copilot keys.
  - Elevated windows are not affected unless PowerToys runs as admin.
  - No password screens.
  - Win+L and Ctrl+Alt+Del cannot be remapped.
  - Win+G may still open the Game Bar.
  - Pause sends a single key-down.

  — [PowerToys Keyboard Manager](https://learn.microsoft.com/en-us/windows/powertoys/keyboard-manager)
- **Pitfalls and fixes in source:**
  - Extended flag for navigation and media keys (NumLock, #3478).
  - `wScan` set because Windows Terminal ignores scancode 0 (PR #7143).
  - 0xFF dummy key around Win and Alt transitions.
  - Original key passed through when SendInput fails.
  - No re-press of modifiers (PR #48571).
  - Remap accepted on `WM_SYSKEYDOWN` too (PR #48571).
  - Mutex unlocked before SendInput (PR #1789).
  - NumLock state reset after suppression.
  - Numpad-with-Shift fix (#22346).
  - IME/Caps Lock modifier reset.

  — [Helpers.cpp](https://github.com/microsoft/PowerToys/blob/main/src/modules/keyboardmanager/common/Helpers.cpp); [KeyboardEventHandlers.cpp](https://github.com/microsoft/PowerToys/blob/main/src/modules/keyboardmanager/KeyboardManagerEngineLibrary/KeyboardEventHandlers.cpp); [PR #48571](https://github.com/microsoft/PowerToys/pull/48571)
- **Stuck-key issue history.** A GitHub search of Keyboard Manager-labelled issues with "stuck" in the title returned 15 results from 2020 to 2026, for example #17035, #14815, #27385, #12825, #29015, #45897, #39705 and #46693. — [GitHub search via API](https://github.com/microsoft/PowerToys/issues?q=label%3A%22Product-Keyboard+Shortcut+Manager%22+stuck+in%3Atitle)

**AutoHotkey v2**
- **Send modes.** SendInput is the default and buffers user input during the send. AHK uninstalls its own hook during SendInput and falls back to SendEvent if another AHK-style hook is present. SendEvent sends one event at a time with a key delay. SendPlay is deprecated: "On Windows 11 and later, SendPlay may have no effect at all." — [SendMode](https://www.autohotkey.com/docs/v2/lib/SendMode.htm); [FAQ](https://www.autohotkey.com/docs/v2/FAQ.htm)
- **Implementation:**
  - `KeyEvent()` fills `wScan` via `vk_to_sc`, sets the extended flag from the high byte, and tags `dwExtraInfo` with `KEY_IGNORE*` values.
  - `SetModifierLRState()` releases and presses modifiers in a "very delicate order" and disguises Alt and Win with the mask key (default LCtrl).
  - `SendKeys` restores modifiers the user is still physically holding (Blind changes this).
  - The hook masks Alt or Win after suppressed hotkeys.
  - Win+L protection: Send waits for Win to be released before sending an L.

  — [keyboard_mouse.cpp](https://github.com/AutoHotkey/AutoHotkey/blob/alpha/source/keyboard_mouse.cpp); [Send](https://www.autohotkey.com/docs/v2/lib/Send.htm); [A_MenuMaskKey](https://www.autohotkey.com/docs/v2/lib/A_MenuMaskKey.htm)
- **Remap pitfalls in the docs.** A key remapped to Alt cannot Alt+Tab properly (the workaround is `*Tab::Send "{Blind}{Tab}"`). Ctrl → Alt inserts a Ctrl-up. Registry remapping "works in a broader variety of games, it has no known alt-tab issues". — [Remap](https://www.autohotkey.com/docs/v2/misc/Remap.htm)
- **UAC.** "a non-elevated program cannot spy on input intended for an elevated program". The recommended workaround is to run with UI access, which requires installation under Program Files. — [FAQ § UAC](https://www.autohotkey.com/docs/v2/FAQ.htm)

**kanata (Windows LLHOOK backend)**
- **Design:**
  - Ignores all `LLKHF_INJECTED` events.
  - Makes one `SendInput` per key.
  - The default build sends `KEYEVENTF_SCANCODE`, with scan codes from `MapVirtualKeyA` and an E0 prefix and extended flag for a hard-coded VK list. The `winiov2` variant also reads scan codes in the hook.
  - Runs at REALTIME priority.
  - Synchronises state with `GetAsyncKeyState` (`windows-sync-keystates`).

  — [src/oskbd/windows/llhook.rs](https://github.com/jtroo/kanata/blob/main/src/oskbd/windows/llhook.rs); [src/oskbd/windows/mod.rs](https://github.com/jtroo/kanata/blob/main/src/oskbd/windows/mod.rs); [Cargo.toml](https://github.com/jtroo/kanata/blob/main/Cargo.toml); [src/kanata/mod.rs](https://github.com/jtroo/kanata/blob/main/src/kanata/mod.rs)
- **Documented LLHOOK limitations:**
  - Win+L cannot be intercepted.
  - "OS-level key remapping behaves differently" (#152).
  - Conflicts with other low-level hook apps (#55, #250, #430, espanso #1488).
  - AltGr misbehaviour.
  - NumLock and arrow issues.
  - Shift highlighting breaks with arrows unless Shift is in `defsrc`.

  Several of these are fixed in winiov2, the scan-code variant. Elevated windows need UIAccess via the `EnableUIAccess` script and the `win_manifest` feature. — [kanata platform-known-issues](https://github.com/jtroo/kanata/blob/main/docs/platform-known-issues.adoc); [kanata config § enable in elevated windows](https://github.com/jtroo/kanata/blob/main/docs/config.adoc)
- **Interception backend (driver-based) issues.** Inputs can stop working after sleep or enough device replugs, and some less-common keys are unsupported. — [kanata platform-known-issues](https://github.com/jtroo/kanata/blob/main/docs/platform-known-issues.adoc)

**Scancode Map / SharpKeys / KeyTweak (static)**
- Registry remapping is "more pure and effective", with no running process and no Alt+Tab issues. However:
  - "a reboot is required to undo the changes or put new ones into effect";
  - it is global, with no per-user, per-app or per-locale remaps;
  - "It cannot send keystrokes that are modified by Shift, Ctrl, Alt, or AltGr";
  - it is keyboard-only.

  — [AHK Remap § Scancode Map](https://www.autohotkey.com/docs/v2/misc/Remap.htm#registry)

### Inferences
- **Why Scancode Map is out.** It maps one scan code to one scan code with no modifiers and no chords. Of the required outputs, only F4 → Play/Pause (0x3E → E0 22) could be done statically. Win+Ctrl+Left, the Alt+digit holds and Win+C → Win+Alt+D all need the dynamic hook-and-inject design.
- **Fancy's elevation.** Because Fancy runs elevated (High IL), its hook sees and its `SendInput` reaches elevated windows. This avoids the PowerToys "Run As Admin" and AHK/kanata UIAccess issues; only the secure desktop and lock screen remain unreachable. Running elevated is enough; Fancy does not need UIAccess.
- **Interaction with the AHK script.** If the AHK script keeps running during migration, two low-level hooks will fight over the same keys. AHK's `SendInput` would also silently degrade to SendEvent, because it detects another hook only in AHK processes. Retire the AHK script before enabling the module.
- **Test design.** PowerToys' `MockedInput` abstraction keeps tests from injecting real keystrokes. It puts `SendInput` and `GetAsyncKeyState` behind an interface and simulates hook recursion and the `WM_SYSKEYDOWN`-when-Alt rule. That model fits the constraint of not sending keystrokes on this machine during development.

### Gaps
- SharpKeys itself was not researched separately. The Scancode Map facts come from AHK's documentation, and SharpKeys is a GUI over the same registry value.
- PowerToys issue #3703 (gestures) and kanata issues #55, #152, #250 and #430 were not opened individually. Only their titles and references from the docs are cited.
- There is no single authoritative statement of how Windows orders multiple `WH_KEYBOARD_LL` hooks on Windows 11. The common understanding is "most recently installed is called first", which matches PowerToys' advice to re-enable to fix interference, but it was not verified from MS docs in this session.
