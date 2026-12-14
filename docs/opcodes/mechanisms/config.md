# Config screen definitions

[Opcode reference](../README.md) · [Instruction format](../FORMAT.md)

## Five CSV sections

Sections use semicolons; fields use commas. Empty fields are preserved.

| Section | Clear fields | Contents |
|---|---:|---|
| Header | 22 | Four layer IDs, page count, side image/XY, labels/XY, tab image/XY/deltaXY, exit image/XY, main image/XY |
| Effects | 147;older variant144 | Page image/XY, nine3-field radios, six optional4-field toggles, six15-field sliders; new variant adds fullscreen image/XY |
| Messages | 42 | Page image/XY, three3-field radios, two15-field sliders |
| Sound | 438 | Page image/XY, fifteen29-field groups; unused groups begin with-1 |
| Video | 36 | Page image/XY, three-field toggle, two15-field sliders |

Slider15: `width, height, bar, barX, barY, pin, pinX, pinY, travel, deltaX, deltaY,
property, min, max, step`.

Sound group 29: `playback image/XY, enable image/XY, slider(15), sample-label
image/XY, sample ID, character ID, sample text XY, optional dot-separated character IDs`.
Playback and enable order matters: the first is a note/sample button, the second
is the sound-enable checkbox. Blue playback state is not persistent mute.

## Coordinates and states

- Side XY is absolute; labels, tabs and EXIT are relative to side.
- Main XY is absolute; page artwork is relative to main.
- Sliders/sound controls use page-layer XY; Clear page Y is offset8.
- Radio/ordinary toggles on Effects, Messages, Video use main coordinates.
- Input hitboxes follow the rendered rectangle.

Tab/EXIT captions are already in the labels image, not generated Japanese text
in C++. Toggle strips have6 frames, sound playback/enable4, sample labels3.
Sliders have four vertical frames: blue/white and pressed blue/white.
White fills/outlines cannot be removed by a universal colorkey. Section highlights
receive the side-image mask without applying that coverage twice.

## System registers

S denotes original system registers, named getR/setR in the current GameState
API, distinct from the interpreter's story R/T.

| Item | Binding |
|---|---|
| Three GUI mode groups | S[S15+0..2], top-to-bottom choices2/1/0 |
| Local flags | S[S15+4] |
| Skip unread, parameter120 | S10 bits 4..7:0 read-only skip,0x10 allows unread |
| Local flag parameters | 126→bit 0,127→bit 2,129→bit 3,130→bit 4 |
| Compact wheel history/high-quality resize | Local flag bits 2/3 |
| Base effect durations | S17..S22 |
| Auto minimum/character wait | S13/S12;both belong to Auto |
| Music mute/volume | S31/S32 |
| Environment mute/volume | S34/S35 |
| Effect mute/volume | S37/S38 |
| Shared voice mute/volume when S30=0 | S40/S41 |
| Per-character voice mute/volume when S30!=0 | S[43+2*id]/S[44+2*id] |
| Movie audio flag | S23 bit 0 |
| Movie quality/volume | S24 bits 12..15, inverted slider7-value / bits 0..11 |
| Last ordinary slot | S5, not a volume setting |

ExHIBIT volume is0..256. Master and script volume multiply; SDL receives a
linear conversion to 0..128.

OpenEXhibit preserves the compact-history flag in the original profile. The
wheel browses past lines in the dialogue box regardless of that flag, and in
the log when the log is open. Android uses linear presentation filtering when
the display enlarges the logical viewport.

## Sample playback and mute

The first note click starts preview; the next stops it. Music/environment/effect
previews loop. Only one voice preview plays: another replaces it; completion
clears blue state. Disabled categories cannot start previews. Closing Config
stops previews and restarts replaced music from the beginning, not its old
stream position. Original config-loop functions are playMusic/stopMusic,
playEnv/stopEnv, playLoopEffect/stopLoopEffect, testVoice/stopVoice. Mute is separate.

## Persistence

| File | Role |
|---|---|
| ExHIBIT.ini | Project structure:CLASS, USER_FOLDER, CHARACTERS, N_REG/N_STRREG, N_MESSAGE/N_LOCREG, etc. |
| USER_FOLDER/CLASS.system.dat | FCReg settings, progress and read map |
| USER_FOLDER/config.rnf | Original fq/refq/sx/sy; exact protocol not established |
| OpenExHIBIT.ini | Interpreter extensions:overlays, fonts, save_mode |

Config writes only touched CLASS.system.dat fields, preserving other bytes,
neighbouring bits and original array size. commitSaveIndex supplies backup
and atomic replacement. Corrupt files are not treated as empty; missing files
may be created from current system registers. Reading validates FCReg/NUL,
length and register count before applying anything, avoiding partial state.

Known mute/volume settings apply at startup. Quick/native/enhanced loading does
not roll system settings or read tracking back with story state. OpenEXhibit
does not overwrite config.rnf by guessing fq/refq semantics.
