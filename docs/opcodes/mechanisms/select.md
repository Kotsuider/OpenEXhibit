# Choice item control

[Opcode reference](../README.md) · [Instruction format](../FORMAT.md)

## SelectItem

0x5A CSV: `itemExpression,layer,flags,condition`.
cmdCtrlSelectItem95989 evaluates itemExpression, remaps layer, checks
liteCheckCondition and applies flags. Low-bit masks:

| Mask | Operation |
|---|---|
| 1 | Increment availability counter |
| 2 | Decrement availability counter |
| 4 | Increment visibility counter |
| 8 | Decrement visibility counter |

The first bit wins within each pair. These are counters, not Boolean writes,
as shown by FUN_100976e0/97720/97760/977a0 → FUN_100ba460/ba4f0/ba380/ba410.
A nonnegative count means enabled. Unavailable buttons are dimmed, do not
highlight and cannot be pressed. Hidden buttons are neither drawn nor interactive.
A false condition changes nothing.
