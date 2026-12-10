# DLT: preparation, execution and completion

[Opcode reference](../README.md) · [Instruction format](../FORMAT.md)

## Original contract

cmdEnterAnimation87606: CSV v0 has 12 fields, v1 has 13, v2 has 14:
`slot, sourceKind, resource, layer, coverage, fadeMs, x, y, minimumWidth, minimumHeight,
surfaceArgument, frameInterval, flags, proxy`. Flags and proxy appear in v1/v2.
The minimum-size/surfaceArgument names describe argument flow into initAnimation,
not a complete physical-surface contract.

- sourceKind=0 selects a DLT number; otherwise resource is a path. Logical slots 0..2.
- Coverage is0..16; negative preserves opacity.
- x/y are surface-creation coordinates, not duration/delay.
- frameInterval=-1 uses the file interval; positive values specify milliseconds
  per frame. Flow: initAnimation → tmInitDelta → TmAsyncDelta::prepare →
  FUN_10018120 → FUN_10011dd0. Constructor0x10021560 loses prepare arguments
  in pseudo-C; their passage is established by machine instructions.
- Looping comes from the low DLT header flag bit (FUN_10048340/100488d0), not
  an assumption that all animations loop forever.
- execAnimation48052 invokes tmFadeEngine(...,8,...); tmFadeEngine64759 calls
  tmExecFade(false). A nonzero entry fade blocks scenario execution while
  the animation itself continues.

0x75/0x78 share original dispatch exitAnimation(slot, fade, wait), with
exitAnimation52111 and tmExitDelta62122:

- wait=true first waits for stream completion; infinite loops do not finish alone.
- wait=false does not wait for the stream. Positive fade lets it advance during
  fade-out; the fade blocks the scenario, then the stream is destroyed.
- fade=0 hides immediately; fade=-1 stops while retaining the last frame.
- layer<0 skips hide/fade, leaving the last directly drawn frame.
- Positive fade after wait=true starts only after stream completion.

## Remaining limits and snapshot versions

Complete physical addressing, source/destination rectangles, minimum dimensions,
surfaceArgument, flags and proxy behavior remain partial. Nonstandard values
produce partial-support diagnostics. Interaction with other fades/Blink, full
layer ordering and replacement of existing physical surfaces need separate
analysis. Existing UI geometry takes precedence over new DLT x/y in the fallback.
Coverage transitions use float rather than the original integer scale.

QFX payload 3 introduced DLT/stopped-frame serialization: path/fingerprint,
color/alpha surfaces, frame cursor, time remainder, loop, stop and fade.
Textures/resources are prepared before clearing the old scene. A resource
mismatch rejects loading without replacing current DLT. Earlier quick files
remain readable but cannot reconstruct DLT snapshots they never stored;
a new save is required. Later snapshot support is described in
[scene snapshots](scene.md). Queues are described in[dlt-queues.md](dlt-queues.md).

## Preparation and execution:0x76/0x77

0x76 has nine integers: `slot, animID, layer, x, y, minimumWidth, minimumHeight,
surfaceArgument, frameInterval`. Slot0..2; interval=-1 uses the file, otherwise
a positive frame interval. Clear uses x=y=0, minWidth/Height=-1,
surfaceArgument=-2, interval=-1. Original initAnimation additionally receives
animID as stream identity, flags0 and null proxy. AnimSlot retains the identity;
complete notification/queue semantics remain limited.

Preparation loads without registering execution. The prepared slot does not
advance, render or participate in Still composition. Repreparation replaces
the resource; stopping before startup cancels preparation. System experienceCg
and full physical aliases/geometry remain open as for 0x74.

QFX payload 4 introduced a started flag per DLT, preserving preparation without
premature activation after loading. Readers accept earlier payloads; v3 DLT
is treated as started, matching its old model. That addition did not alter
native/enhanced formats. Queue state was added in payload 5.
