param([string]$MsysRoot = 'C:\msys64', [switch]$Static, [switch]$DebugBridge)
$ErrorActionPreference = 'Stop'
$env:PATH = (Join-Path $MsysRoot 'ucrt64\bin') + ';' + $env:PATH
$buildName = if ($Static) { 'build-windows-static' } else { 'build-msys2' }
$bridgeOption = if ($DebugBridge) { 'ON' } else { 'OFF' }
if ($DebugBridge) { $buildName += '-bridge' }
$build = Join-Path $PSScriptRoot $buildName
$staticOption = if ($Static) { 'ON' } else { 'OFF' }
cmake -S $PSScriptRoot -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DOPENEXHIBIT_STATIC_WINDOWS=$staticOption" "-DOPENEXHIBIT_DEBUG_BRIDGE=$bridgeOption" -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
if ($LASTEXITCODE) { throw 'CMake configuration failed' }
cmake --build $build --target OpenEXhibit --parallel 4
if ($LASTEXITCODE) { throw 'Build failed' }

if ($Static) {
    & (Join-Path $PSScriptRoot 'tools/verify_windows_imports.ps1') -Executable (Join-Path $build 'OpenEXhibit.exe') -MsysRoot $MsysRoot
    $output = Join-Path $PSScriptRoot 'artifacts/windows/standalone'
    if ($DebugBridge) { $output = Join-Path $PSScriptRoot 'artifacts/windows/bridge' }
    New-Item -ItemType Directory -Force $output | Out-Null
    Copy-Item -LiteralPath (Join-Path $build 'OpenEXhibit.exe') -Destination $output
    Write-Host "Standalone EXE: $output\OpenEXhibit.exe"
}
