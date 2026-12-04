#Requires -RunAsAdministrator
param([Parameter(Mandatory)][ValidateRange(1,65535)][int]$Port,
      [string]$Build = (Join-Path $PSScriptRoot 'build'))
$ErrorActionPreference = 'Stop'
$name = 'FancyInputSwitch'
$exe = Join-Path $Build "$name.exe"
if (!(Test-Path -LiteralPath $exe)) { throw 'Build the receiver before installing it.' }
$folder = Join-Path $env:ProgramFiles $name
New-Item -ItemType Directory -Force $folder | Out-Null
$key = Join-Path $folder 'pairing.key'
if (!(Test-Path -LiteralPath $key)) {
    $acl = New-Object Security.AccessControl.FileSecurity
    $acl.SetAccessRuleProtection($true, $false)
    foreach ($sid in 'S-1-5-18','S-1-5-32-544') {
        $identity = [Security.Principal.SecurityIdentifier]::new($sid)
        $acl.AddAccessRule([Security.AccessControl.FileSystemAccessRule]::new($identity, 'FullControl', 'Allow'))
    }
    $rng = [Security.Cryptography.RandomNumberGenerator]::Create()
    $bytes = New-Object byte[] 32
    try { $rng.GetBytes($bytes) } finally { $rng.Dispose() }
    $stream = [IO.FileStream]::new($key, 'CreateNew', 'Write', 'None', 4096, 'None', $acl)
    try {
        $encoded = [Text.Encoding]::ASCII.GetBytes([Convert]::ToBase64String($bytes))
        $stream.Write($encoded, 0, $encoded.Length)
    } finally { $stream.Dispose() }
}
$service = Get-Service $name -ErrorAction SilentlyContinue
if ($service) { Stop-Service $name }
$installed = Join-Path $folder "$name.exe"
Copy-Item -LiteralPath $exe -Destination $installed -Force
$settings = 'HKLM:\SOFTWARE\FancyInputSwitch'
New-Item -Force $settings | Out-Null
New-ItemProperty $settings -Name Port -Value $Port -PropertyType DWord -Force | Out-Null
if (!$service) {
    New-Service -Name $name -DisplayName 'Fancy mouse and keyboard switch' -BinaryPathName ('"' + $installed + '"') -StartupType Automatic | Out-Null
}
Start-Service $name
Get-Service $name
