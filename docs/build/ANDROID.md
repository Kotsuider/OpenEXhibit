# Android

The launcher uses Jetpack Compose; the engine uses shared C++/SDL2 code.
Current configuration: Android 9+/API28, arm64-v8a, compile/target SDK 35.

| Tool | Project version |
|---|---|
| JDK | 17 |
| Gradle wrapper | 8.10.2 |
| Android Gradle Plugin | 8.7.3 |
| Kotlin / Compose compiler | 2.1.0 |
| Android Build Tools | 35.0.0 |
| NDK | 27.2.12479018 |
| Android CMake | 3.22.1 |

Install Git, Python 3.10+, JDK17, Android SDK command-line tools and components
`platforms;android-35`, `build-tools;35.0.0`, `ndk;27.2.12479018` and `cmake;3.22.1`.
The build downloads Gradle dependencies and pinned native library sources.

## Windows

```powershell
.\tools\build_android.ps1 -Sdk "C:\Android\Sdk" -JavaHome "C:\Java\jdk-17"
```

`prepare_android.py` fetches SDL2/SDL_ttf/SDL_mixer/FreeType at pinned Git
commits, applies the GLES2 cache patch and copies license notices.
Unexpected local changes or revisions stop preparation. Dependencies are
stored in `deps/android` and are not published with the project sources.

The script builds a debug APK and verifies its signature. It does not launch
the application; a device and ADB are not required. Output is in
`artifacts/android`. The debug APK is not a release package signed with your own key.

## Linux / Android Studio

```sh
export JAVA_HOME=/path/to/jdk-17
export ANDROID_HOME=/path/to/Android/Sdk
python3 tools/prepare_android.py
chmod +x android/gradlew
cd android
./gradlew assembleDebug --max-workers=4
```

Open `android/` in Android Studio after preparing dependencies.
Gradle output: `android/app/build/outputs/apk/debug/app-debug.apk`.

CMake verifies the required [SDL GLES2 patch](../../packaging/android/SDL_PATCHES.md)
before compiling. Do not substitute an arbitrary SDL revision without reviewing
it again. CMake enables flexible 16 KiB page sizes, and the APK uses modern
native-library packaging. Only arm64 is currently declared.

After installation, users unpack their own game and select its directory
in the [launcher](../ANDROID_LAUNCHER.md). The APK contains no game,
translation or desktop profile data.
