# Characters and group movement

[Opcode reference](../README.md) · [Instruction format](../FORMAT.md)

## Group22/23/24

- **22**: `duration,character,position,curve`. Dispatch →
  UxAdvSystem::prepareMoveCharacters → moveVirtual → tmPrepareMove. Requires
  an existing character layer. moveVirtual computes the pixel target and
  changes logical position immediately without moving the image. If the target
  differs from the surface position, preparation captures start/end in an
  AsyncSeq. Shared movement group is3.
- **23**: `async`, plus four `character,position,curve,duration` groups in v1.
  Negative IDs are skipped. It prepares groups, then calls execMoveCharacters →
  tmExecMove(3, async). **async=0 starts and waits; nonzero starts in parallel**,
  following `if (!param_2) tmExitMove(...,true)`.
- **24**: `wait`. tmExitMove(3, wait) waits then deletes for nonzero; zero
  unregisters/deletes without waiting. Internal acceleration substitutes
  drawLastPosition for waiting.

## 27: individual movement

Fields: `character,duration,curve,relative,virtual,coordinates,xOrPosition,y`.
coordinates!=0 selects the coordinate branch first: relative adds current
surface left/top, then moveAbs executes. virtual is unused in that branch.
Coordinates describe the surface origin, not character center.

For coordinates=0, relative applies to logical position. The original normalizes
special-1/-2 transitions and out-of-range positions, with fallback4.
virtual=0 invokes move; nonzero invokes only moveVirtual, changing logical
state without visible movement.

getRealPos: -1 is fully left of screen,-2 fully right. Positions0–19 use
centerX=position*100 with the sprite bottom at the screen bottom.20–39 use
centerX=(position-20)*100 with the sprite top at the screen bottom. Pose
corrections and retained character offsets apply. This is not a universal
scaled eight-slot grid. moveAbs uses group 2 and synchronous tmMoveEngine.

## 25: entry and pose replacement

Clear's11-int form is `character, pose, face, position, mode, allocation, auxiliary,
effectKind, effectValue, offsetX, offsetY`. allocation is layer-manager allocation,
not screen position. auxiliary(a6) reaches enter but is unused in the recovered
wrapper; assigning it a meaning is premature.

a7/a8 are present in 9/11-int forms;a9/a10 only in 11. effectKind1 applies color
transformation;2 applies coverage (usually16). offsetX/Y=-12345 preserves old
offsets. position=-12345 preserves old position or chooses window center for
a new character. enterEngine distinguishes body, face and position changes
and uses paired surfaces. Modes can normalize according to old layer/position:

| Mode | Original branch |
|---|---|
| 1 | initShowHide/addShow/addHide/execShowHide |
| 9 | Fade new/old surfaces using S17 |
| 31/33/35 | New entry starts left/below/right, then moves to target |
| 253,519 | Hide old layer; prepare new coverage 0 |
| 255 | Set visibility/coverage without ordinary fade |

## 26: exit

`character,mode`: leave → CharacterManager::leave → leaveEngine.
9 fades using S18;31 exits left;33 exits down (Y=window height, X=-12345 retained);
35 exits right. Exit movement lasts400ms, reduced to 0 by internal acceleration.
255 has no ordinary fade; other values use default behavior rather than an
assumed fade. Before the manager,521 invokes FUN_1009d0f0 on the layer and
becomes255; the exact copied/retained image scope remains open. Exit resets
offsetX/Y and releases body/layer resources.

## Curves and timing

Flow: AsyncSeq::append → FUN_10021d30(segment fields) → AsyncSeq::get →
FUN_10021e70(interpolation). Instructions10021E70–10022084 establish formulas
where pseudo-C loses x87 sqrt/log arguments. Let e be elapsed time and D duration:

| Curve | Fraction of path |
|---|---|
| 0 | e/D |
| 1 | e²/D² |
| 2 | sqrt(e)/sqrt(D) |
| 3 | log(e+1)/log(D+1) |

Each coordinate is start+trunc((end-start)*fraction). Linear/quadratic branches
use signed division; floating branches use converter100C36F0, truncating toward
zero (cvttsd2si in SSE). Original squares are32-bit before extended multiplication
and can overflow for extreme durations; reproducing overflow is not a requirement.

D=0 or e>D returns the endpoint and completes. At e=D>0 coordinates are final,
but the segment remains active until the next update. e is unsigned current-time
minus segment start. Sequence time starts at the first get, not preparation.
Completed segment durations accumulate, allowing late updates to cross multiple
segments without restarting each from the current frame.

Unknown curves in FUN_10021e70 retain activity without writing coordinates;
there is no linear fallback. FCAsyncEffect::calcInt has a different default,
so its contract cannot be transplanted into AsyncSeq.

### Time correction and skip

UxAsyncSubsystem::correctTime10040730 applies no speed multiplier: if
system+0x623!=0 and subsystem+0x28==0 it returns 0, otherwise original time.
+0x28 is controlled by disableDoSkip(1)/enableDoSkip(0). system+0x623 represents
internal skip/acceleration, not a direct Ctrl-key check. Negative time is not
clamped by correctTime; signed/unsigned exported signatures share the address.

tmPrepareMove/tmMoveEngine call correctTime during segment creation. For an
existing effect, tmExitMove(wait=true) under acceleration unregisters, calls
drawLastPosition and deletes it; normally it waits and deletes afterward.
wait=false neither waits nor calls drawLastPosition. disableDoSkip is not
rechecked in that branch. drawLastPosition uses FUN_100118a0 with large time
0x0fffffff, reaching ordinary short finite endpoints. Arbitrary infinite
program behavior is not established by that analysis.

### Current implementation

CharacterManager retains the curve and uses 0–3. UILayerManager's
ui_async_sequence.cpp also distinguishes all four formulas, including log1p.
Their presence alone does not establish exact rounding, boundary-frame or skip
equivalence. Character and layer movement paths must remain consistent.
