param([string]$Directory = 'C:\Temp\fancy-test', [switch]$Hardware)
$ErrorActionPreference = 'Stop'
Add-Type @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class FancyTest {
 [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindow(string cls, IntPtr title);
 [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetWindowText(IntPtr hwnd, StringBuilder text, int size);
 [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr hwnd, uint msg, IntPtr w, IntPtr l);
 [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
 [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern short VkKeyScan(char c);
 [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr hwnd, uint msg, IntPtr w, IntPtr l);
 [DllImport("user32.dll")] public static extern int GetMenuItemCount(IntPtr menu);
 [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetMenuString(IntPtr menu, uint item, StringBuilder text, int size, uint flags);
}
'@
function Title {
 $s = New-Object Text.StringBuilder 256
 [void][FancyTest]::GetWindowText($script:window, $s, 256)
 return $s.ToString()
}
function Expect([string]$text, [bool]$present = $true) {
 $deadline = [DateTime]::UtcNow.AddSeconds(6)
 do { $value = Title; if ($value.Contains($text) -eq $present) { return }; Start-Sleep -Milliseconds 100 } while ([DateTime]::UtcNow -lt $deadline)
 throw "Expected '$text' to be $(if ($present) { 'present' } else { 'absent' }), got '$value'"
}
function Key([byte]$vk, [bool]$shift = $false) {
 [FancyTest]::keybd_event(0x11,0,0,[UIntPtr]::Zero)
 [FancyTest]::keybd_event(0x12,0,0,[UIntPtr]::Zero)
 if ($shift) { [FancyTest]::keybd_event(0x10,0,0,[UIntPtr]::Zero) }
 [FancyTest]::keybd_event($vk,0,0,[UIntPtr]::Zero)
 [FancyTest]::keybd_event($vk,0,2,[UIntPtr]::Zero)
 if ($shift) { [FancyTest]::keybd_event(0x10,0,2,[UIntPtr]::Zero) }
 [FancyTest]::keybd_event(0x12,0,2,[UIntPtr]::Zero)
 [FancyTest]::keybd_event(0x11,0,2,[UIntPtr]::Zero)
 Start-Sleep -Milliseconds 150
}
$config = Join-Path $Directory 'fancy.cfg'
$original = [IO.File]::ReadAllBytes($config)
$arguments = @{ FilePath = (Join-Path $Directory 'fancy.exe'); PassThru = $true }
if (!$Hardware) { $arguments.ArgumentList = '--dry-run' }
$p = Start-Process @arguments
try {
 $deadline = [DateTime]::UtcNow.AddSeconds(15)
 do {
  $script:window = [FancyTest]::FindWindow('Fancy.FanPresets.1', [IntPtr]::Zero)
  if ($window -ne [IntPtr]::Zero) { break }
  Start-Sleep -Milliseconds 100
 } while ([DateTime]::UtcNow -lt $deadline)
 if ($window -eq [IntPtr]::Zero) { throw 'No hidden Fancy window found' }
 Expect '40_70'
 # Double-clicking the tray icon switches the headset click to Ctrl+` and back.
 Expect 'HS80 click' $false
 [void][FancyTest]::PostMessage($window, 0x8001, [IntPtr]::Zero, [IntPtr]0x0203)
 Expect 'HS80 click: Ctrl+`'
 [void][FancyTest]::PostMessage($window, 0x8001, [IntPtr]::Zero, [IntPtr]0x0203)
 Expect 'HS80 click' $false
 Key 0x6b; Expect '50_75'
 Key 0x6b; Expect '60_80'
 Key 0x6b; Expect '80_90'
 Key 0x6b; Expect '100%'
 Key 0x6b; Expect '100%'
 Key 0x6d; Expect '80_90'
 Key 0x6d; Expect '60_80'
 Key 0x6d; Expect '50_75'
 Key 0x6d; Expect '40_70'
 Key 0x6d; Expect '40_70'
 $plus = [FancyTest]::VkKeyScan('+')
 $minus = [FancyTest]::VkKeyScan('-')
 # Regression: the physical +/= key must work with precisely Ctrl+Alt.
 # The original test only sent the shifted character and missed this bug.
 Key ([byte]($plus -band 255)); Expect '50_75'
 Key ([byte]($minus -band 255)); Expect '40_70'
 # Also support users who hold Shift to type the + character.
 Key ([byte]($plus -band 255)) (($plus -band 256) -ne 0); Expect '50_75'
 Key ([byte]($minus -band 255)) (($minus -band 256) -ne 0); Expect '40_70'
 # Shift is optional for both directions, on both keyboard sections.
 Key ([byte]($plus -band 255)) $true; Expect '50_75'
 Key ([byte]($minus -band 255)) $true; Expect '40_70'
 Key 0x6b $true; Expect '50_75'
 Key 0x6d $true; Expect '40_70'
 Key 0x6b; Expect '50_75'
 Key 0x6b; Expect '60_80'
 $text = [Text.Encoding]::UTF8.GetString($original)
 [IO.File]::WriteAllText($config, $text.Replace('60,80','65,85'))
 Expect '65%'
 [IO.File]::WriteAllText($config, $text.Replace('60,80','101,85'))
 Start-Sleep -Milliseconds 900
 Expect '65%'
 [IO.File]::WriteAllBytes($config, $original)
 Expect '60%'
 # Exercise the tray context-menu handler and inspect its actual menu resource.
 [void][FancyTest]::PostMessage($window, 0x8001, [IntPtr]::Zero, [IntPtr]0x007b)
 Start-Sleep -Milliseconds 300
 $popup = [FancyTest]::FindWindow('#32768', [IntPtr]::Zero)
 if ($popup -eq [IntPtr]::Zero) { throw 'Tray menu not shown' }
 $menu = [FancyTest]::SendMessage($popup, 0x01e1, [IntPtr]::Zero, [IntPtr]::Zero)
 if ([FancyTest]::GetMenuItemCount($menu) -ne 2) { throw 'Tray menu must contain exactly two items' }
 $labels = @()
 foreach ($i in 0..1) {
  $s = New-Object Text.StringBuilder 64
  [void][FancyTest]::GetMenuString($menu, $i, $s, 64, 0x400)
  $labels += $s.ToString()
 }
 if (($labels -join ',') -ne 'Edit,Exit') { throw "Unexpected tray menu: $labels" }
 [FancyTest]::keybd_event(0x1b,0,0,[UIntPtr]::Zero)
 [FancyTest]::keybd_event(0x1b,0,2,[UIntPtr]::Zero)
 $p.Refresh(); $cpu = $p.TotalProcessorTime.TotalMilliseconds
 Start-Sleep -Seconds 2
 $p.Refresh()
 [ordered]@{ result='passed'; title=(Title); menu=$labels; workingSetBytes=$p.WorkingSet64; privateBytes=$p.PrivateMemorySize64; threads=$p.Threads.Count; idleCpuMilliseconds=($p.TotalProcessorTime.TotalMilliseconds-$cpu) } | ConvertTo-Json
} catch {
 Write-Host $_
 throw
} finally {
 [IO.File]::WriteAllBytes($config, $original)
 if ($window -ne [IntPtr]::Zero) { [void][FancyTest]::PostMessage($window, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero) }
 if (!$p.WaitForExit(10000)) { throw 'Fancy did not shut down cleanly' }
}
