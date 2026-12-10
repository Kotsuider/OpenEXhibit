# Still composition

[Opcode reference](../README.md) · [Instruction format](../FORMAT.md)

## Original behavior

0x61 still combines the old base with up to six selected layers into a
fullscreen RGB image, draws it as the base, then releases those layers.
It is not a tween wait or timed movement stop.

0x62 enterStill releases previous StillWork, retains the old base/draw state,
composes the same image and hides selected layers without deleting them.
Hidden layers may keep changing; their internal state is not frozen.

0x63 leaveStill restores the old base and reveals layers when restore=true,
then releases StillWork. False releases without restoring. Positive duration
uses layer fades/drawing in the original; a2!=-1 also changes draw state.
All18 known Clear calls use[1,0,-1].

Each of the six0x61/62 arguments is remapped independently. Negative IDs are
skipped, not list terminators.300/600 are distinct billboard ranges;1000+N maps
to character N's physical layer. OpenEXhibit stores logical billboard IDs and
characters separately, so physical offsets must not be subtracted twice.

## Implementation and limits

Render filters select only requested characters/billboards/animations over
the current base. Textbox and other live layers are excluded. The generated
background has a separate internal ID in CPU/GPU caches; CPU pixels are needed
by mask transitions. 0x4A replaces it normally. Unused composites are released
with transition/StillWork ownership in mind.

0x62 sets a separate hidden flag and excludes buttons from input. Tweens still
update geometry. 0x63 restores the old background/camera and clears the flag,
revealing each live layer's updated position. Loading resets work without
carrying old hidden layers across scenes. Ordinary RLD changes retain Still;
title/start reset its working state.

[1,0,-1] and restore=false discard are supported. Nonzero duration currently
restores immediately with a diagnostic; a2!=-1 is not emulated. Character/UI
ordering follows the current renderer. Full physical sorting, special IDs0..86
and GUI capture mapping remain open. These handlers do not establish all cmdLid2lid aliases.

Capture is rejected during active video. The engine's panorama profile is
captured as the current base frame; active composition takes priority over
live panorama rendering. This matters for 0610a_02:0x61[302] just before 0x83.
In0611a_06:151–156,0x62[1005] surrounds shake/dialogue before 0x63.

## Saves

QFX1 supports composite pixels and StillWork in quick saves. This path does
not export them into native/enhanced records. Enhanced saving during active
work/composite backgrounds is rejected; native builders do not serialize an
internal ID as an original background. A prior native checkpoint can remain
usable until another capture requires composite state. After0x63 restores a
normal background, or 0x4A replaces it, this restriction ends unless StillWork
or hidden layers left by discard remain. File formats are otherwise unchanged.
