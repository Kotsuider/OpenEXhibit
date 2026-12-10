# Public repository contents

Published materials include engine/launcher sources, build configuration,
maintained tools, documentation, original icon artwork and license notices.
The opcode reference is standalone parameter and behavior documentation.

Game/translation files, original DLLs/EXEs, game fonts, saves, decompilations,
dumps, raw RLD inventories, personal paths/network reports, execution histories,
old checks, PSD files and generated APK/RPM/EXE files are not published.
`research/`, `INS/`, `deps/`, `build*` and `artifacts/` are local directories.

English guides are in `docs/`; the preserved Russian version is in `Docs-ru/`.
Both language trees are included in source exports.

## Preparing a source package

```powershell
python tools/export_source.py --output artifacts/source/OpenEXhibit
```

The exporter uses an explicit list of public roots, excludes build/local
files, checks file extensions, and creates a SHA-256 manifest and ZIP beside
the output directory. A nonempty output is not overwritten. The command
performs no `git init`, commit, push or network operations.

`.gitignore` complements export filtering; it does not remove files already
in the Git index. Review `git status --short` and staged contents before the
first commit. On Linux, `android/gradlew` and
`packaging/sailfish/openexhibit-sailfish` require the executable bit.
The ZIP sets it; use `git update-index --chmod=+x` in Git if necessary.

Original project code is [MIT](../LICENSE). [Third-party licenses](../THIRD_PARTY.md)
remain separate. A static Windows EXE needs a separate dependency license
bundle; the source ZIP is not a binary release.
