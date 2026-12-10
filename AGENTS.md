# Working on OpenEXhibit

## Navigation

- Read docs/ARCHITECTURE.md for ownership and docs/README.md for public guides.
- Public documentation is English in docs/; preserve the Russian version in
  Docs-ru/ and README.ru.md. Do not remove it when updating translations.
- Opcode documentation lives in docs/opcodes; update the card and catalog.json,
  then run python tools/update_opcode_index.py. No game/decompilation is needed.
- Private work notes, original binaries, experiments and archived checks stay in
  ignored research/ and INS/. They must not be copied into public documentation.
- If local research/CURRENT_STATUS.md exists, read it for ongoing work context.

## Permanent rules

- C++17 / SDL2; working Windows toolchain: MSYS2 UCRT64.
- Do not launch the game, automated tests or CTest unless explicitly authorized
  by the user. The user performs visual/gameplay checks.
- Build only OpenEXhibit for runtime changes. Windows: ./build_msys2.ps1;
  standalone variant: ./build_msys2.ps1 -Static. Never kill a running game.
- Preserve original resources and saves. After a runtime fix, back up a local
  Clear_test/OpenEXhibit.exe before deployment; if locked, use another filename.
  Documentation/build preparation does not require game deployment.
- Android and Sailfish procedures are in docs/build/. Do not include game data,
  desktop saves, local credentials or signing keys in packages.
- Opcode handlers own IP and wait transitions; dispatch must not advance twice.
- Resolve resources through EngineConfig/ProjectPaths; no machine-specific
  runtime paths. Keep mutable images separate from the resource cache.
- Original, enhanced and quick saves have distinct format/restore contracts.
- Preserve useful smooth/modern behavior while documenting semantic differences.
  Do not call a missing result, wait or effect an intentional modernization.
- Account for every known field; mark uncertain semantics and version differences.
  Source/decompiler assumptions and implementation claims must be distinguished.
- Public opcode pages contain behavior and limitations, not playthrough reports,
  helper scenario contents or personal observations. Keep history locally.
- Maintain a local handoff summary when doing ongoing work. Public documentation
  describes the resulting project, not the chat timeline.
