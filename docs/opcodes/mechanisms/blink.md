# Layer blinking

[Opcode reference](../README.md) · [Instruction format](../FORMAT.md)

## Parameters

0x66 CSV contains slot, then three independent groups. Slots are0/1.
v1 group: `layer,high,low,highMs,lowMs,riseMs,fallMs,delayMs`.
The old seven-field group defaults delayMs=0. Negative layers are skipped
independently; later valid groups still execute.

After delay, coverage rises low→high in min(highMs, riseMs), holds high for
positive highMs-riseMs, falls in min(lowMs, fallMs), then holds low for positive
lowMs-fallMs. Cycle length is highMs+lowMs. Zero transition time is a step,
not division by zero. Coverage is integer0..16. Existing coverage is unchanged
until delay expires. Blink changes coverage, not layer visibility.

0x67 v1: a0 slot, a1 destroy. Legacy: slot 0, a0 destroy. False unregisters updates
and retains coverage; true also releases the layers. A new0x66 in the same
slot replaces the old effect without deleting its layers. The other slot continues.

## Implementation and limitations

UILayerManager owns two sets of up to three layers and computes phases from
elapsed milliseconds. UI layers and characters1000+N are supported;0x67 also
removes associated animations. Coverage changes alone do not reveal hidden Still layers.

Loading clears old Blink through layer/slot cleanup; title/start cancel both
slots. An ordinary RLD switch does not. Ctrl/Skip does not turn an infinite
cycle into a finite one:0x67, replacement or loading ends it.

Zero-length cycles are rejected (the original otherwise reaches modulo0);
negative durations clamp to 0. Complete physical aliases, competing-effect
ordering and original worker-thread timing are not reproduced separately.
Quick snapshots store phase in QFX1. Enhanced/native builders reject a new
snapshot during active Blink; an earlier native checkpoint may still be used.
Loaded quick-scene Blink resumes; pre-load scene Blink is cleared.

Clear has 12 starts and 9 ends. For example,0610a_03:31/35 blinks image1501 on
layer 300 at high16/low0 and 800/500 ms;0x67[0,1] removes the layer.
