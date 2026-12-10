# RLD instruction format and field order

[Command index](README.md) · [Resource formats](../FORMATS.md)

## Header

Numeric fields are little-endian. The RLD header occupies 16 bytes:

| Offset | Type | Meaning |
|---:|---|---|
| 0x00 | 4 bytes | `00 44 4C 52` (`\0DLR`) |
| 0x04 | uint32 | Container version |
| 0x08 | uint32 | Instruction stream offset |
| 0x0C | uint32 | Declared instruction count |

Clear may place a terminal JUMP/RET after the declared count. The parser
handles the supported terminal form separately; this does not permit reading
arbitrary trailing bytes as extra instructions.

## Instruction descriptor

A uint32 descriptor is followed by integer arguments, then strings:

| Bits | Meaning |
|---|---|
| 0..15 | Opcode |
| 16..23 | int32 argument count |
| 24..27 | NUL-terminated string count |
| 28..30 | Command parameter version |
| 31 | Separate flag whose meaning depends on the command |

Next come `intCount` signed int32 values and `strCount` byte sequences ending
at NUL. Container version and command parameter version are different values.
String decoding is selected by [configuration](../CONFIGURATION.md).

## Notation

- `a0`, `a1`, …: integer arguments in physical instruction order.
- `s0`, `s1`, …: strings in physical instruction order.
- `c0`, `c1`, …: CSV fields inside the selected string, when the command uses CSV.
- Multiple CSV sections retain their original string/section boundaries.
- Indexing starts at zero. Decimal and `0x` values are identified explicitly;
  page filenames use hexadecimal opcode numbers.

In record-form tables, `[[14]]` means one string with one 14-field CSV section.
`[]` means no CSV sections. Counts describe a known record form, not support
for every field value. A comma in ordinary dialogue does not make it CSV.
An empty field, a missing field and `-1` can have different meanings.

## Execution

ScriptVM reads the descriptor and passes the instruction to the appropriate
group handler. The handler owns IP changes, waits and side effects.
A synchronous effect may wait through the event loop; avoiding blocking Sleep
does not remove the requirement to reach its terminal state.

The primary profile is Clear 2007. SDK 2011 changes are explicit in each card;
internal object-layout changes are not automatically new RLD fields.
An unknown argument remains unknown even when its resource value is constant.

## Reference contents

Each card contains purpose, implementation location, known record forms,
recovered fields/algorithm and limitations. Shared algorithms live in
`mechanisms/`. `catalog.json` contains the index, not game scenarios.
Some complete contracts have not yet been recovered; a page and a `case`
do not establish support for all modes. Verification reports and observation
history are kept outside the public reference.
