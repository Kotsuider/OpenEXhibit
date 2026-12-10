# Linux

Required: a C++17 compiler, CMake 3.16+, Ninja, pkg-config, and development
packages for SDL2 >=2.0.18, SDL2_ttf >=2.20 and SDL2_mixer. Threads and Iconv
are also required; on glibc systems Iconv is usually part of the system library.

Example Debian/Ubuntu package names:

```sh
sudo apt install build-essential cmake ninja-build pkg-config libsdl2-dev libsdl2-ttf-dev libsdl2-mixer-dev
cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux --target OpenEXhibit --parallel 4
./build-linux/OpenEXhibit --game /path/to/Clear --user-data /path/to/profile
```

Package names and minimum versions depend on the distribution. Linux desktop
shares the UNIX build path with Sailfish; this does not imply validation of
every distribution or window system.

Filenames are case-sensitive. The override file is named exactly
`OpenExHIBIT.ini`. A Windows-only font must be replaced with an available
file/family through [configuration](../CONFIGURATION.md).
Resources and profiles are selected explicitly and are not part of the build.
