# Clear Crystal Stories (ClearCS, 2008)

[Opcode reference](README.md)

Of the 45 additional DLL registrations, seven appear in these scripts. Six have partial runtime handlers. 0xC3 is recorded as definition metadata only. The other 38 entries have no examples in the RLD set.

Version numbers below describe instruction parameters. Counts are static occurrences across 145 RLD files, including definitions. They do not measure execution frequency or route coverage.

## Additional commands in scripts

| Code | Version | Records | Purpose |
|---|---|---:|---|
| [0x86](86.md) | v1 | 2 | Clip view and actor focus |
| [0xA0](A0.md) | v0 | 7 | Create a layer clipping mask |
| [0xA2](A2.md) | v0 | 2 | Remove layer clipping masks |
| [0xA7](A7.md) | v0 | 18 | Color filter for current and future actors |
| [0xC0](C0.md) | v0 | 96 | Start TK timer |
| [0xC1](C1.md) | v0 | 90 | Check TK timer |
| [0xC3](C3.md) | v0 | 1 | Def Crypt Key |

Timers [0xC0](C0.md) and [0xC1](C1.md) occur only in credits. They account for 186 of the 216 records across the seven commands. Prioritize [0x11](11.md) for story progression.

## Additional forms of existing commands

| Code | Version | Records | Purpose |
|---|---|---:|---|
| [0x1C](1C.md) | v3 | 352 | Dialogue, voice and read tracking |
| [0x20](20.md) | v1 | 9 | Set up a group of characters |
| [0x25](25.md) | v1 | 3208 | Character entry / pose change |
| [0x26](26.md) | v1 | 7 | Character exit |
| [0x28](28.md) | v2 | 1 | Config definition |
| [0x31](31.md) | v1 | 8 | Character pose/face definition |
| [0x48](48.md) | v2 | 2 | Select a message window style |
| [0x49](49.md) | v5 | 2 | Message area and font definition |
| [0x4E](4E.md) | v1 | 58 | Event/scene fade-out |

## Runtime behavior and limits

- **[0x11](11.md) v2** A terminal 0x21000011 is accepted after the declared count if its three fields end at EOF and c0 is nonempty. c2 remains unresolved.
- **[0x5F](5F.md) v1** One definition file contains descriptor `0x1100005F` after its declared count. The VM can read this form inside the stream. The loader drops it outside the count. Execution of this trailing record by the original engine remains unconfirmed.
- **[0x0B](0B.md) v0** Selectors 24, 27/28, 30, 35, 38, 41 and 50 now handle prepared loads, Skip/Auto cancellation, target names, hover audio, local flags, control retirement by ID range and strip drawing. Deferred loads require selector 24 in the same block. Channel 0 and the observed decimal counter layout are supported.
- **[0x20](20.md) v1** c0 bit 0 selects immediate entry when set and grouped fade otherwise. Five groups of eight start at c1, c9, c17, c25 and c33. Negative IDs are empty. Native Clear snapshots still hold four actors. ClearCS uses five slots at R100–139 and T8 for per-actor offsets and focus.
- **[0x86](86.md)** R7 holds signed X/Y, R8 holds unsigned width/height and R9 holds the layer threshold. The first value of each pair occupies the upper 16 bits. T5 is independent.
- **[0xA0](A0.md), [0xA2](A2.md), [0xA7](A7.md)** T3 stores masks and T4 the global filter. For manual native saves the VM takes R7–9, R78, R100–139, T3–5 and T8 from the same script checkpoint.
- **[0x81](81.md), [0x74](74.md), [0x73](73.md)** OpenEXhibit draws active layer 0 scrolling weather below DLT masks 300–399, followed by actors. Boosting low fog opacity and additive blending of black-base color DLTs remain heuristics.
- **[0x31](31.md) v1** The loader reads pose focus from c6/c7. −12345 selects the default independently on each axis. Face count and coordinates move to c20–22. See [clip view](86.md).
- **[0x28](28.md) v2** The 44-field settings page ends with a count (c42) and a list (c43). The list uses $ between records and # between eleven fields. ClearCS sets the count to zero. Nonempty lists are unsupported.
- **[0x48](48.md) v2** The VM evaluates c0 as a style expression and reads the close time from c1. A successful selection updates R77.
- **[0x49](49.md) v5** Both font readers use the nine-field blocks at c37 and c46. The additional header fields are not fully mapped.
- **[0x4E](4E.md) v1** c0 and c1 contain separate cleanup flags, c2 and c3 control timing, c4 is the color and c5 the layer. The VM handles audio, characters, layer groups and selected effect resets. Some layer and effect flags remain approximate.
- **[0x26](26.md) v1** a0 and a1 select the actor and exit mode. a2 bit 0 enables a simultaneous fade. a3 controls movement time in ms (default 400), a4 controls fade time (default S18), a5 selects the curve. The VM caps simultaneous fading at the movement duration.
- **[0x25](25.md) v1** The eleven arguments retain their positions. For mode 9, nonnegative a6 overrides fade time in milliseconds. Negative values use S17.
- **[0x1C](1C.md) v3** The DLL passes a7–a12 together. All observed records use the implicit v2 default −1 for a12. The VM uses the common dialogue path and logs other a12 values. Extended print effects remain incomplete.

## Registered without a matching RLD record

- [0x6C](6C.md), [0x6D](6D.md), [0x84](84.md), [0x87](87.md), [0x8A](8A.md), [0x9D](9D.md), [0x9E](9E.md)
- [0x9F](9F.md), [0xA1](A1.md), [0xA3](A3.md), [0xA4](A4.md), [0xA5](A5.md), [0xA6](A6.md)
- [0xA8](A8.md), [0xA9](A9.md), [0xAA](AA.md), [0xAB](AB.md), [0xAC](AC.md), [0xAD](AD.md), [0xAE](AE.md)
- [0xAF](AF.md), [0xB0](B0.md), [0xB1](B1.md), [0xB2](B2.md), [0xB3](B3.md), [0xB4](B4.md), [0xB5](B5.md), [0xB6](B6.md)
- [0xB7](B7.md), [0xB8](B8.md), [0xB9](B9.md), [0xBA](BA.md), [0xBB](BB.md), [0xBC](BC.md), [0xBD](BD.md), [0xBE](BE.md)
- [0xBF](BF.md), [0xC2](C2.md)
