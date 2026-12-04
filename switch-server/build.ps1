param([string]$Output = (Join-Path $PSScriptRoot 'build'))
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force $Output | Out-Null
$csc = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
& $csc /nologo /warnaserror+ /optimize+ /target:winexe /platform:x64 "/out:$Output\FancyInputSwitch.exe" /reference:System.ServiceProcess.dll (Join-Path $PSScriptRoot 'Receiver.cs') (Join-Path $PSScriptRoot 'Session.cs') (Join-Path $PSScriptRoot 'Desktop.cs')
if ($LASTEXITCODE) { throw 'Receiver build failed' }
