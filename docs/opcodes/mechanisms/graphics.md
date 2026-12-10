# Backgrounds, screen drawing and Handycam

[Opcode reference](../README.md) · [Instruction format](../FORMAT.md)

## 4A: modes, source preparation and completion

The command contract accounts for a0..a15. Additional details:

| Field/branch | Established algorithm | OpenEXhibit |
|---|---|---|
| a4 | CG-loader argument/seed | Separate override load without contaminating the cache |
| a5, a6 | Screen placement X/Y | Bounded clipping |
| a11, a12 | Result rect size;negative defaults to viewport | Separate canvas;native zero may yield empty output, not seed/audio in the ordinary branch |
| a13 low bits | Filter group 0xCFC before crop,0x303 afterward | Immutable source/result copies |
| bit 1/0x400 | flipY | Reflect pixels and alpha |
| bit 2/0x800 | flipX | Same |
| bit 4 | Grayscale luma=(30R+59G+11B)/100 | Preserve alpha |
| bit 8 | Sepia tintR250/G227/B217 | Same integer luma, channel*gray/255 |
| 0x40/0x100 |5x5 kernel with central3x3 | Normalized kernel and safe edge clamping |
| 0x80/0x200 |5x5 all-ones kernel | Same |
| 0x10/0x20 |90CW/CCW source rotation with rect;rect dimensions/origin also rotate | Recovered from column traversal;direction still needs clarification |
| a15&7 | Selected BGM/ENV/loopSFX fade+stop | Native duration+400;leave unrelated channels untouched |
| a15&0x4000 | Clear message around transition | Existing dialogue lifecycle;restore policy open |
|15-int form | a14 also carries lifecycle for nonnegative mode | Wrapper rule(mode<0?0:a14) |

Flashback a1=-2/-3 uses a14 nested mode, a11 SFX, a3 outgoing duration, a12 incoming
duration. Nested529 fades to white(-2) or a2 RGB(-3), default 100 ms, draws the CG
immediately with rect/filter, then fades in(default 1200) and waits for nonzero
SFXslot1. Negative SFX defaults to 216. Other valid nested modes 10..23/26..37
use direct drawing, default 500 ms and negative SFX→26. Invalid modes are no-ops.
Only-3 passes a15 to draw. Clear has three-3/529 calls with SFX0, a3/a12=-1, color255.
A nonblocking state machine handles them;Ctrl reaches terminal state and completes
its own audio wait.

## 4B: screen destination

Negative a6 selects the main viewport. a7..10 is destination, a11..14 source;
-1 dimensions resolve against backing surfaces. Common clipping does not imply
fullscreen scaling. a15/a16 give raw8 mask origin. a5 bits 8..11 select CG/fill/live
layer;a4 seed is retained. Palette/pair/tile layer flags use the layer executor.

The screen branch owns an independent CPU canvas published as generated background.
1/255 copy immediately;9/520 blend alpha;518 uses indexed mask/curve a17;
geometric modes share the region transition executor. The last frame fully
copies;24-bit blending honors source alpha. Source GYU/cache are unchanged.
Logical IDs are retained instead of duplicating native physical allocations.
A complete cmdLid2lid map must be shared, not implemented inconsistently only here.

## 4C: backup and release

Original enterBackup copies the viewport;leaveBackup releases work/resets rect
bookkeeping without redrawing the original CG. Partial output after release
must not become a full CG redraw.

An outgoing snapshot excludes textbox/modals;scene layers already captured
must not render twice. Fixed UI stays independent and logical resources remain
unchanged. Incoming release freezes the final crop as displayed background
and resets Camera;retain0x10000 preserves camera/source. Outgoing-only c0<256
without a plane also freezes its result so resetCamera cannot reveal the old
image. Color-plane/SFX behavior remains. Concurrent snapshot writes/DLT and
exact original viewport layer partitioning are still separate questions.

## Handycam54

CSV17: c0..3 initial rect;c4..7 valid rect;c8/9 main min/max;c10/11 sub min/max;
c12/13 duration min/max;c14 curve;c15 temporal blur;c16 flags. Masks1 mainY,
2 returnInitial on exit,4 alternate sign,8 reflect initial/valid Y,
16 reflect X relative to source,32 prefer current clip X/Y when inside valid.
Control56 does not repeat54's8/16/32 transformations because its wrapper does not.

Handycam owns a work source built from valid area and normalized to the logical
frame relative to initial dimensions. draw56's new CG crop must map into the
same coordinate system rather than just changing sourceId under the old rect.

Blur is previous-presented-frame history at coverage c15/16, not spatial Gaussian.
The original updates when integer rect changes. OpenEXhibit can use fixed-time
updates for FPS stability while retaining the trail meaning. Its own RNG, float
interpolation, SDL loop and smooth blending remain;identical random trajectories
and legacy stutter are not required. Zero-time camera jumps remain immediate.

## Handycam55

CSV3 is passed as leaveHandycam(duration, mode, extra), but the 2007 body reads none
of those three values. tmExit requests segment completion;flag 2 adds a return
to initial. The current frame, including56-replaced pixels, must remain visible.
No duration is invented from CSV. Immediate stopping without flag 2 is an
intentional responsive adaptation retaining the current crop.

## Handycam56

v0 CSV19:54's first17 config fields, then control-transition duration/curve.
v1 type0 has 20 fields:the type plus those19. Type1 has six fields:
`1,CGid,sourceX,sourceY,sourceW,sourceH`, with 300 ms fixed by the wrapper.
W/H<1 uses the new CG dimensions. c_draw extracts that source rect, scales it
to the complete work surface and blends replacement over300ms, without leaving
an old-source remainder. Repeated56 takes the current blend as outgoing without
jumping back. Geometry state/RNG are not restarted.

## Modern smoothness

9/dissolve and Handycam replacement use continuous progress instead of 16
coverage steps while preserving endpoints and the value speed factor.
modern-rule=0 retains raw8 threshold masks;modern-rule=1 smooths reveals.
Camera rendering uses float UV(SDL_RenderGeometry) and linear sampling;CPU
history uses float crop. Temporal blur is elapsed-time normalized against60Hz
so trail length does not depend on FPS. These are intentional differences,
not pixel-perfect-original claims.

## Implemented scope and remaining limits

4A includes seed override, staged flip/grayscale/sepia/3x3/5x5 filters, rect
rotation, result size/placement, preserved clip, flashback529/direct variants and
selected audio lifecycle.4B adds clipped screen copy/mask/dissolve/geometry
and mask origins without replacing the indexed-layer executor.4C captures
outgoing scenes without fixed UI/textbox, suppresses duplicate rendering and
freezes final crops. Handycam includes owned cropped sources, repeated-blend
interruption, bit 32, temporal history, smooth UV and frozen modified pixels on55.
QFX10/Enhanced FXS1 store Handycam history and Weather phases;blocking4A/4B/4C
remain unsavable arbitrary states.

Remaining:physical aliases/nonexistent UI or character destinations for 4B,
full0x212/0x213 modes, precise palette/paired-alpha/surface flags, native HQ kernel
edges, dynamic4C snapshot writes and overlay ownership outside scene IDs>=100.
Retained clips with result size different from viewport and post-filters beyond
the first rect need further analysis. Generated Still IDs hold transformed
screens/Handycam;Quick stores pixels while Native may reject them.
