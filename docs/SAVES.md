# Saves

## Three independent paths

| Type | Purpose | Limitations |
|---|---|---|
| `save_mode=original` | Ordinary slots in the original game format, using native checkpoint/replay | Not an exact snapshot of arbitrary dialogue; compatibility depends on the supported original save variant |
| `save_mode=enhanced` | Separate OpenEXhibit enhanced slots in `userdata/openexhibit/saves` | The original engine cannot read them |
| Quick | OpenEXhibit quick snapshots, independent of `save_mode` | A separate format, not a replacement for ordinary native slots |

CLI `--user-data` sets the profile root; otherwise the game's `USER_FOLDER`
is used. Switching modes does not automatically convert existing slots.
Back up the profile before moving it between engine versions.

## Enhanced and quick snapshots

Supported state includes the scene, dialogue/choice, current text page,
characters, prepared movement, and supported phases of the camera, DLT,
Handycam, Weather and some UI operations. Data is serialized, not SDL pointers;
resources and textures are recreated on load. Readers for earlier snapshot
versions handle files without the newer optional sections.

Arbitrary VM instruction state is not fully serializable. Saving may be
rejected before writing during an unsupported blocking transition, video,
audio fade or unfinished character transition. Restoring a particular effect
depends on its implementation, not merely on quick-save availability.

The saved dialogue page is restored fully printed. If the font or text area
changes between saving and loading, pages are recalculated and the saved
page index is clamped to the new page count.

## Storage

`save_storage.*` owns safe writes, separate namespaces and recovery from
incomplete operations. `original_save_*` handles native formats/metadata;
`enhanced_save.*` handles enhanced records; `quick_scene_state.*` and
`script_vm_quick_*` handle scene snapshots. Android profiles are separated
from game resources and from each other. Desktop profiles are not copied
into mobile profiles automatically.
