# AutoHotkey v2 hotkey, remap and Send semantics for a Fancy reimplementation (scope: VirtualDesktopBindings.ahk)

Scope note: the coordinator narrowed scope mid-task. FlowL2.ahk is out of scope. These notes cover only what is needed to reproduce `VirtualDesktopBindings.ahk` faithfully. The interpreter-embedding question is answered briefly in section 6, using data already collected.

Method: the official v2 docs were fetched on 2026-11-14. The AutoHotkey source was read on the `v2.0` branch, fetched the same day, to confirm behaviour only. It is the branch for the 2.0.x line; the latest release is v2.0.31 of 2026-10-25, per [GitHub releases](https://github.com/AutoHotkey/AutoHotkey/releases/tag/v2.0.31). Source line numbers below are approximate and refer to that fetch. AutoHotkey was not run and no keystrokes were sent. Every keystroke sequence labelled "derived from source" is a reading of the code, not an observation.

The script being reproduced uses these constructs (read from `/mnt/c/Users/david/Documents/AutoHotkey/VirtualDesktopBindings.ahk`, CRLF, 140 lines):
- `#Requires AutoHotkey v2.0`, `#SingleInstance Force`, `;` comments (whole-line and commented-out blocks).
- `$F1::Send "#^{Left}"`, `$F2::Send "#^{Right}"`, `$F4::Send "{Media_Play_Pause}"`.
- `!1::` followed by a `{ ... }` block on the next lines, which sets a global flag and runs `SendEvent "{F1 down}"`. The same pattern repeats for 2, 3 and 4.
- `#HotIf alt1F1Down` / `*1::SendEvent "{F1 down}"` / `*1 Up::ReleaseAlt1F1()` / `#HotIf`.
- Top-level `alt1F1Down := false` and `OnExit(ReleaseAlt1F1)`, plus the function `ReleaseAlt1F1(*) { global ...; if !alt1F1Down return; SendEvent "{F1 up}"; alt1F1Down := false }`.
- `#c::` with a `{ Send "{Blind}!d" }` block.
- A commented-out `$*F3::` / `$*F3 Up::` pair that would use `SendEvent "{Ctrl down}{vkC0sc029 down}"`.

## 1. Hotkey label syntax

### Takeaway
A hotkey label has the form `[prefixes][modifiers]Key[ Up]::`, or `KeyA & KeyB[ Up]::` for a custom combination. The prefixes are `~ * $`. The modifiers are `# ! ^ +`, each optionally preceded by `<` or `>`, and `<^>!` means AltGr. Modifier order does not matter and key names are case-insensitive. The body can be a single line after `::`, an OTB `{` on the same line, a `{ }` block on the following lines, or a named function definition directly after the label. Stacked labels share one body.

### Cited Findings
**Modifier symbols**
- `#` = Win, `!` = Alt, `^` = Ctrl, `+` = Shift, `&` = custom combination of two keys, `<`/`>` = the left or right key of the pair, `<^>!` = AltGr. Example: `<^>!m::` vs `<^<!m::`. — [Hotkeys](https://www.autohotkey.com/docs/v2/Hotkeys.htm)
- Hotkeys containing Win "will wait for Win to be released before sending any text containing an L keystroke". This applies to every send mode except SendPlay, Blind mode and Text mode. Hotkeys that include Win or Alt "may result in extra simulated keystrokes (Ctrl by default)", which is the menu-mask mechanism (see section 3). — [Hotkeys](https://www.autohotkey.com/docs/v2/Hotkeys.htm)
- Modifier order does not matter (`^!c` = `!^c`). Key names must be spelled consistently for variant matching: `Esc` and `Escape` are distinct, "though the case does not matter". A wildcard hotkey (`*F1`) and its non-wildcard form (`F1`) are separate hotkeys, each with its own variants. — [#HotIf](https://www.autohotkey.com/docs/v2/lib/_HotIf.htm)
- Source: `Hotkey::TextToModifiers` scans prefix characters only while `marker[1]` exists and is not a space. As a result, the last character is never treated as a modifier, so a symbol can double as a key name, and scanning stops at the first space. The source comments say `"+ ::"` is invalid and "trailing spaces are not allowed in any other hotkeys". `<` and `>` set left/right flags that apply to the next modifier symbol. `*` sets "allow extra modifiers" and `$` sets "keyboard hook mandatory". — [hotkey.cpp ~L1621-1690](https://github.com/AutoHotkey/AutoHotkey/blob/v2.0/source/hotkey.cpp)
- The custom-combination delimiter is exactly `" & "`: `#define COMPOSITE_DELIMITER _T(" & ")`. — [hotkey.h L53](https://github.com/AutoHotkey/AutoHotkey/blob/v2.0/source/hotkey.h)

**Prefixes**
- `*` (wildcard): the hotkey fires even if extra modifiers are held. Wildcard hotkeys always use the keyboard hook, as does any hotkey eclipsed by one (e.g. `*a::` forces `^a::` onto the hook). — [Hotkeys](https://www.autohotkey.com/docs/v2/Hotkeys.htm)
- `~`: the key's native function is not blocked. Unlike the other prefixes, `~` may be present on some variants and absent on others. If any variant of a keyboard hotkey has `~`, the hotkey always uses the hook. — [Hotkeys](https://www.autohotkey.com/docs/v2/Hotkeys.htm)
- `$`: forces the keyboard hook, which "as a side-effect prevents the Send function from triggering it". It is equivalent to `#UseHook`. It has no effect on mouse hotkeys or on hotkeys that already need the hook (`~`, `*`, key-up hotkeys, custom combinations). — [Hotkeys](https://www.autohotkey.com/docs/v2/Hotkeys.htm)
- `Up`: "The word UP may follow the name of a hotkey" so the hotkey fires on release. It also works with combinations (`F1 & e Up::`). An `Up` hotkey with no down counterpart "will completely take over that key to prevent it from getting stuck down". "Up" hotkeys and their key-down counterparts always use the hook. — [Hotkeys](https://www.autohotkey.com/docs/v2/Hotkeys.htm)

**Firing rules**
- A hotkey normally fires on key-down. The neutral modifier hotkeys `Ctrl::`, `Alt::` and `Shift::`, prefix-key hotkeys and key-up hotkeys fire on release. `LCtrl::` and the other L/R forms fire on press. — [Hotkeys](https://www.autohotkey.com/docs/v2/Hotkeys.htm); [Key List](https://www.autohotkey.com/docs/v2/KeyList.htm)
- Custom combinations:
  - The prefix key loses its native function unless it is a modifier or toggleable key.
  - A hotkey on the prefix key alone fires on release, and only if no other key was pressed.
  - Combinations act as if they had `*`.
  - Three-key combinations are unsupported.
  - They always use the hook.
  — [Hotkeys](https://www.autohotkey.com/docs/v2/Hotkeys.htm)

**Key names**
- Letter and digit keys are named by the character (`b`, `5`). Any single character is layout-dependent. `a`-`z` refer to vk41-vk5A even if absent from the layout.
- Named keys:
  - Function keys: `F1`-`F24`.
  - Arrows: `Up`, `Down`, `Left`, `Right`.
  - Media: `Media_Play_Pause`, `Media_Next`, `Media_Prev`, `Media_Stop`, `Volume_*`, `Browser_*`, `Launch_*`.
  - Modifiers: `LWin`/`RWin` (there is no neutral Win), `Control`/`Ctrl`, `Alt`, `Shift` and their L/R forms.
  - Aliases: `Escape`/`Esc`, `Backspace`/`BS`, `Delete`/`Del`, `Insert`/`Ins`.
- `SCnnn` takes a hex scan code and `VKnn` a hex virtual key. A hotkey cannot combine them: "Only Send, GetKeyName, GetKeyVK, GetKeySC and A_MenuMaskKey support combining VKnn and SCnnn... For example, vk1Bsc001:: raises an error."
- A `VKnn` hotkey can avoid the hook. For example, `^VK24::` fires for both Home and NumpadHome, but a hook-forced `*VK24`/`~VK24` fires for only one of the two keys.
- Numpad keys have different names depending on NumLock (Numpad1/NumpadEnd).
— [Key List](https://www.autohotkey.com/docs/v2/KeyList.htm)

**Bodies**
- A single line to the right of `::` is an implicit one-line body. Braces define a function body, and the `{` may sit on the same line (OTB). The hotkey function receives the parameter `ThisHotkey`, which is the hotkey name without the trailing colons. — [Hotkeys](https://www.autohotkey.com/docs/v2/Hotkeys.htm)
- Stacked labels (several `X::` lines over one body) all run the same action. Named function hotkeys: a function definition directly after the label(s), with "only whitespace or comments between the hotkey and the function name". The function's first parameter receives the hotkey name. — [Hotkeys](https://www.autohotkey.com/docs/v2/Hotkeys.htm)
- Source: OTB is detected when the action text is exactly `{` (the line is already right-trimmed). A remap cannot be stacked under another label (error `ERR_HOTKEY_MISSING_BRACE`). "Hotkeys/hotstrings are not allowed inside functions or classes." — [script.cpp ~L1935-2060](https://github.com/AutoHotkey/AutoHotkey/blob/v2.0/source/script.cpp)

### Inferences
- The parser must accept these label forms for this script: `$F1`, `$F2`, `$F4`, `!1`-`!4`, `*1`-`*4`, `*1 Up`-`*4 Up`, `#c`, and the commented-out `$*F3` / `$*F3 Up`.
- Supporting the full prefix and modifier grammar (`~*$`, `<>`, `<^>!`, `&`, ` Up`, `vkNN`, `scNNN`) costs little and stops a future edit from silently mis-parsing.
- The parser should reject `vkNNscNNN` as a hotkey key, as AutoHotkey does, but allow it inside Send strings.
- Fancy's key-name table should be case-insensitive, and canonical aliases (`Esc`/`Escape`) should resolve to the same VK. However, the AHK rule that variants must use the same spelling only matters if Fancy implements variants. Fancy can simply treat aliases as identical.

### Gaps
- I did not trace every alias in AHK's internal key table, for example `AppsKey` or the `Control`/`Ctrl` aliases inside Send. The Key List and Send pages document the user-visible names.

## 2. Remapping `a::b` and whether `!1::F1` reproduces the hold-through pattern

### Takeaway
`!1::F1` expands to two hotkeys: `*!1::{SetKeyDelay -1; Send "{Blind!}{F1 DownR}"}` and `*!1 up::{SetKeyDelay -1; Send "{Blind}{F1 Up}"}`. It reproduces the user's pattern only in part.

What it gets right:
- F1 is released exactly when 1 is released, even if Alt was released first.
- No stray "1" reaches the window.

Where it differs:
- F1 auto-repeat stops as soon as Alt is released, because the repeats of 1 are suppressed and nothing is sent.
- The wildcard `*` lets Ctrl+Alt+1 or Shift+Alt+1 trigger the remap, and the extra modifier passes through to F1 (Ctrl+F1). The user's `!1::` never fires for those combinations.

### Cited Findings
- The documented expansion of `a::b` is `*a:: { SetKeyDelay -1; Send "{Blind}{b DownR}" }` plus `*a up:: { SetKeyDelay -1; Send "{Blind}{b Up}" }`. Exceptions:
  - A key remapped to a mouse button gets a `GetKeyState` guard against auto-repeat.
  - A custom-combination source omits `*`.
  - Ctrl→Alt remaps insert `{LCtrl up}` or `{RCtrl up}`.
  - "If any of the modifier symbols in !#^+ are applied to the source key and not the destination key, they are inserted after the word 'Blind' to allow those modifiers to be released by Send. For example, ^a::b would use {Blind^}."

  — [Remapping](https://www.autohotkey.com/docs/v2/misc/Remap.htm)
- Source confirms this. The down hotkey's source is `*` plus a `+` if the source is a single uppercase character, plus the original label. The modifiers used in `{Blind...}` are each of `!#^+` that appears in the source (excluding the final character) and not in the destination's modifiers. The down body is formatted as `Send("{Blind%s}%s%s{%s DownR}")` and the up body as `Send("{Blind}{%s Up}")`; the source comment notes that the destination's modifiers are not included for the up event. — [script.cpp ~L2001-2176](https://github.com/AutoHotkey/AutoHotkey/blob/v2.0/source/script.cpp)
- The remapping rule is single-line only. The right-hand side must be a key name with optional modifiers, and `Pause` as a destination is treated as the function, not a key. "Pause" and `{`/`}` destinations are unsupported, a `{` destination must be written as `` x::`{ ``, and the mouse wheel cannot be remapped. — [Remapping](https://www.autohotkey.com/docs/v2/misc/Remap.htm); [script.cpp ~L1960-2030](https://github.com/AutoHotkey/AutoHotkey/blob/v2.0/source/script.cpp)
- Documented remap properties:
  - Modifiers held with the origin key carry over (b::a with Ctrl gives Ctrl+A).
  - The destination stays down as long as the origin is held.
  - Remapped keys auto-repeat while held (except key→mouse).
  - A remap cannot trigger hook hotkeys by default.

  — [Remapping](https://www.autohotkey.com/docs/v2/misc/Remap.htm)
- `{Blind!}` means: leave the modifiers that are already down in place, except Alt, which Send may release. At the end of a selective-Blind send, AHK pushes the released modifiers back down. Source: `mods_released_for_selective_blind` is added back to `mods_to_set`, "such as for `*^1::Send "{Blind^}2"` when Ctrl+Alt+1 is pressed". — [Send](https://www.autohotkey.com/docs/v2/lib/Send.htm); [keyboard_mouse.cpp ~L150-171, L372-385, L846-858, L898-905](https://github.com/AutoHotkey/AutoHotkey/blob/v2.0/source/keyboard_mouse.cpp)
- Key-up pairing in the hook:
  - On key-down, if a down hotkey fires, the hook stores its paired up hotkey in `this_key.hotkey_to_fire_upon_release`.
  - On key-up, the hook fires that stored hotkey without re-checking modifiers.
  - Key-repeat deliberately does not clear it ("key-repeat should not prevent a previously-selected key-up hotkey from executing").
  - If a later key-down matches no hotkey but an up hotkey is pending and eligible, the down event is suppressed: "suppress if and only if key-down was suppressed".

  — [hook.cpp ~L548-557, L648-660, L1238-1336](https://github.com/AutoHotkey/AutoHotkey/blob/v2.0/source/hook.cpp)
- Changelog fixes in this area:
  - v2.0.12 (2024-03-23): "Fixed key-up hotkeys not firing if the key repeats after modifiers change. For example, F1::Send "{Ctrl down}" should allow F1 up:: to execute when the key is released even though Ctrl is down".
  - v2.0.19 (2025-01-25): "Fixed key-up erroneously being suppressed after key-repeat presses it down in some cases."
  - v2.0.20 (2026-02-08), v2.0.22 (2026-03-22) and v2.0.23 (2026-04-05): several more key-up and suppression fixes.

  So this behaviour has changed recently and differs between 2.0.x builds. — [v2 changelog](https://www.autohotkey.com/docs/v2/ChangeLog.htm)
- Pairing rules (source): an up hotkey is paired with a down hotkey only if the down hotkey cannot fire in modifier states the up hotkey does not allow. Source examples: `*!1 up` is not paired with `*<^1`, and `a up` is not paired with `*a`. A wildcard up hotkey with no required modifiers, such as `*1 up`, can be paired with `!1`. — [hook.cpp ~L3570-3650](https://github.com/AutoHotkey/AutoHotkey/blob/v2.0/source/hook.cpp)
- Hotkeys run with `#MaxThreadsPerHotkey` 1 by default: "if a hotkey ... is pressed again while its subroutine is already running, the press will be ignored". This affects auto-repeat bursts. — [#MaxThreadsPerHotkey](https://www.autohotkey.com/docs/v2/lib/_MaxThreadsPerHotkey.htm)
- Defaults:
  - Send = SendInput, which ignores key delays.
  - SendEvent waits 10 ms after every keystroke, with press duration -1.

  — [SendMode](https://www.autohotkey.com/docs/v2/lib/SendMode.htm); [SetKeyDelay](https://www.autohotkey.com/docs/v2/lib/SetKeyDelay.htm)

### Inferences (keystroke sequences derived from source, not observed)
Notation: `MASK↓↑` is a tap of `A_MenuMaskKey`, by default `vk11sc01D` (LCtrl); see section 3. "Physical" events pass through the hook unchanged. All other events are injected by AHK and marked so AHK's own hook ignores them.

**A. The user's script**

Hotkey types: `*1` is a wildcard on the same key, which forces `!1` onto the hook, and `*1 Up` is hook-only.

1. User presses LAlt: `LAlt↓` (physical, passes).
2. User presses 1. The `!1` hotkey (global variant) matches and the `1↓` is suppressed. The hook queues `*1 Up` as the up hotkey and arms the Alt-up mask, because `!1` requires Alt and Ctrl is not down. The body runs `SendEvent "{F1 down}"`, a non-Blind send:
   - `MASK↓ MASK↑ LAlt↑` releases Alt before the key, with the mask.
   - `F1↓`.
   - `MASK↓ LAlt↓ MASK↑` restores Alt because it is still physically held.
   - Each event is followed by about 10 ms of SendEvent delay.
3. Auto-repeat of 1 while Alt is still held: Alt is logically down again, so `!1` fires again and the window sees the same Alt-flicker-plus-`F1↓` each time. While earlier threads are still running, some repeats may be dropped (#MaxThreadsPerHotkey 1).
4. If Alt is released first: the physical `LAlt↑` is preceded by a hook-generated `MASK↓↑`, because the next Alt-up after a hook hotkey that required Alt is masked. Later repeats of 1 have no modifiers and match `*1`, whose `#HotIf alt1F1Down` is true, so the window sees `F1↓` repeats with no Alt flicker. **F1 keeps auto-repeating.**
5. On release of 1: `*1 Up` fires (it was queued, and its #HotIf is true). `ReleaseAlt1F1` sends `F1↑`. If Alt is still held, the non-Blind SendEvent also flickers Alt (`MASK↓↑ LAlt↑ F1↑ MASK↓ LAlt↓ MASK↑`), because Send adjusts modifiers for key-up events too (keyboard_mouse.cpp ~L1040-1095). The `1↑` is suppressed.
6. On script exit, OnExit releases any F1-F4 the script still holds.

**B. The remap `!1::F1`**

1. User presses LAlt: `LAlt↓`.
2. User presses 1. `*!1` fires and suppresses `1↓`. `*!1 up` is queued and the Alt-up mask is armed. One SendInput batch sends `MASK↓ MASK↑ LAlt↑ F1↓ MASK↓ LAlt↓ MASK↑`, with no delays.
3. Repeats while Alt is held: the same batch each time, so F1 auto-repeats with Alt flicker.
4. If Alt is released first: `MASK↓↑ LAlt↑` (hook mask). Repeats of 1 now match no hotkey. Because `*!1 up` is pending and suppressible, each repeat is **suppressed and nothing is sent: F1 stays down but stops auto-repeating.** No "1" leaks.
5. On release of 1: the queued `*!1 up` fires and sends `{Blind}{F1 Up}`, which is just `F1↑` with no Alt changes. The `1↑` is suppressed.
6. Ctrl+Alt+1 also triggers the remap, which is the opposite of the user's `!1::`. Ctrl stays down (Blind), the result is Ctrl+F1, and no mask is needed while Ctrl is down.

**Verdict: partial.**
- Matches: release is tied to 1, there is no leakage, and F1 auto-repeats while Alt is held.
- Differs:
  - F1 auto-repeat stops once Alt is released.
  - Extra modifiers are accepted and forwarded.
  - SendInput is used instead of SendEvent with 10 ms delays.
  - There is no OnExit release. If the process dies while 1 is held, F1 can stay logically down until it is pressed again.

**C. Declarative options for Fancy**
- Implement AHK's remap expansion exactly and accept the auto-repeat difference.
- Add a "latched remap" primitive internally: on matching down, record source scan code → destination. Forward every later down of that source key as a destination down regardless of modifiers, and the source up as destination up. Release all latches on exit or suspend. This is what the user's #HotIf pattern implements.
- Recognise the user's exact idiom without changing their file. The idiom is a flag variable, `#HotIf <flag>`, a `*N` repeat hotkey, a `*N Up` release hotkey and an `OnExit` cleanup. Fancy would map it onto the latched primitive. This is the "small imperative subset" route; see section 6.
- Fancy's LL hook can keep `hotkey_to_fire_upon_release`-style state per scan code (an array of 256 or 512 entries). That gives AHK's behaviour without a scripting thread.

### Gaps
- Behaviour was not observed empirically (constraint: do not run AHK). The exact interleaving of mask keys and the 10 ms delays in SendEvent should be checked with a key-history tool before Fancy's output is claimed to be identical.
- I could not confirm which of `!1` and `*1` wins when Alt is held and both are eligible. The table-building code assigns the more specific hotkey after the general one, so I infer `!1` wins, at moderate confidence.
- A forum thread found by search ([autohotkey.com p=564393](https://www.autohotkey.com/boards/viewtopic.php?p=564393)), reportedly about key-repeat resetting the queued release hotkey, returned HTTP 403 and could not be read. The v2.0.12 and v2.0.19 changelog entries suggest it describes a bug that is now fixed.
- I did not verify whether a hook hotkey thread dropped by #MaxThreadsPerHotkey still suppresses the key event (it most likely does).

## 3. Send syntax, modes, modifier handling, menu masking, and `Send "{Blind}!d"` under Win

### Takeaway
The characters `^+!#` apply a modifier to the next key only, and `{}` encloses key names and options:
- `{Key}`, `{Key N}`, `{Key down|up|DownTemp|DownR}`
- `{Blind[mods]}`, which must come first; `{Raw}` and `{Text}`, which last for the rest of the string
- `{U+nnnn}`, `{ASC n}`, `{vkXXscYYY}`, `{Click}`

Plain Send is SendInput. A non-Blind Send releases held modifiers the script did not put down and restores the physically held ones afterwards. Releasing Alt or Win is disguised with the menu-mask key, LCtrl by default.

While Win is held, `Send "{Blind}!d"` produces `LAlt↓ d↓ d↑ LAlt↑`, with Win left down and no mask, so the shell sees Win+Alt+D.

### Cited Findings
**Syntax**
- `^+!#` mean Ctrl/Shift/Alt/Win and affect only the very next key. `#` uses LWin. Uppercase letters are sent with Shift, so `!A` is Alt+Shift+A. Braces enclose key names or escape specials: `{!}`, `{#}`, `{+}`, `{^}`, `{{}`, `{}}`. A brace-enclosed ASCII letter is sent as its VK even if absent from the layout. — [Send](https://www.autohotkey.com/docs/v2/lib/Send.htm)
- Repeat counts: `{DEL 4}`, `+{TAB 4}`. Hold and release: `{b down}`/`{b up}`. A key held this way does not auto-repeat ("auto-repeat is a driver/hardware feature").
- `DownTemp` and `DownR` differ from `Down` only for modifier keys:
  - `DownTemp` marks the modifier as not permanently down, so later sends may release it.
  - `DownR` ("remapping") lets a later Send release the modifier but presses it again after that Send.

  — [Send](https://www.autohotkey.com/docs/v2/lib/Send.htm)
- Source parsing of brace items:
  - Whitespace after `{` is skipped and empty `{}` is ignored. A `{` with no closing `}` is ignored.
  - `Click`, `Raw` and `Text` are recognised case-insensitively.
  - The word after the key name is handled as follows:
    - "Down" prefix (case-insensitive) → down. "DownTemp" → temp. A fifth character of exactly uppercase `R` → DownR; the code is `toupper(next_word[4] == 'R')`, so `{x downr}` in lower case is treated as plain persistent Down.
    - Exactly "Up" → up.
    - Anything else → `ATOI` repeat count. A count below 1 skips the item silently.

  — [keyboard_mouse.cpp ~L470-600](https://github.com/AutoHotkey/AutoHotkey/blob/v2.0/source/keyboard_mouse.cpp)
- `{vkXXscYYY}`: hex VK and SC. If one part is omitted, "the most appropriate value is sent in its place". `{U+nnnn}` is sent with SendInput/WM_CHAR, ignores the send mode and usually does not trigger hotkeys. — [Send](https://www.autohotkey.com/docs/v2/lib/Send.htm)

**Modes**
- `{Raw}`: `^+!#{}` are literal from that point on. `{Text}`: like Raw, but characters are sent as Unicode characters, not keystrokes. `` `r`n `` becomes one Enter, `` `t `` Tab and `` `b `` Backspace. `{Text}` at the start, or `{Blind}{Text}`, also skips the CapsLock handling and the Win+L wait. `SendText` is the same as `{Text}`. `{Blind}` is not supported by SendText; use `{Blind}{Text}`. — [Send](https://www.autohotkey.com/docs/v2/lib/Send.htm)
- `{Blind}` must be the first item. Its effects:
  - It does not release modifiers that started down, unless they are excluded via `{Blind!#^+}`.
  - It restores modifiers differently, so `^space::Send "{Blind}{Ctrl up}"` leaves Ctrl logically up.
  - It ignores SetStoreCapsLockMode.
  - It disables Send's own menu masking. Blind mode "does not prevent masking performed by the keyboard hook following activation of a hook hotkey".
  - It does not wait for Win to be released before an L.

  — [Send](https://www.autohotkey.com/docs/v2/lib/Send.htm)
- Source: `{Blind` is recognised only at offset 0 (case-insensitive), and the characters before `}` select the excluded modifiers. `{Text}` is honoured at offset 0, or right after `{Blind...}`, for the early skip. — [keyboard_mouse.cpp ~L150-180](https://github.com/AutoHotkey/AutoHotkey/blob/v2.0/source/keyboard_mouse.cpp)

**Send functions**
- `Send` is SendInput by default (changeable with SendMode). `SendEvent` is the traditional `keybd_event`-style method with SetKeyDelay, default 10 ms. `SendInput` is atomic and buffers user input during the send. `SendPlay` is deprecated: "On Windows 11 and later, SendPlay may have no effect at all." — [Send](https://www.autohotkey.com/docs/v2/lib/Send.htm); [SendMode](https://www.autohotkey.com/docs/v2/lib/SendMode.htm)
- During a SendInput, AHK uninstalls its own low-level keyboard hook and reinstalls it afterwards, so SendInput generally cannot trigger the script's own hook hotkeys. If another AutoHotkey script's hook is detected, SendInput reverts to SendEvent. It cannot detect hooks from non-AHK programs. SendInput is limited to about 5000 characters. — [SendMode](https://www.autohotkey.com/docs/v2/lib/SendMode.htm)

**Modifier release and restore**
- By default, Send does not release modifiers that a previous Send pressed down. Without Blind, `Send "a"` "may behave similar to `Send "{Blind}{Ctrl up}a{Ctrl down}"` if the user is physically holding Ctrl". — [Send](https://www.autohotkey.com/docs/v2/lib/Send.htm)
- Source:
  - Non-Blind persistent modifiers are only those this script put down (`sModifiersLR_persistent`).
  - Win and Alt are released right after the key that needed them to be up. Ctrl and Shift are released lazily.
  - At the end of a non-Blind send, every modifier still physically down is pushed back down.
  - In SendInput mode the restore is appended to the same SendInput batch, so it is atomic.
  - v2.0.19 changed this so that modifiers released externally during the Send are not restored.

  — [keyboard_mouse.cpp ~L305-390, L814-923, L1040-1175](https://github.com/AutoHotkey/AutoHotkey/blob/v2.0/source/keyboard_mouse.cpp); [v2 changelog](https://www.autohotkey.com/docs/v2/ChangeLog.htm)
- Source, `SetModifierLRState`, menu masking during Send. "MASK" is one tap of the mask key (`KeyEventMenuMask`, which sends `g_MenuMaskKeyVK/SC`).
  - Alt release: MASK, then Alt-up, if Ctrl is not down and disguise-up is requested.
  - LWin/RWin release: MASK, then Win-up, if none of Ctrl, Shift or Alt is down.
  - Alt press while Ctrl is not down (and will not be): MASK-down, Alt-down, MASK-up.
  - The Win release that SendKey makes right after a key passes disguise-up=false, because the key it just modified already prevents the menu.

  — [keyboard_mouse.cpp ~L1095, L1150-1175, L1844-1848, L3089-3290](https://github.com/AutoHotkey/AutoHotkey/blob/v2.0/source/keyboard_mouse.cpp)

**A_MenuMaskKey**
- The default is `vk11sc01D` (left Ctrl). The docs suggest `vkE8` ("unassigned") or `vkFF` ("no mapping") as keys with fewer side effects, and warn that vk07 has opened the Game Bar since Windows 10 1909. The setting is global.
- The hook masks the next Alt-up or Win-up after a hook hotkey only when all of these hold:
  - The hotkey is suppressed (no `~`).
  - The modifier was logically down.
  - The modifier was physically down or required by the hotkey.
  - For Alt: Ctrl was not down.
  - For Win: the most recent Win-down was not modified with Ctrl, Shift or Alt.
  - No other unsuppressed key event occurred since that Alt or Win down.

  — [A_MenuMaskKey](https://www.autohotkey.com/docs/v2/lib/A_MenuMaskKey.htm)
- Source: the hook sets `sDisguiseNextMenu` when Alt is logically down, Ctrl is not, and the fired hotkey requires Alt. It then sends the mask on the next Alt or Win release while Alt or Win is still logically down. — [hook.cpp ~L1425-1446, L2005-2031](https://github.com/AutoHotkey/AutoHotkey/blob/v2.0/source/hook.cpp)

**Privileges and ignore markers**
- Send "may have no effect if the active window is running with administrative privileges and the script is not" (UIPI). — [Send](https://www.autohotkey.com/docs/v2/lib/Send.htm)
- AHK marks its injected events with `dwExtraInfo` values around `KEY_IGNORE` = `0xFFC3D44F`. Lower values encode SendLevel, and `KEY_BLOCK_THIS` = `KEY_IGNORE+1`. Hook hotkeys at #InputLevel 0 ignore every event in that range. — [keyboard_mouse.h L253-273](https://github.com/AutoHotkey/AutoHotkey/blob/v2.0/source/keyboard_mouse.h); [SendLevel](https://www.autohotkey.com/docs/v2/lib/SendLevel.htm)

### Inferences (sequences derived from source)
- `$F1::Send "#^{Left}"`:
  - The hook suppresses `F1↓`.
  - SendInput sends `LWin↓ LCtrl↓ Left↓ Left↑ LWin↑ LCtrl↑`. Win is released while Ctrl is still down, so no mask is sent.
  - `F1↑` is suppressed, because its down was suppressed.
  - Shift+F1, Ctrl+F1 and the like do not fire, because there is no `*`; they reach the window unchanged.
  - Holding F1 repeats the hotkey, which switches desktops repeatedly.
  - Fancy must set `KEYEVENTF_EXTENDEDKEY` for Left and Right, or Windows may treat them as numpad arrows.
- `$F4::Send "{Media_Play_Pause}"`: `F4↓` is suppressed, then `VK_MEDIA_PLAY_PAUSE↓↑` is sent, then `F4↑` is suppressed.
- `#c::{ Send "{Blind}!d" }`, with LWin physically held:
  - Win stays down because it is a Blind send.
  - `!` adds LAlt for the next key, giving `LAlt↓ d↓ d↑ LAlt↑`. Alt-down is not disguised, and Alt is released right after `d` without a mask (disguise-up=false in that path).
  - When the user later releases LWin, Start should not open, because Win modified other keys.
  - If `#c` is a hook hotkey, the hook's own mask rules may also apply.
  - With `RegisterHotKey`, the `c` key-down is consumed by the system, but the `c` key-up is probably delivered to the focused window. With the hook, `c↑` is suppressed.
- The `$` on F1, F2 and F4 is load-bearing. The `!1` handler sends F1 down itself. With `RegisterHotKey`, that injected F1 would re-trigger `F1::`, because RegisterHotKey cannot tell injected from physical input. On the hook, the injected F1 carries AHK's ignore marker.
- Fancy needs the equivalent: tag every injected `INPUT` with a private `dwExtraInfo` and have its hook ignore those events. Do not rely on `LLKHF_INJECTED`, which would also ignore other programs' remaps.
- To match AHK, Fancy's masking should send `vk11sc01D` (LCtrl) by default. The user may prefer `vkE8` to avoid stray Ctrl taps, but that is a deliberate deviation. AHK's own default is LCtrl.

### Gaps
- Exactly what Windows 11 build 26300 does with Win+Alt+D (date/time flyout) and Win+C was not verified.
- Whether `RegisterHotKey(MOD_WIN, 'C')` succeeds on this build is unknown. If it fails, AHK falls back to the hook (section 4).
- The ordering of the final Ctrl/Shift releases inside a SendInput batch was read from code, not observed.

## 4. `$`, RegisterHotKey vs keyboard hook, `#HotIf`, and declarative coverage of hold-through

### Takeaway
AHK uses `RegisterHotKey` by default. It switches to its low-level keyboard hook when any of these apply:
- `$`, `#UseHook`, `*`, `~` or ` Up` is used.
- The hotkey is a custom combination, or its key is used as a prefix key.
- The hotkey is eclipsed by a wildcard.
- All of its variants have `#HotIf` criteria.
- #InputLevel is above 0.
- `RegisterHotKey` fails.

`#HotIf expr` is positional. Its expression is evaluated on the main thread each time the key is pressed, and when it is false the key performs its native function.

In VirtualDesktopBindings every hotkey except probably `#c` ends up on the hook.

### Cited Findings
- `#UseHook` off (the default) means `RegisterHotKey()` is used "whenever possible". With the hook, hotkeys "cannot be triggered by means of the Send function". `$` is the per-hotkey equivalent. — [#UseHook](https://www.autohotkey.com/docs/v2/lib/_UseHook.htm); [Hotkeys](https://www.autohotkey.com/docs/v2/Hotkeys.htm)
- Source, `Hotkey::ManifestAllHotkeysHotstringsHooks`:
  1. A hotkey whose `mKeybdHookMandatory` flag is set (by `$`, `~`, `*` and similar) becomes HK_KEYBD_HOOK.
  2. A key-up hotkey forces down hotkeys with the same VK and modifiers onto the hook.
  3. A wildcard hotkey with no L/R modifiers forces the hotkeys it eclipses onto the hook.
  4. Further hotkeys move to the hook: suffixes that are also prefix keys, and #HotIf hotkeys without an enabled global variant.
  5. `if (!hot.Register()) hot.mType = HK_KEYBD_HOOK;` — a failed registration falls back to the hook.

  — [hotkey.cpp ~L235-445](https://github.com/AutoHotkey/AutoHotkey/blob/v2.0/source/hotkey.cpp)
- When `RegisterHotKey` is used for a key that is itself a modifier, AHK adds that key's own modifier flag (+SHIFT for Shift, and so on). — [hotkey.cpp ~L1940-1970](https://github.com/AutoHotkey/AutoHotkey/blob/v2.0/source/hotkey.cpp)
- Hotkeys using the "reg" method cannot tell physical from artificial input, so SendLevel does not affect them. Hotkeys above level 0 always use the hook. — [SendLevel](https://www.autohotkey.com/docs/v2/lib/SendLevel.htm)

**#HotIf**
- The expression becomes an implicit function with parameter `ThisHotkey`. #HotIf is positional and applies to the double-colon hotkeys below it until the next `#HotIf`; a bare `#HotIf` ends context sensitivity. Braces have no effect on it, and it cannot be executed conditionally.
- When a hotkey is disabled via #HotIf, "it performs its native function".
- Variants: the top-most eligible variant fires, but the global (criterion-less) variant always has the lowest precedence. — [#HotIf](https://www.autohotkey.com/docs/v2/lib/_HotIf.htm)
- Evaluation:
  - The expression can be evaluated whenever the program needs to know whether the hotkey is active, not only on key press.
  - Input is buffered until evaluation completes or times out.
  - Evaluation runs only on the script's main thread, never in the hook.
  - Only simple `WinActive`/`WinExist` calls with string literals are optimised to run without script evaluation. "Any use of variables will disqualify the expression."

  — [#HotIf](https://www.autohotkey.com/docs/v2/lib/_HotIf.htm)
- `#HotIfTimeout` defaults to 1000 ms. Past it, the hook proceeds as if the expression returned false. Windows' own `LowLevelHooksTimeout` defaults to 300 ms, and the hook "is silently removed if it times out an 11th time". — [#HotIfTimeout](https://www.autohotkey.com/docs/v2/lib/_HotIfTimeout.htm)

### Inferences
- Classification for VirtualDesktopBindings:
  - `$F1`, `$F2`, `$F4`: hook, because of `$`.
  - `*1`-`*4` and `*1 Up`-`*4 Up`: hook.
  - `!1`-`!4`: hook, eclipsed by `*N`.
  - `#c`: `RegisterHotKey`, unless that fails.
- Fancy could run every hotkey through its own LL hook, which simplifies modifier and suppression semantics. Fancy's existing Ctrl+Alt+Plus/Minus preset hotkeys could stay on `RegisterHotKey`.
- A Fancy flag such as `alt1F1Down` can be read directly inside the LL hook callback, with no cross-thread evaluation. That is strictly more robust than AHK's #HotIf, with no timeout risk.
- Declarative ways to cover the hold-through:
  - Accept `!1::F1` with AHK's semantics, which leaves the repeat gap from section 2.
  - Accept the user's exact `#HotIf <boolean global>` idiom through a small whitelisted statement set (section 6).
  - Add a Fancy-only directive.

  The second keeps the file unchanged and behaves the same. The first is simplest but changes behaviour slightly.

### Gaps
- Whether Windows 11 build 26300 reserves Win+C for the shell (Copilot or another feature), and so makes `RegisterHotKey` fail, was not checked.

## 5. Script-level syntax a minimal parser must accept or reject

### Takeaway
To read this file unchanged, the parser must handle:
- Optional UTF-8 BOM and CRLF line endings.
- `;` comments, which are not quote-aware.
- `/* */` blocks with line-position rules.
- The directives `#Requires`, `#SingleInstance` and `#HotIf`.
- Hotkey labels with single-line bodies or `{ }` blocks (OTB or next-line).
- `"..."` and `'...'` strings with backtick escapes.
- A small statement set: `Send`/`SendEvent`/`SendInput`/`SendText` in command or call form, plus whatever imperative subset is chosen in section 6.

Anything else, including continuation sections, should be rejected with a line number.

### Cited Findings
**Encoding**
- AHK v2 reads scripts as UTF-8 by default. A UTF-8 or UTF-16 LE BOM overrides that. — [Scripts](https://www.autohotkey.com/docs/v2/Scripts.htm)

**Comments**
- A `;` at the start of a line, or a `;` with a space or tab immediately to its left, starts a comment.
- `/*` must be first on its line (ignoring whitespace). `*/` may appear only at the start or end of a line. An unclosed `/*` comments out the rest of the file.

— [Language](https://www.autohotkey.com/docs/v2/Language.htm)
- Source: trailing-comment detection is not quote-aware. The code scans for `;` and treats the first one preceded by a space, tab or NBSP as a comment, even inside a quoted string. A `` `; `` escape is honoured. — [script.cpp ~L3388-3420](https://github.com/AutoHotkey/AutoHotkey/blob/v2.0/source/script.cpp); [Escape sequences](https://www.autohotkey.com/docs/v2/misc/EscapeChar.htm)

**Strings and escapes**
- Strings may use `"` or `'` quotes. Include a quote by escaping it or by using the other quote type.
- The escape sequences are `` ` `` followed by one of: `` ` ``, `;`, `:`, `{`, `n`, `r`, `b`, `t`, `s`, `v`, `a`, `f`, `"`, `'`. `` `{ `` is needed only for a remap to `{`.

— [Language](https://www.autohotkey.com/docs/v2/Language.htm); [Escape sequences](https://www.autohotkey.com/docs/v2/misc/EscapeChar.htm)

**Line continuation**
- Line continuation comes in three forms:
  - Continuation operators: a line starting or ending with an expression operator joins its neighbour.
  - Continuation by enclosure: an unclosed `(`, `[` or `{` in an expression.
  - Continuation sections: `(` on its own line, with options `Join`, `LTrim`, `RTrim0`, `Comments`, `` ` ``, through a closing `)`.
- A line starting with `(` begins a continuation section unless a `)` closes it on the same line.

— [Scripts](https://www.autohotkey.com/docs/v2/Scripts.htm)

**Directives**
- `#Requires AutoHotkey v2.0`:
  - The requirement must start with "AutoHotkey", otherwise AHK shows an error.
  - The optional version means ">= this version, < next major".
  - Comparison operators and "32-bit"/"64-bit" are also allowed.

  — [#Requires](https://www.autohotkey.com/docs/v2/lib/_Requires.htm)
- `#SingleInstance [Force|Ignore|Prompt|Off]`, with Force as the default when no word is given. — [#SingleInstance](https://www.autohotkey.com/docs/v2/lib/_SingleInstance.htm)
- `Persistent` is a function, not a directive. Scripts with hotkeys become persistent automatically. — [Persistent](https://www.autohotkey.com/docs/v2/lib/Persistent.htm)
- The `#HotIf` expression may span lines using continuation operators. Other directives cannot use continuation operators. — [Scripts](https://www.autohotkey.com/docs/v2/Scripts.htm)

**Other rules**
- Hotkeys are not allowed inside function or class bodies. — [script.cpp ~L1940](https://github.com/AutoHotkey/AutoHotkey/blob/v2.0/source/script.cpp)
- `OnExit` callbacks receive `(ExitReason, ExitCode)` and must end with `*` if they declare fewer parameters, hence `ReleaseAlt1F1(*)`. They run on any exit except a kill such as End Task. — [OnExit](https://www.autohotkey.com/docs/v2/lib/OnExit.htm)

### Inferences
**Accept**
- Strip a BOM and CR, and drop blank lines.
- Comments: whole-line `;`, and trailing ` ;` or `\t;` with AHK's quote-blind rule. Use the same rule for compatibility, so `Send "a ;b"` behaves as in AHK, where it is a broken string.
- `/* ... */` blocks.
- `#Requires AutoHotkey ...`: validate the "AutoHotkey" word and optionally the v2 floor, otherwise ignore.
- `#SingleInstance ...`: ignore, since Fancy is already single-instance.
- `#HotIf` (bare) and `#HotIf <identifier>`, plus `!identifier` if desired.
- Hotkey lines and remap lines.
- Functions `Name(*)` or `Name()` with a `{ }` body. Bodies may contain `global a, b`, `x := true|false`, `if !x` / `if x` with a single-line `return` or a block, calls to known functions, and Send-family calls.
- Top-level `x := false` and `OnExit(Name)`.

**Reject cleanly**
- Hotstrings (`::abc::`) and continuation sections or operators.
- Expressions with operators beyond `!`, string concatenation, other built-ins, `#Include`, and classes.
- Raise one error naming the line, and keep the last valid config, matching Fancy's existing "invalid edits keep the last valid settings" rule.

**Fitting into fancy.cfg**
- fancy.cfg already uses `;` comments and `[section]` headers. The AHK block needs a clear boundary, for example a `[hotkeys]` or `[autohotkey]` section whose raw lines go to the AHK parser.
- AHK lines never start with `[`, but AHK's `/* */` and `#` lines must not be read as cfg syntax. The CRLF/LF handling Fancy already has should be reused.

### Gaps
- I did not enumerate every reserved word or edge case in AHK's label detection (for example `:::` or `::` as a key). These matter only if Fancy wants exact error parity.

## 6. Constructs in VirtualDesktopBindings beyond a declarative subset (and a brief note on embedding)

### Takeaway
A purely declarative subset (hotkey → Send string, remaps) covers `$F1`, `$F2`, `$F4` and `#c` exactly. The Alt+1..4 hold-through uses non-declarative constructs: global mutable flags, `global` declarations, assignments, `if !flag return`, user functions with variadic `(*)` parameters, function-call hotkey bodies, `#HotIf <variable>` and `OnExit(Func)`.

Fancy can either recognise this idiom or support a tiny whitelisted imperative subset (booleans only). Embedding a real interpreter is not justified for this one file.

### Cited Findings
- `#HotIf` with a variable is a general expression evaluated as an implicit function on the main thread. "Any use of variables will disqualify the expression" from the fast path. — [#HotIf](https://www.autohotkey.com/docs/v2/lib/_HotIf.htm)
- `OnExit(Callback)` registers callbacks that run on any exit except a kill, with arguments `(ExitReason, ExitCode)`. A callback that returns non-zero prevents exit. — [OnExit](https://www.autohotkey.com/docs/v2/lib/OnExit.htm)

**Embedding options (brief)**
- AutoHotkey v2.0.31's `AutoHotkey64.exe` is 1,284,608 bytes. The release zip is 3,160,453 bytes, and the release ships only a zip and a setup exe, with no DLL. Measured by listing the release zip. — [v2.0.31 release](https://github.com/AutoHotkey/AutoHotkey/releases/tag/v2.0.31)
- The official source has an experimental `Release.dll` build configuration ("AutoHotkeyLib") for hosting the interpreter. Its properties:
  - "The syntax and behaviour described here may change between releases, without notice". It is Unicode-only.
  - `Host()` returns an IDispatch.
  - `Lib.Main` "does not return" for a persistent script, and "ExitApp causes the whole program to terminate".
  - The project builds with Visual Studio; the README names the 2026 toolset.

  — [README-LIB.md](https://github.com/AutoHotkey/AutoHotkey/blob/v2.0/README-LIB.md); [README.md](https://github.com/AutoHotkey/AutoHotkey/blob/v2.0/README.md)
- AutoHotkey_H by thqby, an AutoHotkey.dll fork, is GPL-2.0. Its default branch `alpha-h` was last pushed on 2026-04-30 and it has about 145 stars. Its latest releases are v2.0.25 and v2.1-alpha.28 (2026-04-30, 7z about 1.6 MB), which lag the official 2.0.31. It exposes COM `AutoHotkey2.Script` and C exports in `ahkapi.h`. — [AutoHotkey_H](https://github.com/thqby/AutoHotkey_H); [releases](https://github.com/thqby/AutoHotkey_H/releases)

### Inferences
- **Minimal imperative subset** (keeps the file byte-for-byte compatible):
  - Booleans only. Globals are initialised at top level to `true` or `false`.
  - Statements: `global` lists, `x := true|false`, `if !x` / `if x` + `return`, calls to user functions with no arguments, and Send-family calls with a string literal.
  - `#HotIf` with a bare identifier or `!identifier`.
  - `OnExit(Name)`, run on Fancy exit and on config reload before the hotkeys are torn down.

  This is a few hundred lines of C. It runs on the hook thread or the main thread, with no general expression evaluator.
- **Idiom recognition**: map the four-hotkey pattern onto a native "latched remap". This needs less code but is brittle against small edits.
- **Embedding the AHK DLL or AutoHotkey_H** in an elevated C tray app would:
  - add a second message loop and keyboard hook;
  - require an MSVC-built DLL;
  - bring a process-killing `ExitApp`;
  - make Fancy a GPL-2.0 combined work if it were ever distributed.

  For this script it is not worth it. Keeping AutoHotkey64.exe as a separate process is simply the status quo, which the user wants to retire.

### Gaps
- None material for the narrowed scope.

## 7. Licensing: reimplementing AHK syntax and semantics in Fancy

### Takeaway
AutoHotkey's software is GPL-2.0. The GPL governs copying, distribution and modification, not reading or running. Reimplementing AHK's documented syntax and behaviour in original C does not copy AHK's code. Under the EU SAS v WPL ruling, the functionality, programming language and file formats of a program are not protected expression. It is fine to consult the source to confirm behaviour. Do not transcribe code or tables from it, and do not paste documentation prose into Fancy. Fancy is personal and not distributed, which further limits GPL exposure. This is not legal advice.

### Cited Findings
- GPL-2.0 §0: "Activities other than copying, distribution and modification are not covered by this License... The act of running the Program is not restricted". A "work based on the Program" means the Program or a derivative work under copyright law, including translations. §2(b): distributed works containing or derived from the Program must be licensed as a whole under the GPL. — [AutoHotkey license page](https://www.autohotkey.com/docs/v2/license.htm)
- The AutoHotkey repository is GPL-2.0, as is AutoHotkey_H. — [GitHub API: AutoHotkey/AutoHotkey](https://github.com/AutoHotkey/AutoHotkey); [license.txt](https://github.com/AutoHotkey/AutoHotkey/blob/v2.0/license.txt); [thqby/AutoHotkey_H](https://github.com/thqby/AutoHotkey_H)
- GPL FAQ: "The GPL does not require you to release your modified version... You are free to make modifications and use them privately". All GPL versions "permit such combinations privately". — [GNU GPL FAQ #GPLRequireSourcePostedPublic](https://www.gnu.org/licenses/gpl-faq.en.html#GPLRequireSourcePostedPublic); [#WhatDoesCompatMean](https://www.gnu.org/licenses/gpl-faq.en.html#WhatDoesCompatMean)
- CJEU, SAS Institute v World Programming (C-406/10, 2 May 2012), as summarised by a secondary source:
  - Neither a program's functionality nor its programming language and data-file formats are protected by copyright.
  - A licensee may observe, study and test a program to find its underlying ideas.
  - However, reproducing elements of a user manual can infringe if they express the author's intellectual creation.

  — [Wikipedia summary of SAS v WPL](https://en.wikipedia.org/wiki/SAS_Institute_Inc_v_World_Programming_Ltd); I could not load the primary judgment text from curia or EUR-Lex.
- The AutoHotkeyDocs repository has no licence detected by GitHub's API (`license: null`), and its README returned 404. I found no explicit licence for the documentation text. — [AutoHotkey/AutoHotkeyDocs](https://github.com/AutoHotkey/AutoHotkeyDocs)
- Fancy already tracks third-party licences in `third_party/NOTICE.txt` (MPL-2.0 adaptation, LGPL module, GPL-2.0 driver used through its interface). — local file `/home/david/code/fancy/third_party/NOTICE.txt`

### Inferences
**Allowed:**
- Implement the documented syntax (the file format) and the observable behaviour in original C.
- Describe behaviour in Fancy's own words in comments and the README, linking to the AHK docs.

**Avoid:**
- Copying AHK source: functions, the remap expansion code, hook logic, or the key-name-to-VK table (`g_key_to_vk` and similar arrays).
- Pasting documentation paragraphs.

**Key-name table:** build it from the user-visible names in the Key List and Send docs, mapped to Microsoft's `VK_*` constants from the Windows headers. The list of names is largely factual and dictated by the format. The specific source array, with its ordering and comments, is GPL code.

**If Fancy is ever published:** a clean behavioural reimplementation keeps Fancy free of GPL obligations. Embedding or linking AHK code in-process would not.

### Gaps
- The legal position outside the EU/UK (for example US §102(b) and Google v. Oracle) was not researched.
- The SAS v WPL holding is cited through a secondary summary.
- No authoritative statement was found on the licence of the AHK documentation text.
