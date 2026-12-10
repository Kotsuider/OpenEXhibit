# Android

Лаунчер — Jetpack Compose, движок — общий C++/SDL2. Текущая конфигурация:
Android 9+/API28, arm64-v8a; compile/target SDK35.

| Инструмент | Версия в проекте |
|---|---|
| JDK | 17 |
| Gradle wrapper | 8.10.2 |
| Android Gradle Plugin | 8.7.3 |
| Kotlin / Compose compiler | 2.1.0 |
| Android Build Tools | 35.0.0 |
| NDK | 27.2.12479018 |
| Android CMake | 3.22.1 |

Установите Git, Python 3.10+, JDK17, Android SDK command-line tools и компоненты
`platforms;android-35`, `build-tools;35.0.0`, `ndk;27.2.12479018`, `cmake;3.22.1`.
Сборка скачивает зависимости Gradle и закреплённые исходники библиотек.

## Windows

```powershell
.\tools\build_android.ps1 -Sdk "C:\Android\Sdk" -JavaHome "C:\Java\jdk-17"
```

`prepare_android.py` получает SDL2/SDL_ttf/SDL_mixer/FreeType по закреплённым
Git commit, применяет GLES2 cache-патч и копирует лицензионные уведомления.
Неожиданные локальные изменения или другая ревизия приводят к остановке;
зависимости лежат в `deps/android` и не публикуются.

Скрипт собирает debug APK и проверяет подпись; приложение не запускается,
устройство и ADB для сборки не нужны. Результат лежит в `artifacts/android`.
Debug APK не является подписанным пользовательским ключом release-пакетом.

## Linux / Android Studio

```sh
export JAVA_HOME=/path/to/jdk-17
export ANDROID_HOME=/path/to/Android/Sdk
python3 tools/prepare_android.py
chmod +x android/gradlew
cd android
./gradlew assembleDebug --max-workers=4
```

В Android Studio открывайте `android/` после подготовки зависимостей.
Результат Gradle — `android/app/build/outputs/apk/debug/app-debug.apk`.

Обязательный [SDL GLES2 patch](../../packaging/android/SDL_PATCHES.md)
проверяется CMake до компиляции; не заменяйте SDL произвольной ревизией без
повторного разбора. CMake включает flexible 16 KiB page sizes, APK использует
современную упаковку native-библиотек. Архитектуры, кроме arm64, не объявлены.

После установки пользователь распаковывает собственную игру и выбирает
папку в [лаунчере](../ANDROID_LAUNCHER.md). Игра, перевод и ПК-профиль
в APK не включаются.
