# Tools

Tools run explicitly; preparation/build scripts do not launch the novel.
Python tools target Python 3.10+. External authoring dependencies are noted below.

| Tool | Purpose |
|---|---|
| `build_msys2.ps1` | Windows DLL/standalone builds |
| `tools/verify_windows_imports.ps1` | Static PE import check for the standalone EXE |
| `tools/build_android.ps1`, `prepare_android.py` | Pinned sources, SDL patch and APK build |
| `tools/build_sailfish.ps1` | SDK staging and RPM build through sfdk |
| `tools/render_android_icons.py`, `render_sailfish_icons.py` | Render original SVG icons; requires resvg-py |
| `tools/gyu_converter.py`, `gyu_converter.bat` | GYU ↔ PNG conversion |
| `tools/dump_gyu.cpp` | Optional C++ GYU dump utility; `dump_gyu` target with `OPENEXHIBIT_BUILD_TOOLS=ON` |
| `tools/update_opcode_index.py` | Regenerate the index from public catalog.json |
| `tools/check_docs.py` | Static Markdown link, reference-content and language inventory |
| `tools/export_source.py` | Allowlisted source tree, ZIP and SHA-256 manifest |

## GYU ↔ PNG

Install Pillow for PNG support: `python -m pip install Pillow`. The built-in
fallback does not replace Pillow's support for all PNG modes.

```sh
python tools/gyu_converter.py image.gyu image.png
python tools/gyu_converter.py unpack original-gyu exported-png
python tools/gyu_converter.py pack translated-png output-gyu -t original-gyu
```

Use the GYU template directory through `-t` to preserve the original format;
dimensions must match. Write to a separate output, not over originals.
A missing/unsuitable template is an error, not a reason to silently change
formats. Batch packing skips `*.alpha.png` files.

The converter preserves RGB and does not automatically make white palette
index255 transparent. Button coverage may be stored in a parent mask instead
of the button's GYU. An export that omits that relationship is not the final
UI appearance; translated text with a different shape may require editing
the parent mask as well.

Limitations: the converter does not implement every UNGYU/0x0800 or 32-bit
variant; runtime GyuLoader support is broader. PNG→GYU conversion does not
establish full equivalence for arbitrary source files.

One-off translation-specific scripts, legacy check generators and raw
disassembler inventories are outside the maintained public tools.
