# Retouch / ExHIBIT opcode reference

[Project documentation](../README.md) · [Format and field order](FORMAT.md)

[Clear Crystal Stories (2008)](ClearCS.md)

The primary profile is Clear 2007. SDK 2011 differences are identified explicitly.
This reference describes instruction purpose, record forms, parameters and algorithms;
verification scenarios and observation histories are kept outside the reference.

The catalog contains 174 opcodes in numeric order.
Not every command has a handler or a complete independent contract. Implementation
status does not establish compatibility with every version, mode or parameter combination.

## Reading the reference

`aN` denotes an int32 argument, `sN` a string, and `cN` a CSV field; indexing starts at zero.
See [FORMAT.md](FORMAT.md) for the record layout. Each card identifies its purpose,
implementation entry point, known forms, recovered behavior and limitations.
An unrecovered field must remain explicitly unknown rather than being assigned a guess.

System subcommands: [0x0B / SYSTEM_CALLS.md](SYSTEM_CALLS.md).

## All commands

| Code | Purpose | Category | Implementation |
|---|---|---|---|
| 0x00 | [Empty instruction (NOP in OpenEXhibit)](00.md) | Control and text | Implemented |
| 0x05 | [Block boundary, condition, checkpoint and scene title](05.md) | Control and text | Partial |
| 0x06 | [Assignment/operation on story register R](06.md) | Control and text | Partial |
| 0x07 | [Arithmetic evaluation in R/S](07.md) | Control and text | Partial |
| 0x08 | [Assignment/operation on system register S](08.md) | Control and text | Partial |
| 0x0A | [Assignment to text register T](0A.md) | Control and text | Implemented |
| 0x0B | [ExHIBIT system command with CSV subcommands](0B.md) | Control and text | Partial |
| 0x0C | [Autosave](0C.md) | Control and text | Partial |
| 0x0D | [Delay](0D.md) | Control and text | Partial |
| 0x11 | [Switch scenario / exit](11.md) | Control and text | Partial |
| 0x12 | [Show/hide the message window](12.md) | Control and text | Partial |
| 0x13 | [Message control visibility/availability](13.md) | Control and text | Implemented |
| 0x14 | [Conditional jump to a block/label](14.md) | Control and text | Partial |
| 0x15 | [Answer selection](15.md) | Control and text | Partial |
| 0x16 | [Conditional subroutine call](16.md) | Control and text | Partial |
| 0x17 | [Conditional subroutine return](17.md) | Control and text | Partial |
| 0x18 | [End scenario execution](18.md) | Control and text | No handler |
| 0x1C | [Dialogue, voice and read tracking](1C.md) | Control and text | Partial |
| 0x1D | [Print-manager newline/return](1D.md) | Control and text | No handler |
| 0x1E | [Clear text with optional fade](1E.md) | Control and text | Partial |
| 0x20 | [Set up a group of characters](20.md) | Characters | Partial |
| 0x21 | [Remove multiple characters](21.md) | Characters | Implemented |
| 0x22 | [Prepare character movement](22.md) | Characters | Implemented |
| 0x23 | [Start prepared character movements](23.md) | Characters | Implemented |
| 0x24 | [Wait for/interrupt group movement](24.md) | Characters | Implemented |
| 0x25 | [Character entry / pose change](25.md) | Characters | Partial |
| 0x26 | [Character exit](26.md) | Characters | Partial |
| 0x27 | [Character movement by slot/coordinates](27.md) | Characters | Implemented |
| 0x28 | [Config definition](28.md) | Definitions | Partial |
| 0x29 | [Ordinary Save GUI definition](29.md) | Definitions | Partial |
| 0x2A | [Ordinary Load GUI definition](2A.md) | Definitions | Partial |
| 0x2B | [Message history definition](2B.md) | Definitions | Partial |
| 0x2C | [Shared GUI control/notification definition](2C.md) | Definitions | Partial |
| 0x2D | [Resource preloading](2D.md) | Definitions | No handler |
| 0x2E | [Choice appearance definition](2E.md) | Definitions | Partial |
| 0x2F | [Subroutine label in OpenEXhibit](2F.md) | Definitions | Partial |
| 0x30 | [Character creation (createCharacter)](30.md) | Definitions | Partial |
| 0x31 | [Character pose/face definition](31.md) | Audio and utility commands | Partial |
| 0x32 | [Play music](32.md) | Audio and utility commands | Partial |
| 0x33 | [Stop/fade out music](33.md) | Audio and utility commands | Partial |
| 0x34 | [Play looping ambience](34.md) | Audio and utility commands | Partial |
| 0x35 | [Stop ambience](35.md) | Audio and utility commands | Partial |
| 0x36 | [Play a looping sound effect](36.md) | Audio and utility commands | Partial |
| 0x37 | [Stop a looping effect](37.md) | Audio and utility commands | Partial |
| 0x38 | [One-shot effect (cmdPlaySE true)](38.md) | Audio and utility commands | Partial |
| 0x39 | [End an effect / special voice variant](39.md) | Audio and utility commands | Partial |
| 0x3A | [Play SE/voice (cmdPlaySE false)](3A.md) | Audio and utility commands | Partial |
| 0x3B | [Change channel volume](3B.md) | Audio and utility commands | Partial |
| 0x3C | [Wait for a volume fade (cmdWaitFadeVolume)](3C.md) | Audio and utility commands | Partial |
| 0x3D | [Create an integer database](3D.md) | Audio and utility commands | No handler |
| 0x3E | [Read an integer from a database](3E.md) | Audio and utility commands | No handler |
| 0x3F | [Write an integer to a database](3F.md) | Audio and utility commands | No handler |
| 0x40 | [Textbox button and popup definition](40.md) | Dialogs, GUI and styles | Partial |
| 0x41 | [User dialog](41.md) | Dialogs, GUI and styles | Partial |
| 0x42 | [Dialog window definition](42.md) | Dialogs, GUI and styles | Partial |
| 0x43 | [Help definition](43.md) | Dialogs, GUI and styles | No handler |
| 0x44 | [Debug message](44.md) | Dialogs, GUI and styles | No handler |
| 0x45 | [Debug register view](45.md) | Dialogs, GUI and styles | No handler |
| 0x46 | [Engine environment definition](46.md) | Dialogs, GUI and styles | Partial |
| 0x47 | [Debug settings definition](47.md) | Dialogs, GUI and styles | Partial |
| 0x48 | [Select a message window style](48.md) | Dialogs, GUI and styles | Partial |
| 0x49 | [Message area and font definition](49.md) | Dialogs, GUI and styles | Partial |
| 0x4A | [Background change with transition/mask/viewport](4A.md) | Graphics and camera | Partial |
| 0x4B | [Draw into a layer surface (cmdDrawLayer)](4B.md) | Graphics and camera | Partial |
| 0x4C | [Two-stage zoom with background replacement](4C.md) | Graphics and camera | Partial |
| 0x4E | [Event/scene fade-out](4E.md) | Graphics and camera | Partial |
| 0x4F | [Enter scene backup (enterBackup)](4F.md) | Graphics and camera | Partial |
| 0x50 | [Clip/scale the background area and wait](50.md) | Graphics and camera | Partial |
| 0x51 | [Asynchronous background clip/zoom](51.md) | Graphics and camera | Partial |
| 0x52 | [Finish/interrupt clipping](52.md) | Graphics and camera | Partial |
| 0x53 | [Release clipping / reset the viewport](53.md) | Graphics and camera | Partial |
| 0x54 | [Start a Handycam effect](54.md) | Graphics and camera | Partial |
| 0x55 | [Finish Handycam](55.md) | Graphics and camera | Partial |
| 0x56 | [Control Handycam](56.md) | Graphics and camera | Partial |
| 0x57 | [Enable blur](57.md) | Layers and interface | No handler |
| 0x58 | [Finish blur](58.md) | Layers and interface | No handler |
| 0x5A | [Control a GUI choice item](5A.md) | Layers and interface | Partial |
| 0x5B | [Prepare a GUI choice button/item](5B.md) | Layers and interface | Partial |
| 0x5C | [Start an interactive GUI menu](5C.md) | Layers and interface | Partial |
| 0x5D | [Finish an interactive GUI menu](5D.md) | Layers and interface | Partial |
| 0x5E | [Create a billboard: image/color/container](5E.md) | Layers and interface | Partial |
| 0x5F | [Delete a billboard](5F.md) | Layers and interface | Partial |
| 0x61 | [Still: capture layers in the original engine](61.md) | Layers and interface | Partial |
| 0x62 | [Enable Still for layers](62.md) | Layers and interface | Partial |
| 0x63 | [Finish Still](63.md) | Layers and interface | Partial |
| 0x64 | [Start layer movement / a tween sequence](64.md) | Layers and interface | Partial |
| 0x65 | [Wait for/interrupt a movement sequence](65.md) | Layers and interface | Partial |
| 0x66 | [Start layer Blink](66.md) | Layers and interface | Partial |
| 0x67 | [Finish layer Blink](67.md) | Layers and interface | Partial |
| 0x69 | [Group layer fade](69.md) | Layers and interface | Partial |
| 0x6A | [Wait for/finish a fade](6A.md) | Layers and interface | Partial |
| 0x6B | [Key definitions](6B.md) | Layers and interface | Partial |
| 0x6C | [Local Pos Correct](6C.md) | ClearCS | No handler |
| 0x6D | [Def Key1](6D.md) | ClearCS | No handler |
| 0x6E | [Billboard animation](6E.md) | Layers and interface | No handler |
| 0x70 | [Blocking video playback](70.md) | Animation | Partial |
| 0x71 | [Start a movie asynchronously](71.md) | Animation | Approximation |
| 0x72 | [Finish/wait for a movie](72.md) | Animation | Approximation |
| 0x73 | [View animation (cmdViewAnimation)](73.md) | Animation | Partial |
| 0x74 | [Start DLT animation in a slot or layer, including ClearCS mask targets](74.md) | Animation | Partial |
| 0x75 | [Finish DLT animation](75.md) | Animation | Partial |
| 0x76 | [Initialize animation](76.md) | Animation | Partial |
| 0x77 | [Execute prepared animation](77.md) | Animation | Partial |
| 0x78 | [Finish animation (shared branch with 0x75)](78.md) | Animation | Partial |
| 0x79 | [Prepare an animation sequence](79.md) | Animation | Partial |
| 0x7A | [Finish looping animation](7A.md) | Animation | Partial |
| 0x7B | [Append to an animation sequence](7B.md) | Animation | Partial |
| 0x7D | [Change Delta animation speed](7D.md) | Animation | Partial |
| 0x7E | [Pause Delta animation](7E.md) | Animation | Partial |
| 0x7F | [Resume Delta animation](7F.md) | Animation | Partial |
| 0x80 | [Initialize a Weather effect](80.md) | Audio and video | Partial |
| 0x81 | [Prepare Weather or a scrolling layer, including ClearCS fog](81.md) | Audio and video | Partial |
| 0x82 | [Start Weather](82.md) | Audio and video | Partial |
| 0x83 | [Finish Weather](83.md) | Audio and video | Partial |
| 0x84 | [Cg Mode](84.md) | ClearCS | No handler |
| 0x86 | [Clip view and actor focus](86.md) | ClearCS | Partial |
| 0x87 | [Leave Clip View](87.md) | ClearCS | No handler |
| 0x88 | [Camera/scene shake](88.md) | Audio and video | Partial |
| 0x8A | [Ctrl Layer](8A.md) | ClearCS | No handler |
| 0x8B | [Layer input control](8B.md) | Audio and video | Partial |
| 0x8C | [End scenario (shared branch with 0x18)](8C.md) | Audio and video | No handler |
| 0x8D | [Initialize a Fire effect](8D.md) | Audio and video | No handler |
| 0x8E | [Prepare a Fire effect](8E.md) | Audio and video | No handler |
| 0x8F | [Control a Fire effect](8F.md) | Audio and video | No handler |
| 0x90 | [Start a Fire effect](90.md) | Extensions and system commands | No handler |
| 0x91 | [Finish a Fire effect](91.md) | Extensions and system commands | No handler |
| 0x93 | [Initialize a Raster effect](93.md) | Extensions and system commands | No handler |
| 0x94 | [Start a Raster effect](94.md) | Extensions and system commands | No handler |
| 0x95 | [Finish a Raster effect](95.md) | Extensions and system commands | No handler |
| 0x96 | [Change Raster parameters](96.md) | Extensions and system commands | No handler |
| 0x97 | [Initialize Parax2](97.md) | Extensions and system commands | No handler |
| 0x98 | [Prepare Parax2](98.md) | Extensions and system commands | No handler |
| 0x99 | [Start Parax2/animation](99.md) | Extensions and system commands | No handler |
| 0x9A | [Finish Parax2](9A.md) | Extensions and system commands | No handler |
| 0x9B | [Control Parax2](9B.md) | Extensions and system commands | No handler |
| 0x9D | [Prepare Mirror](9D.md) | ClearCS | No handler |
| 0x9E | [Exec Mirror](9E.md) | ClearCS | No handler |
| 0x9F | [Exit Mirror](9F.md) | ClearCS | No handler |
| 0xA0 | [Create a layer clipping mask](A0.md) | ClearCS | Partial |
| 0xA1 | [Set Clipper](A1.md) | ClearCS | No handler |
| 0xA2 | [Remove layer clipping masks](A2.md) | ClearCS | Partial |
| 0xA3 | [Init Firefly](A3.md) | ClearCS | No handler |
| 0xA4 | [Prepare Firefly](A4.md) | ClearCS | No handler |
| 0xA5 | [Exec Firefly](A5.md) | ClearCS | No handler |
| 0xA6 | [Exit Firefly](A6.md) | ClearCS | No handler |
| 0xA7 | [Color filter for current and future actors](A7.md) | ClearCS | Partial |
| 0xA8 | [Init Color Filter](A8.md) | ClearCS | No handler |
| 0xA9 | [Prepare Color Filter](A9.md) | ClearCS | No handler |
| 0xAA | [Exec Color Filter](AA.md) | ClearCS | No handler |
| 0xAB | [Exit Color Filter](AB.md) | ClearCS | No handler |
| 0xAC | [Prepare Evaporation](AC.md) | ClearCS | No handler |
| 0xAD | [Exec Evaporation](AD.md) | ClearCS | No handler |
| 0xAE | [Exit Evaporation](AE.md) | ClearCS | No handler |
| 0xAF | [Init Fireworks](AF.md) | ClearCS | No handler |
| 0xB0 | [Ctrl Fireworks](B0.md) | ClearCS | No handler |
| 0xB1 | [Exec Fireworks](B1.md) | ClearCS | No handler |
| 0xB2 | [Exit Fireworks](B2.md) | ClearCS | No handler |
| 0xB3 | [Create Camera](B3.md) | ClearCS | No handler |
| 0xB4 | [Prepare Camera](B4.md) | ClearCS | No handler |
| 0xB5 | [Enter Camera](B5.md) | ClearCS | No handler |
| 0xB6 | [Leave Camera](B6.md) | ClearCS | No handler |
| 0xB7 | [Destroy Camera](B7.md) | ClearCS | No handler |
| 0xB8 | [Enter Mes Link](B8.md) | ClearCS | No handler |
| 0xB9 | [Leave Mes Link](B9.md) | ClearCS | No handler |
| 0xBA | [Set Camera](BA.md) | ClearCS | No handler |
| 0xBB | [Clear Camera](BB.md) | ClearCS | No handler |
| 0xBC | [Correct Character](BC.md) | ClearCS | No handler |
| 0xBD | [Set Done Flag](BD.md) | ClearCS | No handler |
| 0xBE | [Set System Sound](BE.md) | ClearCS | No handler |
| 0xBF | [Action](BF.md) | ClearCS | No handler |
| 0xC0 | [Start TK timer](C0.md) | ClearCS | Partial |
| 0xC1 | [Check TK timer](C1.md) | ClearCS | Partial |
| 0xC2 | [Control TK timer](C2.md) | ClearCS | No handler |
| 0xC3 | [Def Crypt Key](C3.md) | ClearCS | No handler |

## Shared mechanisms

- [Asynchronous layer sequences](mechanisms/async.md)
- [Layer blinking](mechanisms/blink.md)
- [Characters and group movement](mechanisms/characters.md)
- [Conditions, CALL and RET](mechanisms/conditions.md)
- [Config screen definitions](mechanisms/config.md)
- [DLT queues](mechanisms/dlt-queues.md)
- [DLT: preparation, execution and completion](mechanisms/dlt.md)
- [Fade groups](mechanisms/fades.md)
- [Backgrounds, screen drawing and Handycam](mechanisms/graphics.md)
- [Layer drawing executor](mechanisms/layer-draw.md)
- [DLT, dialogue pages and effect snapshots](mechanisms/scene.md)
- [Choice item control](mechanisms/select.md)
- [Sound waits and completion](mechanisms/sound-end.md)
- [Still composition](mechanisms/still.md)
- [Message window styles](mechanisms/styles.md)
- [Volume and audio waits](mechanisms/volume.md)

## Maintaining the reference

Cards are maintained as Markdown. `catalog.json` is the public machine-readable index;
`python tools/update_opcode_index.py` updates this page without rewriting the cards.
No game, decompilation or local research report is needed to regenerate the index.
