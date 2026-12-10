# Resource formats

Decoder implementations are the source of truth when updating this overview.
Game resources, translation samples and original binaries are not published.

## RLD

An instruction container with a 16-byte `00 44 4C 52` header, int32 arguments
and NUL-terminated strings. See [FORMAT.md](opcodes/FORMAT.md) for the full
layout and field order. Decoder: [rld_script.cpp](../src/rld_script.cpp).

## GYU

The header starts with ASCII `GYU` followed by `1A`. The supported header
structure occupies 36 bytes:

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | Signature `47 59 55 1A` |
| 4 | 2 | Flags |
| 6 | 2 | Type / compression method |
| 8 | 4 | RGB stream shuffle seed |
| 12 | 4 | Encoded pixel depth |
| 16 | 4 | Width |
| 20 | 4 | Height |
| 24 | 4 | Stored RGB stream length |
| 28 | 4 | Alpha stream length |
| 32 | 4 | Palette entry count |

The palette and streams follow the header; pixel rows are four-byte aligned.
Loader branches include raw/LZSS/UNGYU and seed-driven shuffling. Decoded output
is RGBA; indexed images also retain indices/palettes. The converter supports
fewer variants than the runtime. Decoder: [gyu_loader.cpp](../src/gyu_loader.cpp).

White palette entries may be real outlines, not transparency. UI coverage
often comes from a separate parent image using Def geometry, replacing rather
than multiplying the local mask. Exporting must not automatically remove
all white pixels. See [tools](TOOLS.md).

## DLT

Delta animation contains a base image, pixel/palette changes, timing and
control flags/instructions. A frame depends on earlier state; seeking requires
restoring the base and preceding delta chain. Looping is defined by the
resource/command, not forced on every animation. Slots and destination surfaces
belong to scene graphics state.
[Mechanism](opcodes/mechanisms/dlt.md), [queues](opcodes/mechanisms/dlt-queues.md),
[delta_animation.cpp](../src/delta_animation.cpp).

## Audio, video and saves

Clear uses OGG music and WAV/supported mixer formats for effects and voice.
Video is MPEG-1/MP2 through [pl_mpeg.h](../include/pl_mpeg.h); this path does not
require external ffmpeg. Renaming or converting a file to WebM/MP4 does not
make that format supported.

Native FCReg/FCStrReg, slot metadata, enhanced saves and quick snapshots are
different formats: see [restoration guarantees](SAVES.md). Changing a resource
format requires changes to its loader and consumers, not only the converter.
