# Windows: VS Code and MSYS2 UCRT64

The working 64-bit toolchain is MSYS2 UCRT64: GCC, CMake, Ninja and pkg-config.
VS Code is the editor; Microsoft Visual Studio is not required for this build.
All libraries must use the same architecture and UCRT64 environment.

## Dependencies

In the **MSYS2 UCRT64** terminal:

```sh
pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-pkgconf mingw-w64-ucrt-x86_64-SDL2 mingw-w64-ucrt-x86_64-SDL2_ttf mingw-w64-ucrt-x86_64-SDL2_mixer
```

Python tools require Python 3.10+. Pillow is needed for full PNG converter
support, not engine compilation. Game files and decompilations are not build inputs.

## PowerShell build

From the project root:

```powershell
.\build_msys2.ps1 -Static
```

MSYS2 defaults to `C:\msys64`; override it with `-MsysRoot`.
The script prepends UCRT64 to the current process's PATH, configures Release,
builds OpenEXhibit and checks PE imports using objdump. It does not launch the game.
Output:

`artifacts/windows/standalone/OpenEXhibit.exe`

SDL2, SDL2_ttf, SDL2_mixer and the dependencies required by Clear's OGG/WAV
paths are linked into the EXE. Windows/UCRT system DLLs and drivers are still
required. MSYS2 SDL_mixer includes an optional FluidSynth MIDI backend that
loads its own DLL dynamically; Clear's standalone support does not make
that unused MIDI backend self-contained.

For an ordinary dynamic build:

```powershell
.\build_msys2.ps1
```

Output is `build-msys2/OpenEXhibit.exe`. SDL and transitive DLLs from the same
UCRT64 toolchain must be beside the program or on PATH. The static build uses
`build-windows-static`. Existing DLLs in game directories are not removed automatically.

## VS Code

Open [OpenEXhibit.code-workspace](../../OpenEXhibit.code-workspace).
Microsoft C/C++ and CMake Tools are recommended.
**Ctrl+Shift+B** runs `OpenEXhibit: standalone EXE`; select
`OpenEXhibit: DLL build` through Run Build Task for the other variant.
After the first build, IntelliSense uses
`build-windows-static/compile_commands.json`. Adjust compilerPath locally
if MSYS2 is installed elsewhere.

## Direct CMake configuration

```powershell
$env:PATH = 'C:\msys64\ucrt64\bin;' + $env:PATH
cmake -S . -B build-windows-static -G Ninja -DCMAKE_BUILD_TYPE=Release -DOPENEXHIBIT_STATIC_WINDOWS=ON
cmake --build build-windows-static --target OpenEXhibit --parallel 4
```

These commands do not copy the result into artifacts.
`OPENEXHIBIT_BUILD_TOOLS=ON` also declares the separately built `dump_gyu` target.
Static mode requires MinGW. A binary release needs the applicable dependency
notices and licensing materials: [THIRD_PARTY.md](../../THIRD_PARTY.md).
