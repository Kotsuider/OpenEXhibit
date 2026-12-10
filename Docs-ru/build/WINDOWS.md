# Windows: VS Code и MSYS2 UCRT64

Рабочий toolchain — 64-битный MSYS2 UCRT64: GCC, CMake, Ninja, pkg-config.
VS Code служит редактором; отдельная Microsoft Visual Studio для этой сборки
не требуется. Все библиотеки должны относиться к одной архитектуре и UCRT64.

## Зависимости

В терминале **MSYS2 UCRT64**:

```sh
pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-pkgconf mingw-w64-ucrt-x86_64-SDL2 mingw-w64-ucrt-x86_64-SDL2_ttf mingw-w64-ucrt-x86_64-SDL2_mixer
```

Для Python-инструментов нужен Python 3.10+; Pillow нужен для полноценного
PNG-конвертера, но не для компиляции движка. Декомпиляции и игра сборке не нужны.

## Сборка из PowerShell

Откройте корень проекта:

```powershell
.\build_msys2.ps1 -Static
```

Путь MSYS2 по умолчанию `C:\msys64`; другой задаётся `-MsysRoot`.
Скрипт добавляет UCRT64 в PATH только текущего процесса, конфигурирует Release,
собирает target OpenEXhibit и проверяет таблицу PE-импортов через objdump.
Игра не запускается. Результат:

`artifacts/windows/standalone/OpenEXhibit.exe`

SDL2, SDL2_ttf, SDL2_mixer и зависимости, необходимые для Clear OGG/WAV,
включены в EXE. Системные DLL Windows/UCRT и драйверы по-прежнему нужны.
В MSYS2 SDL_mixer имеется опциональный FluidSynth MIDI backend, который
динамически загружает собственную DLL; автономность Clear не означает
автономность этого неиспользуемого MIDI backend.

Для обычной динамической сборки:

```powershell
.\build_msys2.ps1
```

Она использует `build-msys2/OpenEXhibit.exe`; рядом с программой или в PATH
должны находиться SDL и транзитивные DLL того же UCRT64 toolchain.
Статическая сборка хранится отдельно в `build-windows-static`.
Старые DLL в каталоге игры автоматически не удаляются.

## VS Code

Откройте [OpenEXhibit.code-workspace](../../OpenEXhibit.code-workspace).
Рекомендуются расширения Microsoft C/C++ и CMake Tools.
**Ctrl+Shift+B** вызывает `OpenEXhibit: standalone EXE`; вторую задачу
`OpenEXhibit: DLL build` можно выбрать через Run Build Task.
IntelliSense использует `build-windows-static/compile_commands.json` после
первой сборки. При нестандартном MSYS2 поменяйте compilerPath локально.

## Ручная конфигурация CMake

```powershell
$env:PATH = 'C:\msys64\ucrt64\bin;' + $env:PATH
cmake -S . -B build-windows-static -G Ninja -DCMAKE_BUILD_TYPE=Release -DOPENEXHIBIT_STATIC_WINDOWS=ON
cmake --build build-windows-static --target OpenEXhibit --parallel 4
```

Эти команды не копируют результат в artifacts. `OPENEXHIBIT_BUILD_TOOLS=ON`
дополнительно объявляет target `dump_gyu`, который собирается отдельно.
Статический режим поддержан только MinGW. Подготовка бинарного релиза требует
уведомлений и материалов по лицензиям зависимостей: [THIRD_PARTY.md](../../THIRD_PARTY.md).
