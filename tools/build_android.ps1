param(
    [string]$Sdk = "$env:LOCALAPPDATA/Android/Sdk",
    [string]$JavaHome = $env:JAVA_HOME
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if (!$JavaHome -or !(Test-Path -LiteralPath "$JavaHome/bin/java.exe")) { throw 'Set JAVA_HOME to JDK 17 or pass -JavaHome.' }
$env:JAVA_HOME = $JavaHome
$env:ANDROID_HOME = $Sdk
foreach ($required in @('platforms/android-35/android.jar', 'build-tools/35.0.0/apksigner.bat', 'ndk/27.2.12479018/build/cmake/android.toolchain.cmake', 'cmake/3.22.1/bin/cmake.exe')) {
    if (!(Test-Path -LiteralPath (Join-Path $Sdk $required))) { throw "Install Android SDK component: $required" }
}
& python "$PSScriptRoot/prepare_android.py"
if ($LASTEXITCODE) { throw 'Dependency preparation failed' }
& "$root/android/gradlew.bat" -p "$root/android" assembleDebug --console=plain --max-workers=4
if ($LASTEXITCODE) { throw 'Android build failed' }
$out = "$root/artifacts/android"
New-Item -ItemType Directory -Force $out | Out-Null
$apk = "$out/openexhibit-0.1.0-android7-arm64-debug.apk"
Copy-Item -LiteralPath "$root/android/app/build/outputs/apk/debug/app-debug.apk" -Destination $apk -Force
& "$Sdk/build-tools/35.0.0/apksigner.bat" verify --verbose $apk
if ($LASTEXITCODE) { throw 'APK signature verification failed' }
Get-FileHash -LiteralPath $apk -Algorithm SHA256
