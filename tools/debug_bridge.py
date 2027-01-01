"""OpenEXhibit local debug client. Run with --help for connection options."""
import argparse
import ctypes
import json
import math
from pathlib import Path
import shutil
import subprocess
import sys
import time
import zlib


class Bridge:
    def __init__(self, pid, timeout=30):
        import msvcrt
        self.timeout = timeout
        deadline = time.monotonic() + timeout
        while True:
            try:
                self.pipe = open(r"\\.\pipe\OpenEXhibit-" + str(int(pid)), "r+b", buffering=0)
                break
            except OSError as exc:
                if getattr(exc, "winerror", None) not in (2, 231) and exc.errno not in (2, 13):
                    raise
                if time.monotonic() >= deadline:
                    raise TimeoutError("No debug pipe for this PID") from exc
                time.sleep(.1)
        self.handle = ctypes.c_void_p(msvcrt.get_osfhandle(self.pipe.fileno()))

    def read(self, deadline):
        available = ctypes.c_uint32()
        while time.monotonic() < deadline:
            if not ctypes.windll.kernel32.PeekNamedPipe(
                    self.handle, None, 0, None, ctypes.byref(available), None):
                raise ConnectionError("Debug pipe disconnected")
            if available.value:
                data = self.pipe.read(min(available.value, 4194304))
                if not data:
                    raise EOFError("Empty pipe response")
                return data
            time.sleep(.002)
        raise TimeoutError("Engine did not respond")

    def send(self, cmd, **fields):
        request = (json.dumps(dict(cmd=cmd, **fields)) + "\n").encode()
        if len(request) > 16384:
            raise ValueError("Command too large")
        if self.pipe.write(request) != len(request):
            raise ConnectionError("Incomplete command")
        deadline = time.monotonic() + self.timeout
        data = bytearray()
        while b"\n" not in data:
            data.extend(self.read(deadline))
            if len(data) > 16777216:
                raise ValueError("Oversized header")
        header, _, pixels = data.partition(b"\n")
        result = json.loads(header)
        if not result["ok"]:
            raise RuntimeError(result["error"])
        if cmd == "screenshot":
            size = result["width"] * result["height"] * 4
            if not 0 < size == result["bytes"] <= 4096**2 * 4:
                raise ValueError("Invalid frame size")
            while len(pixels) < size:
                pixels.extend(self.read(deadline))
            if len(pixels) != size:
                raise ValueError("Frame length mismatch")
            result["pixels"] = bytes(pixels)
        return result

    def frame(self, mode="frame", id=None, overlay=False):
        from PIL import Image, ImageDraw
        meta = self.send("screenshot", mode=mode, id=id)
        image = Image.frombytes("RGBA", (meta["width"], meta["height"]), meta.pop("pixels")).convert("RGB")
        if overlay:
            info = self.send("inspect")
            draw = ImageDraw.Draw(image)
            for group, color in [("characters", "#00ffc0"), ("layers", "#ffc000")]:
                for item in info[group]:
                    if not item["visible"] or min(item["w"], item["h"]) <= 0:
                        continue
                    x, y = item["x"], item["y"]
                    draw.rectangle((x, y, x+item["w"]-1, y+item["h"]-1), outline=color, width=2)
                    label = f"{group[0]}{item['id']} ({x},{y})"
                    draw.text((max(x, 0)+2, max(y, 0)+2), label, fill=color, stroke_width=1, stroke_fill="black")
        return image, meta

    def start_script(self, file):
        state = self.send("pause")
        for _ in range(30):
            if state["state"] not in ("Boot", "WaitingVideo"):
                return self.send("load_script", file=file)
            self.send("advance")
            state = self.send("tick", ms=16)
        raise TimeoutError("Startup did not finish")

    def run_until(self, ip, ms=16, max_frames=3600, auto=False):
        for _ in range(max_frames):
            info = self.send("run_until", ip=ip, ms=ms)
            if info["hit"]:
                return info
            if info["changed_script"]:
                break
            state = info["state"]
            if state == "WaitingDialogue" and auto:
                self.send("advance")
            elif state in ("WaitingDialogue", "WaitingQuestion", "WaitingMenu", "WaitingConfig",
                           "WaitingUserDialog", "WaitingGallery", "Halted"):
                break
        else:
            raise TimeoutError("Frame limit reached before breakpoint")
        raise RuntimeError(f"Stopped before target: {info}")

    def record(self, path, duration_ms, fps=30, **options):
        if not 10 <= fps <= 60 or not 1 <= duration_ms <= 60000:
            raise ValueError("Use 10–60 fps and 1–60000 ms")
        ffmpeg = shutil.which("ffmpeg")
        if not ffmpeg:
            from imageio_ffmpeg import get_ffmpeg_exe
            ffmpeg = get_ffmpeg_exe()
        image, info = self.frame(**options)
        args = [ffmpeg, "-loglevel", "error", "-nostdin", "-n", "-f", "rawvideo",
                "-pixel_format", "rgb24", "-video_size", f"{image.width}x{image.height}",
                "-framerate", str(fps), "-i", "pipe:0", "-an", "-vcodec", "libx264",
                "-vf", "pad=ceil(iw/2)*2:ceil(ih/2)*2", "-pix_fmt", "yuv420p",
                "-crf", "16", "-movflags", "+faststart", str(path)]
        elapsed = 0
        with subprocess.Popen(args, stdin=subprocess.PIPE, creationflags=subprocess.CREATE_NO_WINDOW) as proc:
            for i in range(math.ceil(duration_ms * fps / 1000)):
                if i:
                    image, _ = self.frame(**options)
                proc.stdin.write(image.tobytes())
                target = min(duration_ms, round((i+1)*1000/fps))
                info = self.send("tick", ms=target-elapsed)
                elapsed = target
        if proc.returncode:
            raise RuntimeError(f"FFmpeg exited with {proc.returncode}")
        return info

    def execute(self, cmd, name=None, **fields):
        if cmd == "run_until":
            return self.run_until(**fields)
        if cmd == "tick":
            left = fields["ms"]
            if not isinstance(left, int) or not 0 <= left <= 60000:
                raise ValueError("Use 0–60000 ms")
            while left > 100:
                self.send("tick", ms=100)
                left -= 100
            return self.send("tick", ms=left)
        if cmd == "quick_load":
            result = self.send(cmd, **fields)
            for _ in range(120):
                if not result["loading"]:
                    return result
                result = self.send("tick", ms=16)
            raise TimeoutError("Quick load did not finish")
        if cmd not in ("record", "screenshot"):
            return self.send(cmd, **fields)
        path = Path(name or cmd).with_suffix(".mp4" if cmd == "record" else ".png")
        if path.exists():
            raise FileExistsError(path)
        path.parent.mkdir(parents=True, exist_ok=True)
        if cmd == "record":
            result = self.record(path, **fields)
        else:
            image, result = self.frame(**fields)
            with path.open("xb") as output:
                image.save(output, format="PNG")
        result["output"] = str(path.absolute())
        return result


def main():
    p = argparse.ArgumentParser(description=__doc__)
    connection = p.add_mutually_exclusive_group(required=True)
    connection.add_argument("--pid", type=int, help="connect to a running debug build")
    connection.add_argument("--game", type=Path, help="start a paused debug build in this game directory")
    p.add_argument("--exe", type=Path, default=Path(__file__).resolve().parents[1] /
                   "artifacts/windows/bridge/OpenEXhibit.exe")
    p.add_argument("--user-data", type=Path, help="override the separate debug save directory")
    p.add_argument("--batch", type=Path, help="UTF-8 JSON array of commands")
    p.add_argument("--script", help="start an RLD by filename after boot")
    p.add_argument("--until", type=int, help="skip dialogue up to this instruction in the current RLD")
    p.add_argument("--shot", type=Path, help="write a PNG at the current position")
    p.add_argument("--video", type=Path, help="record a silent MP4 from this position")
    p.add_argument("--seconds", type=float, default=5, help="video duration, up to 60 seconds")
    p.add_argument("command", nargs="?", help="command name, e.g. inspect")
    p.add_argument("fields", nargs="*", help="key=value, e.g. ms=16")
    args = p.parse_args()
    simple = args.script or args.until is not None or args.shot or args.video
    if simple:
        if args.batch or args.command or args.fields:
            p.error("Use shortcut flags separately from batch and command mode")
        if args.video and not .001 <= args.seconds <= 60:
            p.error("Use 0.001–60 seconds")
        jobs = []
        if not args.script:
            jobs.append(dict(cmd="pause"))
        if args.until is not None:
            jobs.append(dict(cmd="run_until", ip=args.until, auto=True))
        if args.shot:
            jobs.append(dict(cmd="screenshot", name=args.shot))
        if args.video:
            jobs.append(dict(cmd="record", name=args.video, duration_ms=round(1000*args.seconds)))
    elif args.batch:
        jobs = json.loads(args.batch.read_text(encoding="utf-8-sig"))
        if not isinstance(jobs, list):
            p.error("Expected an array")
    else:
        job = {"cmd": args.command or "inspect"}
        for field in args.fields:
            key, sep, val = field.partition("=")
            if not sep:
                p.error("Expected key=value")
            try:
                job[key] = json.loads(val)
            except json.JSONDecodeError:
                job[key] = val
        jobs = [job]
    if args.game:
        game = args.game.resolve(strict=True)
        if not args.user_data:
            key = zlib.crc32(str(game).casefold().encode())
            args.user_data = Path(__file__).resolve().parents[1] / "research/bridge-userdata" / f"{key:08x}"
        args.user_data.mkdir(parents=True, exist_ok=True)
        print(f"Debug user data: {args.user_data.resolve()}", file=sys.stderr)
        proc = subprocess.Popen([args.exe.resolve(), "--debug-bridge", "--game", game,
                                 "--user-data", args.user_data.resolve()], cwd=args.exe.resolve().parent)
        args.pid = proc.pid
        print(f"OpenEXhibit PID {proc.pid}", file=sys.stderr, flush=True)
    client = Bridge(args.pid)
    try:
        if args.script:
            print(json.dumps(client.start_script(args.script)), flush=True)
        for job in jobs:
            print(json.dumps(client.execute(**job)), flush=True)
    finally:
        client.pipe.close()


if __name__ == "__main__":
    main()
