# Fancy

Personal C/Win32 fan control for David's **ASUS B650E MAX GAMING WIFI**,
**NCT6701D** controller and **Ryzen 7 9800X3D**. Small, config-driven, tray only.
Fancy controls the two CPU/case fan channels from the old FanControl setup, maps
the Corsair HS80 RGB Wireless volume wheel to Windows media controls, and charts the
fan preset, GPU, VRAM and RAM on a Stream Deck+ touch strip. It also runs David's
AutoHotkey keyboard remaps from `fancy.cfg`, so AutoHotkey itself is not needed.
The GPU manages its own fans.

## Use

Fancy starts automatically **10 seconds after David signs into Windows**, using
the `Fancy` scheduled task with administrator access and no recurring UAC prompt.
If Explorer is still loading, the preset and hotkeys work while Fancy retries the tray icon.
For a manual launch, run `%LOCALAPPDATA%\Fancy\fancy.exe` and accept the prompt.
One instance at a time. The old FanControl startup task is disabled to avoid conflicts;
its definition is saved as `FanControl-startup-backup.xml` beside Fancy.

- **Ctrl+Alt+Plus / Minus:** step up / down. Main keyboard and numpad both work;
  Shift is optional. Stops at either end, without wrapping.
- **HS80 RGB Wireless** — click the volume wheel inward to pause, then click again to
  resume. Hold for at least 0.7 seconds and release without scrolling to go back
  10 seconds. Hold and roll up for the next track or down for the previous
  track, one command per notch. Roll freely to adjust volume.
- **F3** switches the keyboard and mouse to the signed-in desktop on 5800x3d. Press F3 again to return here.
- **Double-click the tray icon:** the HS80 click sends ``Ctrl+` `` instead of play/pause,
  for Wispr Flow, and the icon turns white. Double-click again for play/pause. Holding
  and rolling work the same either way. Fancy starts with play/pause; the choice
  survives config edits and sleep.
- **Keyboard remaps** from the [AutoHotkey block](#autohotkey): F1 / F2 switch to the
  previous / next virtual desktop and F4 plays or pauses. Alt+1 to Alt+4 send the
  original F1 to F4, held until the digit is released. Win+C opens the date and time flyout.
- **Hover:** current preset and percentages, plus ``HS80 click: Ctrl+` `` while the click
  sends ``Ctrl+` ``.
- **Right-click → Edit:** opens `fancy.cfg` in the default Windows text editor
  (the `.txt` association). **Exit:** quits and restores the settings captured at launch.
- **No system notifications.** Errors appear in the tray tooltip and
  `fancy-error.log`, which keeps only the latest error.

| Preset | Fan #1 | Fan #2 |
| --- | ---: | ---: |
| `40_70` — startup | 40% | 70% |
| `50_75` | 50% | 75% |
| `60_80` | 60% | 80% |
| `80_90` | 80% | 90% |
| `100` | 100% | 100% |

`50_75` and `80_90` are the exact midpoints between their neighbours.

## HS80 RGB Wireless

Plug in the wireless dongle, turn on the headset, and start playback in an app
that responds to the Windows media keys. Fancy handles the wheel click inside
the tray process that already starts at sign-in. The mapping works without iCUE,
a firmware flash, or an extra startup program. It is built into Fancy and
requires no setting in `fancy.cfg`. The one headset setting there is the
optional [auto-off timer](#auto-off-timer).

### Connections and troubleshooting

| Windows USB ID | Connection | Where Fancy listens |
| --- | --- | --- |
| `1B1C:0A6B` | Wireless receiver | The paired headset sends clicks over the radio link. |
| `1B1C:0A6A` | Headset charging over USB | The dongle can still carry audio and button presses while the cable charges the headset. |
| `1B1C:0A69` | Direct USB audio | Fancy tries the headset's own control interface first when this device is present. |

To see which connections Windows detects, run this in PowerShell and match
the `PID_` value in `InstanceId` to the table.

```powershell
Get-PnpDevice -PresentOnly |
    Where-Object { $_.InstanceId -match '^USB\\VID_1B1C&PID_0A6[9AB]\\' } |
    Select-Object FriendlyName, InstanceId
```

If scrolling works but clicking does nothing, check that the normal Fancy tray
app is running. A `--dry-run` launch skips the headset. After waking a wireless
headset, allow up to about ten seconds for Fancy to find it again. Try the
keyboard's play/pause key, if available, to check that the player accepts the
same Windows command.

### Auto-off timer

`headset_sleep_minutes` in the `[app]` section of [fancy.cfg](fancy.cfg) sets how
many idle minutes pass before the headset switches itself off. It must be a whole
number from 1 to 90. Anything else is an invalid edit, so the last valid settings
stay active. Without the line, Fancy leaves the headset's own timer unchanged.

`tools\install.ps1` keeps an existing `fancy.cfg`, so an older install needs the
line added by hand. Install the new build first, because older builds reject
the setting as unknown.

While the headset is connected, Fancy compares the value at every ten-second check
and writes only when it differs. A saved change therefore arrives within about ten
seconds, or on the next connection if the headset is off. This also overwrites a
different value set elsewhere, such as in iCUE. A failed write is retried at the next
check and is not logged.

The timer lives on the headset, in properties `0x0D` (enabled) and `0x0E` (duration
in milliseconds, little-endian 32-bit), on the headset's own channel. A value written
this way survived turning the headset off and on. Direct USB audio mode uses the
same code path but has not been tested with the timer.

The 1 to 90 limit is Fancy's, matching the range offered by
[HS80_Control](https://github.com/ST1CKEL/HS80_Control). It is not a known hardware
limit: the headset also stored 120 minutes when written directly. Whether it honours
a value that high, and how far above it will go, has not been tested.

### How the click reaches Windows

Corsair assigns the short wheel press to EQ. During capture, rolling the wheel
produced ordinary volume events in hardware mode. Switching the receiver and
paired headset to software mode exposed a distinct press and release for the
inward click. [Corsair HS80 RGB Wireless quick start guide](https://assets.corsair.com/image/upload/v1700190343/49_002222_AC_NA_HS80_RGB_WIRELESS_QSG_F_LR.pdf)

The CMake target `fancy_hs80` builds the native C integration into `fancy.exe`.
The worker in `src/hs80.c` uses vendor HID page `0xFF42`, usage `1`, to
communicate with the device. It verifies the
headset's product property (`0x12`, accepted values `0x0A69` and `0x0A71`),
then reads the mode property (`0x03`) and switches hardware mode `1` to
software mode `2` where needed. The command targets are `0x08` for the local
USB device and `0x09` for the paired wireless headset.
[HS80 protocol notes](https://github.com/ST1CKEL/HS80_Control/blob/main/docs/PROTOCOL.md)

| 64-byte HID report prefix (hex) | Meaning |
| --- | --- |
| `03 01 02 01` | Wireless wheel pressed |
| `03 01 02 00` | Wireless wheel released |

Counting from zero, byte 1 is the channel (`01` over radio, `00` over direct
USB). Bit 0 of byte 3 is the wheel switch. On the consumer-control collection
(page `0x0C`, usage `1`), `0E 01` means up, `0E 02` means down, and `0E 00`
is neutral. `src/hs80_input.c` receives both collections through the same
Windows Raw Input queue, filtering to the active headset.

Pressing the wheel snapshots the default playback endpoint's master volume and
mute state. Each held notch sends the Windows next/previous track key. Fancy
restores the snapshot immediately and checks again for 180 ms after the last
held notch because Windows can apply the volume step asynchronously. The level
or volume overlay can briefly move. Releasing after a turn completes the gesture.
A free notch cancels any pending
correction and controls volume normally. If Fancy cannot capture the endpoint,
held scrolling falls back to volume control.

For a press without scrolling, Fancy measures the time between the button
reports. A release before 700 ms sends play/pause, or ``Ctrl+` `` after a double-click
on the tray icon. That is left Ctrl and the key left of 1 (virtual key `0xC0`, scan
code `0x29`), the same key as `vkC0sc029` in AutoHotkey, so it is `` ` `` on a US layout. A longer press (including exactly 700 ms) rewinds on release. Any turn during that press consumes the
gesture, even if it happens after the threshold.

`src/media_seek.c` asks the current Windows media session to seek back ten
seconds. It accounts for elapsed playback at the reported rate, uses the
reported position directly when paused, and clamps to the earliest seekable
position. The request runs on a worker so the tray and wheel stay responsive.
If the session is unavailable or seeking is disabled, a long press does nothing.
[Windows media session seeking](https://learn.microsoft.com/en-us/uwp/api/windows.media.control.globalsystemmediatransportcontrolssession.trychangeplaybackpositionasync)

`src/main.c` calls the functions in `src/hs80.h` to start the worker, pass it the
auto-off timer, rescan on device changes, and stop it on suspend or exit. The worker
checks the control mode and timer every ten seconds while connected.
On a clean stop it attempts to restore hardware mode on each channel it
switched. Resume starts discovery again.

### Verified on this PC

On 6 November 2026, with both USB connections present, Windows showed the
charging interface and the wireless receiver. The clicks arrived through the
receiver. With the headset cable unplugged, two clicks produced two distinct
press/release pairs. In the installed Fancy build, David confirmed that the
first wireless click paused playing media and the next resumed it.

Replay checks also covered held-button reports, releases, microphone and
battery events, and both channel values. Direct USB audio mode has replay
coverage only. To repeat the wireless end-to-end check, leave only the dongle
connected, start media, click once, wait two seconds, and click again.

**Auto-off timer.** On 7 November 2026, the installed build moved the wireless
headset's timer from 120 to the configured 90 minutes. A saved 89 reached the
headset, and a saved 91 left it at 89 with the range error in `fancy-error.log`.
The headset actually switching off after the new idle time has not been observed.

**Scrolling while holding the wheel.** The wireless receiver reports the
wheel switch and the scroll direction independently, so Fancy can recognize
this gesture. In a temporary Windows test, two upward notches during a hold
moved the playback endpoint from 12% to 14% to 16% even with both volume keys
registered as hotkeys. A second test using a low-level keyboard hook also
let a confirmed held notch move the endpoint from 12% to 14%. Windows rejected
an exclusive read of the receiver's volume HID collection with a sharing
violation (error 32). These observations motivated restoring the saved level
after the native volume step.

With the updated Fancy running and the cable unplugged, Windows received one
next or previous track key per held notch, including three notches in one hold.
The output briefly reached 14% on upward notches and 10% on downward notches.
It returned to the original 12% after each of those notches. An ordinary
scroll then set the volume to 10%, and the next held downward notch went from
10% to 8% and back to 10%. Releasing after scrolling sent no play/pause command.
David confirmed that the playlist advanced and went back on the wireless headset.

With Chrome playing, the installed long-press binding moved the session from
about 10:26 to 10:16. Gesture checks covered 699 ms and 700 ms holds and a
scroll on either side of the threshold. Timeline checks covered paused media,
playback at half and double speed, and clamping at the start of a seek range.

**Ctrl+\` click.** On 18 November 2026, the smoke test switched the click to
``Ctrl+` `` and back by sending the tray icon's double-click message to Fancy. In the
installed build, David then turned on ``Ctrl+` `` mode from the tray icon, which turned
white, and reported that tapping the wheel triggered Wispr Flow as intended.

## Stream Deck+

Plug in the Deck and the touch strip shows four rolling area charts, one under each
dial, with a 2-pixel white border between neighbours. Each new sample appears at the
right edge every 5 seconds and scrolls left, so a chart spans about 3 minutes 20
seconds. There are no labels, axes or settings, and the keys and dials are left alone.

| Slot | Shows | Colour |
| --- | --- | --- |
| 1 | Active fan preset, one 20% step per preset | Blue, green, orange, yellow, red, from `40_70` up to `100` |
| 2 | GPU usage | Dark purple |
| 3 | VRAM usage | Light purple |
| 4 | RAM usage | Light blue |

A chart starts empty and fills from the right, so the first sample appears 5 seconds
after Fancy finds the Deck. A preset change shows at the next update. With a preset
list other than five, the presets spread across the same five steps. Exit and suspend
blank the strip, and a `--dry-run` launch skips the Deck. Force-killing the process
leaves the last frame on the strip. Fancy finds the Deck again when it is reconnected,
without losing the charts. Anything else writing to the strip, such as the Stream Deck
app, will compete with Fancy for it, so leave those closed.

GPU usage is the busiest engine on the adapter with the most dedicated memory, summed
across processes, which is the figure Task Manager shows. VRAM is that adapter's
dedicated usage as a share of its dedicated memory. Both come from Windows performance
counters (`GPU Engine`, `GPU Adapter Memory`), with the adapter from DXGI, so they need
no vendor library. If those are unavailable, the two charts stay empty. RAM is the
memory load Windows reports.

The strip takes 800x100 baseline JPEG, with no rotation, in 1024-byte output reports:
`02 0B 00`, a last-chunk flag, the chunk length and chunk index as little-endian 16-bit
values, then up to 1016 bytes of image. This follows
[Elgato's protocol](https://docs.elgato.com/streamdeck/hid/stream-deck-plus/). Windows
Imaging Component encodes the frames at quality 0.9.

The CMake target `fancy_deck` builds the worker in `src/deck.c`, the JPEG encoder in
`src/deck_jpeg.c` and the sensors in `src/usage.c`. Drawing and report framing in
`src/deck_strip.c` and counter interpretation in `src/usage_math.c` have no Windows
dependency, so `ctest` covers them on the build machine. `src/hid_device.c` holds the
HID enumeration and overlapped transfers shared with the headset worker.

### Verified on this PC

On 7 November 2026, the `fancy_deck` module drove the attached Deck through all five
presets in a test program: 41 frames, 5.0 to 5.1 seconds apart, with no failed write.
Decoding the frames as sent, the newest samples averaged within 0.4 points of
`nvidia-smi` for VRAM, Windows' WMI memory figures for RAM, and `Get-Counter` with the
same formula for GPU. `nvidia-smi`'s own GPU figure averaged within 0.8 points in that
run, but read 3 to 8% against 0 to 1% during part of an earlier light-load run. Under
sustained heavy load both read at or near 100%. The exit frame decoded as pure black. A loop of 5,000
samples, drawings and encodings, about 7 hours' worth, leaked no handles and settled at
a steady private memory figure.

A dry-run copy of `main.c`, differing only in its window class and mutex and in starting
the Deck during a dry run, then stepped through the presets by hotkey. Each change reached
the next frame in the right height and colour, and its clean exit sent the black frame.

The installed `fancy.exe` then started through the sign-in task and followed hotkey preset
changes. It wrote about 5 KB every 5 seconds, matching five or six reports per frame. David
confirmed the strip's layout, colours and movement by eye, and that the HS80 wheel click
still pauses and resumes playback. The smoke test has not been rerun on this build.

## Mouse and keyboard switch

The `switch_input = F3` binding in `[app]` sends keyboard input, pointer movement,
five mouse buttons and both scroll wheels to 5800x3d. Press F3 again to return.
The tray tooltip shows `Input: connecting` during the handshake and `Input: 5800x3d`
while forwarding. Input stays local until the receiver acknowledges the console
desktop. Switching back restores the local pointer. The existing Alt+3 remap
still sends the original F3 while using the local computer.

To rebind, choose F1 through F24 (except F12), or combine Ctrl, Alt, Shift or Win
with a letter, digit or function key. Remove `switch_input` to disable the switch.
Existing configs without that setting continue to work. The switch runs
independently of the fan controller. A lock, suspend, or lost connection ends
the session. The receiver releases held keys and buttons when the session ends
or its 2.5-second lease expires.

Fancy starts `fancy-switch.exe` when you press the switch hotkey. This local
helper owns the HTTPS connection. Switching back closes the receiver session
and exits the helper, releasing its networking memory. The tray process keeps
the hotkey available for the next switch.

The helper sends batches over HTTPS to `fancy-switch.5800x3d.stge.it`. Candy terminates
TLS and proxies to the Windows receiver on loopback. The receiver uses the
signed-in console user's desktop and permissions. Lock screens, UAC prompts
and higher-integrity windows are outside its reach.

### Build, install and pair the receiver

The standalone Windows service and its build scripts are in `switch-server`.
It builds with the 64-bit .NET Framework compiler included with Windows 10/11.
On the receiver's Candy host, run `candy ls --json` and use the route for this
project directory. For a new installation, register it from the receiver source
directory with `candy register fancy-switch --json`. Use the returned port in
the install command. On 5800x3d Candy assigned port 42011.

In an administrator PowerShell on the receiver, run the following from the
receiver source directory. The installer creates the automatic
`FancyInputSwitch` service and preserves the pairing across updates.

```powershell
.\build.ps1
.\install.ps1 -Port 42011
```

On the Fancy computer, run this from the Fancy source directory under the
Windows account that runs Fancy. It reads the receiver key through the existing
administrator SSH login and stores it with Windows user-scoped DPAPI beside
`fancy.exe`. The key stays out of the config and command history.

```powershell
ssh 5800x3d 'Get-Content -Raw (Join-Path $env:ProgramFiles FancyInputSwitch\pairing.key)' |
    powershell -NoProfile -ExecutionPolicy Bypass -File tools\pair-switch.ps1
```

Use `candy check fancy-switch` on the receiver to verify routing and TLS.
`Get-Service FancyInputSwitch` reports the service state. Fancy writes pairing,
desktop and connection failures to `fancy-error.log`.

## AutoHotkey

Everything after the `[autohotkey]` line in [fancy.cfg](fancy.cfg) is an AutoHotkey v2
script, so that section must come last. Fancy runs it on its own thread inside `fancy.exe`
with `AutoHotkey64.dll`, the interpreter from the
[AutoHotkey_H](https://github.com/thqby/AutoHotkey_H) fork, version 2.0.25. There is no
separate process or tray icon, and AutoHotkey itself does not need to be installed. The
script runs with Fancy's administrator access, so its hotkeys also work in elevated
windows, which an ordinary AutoHotkey script cannot reach. Without the section, Fancy
loads no interpreter.

Saving `fancy.cfg` reloads the script only when the block changed. Fancy closes the old
script, which runs its `OnExit` functions as when AutoHotkey exits, then loads the new
one. Other edits leave it running, so a key held through a remap stays held.

Nothing opens a dialog while the script loads. Fancy adds `#ErrorStdOut` before the block
and `#Warn All, StdOut` after it, then writes the first error or warning to
`fancy-error.log` with its `fancy.cfg` line number, such as `Line 64: AutoHotkey: Unexpected "}"`.
The tray tooltip then ends with "AutoHotkey: see log". A block that fails to load leaves
the previous script running; a block with only warnings runs. The closing `#Warn`
overrides any `#Warn` in the script and also reports local variables named like globals.
Errors while the script runs still show AutoHotkey's own dialog.

The script does not depend on fan control. It starts before the fans are set and keeps
running if fan control fails, and a block that fails to load holds back no other setting.
An edit that is invalid elsewhere in `fancy.cfg` changes nothing, the script included.

Differences from running the same file in AutoHotkey:

- `ExitApp` ends the script, not Fancy. Exiting Fancy ends the script.
- `#SingleInstance` has no effect; Fancy itself allows one instance.
- `--dry-run` skips the script.
- AutoHotkey_H is a third-party fork and trails official AutoHotkey (2.0.31 in November 2026).
  The DLL is unsigned. CMake checks it against the SHA-256 of the release, and
  [third_party/NOTICE.txt](third_party/NOTICE.txt) records its source and licence
  (GPL-2.0-or-later).
- AutoHotkey_H's loader gives up on a script after two seconds, and it can miss one that
  loaded at once when the start races its own signal, most likely while Windows is
  busy signing in. Fancy then looks for the script's window for up to ten seconds in
  all, so such a load succeeds about two seconds late. Fancy also keeps the loader's
  memory in place until the script's thread is done with it, as
  [src/ahk.c](src/ahk.c) explains.

The block holds `VirtualDesktopBindings.ahk`, unchanged, which ran in standalone
AutoHotkey 2.0.31 until 14 November 2026. On 16 November AutoHotkey was uninstalled, and
the old `Documents\AutoHotkey` folder went into `Documents\AutoHotkey-scripts-retired.zip`.
To go back, install AutoHotkey (`winget install --id AutoHotkey.AutoHotkey --exact`),
delete the block, and put a shortcut to the extracted script in the Startup folder
(`shell:startup`).

### Verified on this PC

On 14 November 2026, the `ahk` test passed against the real DLL. A block with an unmatched
`}` was reported as `Line 13: AutoHotkey: Unexpected "}"` and the previous script came back;
a warning was reported with its line number while the script kept running; each load took
well under the two-second limit, so no dialog appeared. `OnExit` ran on every reload and stop.

The smoke test then passed in dry run with the block present. The installed build started
from the sign-in task, loaded the block with no error or warning, and ran its interpreter
thread inside `fancy.exe`, with no other AutoHotkey process left. The standalone script
closed through its own `OnExit`. David then tried the remaps by key and reported that
everything worked: F1 / F2 desktop switching, F4 play/pause, the Alt+1 to Alt+4 hold, Win+C,
and the remaps in an elevated window.

Over the next three days the remaps ran through four sign-ins, and David reported no
problems. One sign-in, just after a fast startup on 15 November, logged `Line 28: AutoHotkey
could not load the [autohotkey] block`: AutoHotkey_H's loader had given up after two
seconds, and the script most likely ran anyway. The `ahk` test reproduced both races, and
Fancy now recovers from them. On 16 November the fixed build was installed and loaded the
block with no error, its interpreter thread running inside `fancy.exe`. AutoHotkey 2.0.31
was then uninstalled.

## Config and hardware

Edit [fancy.cfg](fancy.cfg) beside the executable; saving reloads it automatically.
Invalid edits keep the last valid settings. Reload preserves the selected preset
by name, or uses `initial` if that preset was removed. `initial` also sets startup speed.
`headset_sleep_minutes` is described under [Auto-off timer](#auto-off-timer), and the
`[autohotkey]` block under [AutoHotkey](#autohotkey).

Presets are ordered low to high for both fans: whole percentages 0–100, up to 16
presets. Names use letters, digits, `_` and `-`. Hotkeys accept `Ctrl`, `Alt`,
`Shift`, `Win` plus `Plus`, `Minus`, a letter, a digit, or F1–F24 except F12.
Explicitly configuring Shift makes it required. Restart after a keyboard-layout
change if the shortcuts need remapping.

Preserved FanControl mapping (physical CPU/case labels were not identified):

| Channel | Control | RPM sensor |
| --- | --- | --- |
| Fan #1 | `/lpc/nct6701d/control/0` | `/lpc/nct6701d/fan/0` |
| Fan #2 | `/lpc/nct6701d/control/1` | `/lpc/nct6701d/fan/4` |

Original profiles came from `C:\Users\david\Downloads\FanControl_273_net_10_0\Configurations`.
Those files are unchanged. All other fan channels are untouched.

These are fixed speeds, with no temperature curves or emergency override.
Exit restores the previous settings, which may themselves be manual. Suspend
releases control; resume reapplies the selected preset. Force-killing the process
can leave its last speed in place until another controller takes over or a reboot.

## Dependencies and footprint

Runtime: `fancy.exe`, `fancy-switch.exe` (on demand), `fancy.cfg`, `LpcIO.bin`, `AutoHotkey64.dll` (loaded only for an
`[autohotkey]` block), and the existing **signed PawnIO driver**.
Fancy talks directly to the driver using only its **18 KB LPC module**. Fan control is event-driven.
The driver stays intact because a rebuilt version would need a new signature.
Sources and licenses: [third_party/NOTICE.txt](third_party/NOTICE.txt).

A hardware-enabled run before the HS80 integration measured about **2.9 MiB private committed memory** and
**15 MiB working set**, including shared Windows DLL pages; driver memory is separate.
Idle CPU was zero during the sample. Figures vary with Windows activity.

The Stream Deck+ strip uses only Windows components (HID, performance counters, DXGI
and Windows Imaging Component). With a Deck attached, the installed build measured about
**7.9 MiB private committed memory** and **20 MiB working set** half a minute after starting.
In a test program running the same module, connecting cost about half a second of CPU, then
about 0.1% of one core. Without a Deck, the worker waits for a device change and samples nothing.

With the AutoHotkey block running and a Deck attached, the installed build measured
**9.5 MiB private committed memory**, a **24 MiB working set** and 10 threads about half a
minute after starting, with no CPU time over a 10-second idle sample. Before, Fancy used
7.3 MiB and the standalone AutoHotkey another 4.1 MiB.

On 9800x3d, three F3 round trips measured the tray process at **0.68 MiB of
private resident RAM** before the first switch and **1.14–1.15 MiB** after
switching back. The HTTPS helper used **1.58–1.67 MiB** while controlling
5800x3d and exited after each return. These figures are private working sets.

## Build and install

Fancy builds on Windows with MSYS2's UCRT64 GCC, CMake and Ninja. One-time setup:

```powershell
winget install --id MSYS2.MSYS2 --exact
C:\msys64\usr\bin\bash.exe -lc 'pacman -Syu --noconfirm'
C:\msys64\usr\bin\bash.exe -lc 'pacman -S --needed --noconfirm mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja'
```

Run the `pacman -Syu` line twice if the first run closes after updating its core packages.
Avoid WinLibs. Its default manifest carries the same language as Fancy's, so the linker keeps
both and prints `.rsrc merge failure: multiple non-default manifests`. MSYS2's default manifest
is language-neutral, which the linker drops in favour of Fancy's.

Build and run the unit tests from WSL:

```sh
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$(wslpath -w tools/build.ps1)"
```

From PowerShell in the repo, use `powershell -ExecutionPolicy Bypass -File tools\build.ps1`.
This PC's execution policy is `AllSigned` and the scripts are unsigned, so run every script in
`tools` this way. The bypass applies only to that one process.

`tools\build.ps1` builds into `%LOCALAPPDATA%\fancy-build` and then runs `ctest`. The sources
stay in WSL, but the build folder must be on a Windows drive, because Ninja links through
`cmd.exe`, which cannot work in a `\\wsl.localhost` folder. `-Config Debug` and `-Build <folder>`
override the defaults. Cross-compiling from Linux with `cmake/mingw.cmake` still works.

Exit Fancy, then run `tools\install.ps1` the same way. It installs from
`%LOCALAPPDATA%\fancy-build` to `%LOCALAPPDATA%\Fancy`, preserves an existing config, and
includes `AutoHotkey64.dll`, third-party notices and source. To relaunch through the existing sign-in task,
run `Start-ScheduledTask -TaskName Fancy` in an administrator PowerShell.

To configure startup again, run `tools\startup.ps1` in an administrator PowerShell. Add
`-Remove` to remove Fancy's sign-in task. This does not re-enable FanControl's startup task.
Fan control needs the signed PawnIO driver (`winget install --id namazso.PawnIO --exact`).
Fancy works with PawnIO 2.2.0.

## Checks

The Windows `switch_link` test exercises the local helper's startup, missing
pairing key, ordered multi-batch delivery, repeated shutdown and forced cleanup
of a stalled helper. Its test frames stay inside a temporary local process.

`tools\build.ps1` runs the unit tests after every build. The MSYS2 build (GCC 16, UCRT) has
passed them. The `ahk` test loads the real `AutoHotkey64.dll` with scripts that register no
hotkeys and send no keys. It checks reloading, error and warning reports with line numbers,
the restore after a bad edit, and `OnExit`. It also forces both races in AutoHotkey_H's
loader by delaying the DLL's own event calls, which makes it take about 15 seconds. The hardware checks recorded in this README used the earlier Ubuntu cross-build
(GCC 13, `msvcrt.dll`).

- `tools\smoke-test.ps1 -Directory <disposable build copy>` checks hotkeys, preset
  limits, config reload and tray behavior in dry run. `-Hardware` uses the real
  fans and requires an administrator PowerShell. Exit the running app first.
- `fancy_probe.exe` reads controller identity, control values and RPMs.
  `--test-presets` briefly tests the original 40/70, 60/80 and 100/100 settings,
  then restores and verifies the previous settings. Requires administrator access;
  do not run alongside Fancy.
- `tools\inspect-hs80.ps1` reads the wireless headset's auto-off timer without
  changing it. It needs no administrator access and can run alongside Fancy.

The original presets, restoration, and all eight main/numpad hotkey combinations
(with and without Shift) have been checked on this PC.
