# Fade groups

[Opcode reference](../README.md) · [Instruction format](../FORMAT.md)

## Original contract

0x69 CSV: slot, async, then up to eight `layer,targetCoverage,durationMs,delayMs`
groups. Slots0..9; async=0 waits for the slot, nonzero continues the scenario.
Layer uses calcExpression/cmdLid2lid. Negative targets are skipped independently.
OpenEXhibit retains logical IDs without subtracting physical offsets again.

Target is coverage 0..16, not show/hide. Initial coverage is captured when the
target is prepared, before delay. It remains unchanged until delay ends, then
linearly interpolates on the integer scale. With duration 0 the target value
is set after delay. If already at target, the original completes immediately
without a useless delay. FUN_1009dfb0(..., coverage,0xff) does not toggle visibility.

0x6A: a0 slot, a1 wait, a2 renderLast (parameterVersion1 only). Legacy forms do
not read a2. False wait cancels immediately; true waits for all slot targets.
renderLast=true commits all final coverage values before release; false keeps
current values. Layers are not deleted, and this is not a global engine fade
wait. Normal asynchronous completion retains target descriptions for later
renderLast, matching TmAsyncFade.

## Implementation

ui_fade_groups.cpp stores per-slot targets with individual timers.
WaitingLayerFade replaces a max(duration) timer. Slots are independent.
The shared remainingFadeMs includes group delays for other consumers but does
not determine0x6A behavior.

0x69 changes UI/character1000+N coverage without clearing StillHidden or forcing
hidden layers visible. Preparing a group fade cancels the target's old standalone
surface fade only. Removing a layer removes its targets, not the rest of the
group. Loading/title/start cancel old groups; ordinary RLD changes retain them.

Ctrl/Skip commits active targets, including delayed ones; the wait then releases
the requested slot. This adapts to SDL rather than claiming exact threaded wait timing.

## Quick snapshots

QFX1 retained its magic while payload 2 added slots/targets with from/target,
duration, delay, elapsed, active. Completed descriptions are also retained for
renderLast. Readers accept v1/v2; old standalone UI fades without deletion map
to implicit slot 0, matching the old global-wait model. Missing v1 character
fades cannot be reconstructed. A v1-only EXE cannot read v2. Legacy quick files
without QFX1 remain readable. Native/enhanced formats were not changed by this
addition; their builders reject active groups not representable in their profiles.

## Limits

Complete physical aliases, fade/Blink/other-effect competition on one surface,
and re-registration of an active TmAsyncFade remain open. Each new target's
clock starts at preparation in OpenEXhibit; exact shared-clock behavior needs
separate analysis. Negative duration/delay is rejected instead of unsigned wrap.
Visibility and physical-layer ordering are not inferred from incomplete evidence.
