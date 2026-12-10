# DLT queues

[Opcode reference](../README.md) · [Instruction format](../FORMAT.md)

## Original contract

0x79: slot, then up to six animID, frameInterval pairs. A negative animID ends
the list;-1 interval uses the file. prepareAnimations52163/48136 calls
prepareAnimation48074 → tmPrepareDelta61931 → TmAsyncDelta::prepare33959.
Entries append to the current slot rather than replacing its live stream.
Preparation neither starts the stream nor exits its loop. UxAdvSystem stores
the final appended ID separately.

0x7A: slot, targetID, previousID. exitLoopAnimation48110:

1. previousID=-1 defaults to targetID-1.
2. startNotify(previousID) waits for that current/future stream identity or
   executor completion.
3. tmNextDelta → nextRequest marks the current stream.
4. targetID>=0 waits for its start; otherwise it returns immediately.

nextRequest12742 does not seek frames. FUN_10048340/100488d0 checks the flag
at the end marker and ends the stream instead of looping. Finite animations
end naturally. TmAsyncDelta::exec31479 pops the queue while retaining the
physical layer and signals the corresponding start identity.

Pseudo-C incorrectly shows unaff_retaddr in startNotify12756. Instructions
100083f0..10008490 read its one stack argument, compare it with currentData+d5a0
and wait on an event if needed. This is a stream ID, not a frame number or return address.

0x7B: slot, deduplicate, then up to six animID, frameInterval pairs.
appendAnimations52207 compares the new list's last ID with the stored tail.
If deduplicate is true and they match, nothing is appended. Otherwise it
appends and calls exitLoopAnimation(slot, firstNewID, oldTailID). This is not
merely nonblocking append: it waits for the old tail, exits that loop and
waits for the first new stream to start.

## Implementation and limits

Each slot stores streamTag, tailTag and prepared DLT queue. 0x76 starts with
streamTag=animID; original0x74 uses streamTag0, tailTag=animID. A whole new
batch is loaded before appending, avoiding partial additions after file errors.
The256-pending-resource limit is OpenEXhibit's, not an established original limit.

The next stream inherits coverage and active fade of the physical surface.
Before its first frame, the previous image is retained if dimensions match.
Slots are independent. 0x75 wait=true waits for the entire queue; fading/stopping
releases it with the slot. Ctrl forces the awaited stream/transition forward
to the requested entry or finite queue end: an SDL adaptation, not exact
worker/event timing.

Physical aliases, differing dimensions, masks, experienceCg, exact frame/end-marker
timing and registering already completed executors remain open. Waiting on an
unstarted prepared slot does not reproduce the whole original event lifecycle.
Notifications are VM/frame state, not separate threads or Win32 events.
This queue work did not rewrite the DLT pixel decoder.

## Quick snapshots

QFX payload 5 stores the pending queue, streamTag/tailTag, loop-exit request and
temporarily inherited displayed frame. Queue resources/textures are prepared
before replacing the old scene. v1..v4 remain readable; they had no queue state.
For older DLT snapshots, streamTag/tailTag default to resource ID because the
old format did not record the 0x74/76 distinction. Exact ID transitions after
loading those files are not guaranteed. This addition did not change native/enhanced formats.
