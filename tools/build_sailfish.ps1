param(
    [string]$SdkRoot = 'C:\SailfishOS',
    [string]$Target = 'SailfishOS-5.0.0.62-aarch64',
    [string]$Stage = "$env:USERPROFILE\OpenEXhibit-Sailfish-5.0",
    [string]$Bash = 'C:\msys64\usr\bin\bash.exe'
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$stageRoot = [IO.Path]::GetFullPath($Stage)
if ($stageRoot -eq [IO.Path]::GetFullPath($repo)) { throw 'SDK staging directory must be separate from the checkout.' }
New-Item -ItemType Directory -Force -Path $stageRoot | Out-Null
foreach ($name in @('src','include','rpm','packaging')) {
    $dest = Join-Path $stageRoot $name
    New-Item -ItemType Directory -Force -Path $dest | Out-Null
    Copy-Item -Path (Join-Path $repo "$name\*") -Destination $dest -Recurse -Force
}
Copy-Item -LiteralPath (Join-Path $repo 'CMakeLists.txt') -Destination $stageRoot -Force
New-Item -ItemType Directory -Force -Path (Join-Path $stageRoot 'tools') | Out-Null
Copy-Item -LiteralPath (Join-Path $repo 'tools/dump_gyu.cpp') -Destination (Join-Path $stageRoot 'tools') -Force
# Normalize text inputs only: packaging also contains binary PNG icon assets.
$utf8 = New-Object Text.UTF8Encoding($false)
foreach ($name in @('src','include','rpm','packaging')) {
    Get-ChildItem -LiteralPath (Join-Path $stageRoot $name) -Recurse -File | ForEach-Object {
        $stagedFile = $_
        if ($stagedFile.Extension -notin @('.cpp','.h','.hpp','.spec','.desktop','.svg','.txt','.sh') -and $stagedFile.Name -ne 'openexhibit-sailfish') { return }
        $original = [IO.File]::ReadAllText($stagedFile.FullName)
        $contents = $original.Replace("`r`n","`n")
        if ($contents -cne $original) {
            [IO.File]::WriteAllText($stagedFile.FullName,$contents,$utf8)
        }
        # LF conversion changes bytes, not the source revision. Preserve its
        # timestamp so unchanged headers do not force a full cross-build.
        $relative = $stagedFile.FullName.Substring($stageRoot.Length).TrimStart([char[]]'\/')
        $sourceFile = Get-Item -LiteralPath (Join-Path $repo $relative)
        $stagedFile.LastWriteTimeUtc = $sourceFile.LastWriteTimeUtc
    }
}
function ShellQuote([string]$value) {
    $q = [string][char]39
    $escapedQuote = $q + [char]34 + $q + [char]34 + $q
    return $q + $value.Replace($q,$escapedQuote) + $q
}
$stagePath = $stageRoot.Replace('\','/')
$sdkPath = (Join-Path $SdkRoot 'bin/sfdk').Replace('\','/')
# sfdk accepts Windows paths under the MSYS2 shell. No persistent SDK config changes.
$command = 'cd ' + (ShellQuote $stagePath) + ' && ' + (ShellQuote $sdkPath) + ' --no-session -c ' + (ShellQuote "target=$Target")
& $Bash -lc ($command + ' build-init')
if ($LASTEXITCODE -ne 0) { throw 'sfdk build-init failed' }
& $Bash -lc ($command + ' build -j 1')
if ($LASTEXITCODE -ne 0) { throw 'sfdk build failed' }
