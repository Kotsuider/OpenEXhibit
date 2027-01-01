# OpenEXhibit documentation

[Russian documentation](../Docs-ru/README.md)

- [Windows debug bridge and capture](DEBUG_BRIDGE.md)

## User guides

- [Configuration, translations, encodings and fonts](CONFIGURATION.md)
- [Save modes](SAVES.md)
- [Playable games](../README.md#playable-games)
- [Compatibility and limitations](COMPATIBILITY.md)
- [Android launcher and covers](ANDROID_LAUNCHER.md)

## Building

- [Windows / VS Code / MSYS2](build/WINDOWS.md)
- [Linux](build/LINUX.md)
- [Android](build/ANDROID.md)
- [SailfishOS](build/SAILFISH.md)

[GitHub Actions](https://github.com/Kotsuider/OpenEXhibit/actions/workflows/build.yml)
builds a Windows x64 EXE, an Android arm64 debug APK, and a SailfishOS aarch64 RPM.
Download the packages from the run's **Artifacts** section. Successful pushes
to `main` also publish a [pre-release](https://github.com/Kotsuider/OpenEXhibit/releases)
with checksums and Windows relinking materials. Its APK uses the CI debug key.

## Development

- [Architecture and directory layout](ARCHITECTURE.md)
- [Resource formats](FORMATS.md)
- [Tools](TOOLS.md)
- [Public repository contents](REPOSITORY.md)
- [Contribution guidelines](../CONTRIBUTING.md)

## Opcode reference

The [dedicated reference](opcodes/README.md) lists opcodes in numeric order,
known record forms, parameters, shared algorithms and limitations.
[Instruction format](opcodes/FORMAT.md) explains the descriptor, versions,
integer/string arguments and CSV field order. The reference is usable without
game files or original binaries. Execution reports, verification scenarios
and histories of user observations are not part of this reference.
