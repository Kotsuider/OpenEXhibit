# Sound waits and completion

[Opcode reference](../README.md) · [Instruction format](../FORMAT.md)

## Contract and implementation

0x39 v1 with a2==1 controls voice. Other forms target effect slot a1:
0 or 1; other original values select slot 0. a0<0 stops immediately;
a0=0 waits for natural completion then stops; a0>0 fades for that many
milliseconds and stops afterward. Loop effects and ambience are unaffected.

Effects use Mix_FadeOutChannel; voice uses script group 3 fade then stopVoice.
WaitingSoundEnd keeps SDL/rendering responsive. Ctrl/Skip stops the selected
source and continues. The original stopEffect caps skip fades at 500 ms;
OpenEXhibit completes them immediately.

Numeric0x38/0x3A share the two effect slots selected by a3. 0x38 starts without
waiting;0x3A waits, matching cmdPlaySE(false). v1/a4==1 selects voice.
SDL channels4/5 are reserved; voice0, preview1/2, environment3 retain their roles,
and looping effects are allocated automatically from channel 6 onward.
