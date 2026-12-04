# Pipe the receiver's base64 pairing key into this script as the user running Fancy.
param([string]$Destination = (Join-Path $env:LOCALAPPDATA 'Fancy'))
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Security
$key = [Console]::ReadLine()
if (!$key -or [Convert]::FromBase64String($key).Length -ne 32) { throw 'Expected a 32-byte base64 pairing key on stdin.' }
$blob = [Security.Cryptography.ProtectedData]::Protect([Text.Encoding]::ASCII.GetBytes($key), $null, 'CurrentUser')
[IO.File]::WriteAllBytes((Join-Path $Destination 'input-switch.key'), $blob)
