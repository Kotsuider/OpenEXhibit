param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [string]$MsysRoot = 'C:\msys64'
)
$ErrorActionPreference = 'Stop'
$objdump = Join-Path $MsysRoot 'ucrt64/bin/objdump.exe'
$lines = & $objdump -p $Executable
if ($LASTEXITCODE) { throw 'Cannot inspect EXE imports' }
$imports = @($lines | Select-String 'DLL Name:\s*(.+)' | ForEach-Object { $_.Matches[0].Groups[1].Value.Trim() })
if (!$imports.Count) { throw 'No PE imports found' }
# Only Windows OS DLLs are allowed; never accept arbitrary files on PATH.
$allowed = '^(api-ms-win-.*|ext-ms-win-.*|kernel32|user32|gdi32|winmm|imm32|ole32|oleaut32|version|advapi32|setupapi|shell32|dinput8|dsound|dxgi|d3d11|d3d9|dxguid|uuid|ws2_32|shlwapi|usp10|rpcrt4|dwrite|comdlg32|comctl32|msvcrt|ucrtbase|ntdll|bcrypt|crypt32|secur32|hid|winspool)\.dll$'
$unexpected = @($imports | Where-Object { $_ -notmatch $allowed })
$imports | ForEach-Object { Write-Host "Import: $_" }
if ($unexpected.Count) { throw "Non-system DLL imports: $($unexpected -join ', ')" }
Write-Host 'PE import check passed: Windows system DLLs only (game not launched).'
