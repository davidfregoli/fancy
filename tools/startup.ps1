#Requires -RunAsAdministrator
param([switch]$Remove)
$ErrorActionPreference = 'Stop'
$directory = Join-Path $env:LOCALAPPDATA 'Fancy'
$exe = Join-Path $directory 'fancy.exe'
$existing = Get-ScheduledTask -TaskName 'Fancy' -TaskPath '\' -ErrorAction SilentlyContinue
if ($existing -and ($existing.Actions.Count -ne 1 -or $existing.Actions.Execute -ne $exe)) {
    throw 'A different task named Fancy already exists; leaving it unchanged.'
}
if ($Remove) {
    if ($existing) { Unregister-ScheduledTask -TaskName 'Fancy' -TaskPath '\' -Confirm:$false }
    Write-Output 'Fancy automatic startup removed.'
    return
}
if (!(Test-Path -LiteralPath $exe)) { throw "Fancy is not installed at $exe" }

$identity = [Security.Principal.WindowsIdentity]::GetCurrent()
$action = New-ScheduledTaskAction -Execute $exe -WorkingDirectory $directory
$trigger = New-ScheduledTaskTrigger -AtLogOn -User $identity.Name
$trigger.Delay = 'PT10S'
$principal = New-ScheduledTaskPrincipal -UserId $identity.User.Value -LogonType Interactive -RunLevel Highest
$settings = New-ScheduledTaskSettingsSet -StartWhenAvailable -MultipleInstances IgnoreNew `
    -ExecutionTimeLimit ([TimeSpan]::Zero) -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries `
    -DisallowHardTerminate
Register-ScheduledTask -TaskName 'Fancy' -TaskPath '\' -Action $action -Trigger $trigger `
    -Principal $principal -Settings $settings -Description 'Start Fancy fan presets in David''s tray at sign-in.' -Force | Out-Null

# Retire the exact FanControl startup entry this installation replaces.
$legacy = Get-ScheduledTask -TaskName 'FanControl' -TaskPath '\' -ErrorAction SilentlyContinue
if ($legacy -and $legacy.Settings.Enabled -and $legacy.Actions.Count -eq 1 -and
    $legacy.Actions.Execute -in @('FanControl', 'FanControl.exe') -and
    $legacy.Actions.WorkingDirectory.TrimEnd('\') -eq 'C:\Users\david\Downloads\FanControl_273_net_10_0') {
    $backup = Join-Path $directory 'FanControl-startup-backup.xml'
    if (!(Test-Path -LiteralPath $backup)) {
        Export-ScheduledTask -TaskName 'FanControl' -TaskPath '\' | Set-Content -LiteralPath $backup -Encoding Unicode
    }
    Disable-ScheduledTask -TaskName 'FanControl' -TaskPath '\' | Out-Null
    Write-Output 'Old FanControl startup disabled; its task definition is backed up beside Fancy.'
}
Write-Output 'Fancy starts 10 seconds after this user signs in, elevated and without a recurring UAC prompt.'
