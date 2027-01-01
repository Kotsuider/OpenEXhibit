# Project structure and architecture

## Directories

| Directory | Contents |
|---|---|
| `src/` | C++ implementation |
| `include/` | Headers, state models and embedded pl_mpeg |
| `android/` | Gradle project, Compose launcher and SDLActivity |
| `cmake/` | Platform dependency integration |
| `packaging/` | Android SDL patch, icon artwork, Sailfish desktop/launcher |
| `rpm/` | SailfishOS package spec |
| `tools/` | Maintained build, conversion and documentation tools |
| `docs/` | Guides and the standalone opcode reference |
| `.vscode/` | Shared build tasks and C++ settings |

Build trees `build*`, `deps`, `artifacts`, original binaries in `INS`, local
research in `research`, and game profiles are excluded from publication.

## Execution

`main.cpp` selects game/profile roots, loads configuration and creates `Engine`.
`Engine` owns the SDL window/renderer, audio and event/update/render loop.
`ScriptVM` is a scene and coordinates RLD execution, pending operations and
visual state. Splitting its implementation into cpp files does not by itself
separate ownership of all its state.

The dispatcher in `script_vm.cpp` routes each instruction to a
`script_vm_opcodes_*.cpp` group. A handler owns IP changes and wait state;
the dispatcher must not increment IP a second time. Effects advance during
update, input may finish an interruptible wait, and render displays current state.

| Subsystem | Modules |
|---|---|
| Paths and INI | `project_paths`, `engine_config` |
| RLD and registers | `rld_script`, `game_state`, `register_state`, `script_expression` |
| Backgrounds/transitions | `script_vm_background_draw`, `script_vm_layer_draw`, `script_vm_draw_zoom`, `script_vm_scene_effects`, `image_operations` |
| Camera and effects | `camera`, `handycam`, `script_vm_handycam`, `script_vm_weather` |
| Characters | `character_manager`, `character_enter`, characters handlers |
| UI | `ui_layer_manager`, `ui_async_sequence`, `ui_fade_groups`, `ui_compositing` |
| Text and windows | `textbox_ui`, `textbox_paging`, `config_modal`, `save_load_menu`, `script_vm_modals` |
| DLT and media | `delta_animation`, `script_vm_delta_surfaces`, `audio_manager`, `video_player`, `gyu_loader`, `font_resolver` |
| Saves | `save_storage`, `original_save_*`, `enhanced_save`, `quick_scene_state`, `script_vm_quick_*` |

## State boundaries

The source-resource cache is separated from mutable screen/layer surfaces.
CPU images hold pixels and, when needed, indices/palettes. SDL textures belong
to the renderer and are not serialized. Surface changes require checking
loading, caching, restoration and release together.

Modal input/update routing lives in `script_vm_modals.cpp`. Completing a modal
must not advance IP twice; loading clears temporary cancellation results
before scene restoration. There is no single abstraction for every wait yet:
ScriptVM stores separate effect states and timers.

Native checkpoints, enhanced saves and quick snapshots have different
contracts. Refactoring one must not silently change another format.
Shared phase data belongs in snapshot models; platform pointers remain outside them.

## Platforms

Android: `MainActivity.kt` owns the Compose library/settings; `Library.kt`
owns game descriptors, covers and profiles; `GameActivity.java` hosts the
separate SDL process; `android_platform.cpp` provides the platform adapter.

Sailfish: `sailfish_presentation.*` handles fullscreen, orientation and input
coordinate conversion; `packaging/sailfish/` provides launch/desktop integration.
The VM and decoders are shared. Platform code must not embed a particular
user's paths, device address or game saves.

## Windows debug bridge

The [debug bridge](DEBUG_BRIDGE.md) requires both the CMake option
`OPENEXHIBIT_DEBUG_BRIDGE=ON` and the launch flag `--debug-bridge`.
`src/engine.cpp` polls `src/debug_bridge.cpp` on the game thread. The bridge
controls VM updates and captures logical frames through SDL. The Python
client in `tools/debug_bridge.py` handles batches, annotations and encoding.
