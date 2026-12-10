# SailfishOS

The experimental SDL2 port shares the interpreter and decoders, adding
fullscreen, touch input, output rotation and a desktop icon. The current RPM
configuration targets aarch64. The SDK target must match the actual SailfishOS
version; a connected phone is not required for compilation.

Required: Sailfish SDK / sfdk, a configured Build Engine, and a target with
SDL2 >=2.0.18, SDL2_ttf >=2.20, SDL2_mixer development packages, CMake and C++17.
Dependencies are listed in [rpm/openexhibit.spec](../../rpm/openexhibit.spec).

On Windows with the SDK and MSYS2 installed:

```powershell
.\tools\build_sailfish.ps1 -SdkRoot C:\SailfishOS -Target SailfishOS-5.0.0.62-aarch64
```

`-Stage` selects a separate SDK staging directory; `-Bash` selects MSYS2 bash.
The script copies required sources, normalizes text inputs to LF, and runs
`sfdk build-init` followed by `sfdk build`. The spec builds only OpenEXhibit
and installs the executable, launcher, desktop file and icons into the RPM.
Packages are placed in the SDK staging/build output; installation is separate.
Do not use the staging directory for game resources.

Equivalent CMake configuration inside a suitable target:

```sh
cmake -S . -B build-sailfish -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -DOPENEXHIBIT_SAILFISH=ON
cmake --build build-sailfish --target OpenEXhibit --parallel 1
```

Game files are separate. The desktop launcher defaults to `$HOME/Games/Clear`;
`OPENEXHIBIT_GAME_DIR` selects another path. The default profile is
`$HOME/.local/share/openexhibit/Clear`. Fonts and resource filename case must
suit Linux. Repository tools contain no device addresses, passwords or keys;
network connection and RPM installation are outside the build procedure.
