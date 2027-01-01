# Windows debug bridge

Use MSYS2 UCRT64 with mingw-w64-ucrt-x86_64-jsoncpp. Run from the project root. Substitute the PID printed by the client for 1234. An FFmpeg executable on PATH can replace imageio-ffmpeg.

```powershell
./build_msys2.ps1 -Static -DebugBridge
python -m pip install Pillow imageio-ffmpeg
python tools/debug_bridge.py --game "D:\Games\Example" inspect
python tools/debug_bridge.py --pid 1234 --batch tools/bridge_capture.json
python tools/debug_bridge.py --pid 1234 registers bank=R start=100 count=40
python tools/debug_bridge.py --pid 1234 screenshot mode=scene name=picture overlay=true
python tools/debug_bridge.py --pid 1234 resume
```

The launcher starts artifacts/windows/bridge/OpenEXhibit.exe paused with --debug-bridge and a per-game save directory in research/bridge-userdata. Use --user-data with a copy to replay existing saves. Set this option yourself when launching the executable directly. Ordinary builds omit the pipe.

## Controls

- inspect, layers and characters show the next instruction and scene objects. registers reads up to 256 values from bank R, S or T using start and count.
- pause freezes VM updates and game input. resume restores them. The window can still be closed.
- step dispatches one instruction in Running. tick ms=250 advances time and script execution in slices of up to 100 ms.
- run_until ip=283 stops before dispatch within the current script. Defaults are ms=16, max_frames=3600 and auto=false. auto=true advances dialogue only. Choices, file changes and frame limits interrupt the batch.
- advance completes typing, turns the page or leaves the line. It sends Enter during boot or video. select id=1 picks an active answer or menu button.
- load_script file=example.rld loads an RLD basename without replaying previous scripts. quick_load slot=1 requests quick slot 1–3 and waits for the transition. Check the returned filename and IP.
- screenshot name=picture exports a logical-size PNG. Choose mode=frame, scene, actor or layer. The scene preset uses the internal picture pass without dialogue UI. Actor and layer require id and render on black. overlay=true draws pre-viewport scene bounds.
- record name=clip duration_ms=3000 fps=30 uses the same frame options and exports silent MP4 at 10–60 fps for up to 60 seconds. Recording advances the paused VM and leaves it paused. Audio, movies and some UI timers retain independent clocks.

[Example batch](../tools/bridge_capture.json) captures three seconds from the current position. Output files must be new. The local Windows pipe OpenEXhibit-<PID> serves one client. Send one newline-terminated JSON object of up to 16 KiB and await a JSON line before sending another request. For screenshot, read exactly the announced bytes of RGBA32 after the line. Python handles encoding, annotations, batches and repeated run_until requests. Each engine request checks the breakpoint before dispatch during one update. VM and SDL operations stay on the game thread.

## Quick capture

Use the shortcut flags separately or together. They cannot be mixed with a command or `--batch`. Replace `scene.rld` and 42 with a filename and zero-based instruction index from your script. `--script` advances through startup and loads the RLD. It skips earlier scripts and can retain state from a running session. `--until` advances dialogue and stops at choices or script changes. `--shot` saves a PNG before recording. `--video` records a silent MP4 for five seconds by default. The game stays paused. For an existing instance, replace `--game` and its path with `--pid` and the process ID.

```powershell
python tools/debug_bridge.py --game "D:\Games\Example" --script scene.rld --until 42 --shot research/frame --video research/clip --seconds 3
```

## Check a single opcode

Start from the current RLD with the target still ahead. If the effect depends on an earlier script, reach the scene through normal play or load a copied save. The default debug profile is reused for the same game path. For a clean run, supply a new directory with `--user-data` at launch. Connecting by PID keeps the process's existing profile.


```powershell
python tools/debug_bridge.py --pid 1234 --until 42
python tools/debug_bridge.py --pid 1234 inspect
python tools/debug_bridge.py --pid 1234 screenshot name=research/check/before
python tools/debug_bridge.py --pid 1234 step
python tools/debug_bridge.py --pid 1234 inspect
python tools/debug_bridge.py --pid 1234 --batch tools/bridge_capture.json
```

1. Continue only if the first command succeeds with `hit=true`. Check `file`, `ip`, `state`, `opcode` and `version`. IP counts instructions from zero. Opcode numbers in JSON are decimal, so 116 corresponds to [0x74](opcodes/74.md).
2. Compare the two inspections. A single dispatch may enter a wait without changing IP. The [capture batch](../tools/bridge_capture.json) records the following three seconds under `research/captures/`. It advances time and can execute subsequent instructions. It never advances dialogue explicitly. Choose fresh output names before repeating.
3. Use `mode=frame` for comparison with the game window. Use `mode=scene` to isolate the picture pass, which can exclude interface layers. Use `mode=actor id=3` or `mode=layer id=100` with an ID from inspection to check individual assets. Overlay rectangles use coordinates before camera cropping. An isolated render on black cannot establish final transparency or draw order.

### Reading inspect

| Fields | Meaning |
|---|---|
| `paused`, `clock_ms`, `loading` | Bridge pause, VM clock and quick-load transition. The VM can be paused in any state. |
| `file`, `ip`, `opcode`, `version` | Script basename and cursor. Opcode and parameter version appear only at a valid instruction. |
| `background`, `clip`, `delay_ms` | Background ID, optional custom viewport [x, y, width, height] and delay timer. |
| `characters[]` | ID, bounds, visibility, alpha, pose, face, position slot, draw slot and filter strength. |
| `layers[]` | ID, bounds, visibility, alpha, texture path, mask slot and optional buttons. |
| `speaker`, `text`, `choices`, `group` | Dialogue, optional answer IDs and text, active menu group. |

In `WaitingQuestion` use a positive ID from `choices`. In `WaitingMenu` check `layers[].buttons[]`, visibility, `enabled` and the active group if nonnegative. `select` clicks the button center, which may be covered. In `WaitingDialogue` repeat `advance` as needed. Use `tick` for timed effects. For manual input issue `resume`, interact, then `pause`.

## Check a quick load

Use a copy of a [save profile](SAVES.md) with an existing quick slot. Finish startup and any video first. The bridge exposes quick loading only. Create saves or open ordinary slots through the game UI while resumed.

```powershell
python tools/debug_bridge.py --pid 1234 pause
python tools/debug_bridge.py --pid 1234 quick_load slot=1
python tools/debug_bridge.py --pid 1234 inspect
python tools/debug_bridge.py --pid 1234 screenshot name=research/check/restored
```

The client polls up to 120 updates of 16 ms until `loading=false`. Verify the restored file, cursor, text, actors and image against the expected scene. A completed transition alone does not confirm that the expected state was restored.

## Python and the pipe

Run from the repository root and replace 1234 with the engine PID. Closing the connection leaves the engine in its current pause state.

```python
from tools.debug_bridge import Bridge

bridge = Bridge(1234)
try:
    bridge.send("pause")
    state = bridge.send("inspect")
    print(state["file"], state["ip"], state["state"])
    for actor in state["characters"]:
        if actor["visible"]:
            image, meta = bridge.frame("actor", id=actor["id"])
            print(actor["id"], actor["pose"], image.size)
    bridge.execute("screenshot", mode="scene", name="research/check/scene")
finally:
    bridge.pipe.close()
```

- [Bridge.send](../tools/debug_bridge.py) sends one request. [The engine](../src/debug_bridge.cpp) accepts `tick` and `run_until` with integer `ms` from 0 to 100. Raw `run_until` also requires `ip` and returns `hit` and `changed_script` after at most one update.
- `Bridge.execute` implements CLI behavior, including splitting ticks up to 60000 ms, repeated breakpoint checks, quick-load polling and writing files. `Bridge.frame` returns a Pillow RGB image and metadata. `Bridge.start_script` handles startup before `load_script`, which accepts only a basename ending in lowercase `.rld`.
- A batch is a UTF-8 JSON array executed in order. The first error stops execution. Earlier actions and files remain. CLI values use JSON literals such as `auto=true`, with plain strings accepted as a fallback.
- The endpoint is `\\.\pipe\OpenEXhibit-<PID>`. Responses contain `ok=true` or `ok=false` with `error`. A successful screenshot includes `width`, `height` and `bytes`, followed by width × height × 4 bytes. Each dimension is limited to 4096 pixels.

## Common stops

| Message | Action |
|---|---|
| `No debug pipe for this PID` | Check the engine PID, bridge build, startup flag and whether another client still holds the connection. |
| `close the active modal first` | Resume and close the menu, backlog or popup, then pause again. Inspection, ticks and screenshots remain available on pause. |
| `Stopped before target` | Inspect the current file and wait state. Resolve the choice or select a new IP in the new file. |
| `Frame limit reached before breakpoint` | Check that the route actually reaches the instruction. Adjust `max_frames` for long effects. |
| `FileExistsError` | Change the output name or copy the batch and edit its paths. |
