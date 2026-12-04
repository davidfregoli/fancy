# Builds Fancy and runs its tests with MSYS2's UCRT64 toolchain (GCC, CMake, Ninja).
# The build folder must be on a Windows drive: Ninja links through cmd.exe, which cannot
# use a \\wsl.localhost path as its working directory. The sources can stay in WSL.
param(
    [string]$Build = (Join-Path $env:LOCALAPPDATA 'fancy-build'),
    [string]$Toolchain = 'C:\msys64\ucrt64\bin',
    [ValidateSet('MinSizeRel', 'Release', 'RelWithDebInfo', 'Debug')][string]$Config = 'MinSizeRel'
)
$ErrorActionPreference = 'Stop'
foreach ($tool in 'gcc', 'windres', 'cmake', 'ninja') {
    if (!(Test-Path (Join-Path $Toolchain "$tool.exe"))) {
        throw "$tool.exe not found in $Toolchain. Install MSYS2 (winget install MSYS2.MSYS2), then run in its shell: " +
            'pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja'
    }
}
$env:Path = "$Toolchain;$env:Path"
$repo = Split-Path $PSScriptRoot
$Build = [IO.Path]::GetFullPath($Build)
cmake -S $repo -B $Build -G Ninja -DCMAKE_C_COMPILER=gcc "-DCMAKE_BUILD_TYPE=$Config"
if ($LASTEXITCODE) { throw 'CMake configuration failed' }
cmake --build $Build
if ($LASTEXITCODE) { throw 'Build failed' }
ctest --test-dir $Build --output-on-failure
if ($LASTEXITCODE) { throw 'Tests failed' }
Write-Output "Built in $Build. Exit Fancy, then run tools\install.ps1 to install."
