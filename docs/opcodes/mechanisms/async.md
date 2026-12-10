# Asynchronous layer sequences

[Opcode reference](../README.md) · [Instruction format](../FORMAT.md)

## Simple form

CSV: `slot,duration,async,relative`, then up to six `layer,x,y,curve` groups.
Slots are0..6. async=0 waits for all targets; nonzero starts without waiting.
relative=0 supplies absolute endpoints; nonzero supplies current-position
offsets. Targets/coordinates use the supported expression parser. Negative
targets are skipped independently without discarding later groups.

Each slot owns independent targets, not one LayerTween. Preparation in an
active slot appends targets as TmAsyncMove::prepare does. 0x65 releases a slot;
completed targets are removed.

## Dotted form

CSV: `slot,negativeDuration`, then up to six `layer,spec` pairs; execution is asynchronous.

| Command | Meaning |
|---|---|
| 0 | Reset the program and builder |
| 1 | Capture/update current position without moving by itself |
| 2.x.y | Set builder cursor;-12345 captures the current coordinate during preparation |
| 3.ms.dx.dy.curve | Build a path from cursor to cursor+(dx, dy), then advance the cursor |
| 4.ms.dx.dy.curve | Relative movement from the position at execution time |
| 5 | Set a repeat anchor |
| 6.count | Repeat from the last anchor count additional times; negative means infinite |
| 7.slot.id | Start an effect in the sound slot |
| 8.count | Repeat the entire program count additional times; negative means infinite |
| 255 | End sequence |

Command2 is not a standalone teleport: append_cmd6 changes builder coordinates
without adding movement. The next3 uses that start point. Repeat2 means three
passes;0 means one pass; negative means infinite. The original has one last
repeat anchor, not a nested repeat stack. OpenEXhibit preserves that model.

## Timing, coordinates and curves

The executor stores the program and repeat counters without expanding the
list or imposing a1024-entry limit. Remaining frame time carries across segment
boundaries. Per-frame work is bounded at 4096 steps per target without truncating
the program or dropping accumulated time. Zero-duration segments finish immediately.

Curves0..3 are t, t², sqrt(t), log(elapsedMs+1)/log(durationMs+1).
Unsupported curve IDs are rejected. Character coordinates convert between body
position and offset using current resolution, not fixed width800. GUI51 remains
a virtual layer whose position is consumed by the textbox.

## Completion

0x65 false cancels the group at current coordinates without resetting offsets.
True waits for every target in the slot. Infinite programs do not finish alone.
During a wait, Ctrl/Skip commits finite-path endpoints and cancels infinite
targets in that slot at their current positions. The latter is a safe adaptation,
not proven equivalence to original drawLastPosition for infinite programs.
Static finite repeats can fast-forward without visiting every cycle; dynamic
programs use the same per-frame budget until completion.

Character exit cancels only that character's movement. Layer removal removes
only its target. Load/clear reset all programs. Slots operate independently.

## Remaining limits

The complete cmdLid2lid map, background target-1/other aliases, exact thread
timing, multiple programs on one layer and timing changes during re-registration
remain separate work. The original cmdEnterMove skips target-1 in these CSV forms.
Command7 loads sound during execution; the original prepares it earlier.
Fast-forward omits sound events. Unsupported/truncated commands log an error
rather than silently starting a partially parsed path. Negative segment durations
are rejected instead of converted to unsigned. Active programs are recorded
in quick QFX1; this change did not extend native/enhanced formats. 0x64/65 are
not complete for every game/combination.
