# Layer drawing executor

[Opcode reference](../README.md) · [Instruction format](../FORMAT.md)

## Notation

`T=uint32(a3)`, `V=normalise(a2,a17)`, `t=uint32(now-startTime)`.
`D=surface(remap(a6))`, `S=prepared source`, `M=mask`.
a7..a10 select destination; a11..a14 select source. Working-area calculation
and clipping are distinct from stored source dimensions. Update time is milliseconds.

## States and modes for a layer destination

1. state<0: no update.
2. state=0: capture startTime, clear the previous mask threshold and calculate
   the working area. Empty areas complete; otherwise state becomes1 and
   control returns to the update loop.
3. On the next update select D and `mode=(a2==255 || t<T)?a2:1`.
4. In state1, apply flag bits 1/2 once, then increment state.
5. Execute the mode below. Terminal branches call FCAsyncEffect::end and set
   state=-1; drawLayer unregisters after waiting.

| Mode | Behavior | Completion/redraw |
|---|---|---|
| 1 | Copy the clipped S→D area | Complete on this working update; request redraw |
| 255 | Same copy | Complete without ordinary redraw |
| 518, M!=null, k<V | Incremental masked copy; k defined below | Retain threshold, redraw and continue |
| 518 without mask or k>=V | Full S→D copy | Complete and redraw |
| Other | No dedicated wipe/fade in this branch; ordinary copy | Complete and redraw |

This table applies to nonnegative destinations. Mode9 here is not the screen
fade in another exec branch. drawLayer waits for end but modes 1/255 do not
become T-millisecond delays. An update boundary separates initialization
and work; no fixed wall-clock duration is promised for that wait.

### Mode518 threshold

Local mode selection checks t<T before division; T=0 takes mode 1 without
dividing. For normal nonnegative time and positive V:

```text
k = uint32(uint32(V) * t) / T   // x86: low32 product bits
if signed(k) < signed(V):
    copy pixels where previousThreshold <= maskByte < uint8(k)
    previousThreshold = uint8(k)
    request redraw; keep running
else:
    copy entire area; end
```

previousThreshold starts at 0. k=0 has an empty interval but still requests
redraw. V=0 copies everything on the first working update. t>=T selects mode 1
and copies everything, including mask255. V is therefore not terminal opacity:
completion leaves no partially revealed surface. a17=91/224/254 changes reveal
distribution before the final copy.

Overflow, negative a3/a17, V>255 and timer jumps are not normalized into convenient
SDL behavior. Their numeric operations are specified above, but valid editor
inputs/useful semantics are not established. Pseudo-C's64-bit product is wrong:
ASM100132E3 uses imul eax, ebp then div with edx cleared.

## Mask size, origin and threshold

cmdDrawLayer loads a mask only for a1>=0, a2=518. With a5 bit 0 clear, the original
mask is used directly. With bit 0 set, if it is smaller than the destination
on either axis, a destination-sized buffer is created and tiled, not scaled.
FUN_1008a3d0 uses integer tile counts/remainders, including partial last tiles.
An already large enough mask needs no buffer. Tiler safety for empty/zero
sizes is unestablished; valid resources are assumed.

The layer branch FUN_10086760 intersects source/destination rectangles with
their surfaces, then limits the shared size by mask dimensions. Mask origin
is its zero region. Each selected8-bit pixel copies the S index into D,
not RGB blending or alpha interpolation. DIB traversal accounts for bottom-up
rows and four-byte-aligned stride.

**a15/a16 are unused by this layer-mask branch.** Stored as maskX/Y, they are
used by negative-destination direct drawing through FUN_1008e4a0, whose address
is `base+(abs(height)-row-maskY-1)*alignedStride+maskX`. These are pixel offsets:
X right, logical Y down. The layer-mask call does not receive them.

Direct32-bit drawing tests maskByte<=threshold; the layer executor uses
previous<=maskByte<current. A shared implementation must preserve these boundaries.

## Flags and GYU loading

| Part of a5 | Behavior |
|---|---|
| bit 0 | Conditionally tile mask to destination size; does not itself select518 |
| bit 1 | Copy256 RGBQUAD palette entries S→D on first working phase, then SetDIBColorTable |
| bit 2 | Allow synchronized paired-surface copy under the conditions below |
| bits 8..11 | Source kind:1 CG,2 fill,3 existing layer;0 chooses from a0 |
| a4, a separate field | CG-loader unpacking argument |

bit 2 applies only when S/D both have +0x64 surfaces and equal results for
`hasPair && (surfaceFlags&2)!=0` (FUN_10001420). Pair state is fixed in the first
working phase. Ordinary and incremental masked copies repeat on S.pair→D.pair;
this separate pixel operation cannot be replaced with opacity adjustment.

The GYU argument is a4, not the whole a5. FUN_1008af60→100b2e30→100b2930 uses
it as reconstruction seed:0 takes the header seed;-1 bypasses shuffling.
For0x02000000/0x04000000 packings, it shuffles compressed bytes before decoding.
The packer is a separate GYU contract, not an unknown a5 flag. Non-GYU fallback
through FUN_100923e0 is not specified here.

## Geometry, copying and ownership

Pixel regions are clipped without scaling. FUN_10082a40 adjusts both sides
against surface bounds and rejects nonpositive final width/height. Negative
coordinates shift the opposite origin rather than simply clamping one side to 0.

FUN_10008e50 copies S/M pointers directly. The data destructor does not delete
them: it releases its own auxiliary DLT objects+0x60/+0x64 and string. The effect
destructor separately deletes backup+0x7C. cmdDrawLayer owns CG/fill sources
and temporary masks until synchronous drawLayer returns. Kind3 borrows from
the layer manager. Destination also comes from the manager; the executor
itself does not create a layer.

Kind3 does not snapshot pixels; mask518 reads the live source each update.
Self-copy/overlap is not converted into memmove: byte-copy traverses left-to-right
within rows and bottom-to-top between DIB rows without a full temporary buffer.
Overlap is not guaranteed to preserve the original source. Compatibility must
retain that ordering or establish valid-input restrictions. Palette/mask paths
also borrow the source; competing writes remain Q5.

Invalid kinds leave a null source; the alternative source24 branch may have
no valid resource. Invalid IDs have no established safe fallback. The original
must not be described as simply skipping such commands; behavior outside
valid preconditions is not guaranteed.

## Recovery scope

- Q1: valid surfaces, nonnegative destinations and Clear modes 1/255/518 are
  recovered. Other screen transitions form a separate contract.
- Q2: pixel origins in the other branch, unused layer a15/a16, tiling and interval
  thresholds are recovered. Exotic dimensions/file errors are not declared safe.
- Q3: low3 flags, palette, paired copy and a4 seed are established; complete packing
  and non-GYU fallback are out of scope.
- Q4: ordinary-call borrowing/lifetimes and lack of overlap snapshots are
  established. Concurrent source deletion belongs to Q5.
- Q5/Q6/Q7: cancellation/concurrency, saves and 2011 comparison remain open.

## Source identifiers

E1: RetouchSystem::cmdDrawLayer, Clear 2007 VA10064B60.
E2: UxAsyncSubsystem::drawLayer VA10045840 and TmAsyncDraw create/exec.
E3: internal TmAsyncDraw source/destination/rectangle setup.
E4: cmdLid2lid VA10061920. Addresses apply only to that2007 build,
not SDK 2011 or OpenEXhibit object addresses.
