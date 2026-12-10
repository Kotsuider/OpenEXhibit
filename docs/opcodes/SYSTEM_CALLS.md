# 0x0B system subcommands

[Opcode reference](README.md) · [0x0B instruction](0B.md)

The first CSV field selects a subcommand. Numbers below are decimal.
This is a purpose catalog, not a claim that every field or implementation
has been completely recovered.

| Number | Purpose |
|---:|---|
| 0 | Go to title (liteLoadTitle) |
| 1 | Exit through liteLoadExit |
| 2 | Load menu with result register and coordinates |
| 3 | Restart the engine |
| 8 | Open Config |
| 23 | Set system flag 0 |
| 24 | Execute a prepared load (execLoad) |
| 25 | Open an external address/file after system_dialog (ShellExecuteA) |
| 26 | Powered by RETOUCH / static overlay |
| 27 | Cancel Skip (skipCancel) |
| 28 | Cancel Auto (autoCancel) |
| 29 | Disable/control GUI item availability; exact FUN_10097720 contract needs analysis |
| 30 | Store one of five setting/substitution strings; exact purpose remains open |
| 31 | Utility surface/copy operations with negative submodes |
| 32 | Create a working surface (createWorkSurface) |
| 33 | Mark CG viewed (experienceCg) |
| 34 | Change surface/billboard flags, submodes0/1/2 |
| 35 | Prepare/replace an audio-channel effect WAV, from res/s/e and internal calls |
| 36 | Override Load page coordinates (defLoadPageOverride) |
| 37 | Check save existence and write a register result |
| 38 | Set a local flag (cmdSetLocalFlag) |
| 39 | Mark a CG/sound/scene range experienced, families0/1/2 |
| 40 | Check CG/sound/scene experience and control GUI item availability |
| 41 | Configure one of eight SelectItemManagers; exact fields remain open |
| 42 | Resource viewer:0 characters,1 events,2 DLT,3 movie,4 video,5 alternate event form |
| 43 | Show a user dialog with a result register |
| 44 | Set system flag 1 |
| 45 | DVD/file check with result code; fields remain open |
| 46 | Batch assignment of register/local-bit/experience ranges with a condition |
| 47 | Set T1 (scene/part title) from a literal or another T |
| 48 | Set local system register5 |
| 49 | Control GUI item by lid/ID/condition; exact FUN_100977e0 action remains open |
| 50 | Utility GUI surface-list construction/configuration using expressions; exact purpose remains open |
