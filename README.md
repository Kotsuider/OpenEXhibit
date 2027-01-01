# OpenEXhibit

[Russian](README.ru.md) · [Documentation](docs/README.md) · [Opcode reference](docs/opcodes/README.md)

OpenEXhibit is an independent, open-source implementation of the **Retouch / ExHIBIT** visual novel engine, written in C++17 with SDL2.
The current compatibility target is **Clear (2007)**. SDK 2011 behavior is
documented separately where it differs; universal compatibility with every
ExHIBIT game or engine revision is not claimed.

The project runs existing game scenarios and resources and adds configuration
options for translations, text rendering, saves and smoother graphics.
You must provide your own game files. Game assets, original binaries, fonts,
translations and saves are not included.

## Playable games

| Game | Compatibility | Current scope |
| --- | --- | --- |
| Clear (2007) | Full | Reference game for the engine. |
| Clear Crystal Stories | 80% | Playable. Some commands in this engine revision still need investigation. |
| Sorairo no Organ (空色の風琴, PC) | ~60% | Early scenes and choices are playable with converted RLD scripts. Full routes remain unverified. |

These ratings describe playability. See [compatibility notes](docs/COMPATIBILITY.md) for setup requirements and known limits.

## Features

- RLD scenario VM, registers, conditions, calls, dialogue and choices.
- Translation/resource overlays with configurable search priority.
- Explicit RLD encodings: UTF-8, CP932, GBK and GB18030, with per-file overrides;
  configurable character remapping for translations using custom fonts.
- Custom dialogue/backlog fonts and sizes; word wrapping and multi-page dialogue.
- GYU graphics, layered characters/UI, masks, camera transitions and DLT animation.
- Music, voice, sound effects and MPEG-1/MP2 video through the embedded decoder.
- Original-format save support, separate enhanced saves and quick snapshots;
  supported effect phases and dialogue pages can be restored by enhanced/quick saves.
- Optional smooth Rule transitions and continuous layer/fade animation.
- Windows desktop builds, an experimental SailfishOS port, and an Android
  Jetpack Compose launcher with a two-column library, covers and per-game profiles.

Implementation coverage varies by command, parameter version and save format.
See [compatibility limits](docs/COMPATIBILITY.md) and the [opcode reference](docs/opcodes/README.md).

## Build and run

On Windows, install the MSYS2 UCRT64 dependencies listed in
[Windows build instructions](docs/build/WINDOWS.md), then run:

```powershell
.\build_msys2.ps1 -Static
```

The result is `artifacts/windows/standalone/OpenEXhibit.exe`. The Clear code
paths use statically linked third-party libraries; Windows system DLLs remain
required. Open `OpenEXhibit.code-workspace` in VS Code and use **Ctrl+Shift+B**
to build the same target.

```powershell
.\artifacts\windows\standalone\OpenEXhibit.exe --game "D:\Games\Clear" --user-data "D:\VN-data\Clear"
```

Copy/adapt [OpenExHIBIT.ini](OpenExHIBIT.ini) into the game directory for optional
overrides. The original `ExHIBIT.ini` is loaded first. Do not overwrite an
existing translation configuration without merging its settings.

[Linux](docs/build/LINUX.md) · [Android](docs/build/ANDROID.md) · [SailfishOS](docs/build/SAILFISH.md)

## Documentation

- [Configuration and translation support](docs/CONFIGURATION.md)
- [Save modes](docs/SAVES.md)
- [Windows debug bridge, breakpoints and capture](docs/DEBUG_BRIDGE.md)
- [Project structure and ownership](docs/ARCHITECTURE.md)
- [Formats and opcode parameter order](docs/opcodes/FORMAT.md)
- [Contributing](CONTRIBUTING.md) and [publication layout](docs/REPOSITORY.md)

## License

Original project code and documentation are available under the [MIT License](LICENSE).
Third-party components retain their own licenses; see [THIRD_PARTY.md](THIRD_PARTY.md).
OpenEXhibit is an independent project. Original game/engine names and assets
remain with their respective rights holders.
