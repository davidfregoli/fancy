param(
    [string]$Build = (Join-Path $env:LOCALAPPDATA 'fancy-build'),
    [string]$Destination = (Join-Path $env:LOCALAPPDATA 'Fancy')
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot
if (Get-Process fancy -ErrorAction SilentlyContinue) { throw 'Exit Fancy from its tray menu before installing.' }
foreach ($name in @('fancy.exe', 'fancy-switch.exe', 'LpcIO.bin', 'AutoHotkey64.dll', 'fancy.cfg')) {
    if (!(Test-Path (Join-Path $Build $name))) { throw "Build file missing: $name" }
}
New-Item -ItemType Directory -Force $Destination | Out-Null
Copy-Item (Join-Path $Build 'fancy-switch.exe') $Destination -Force
Copy-Item (Join-Path $Build 'fancy.exe') $Destination -Force
Copy-Item (Join-Path $Build 'LpcIO.bin') $Destination -Force
Copy-Item (Join-Path $Build 'AutoHotkey64.dll') $Destination -Force
if (!(Test-Path (Join-Path $Destination 'fancy.cfg'))) { Copy-Item (Join-Path $Build 'fancy.cfg') $Destination }
Copy-Item (Join-Path $repo 'README.md') $Destination -Force
Copy-Item (Join-Path $repo 'third_party') $Destination -Recurse -Force
# Include the adapted MPL backend's source in the local distribution as well.
$source = Join-Path $Destination 'source'
New-Item -ItemType Directory -Force $source | Out-Null
Copy-Item (Join-Path $repo 'src') $source -Recurse -Force
Copy-Item (Join-Path $repo 'cmake') $source -Recurse -Force
Copy-Item (Join-Path $repo 'tests') $source -Recurse -Force
Copy-Item (Join-Path $repo 'CMakeLists.txt') $source -Force
Copy-Item (Join-Path $repo 'fancy.cfg') $source -Force
Copy-Item (Join-Path $repo 'third_party') $source -Recurse -Force
Write-Output "Installed in $Destination. Existing fancy.cfg preserved."
Write-Output 'Launch fancy.exe; Windows requests administrator access for the motherboard driver.'
