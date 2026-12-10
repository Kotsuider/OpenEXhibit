# Conditions, CALL and RET

[Opcode reference](../README.md) · [Instruction format](../FORMAT.md)

## CALL/RET conditions (0x16/0x17)

liteCheckCondition90870 evaluates up to five conditions together (AND).
Type/index/comparison triples start at a1; right operands are s0..s4.
A negative type disables that condition. Types:0 story R,1 system S,2 string T.
S addressing accounts for S15-relative indices>=1000000.
Numeric comparisons:0 equal,1 not equal,2 greater,3 greater-or-equal,
4 less-or-equal,5 less. String comparisons:0 equal,1 not equal.
Numeric expressions use the supported subset of the engine parser.
Unknown types/operations are rejected conservatively.

Clear contains240 RET instructions, including two conditional CGMode cases:
R1308==R1309 and R1301>=9. CALL uses the same complete condition mechanism.
Local block-counter restoration belongs to[0x05](../05.md).
The special loading billboard is not yet reproduced.
