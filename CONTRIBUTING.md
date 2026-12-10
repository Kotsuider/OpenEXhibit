# Contributing

Start with the [architecture](docs/ARCHITECTURE.md), [build guides](docs/README.md)
and [opcode reference](docs/opcodes/README.md). The project uses C++17 and SDL2.
Make changes in the subsystem that owns the state; do not add machine-specific
paths to runtime code.

## Changing a command

1. Identify the command profile/version and every field position, including unknowns.
2. Separate original semantics from the current OpenEXhibit implementation.
   Do not infer a flag's meaning solely from a variable name or one resource value.
3. Describe startup, waiting, cancellation, terminal state and side effects.
4. Update `docs/opcodes/XX.md` and `catalog.json`. Regenerate the index with
   `python tools/update_opcode_index.py`; no game or decompilation is needed.
5. Document compatibility limits and intentional modern differences.

Execution reports, screenshots, verification dialogue and discussions of user
observations do not belong in the opcode reference. Keep them locally.
A missing command, result or wait does not become an intentional modernization
simply because the architecture differs.

## Code and validation

Handlers own IP/wait transitions. Do not advance IP again in the dispatcher.
Resource paths go through EngineConfig/ProjectPaths; mutable pixel copies
remain separate from cached originals. Native, enhanced and quick formats
must not change implicitly.

For source/build changes, build the relevant target while preserving game
files and profiles. In this workflow the agent does not launch the game or
automated game tests; visual checks are performed by the user. Report what
was actually validated without treating a successful build as compatibility.
Legacy research checks are not part of the public build.

Original code/documentation contributions use [MIT](LICENSE). Imported components
must retain their original attribution and licenses. Do not add game assets,
original executable code, decompilations or personal data.
