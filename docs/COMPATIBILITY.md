# Compatibility scope

The primary target is Clear 2007. SDK 2011 command behavior is used for
comparison, but the versions are not interchangeable: fields, values,
registers and internal executors differ. Game files and original binaries
are not included. The project is not a universal loader for every Retouch game.

## Game support

The [playable games table](../README.md#playable-games) gives project estimates of playability. A percentage does not measure how much of the story has been completed or how many opcodes have handlers.

- **Clear (2007)** is the reference release. Full support applies to ordinary play. Optional graphics modes and save formats can differ from the original.
- **Clear Crystal Stories** has a separate [opcode profile](opcodes/ClearCS.md) covering script transitions, character records, message styles and additional commands.
- **Sorairo no Organ (PC)** requires a prepared set of RLD scripts and resource mappings with `legacy_retouch=1` in `[setting]`. The original scenario DLL alone is insufficient. The estimate reflects working dialogue, character display, choices and basic save/load menus. Route logic, some effects and the original settings screens remain incomplete. The estimate excludes the console release.

## Supported subsystems

RLD control flow and registers, dialogue/choices, characters, Def-based UI,
GYU images, DLT, background transitions, camera, Handycam, Blink/AsyncSeq,
music/voice/SFX and MPEG-1/MP2. See the [opcode reference](opcodes/README.md)
for individual command behavior and limits.

## Limitations

- Not every known opcode, 0x0B subcommand or parameter version has a complete
  handler or independent specification. An unknown instruction may be
  skipped; that does not establish correct scene playback.
- Special flags, palette/paired surfaces, original physical layer aliases
  and concurrent surface operations are only partially recovered.
- Native slots, enhanced saves and quick snapshots provide different
  restoration guarantees. Arbitrary execution points cannot be saved.
- The loader requires accessible RLD and resource files. Support for every
  archive, packing or game-protection variant is not claimed.
- Embedded video supports MPEG-1/MP2. Converting resources to WebM/MP4 does
  not by itself add decoding support to the engine.
- Android currently targets arm64-v8a and Android 9+. The launcher uses a
  local filesystem directory, not universal streaming from any content URI.
- SailfishOS is experimental; packages must match the device OS and ABI.

## Intentional differences

A nonblocking SDL event loop, safe working-surface ownership, bounds on
invalid timing, and optional smooth Rule/animation behavior are used instead
of reproducing every legacy-engine detail. A difference is acceptable when
it preserves command meaning, completion order and the expected result.
Implementation completeness is not measured by the percentage of discovered
`case` labels or the number of handlers that compile.
