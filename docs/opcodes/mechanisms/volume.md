# Volume and audio waits

[Opcode reference](../README.md) · [Instruction format](../FORMAT.md)

## Original contract

0x3B: a0 selects group 0 music,1 ambience,2 looping effect,3 voice.
a1/a2 are target left/right volumes; a3 is transition milliseconds.
a4=0 starts without waiting; a4!=0 waits. This follows the inversion in
cmdSetVolume and false-condition wait in FUN_1009f890. a5 is used only for
per-character voice correction. An already active skip zeros duration through
the original this+0x623 flag.

0x3C waits for the a0 group's fade without stopping sound. The original does
not read its second parameter. Missing sources/fades return immediately.

## Implementation

AudioManager owns four independent fade states rather than directly assigning
SDL channel volume. Values interpolate linearly using SDL_GetTicks64; a new
fade starts from the current value. User master volumes are applied separately
and do not reset script fades. Ambience/loop/voice use SDL_mixer volume and
panning for L/R. Mix_Music currently uses the L/R average; Clear's targets match.

WaitingAudioFade handles the VM wait. Ctrl/Skip commits target volume and
continues without stopping sound. Replacing/stopping a source cancels its
fade. Quick loading clears old fades; ordinary loading replaces audio sources.
Changing RLD alone does not cancel fades.

Limits: a5 correction, original paired physical sources for crossfades, and
exact original audio timing/curves are not reproduced. Save formats do not
store exact audio-fade state; quick saves do not restore the precise transition.
Autosaves/enhanced saves during active script fades are rejected by unfinished-
effect restrictions. The original packs duration into ushort; OpenEXhibit
accepts int milliseconds. Clear values fit both ranges.
