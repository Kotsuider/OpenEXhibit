"""Record one event route against a prepared game directory."""
import argparse
import json
import re
from pathlib import Path
import subprocess
import sys
import time

import numpy as np
import psutil
from PIL import Image

from capture import Capture
from launch import japanese
from media import Movie, FPS
from prepare import FILES, check_ini, files, saves, sha, translated_files
from window import find, info, send, user, windows

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from debug_bridge import Bridge


def require_idle():
    for p in psutil.process_iter(["name"]):
        if (p.info["name"] or "").lower() == "exhibit.exe":
            raise RuntimeError(f"ExHIBIT PID {p.pid} still running")


def verify(game):
    check_ini(game)
    manifest = json.loads((game / "reference.json").read_text("utf8"))
    source = Path(manifest["source"]).resolve(strict=True)
    if game.is_relative_to(source) or source.is_relative_to(game):
        raise ValueError("Unsafe copy")
    allowed = [*FILES, "reference.json", "res", "rld", "userdata", "profiles"]
    if (game/"ru.json").is_file():
        hashes = json.loads((game/"ru.json").read_text("utf8"))
        if set(hashes) != set(translated_files(game)):
            raise ValueError("Changed translation file list")
        if any(sha(game/name) != digest for name, digest in hashes.items()):
            raise ValueError("Translation or font changed")
        allowed.extend(["ru.json", "translation", "OpenExHIBIT.ini", "OUCTSfontD1.ttf"])
    if (game/"hook.json").is_file():
        hook = json.loads((game/"hook.json").read_text("utf8"))
        if set(hook) != {"version.dll", "fontconf.ini"} or any(
                sha(game/name) != digest for name, digest in hook.items()):
            raise ValueError("Changed compatibility module or font settings")
        allowed.extend([*hook, "hook.json", "clear_hook.log"])
    extra = [p.name for p in game.iterdir() if p.name not in allowed]
    if extra or any(p.is_symlink() or p.is_junction() for p in game.iterdir()):
        raise ValueError(f"Unexpected files or links in copy: {extra}")
    if set(files(game)) != set(manifest["files"]):
        raise ValueError("Game file list changed")
    cache = game/"profiles"/"verified.json"
    key = sha(game/"reference.json")
    saved = json.loads(cache.read_text("utf8")) if cache.exists() else {}
    stamps = {}
    for name, digest in manifest["files"].items():
        path = game / name
        stat = path.stat()
        stamps[name] = [stat.st_size, stat.st_mtime_ns]
        if name in FILES or saved.get(key, {}).get(name) != stamps[name]:
            if sha(path) != digest:
                raise ValueError(f"Modified file {name}")
    cache.parent.mkdir(exist_ok=True)
    cache.write_text(json.dumps({key: stamps}), "utf8")
    return source


def area(im, box):
    return np.asarray(im.crop(box), dtype=np.int16)


def difference(a, b):
    return float(np.abs(a-b).mean())


class Session:
    def __init__(self, out, proc, hwnd, bridge, log):
        self.out, self.proc, self.hwnd, self.bridge, self.log = out, proc, hwnd, bridge, log
        w, h = info(hwnd)[2:]
        scale = min(w/800, h/600)
        self.offset = (round((w-800*scale)/2), round((h-600*scale)/2))
        self.scale = scale
        self.box = (*self.offset, w-self.offset[0], h-self.offset[1])
        log.update(pid=proc.pid, size=[w, h], field=self.box, dpi=user.GetDpiForWindow(hwnd))
        self.start = time.monotonic()
        self.capture = Capture(proc, hwnd)
        self.movie = None
        self.previous = None
        self.last = 0
        self.base = None
        self.timestamps = (out / "frames.jsonl").open("w")
        self.target = hwnd
        if not bridge:
            child = user.FindWindowExW(hwnd, 0, "FCChildWindow", None)
            viewport = user.FindWindowExW(child, 0, "FCViewport24", None) if child else 0
            if viewport and info(viewport)[2:] == (w, h):
                self.target = viewport

    def close(self):
        try:
            self.capture.close()
        finally:
            self.timestamps.close()
            if self.movie:
                self.movie.close()

    def guard(self):
        if (self.out / "STOP").exists() or time.monotonic()-self.start > 100:
            raise InterruptedError("Stop requested or time limit exceeded")
        current = windows(self.proc)
        if self.hwnd not in current or any(d[0] == "#32770" for d in current.values()):
            raise RuntimeError(f"Window missing or unexpected dialog: {current}")
        if user.IsIconic(self.hwnd) or list(current[self.hwnd][2:]) != self.log["size"]:
            raise RuntimeError("Window minimized or resized")

    def frame(self, deadline):
        while time.monotonic() < deadline:
            self.guard()
            if self.capture.error:
                raise self.capture.error
            latest = self.capture.latest
            if latest and latest[0] > self.last:
                break
            time.sleep(.008)
        else:
            raise TimeoutError("No fresh frame or landmark timeout")
        stamp, raw = latest
        if self.last and stamp-self.last > .5:
            self.log.setdefault("capture_gaps_ms", []).append(
                [round((self.last-self.start)*1000), round((stamp-self.start)*1000)])
        self.last = stamp
        if not self.movie:
            self.movie = Movie(self.out / (self.log["engine"] + ".mp4"), raw.size)
            self.base = stamp
        index = round((stamp-self.base)*FPS)
        while self.movie.count < index:
            self.movie.write(self.previous)
        if self.movie.count == index:
            self.movie.write(raw)
        self.previous = raw
        self.timestamps.write(json.dumps([round((stamp-self.start)*1000), index])+"\n")
        return raw.crop(self.box).resize((800, 600)), index

    def action(self, step):
        self.guard()
        action = step.get("action")
        if not action:
            return time.monotonic()
        if not self.bridge and user.GetForegroundWindow() != self.hwnd:
            raise RuntimeError("Focus lost before input")
        if action in ("select", "advance") and self.bridge:
            self.bridge.send("pause")
            try:
                t = time.monotonic()
                self.bridge.send(action, **({"id": step["button"]} if action == "select" else {}))
            finally:
                self.bridge.send("resume")
            return t
        if action not in ("move", "select", "advance"):
            raise ValueError(action)
        x, y = [round(n*self.scale)+o for n, o in zip(step["point"], self.offset)]
        pos = x | (y << 16)
        t = time.monotonic()
        send(self.proc, self.target, 0x200, 0, pos)
        if action != "move":
            time.sleep(.04)
            self.guard()
            if user.GetForegroundWindow() != self.hwnd:
                raise RuntimeError("Focus lost before click")
            t = time.monotonic()
            send(self.proc, self.target, 0x201, 1, pos)
            time.sleep(.045)
            send(self.proc, self.target, 0x202, 0, pos)
        return t

    def event(self, step, templates):
        key, box = step["id"], step["box"]
        print(key, flush=True)
        marker = None
        if templates:
            with Image.open(templates / (key+".png")) as im:
                marker = area(im, box)
        if self.previous and time.monotonic()-self.last > 1:
            raise TimeoutError("Stale capture before input")
        before = area(self.image, box) if self.previous else None
        started = self.action(step)
        deadline = started + step.get("timeout", 12)
        response = previous = stable = None
        samples = 0
        moves = 0
        while True:
            if step.get("action") == "move" and moves < 100:
                x, y = step["point"]
                self.action(dict(step, point=[x + moves % 2, y]))
                moves += 1
            self.image, index = self.frame(deadline)
            if self.last < started:
                continue
            part = area(self.image, box)
            if before is not None and response is None and difference(part, before) > .6:
                response = round((self.last-started)*1000)
            if previous is None or difference(part, previous) > .18:
                stable, previous, samples = self.last, part, 0
            samples += 1
            if self.last-started < step.get("min", .7) or samples < 3 or self.last-stable < .35:
                continue
            if before is not None and (response is None or difference(part, before) <= .6):
                continue
            if part.std() < 5 or (marker is not None and difference(part, marker) > step.get("limit", 3)):
                continue
            event = dict(id=key, frame=index, ms=round((self.last-self.start)*1000), response_ms=response)
            if self.bridge:
                state = self.bridge.send("inspect")
                if [state["file"], state["ip"], state["state"]] != step["vm"]:
                    continue
                state["r1300"] = self.bridge.send("registers", bank="R", start=1300, count=5)["values"]
                self.bridge.send("pause")
                try:
                    self.bridge.frame()[0].save(self.out / (key+"-vm.png"))
                finally:
                    self.bridge.send("resume")
                event["vm"] = state
            self.previous.save(self.out / (key+"-raw.png"))
            self.image.save(self.out / (key+".png"))
            self.log["events"].append(event)
            return


def record(game, route, out, exe, le, templates):
    require_idle()
    source = verify(game)
    require_idle()
    baseline = saves(source)
    specs = json.loads(route.read_text("utf8"))
    engine = "original" if le else "openexhibit"
    steps = specs["steps"]
    if not 1 <= len(steps) <= 20 or (le and not templates):
        raise ValueError("Use 1–20 steps and reviewed templates for the original")
    if templates:
        for step in steps:
            with Image.open(templates / (step["id"] + ".png")) as im:
                if im.size != (800, 600):
                    raise ValueError("Template must match the logical field")
                im.verify()
    out.mkdir(parents=True)
    log = dict(engine=engine, data=sha(game/"reference.json"), scenario=sha(route),
               exe=sha(game/"ExHIBIT.exe" if le else exe), events=[],
               expected=[s["id"] for s in steps], regions=specs["regions"])
    if (game/"ru.json").is_file():
        log["data"] += ":" + sha(game/"ru.json")
        log["font"] = sha(game/"OUCTSfontD1.ttf")
    userdir = out / "userdata"
    if le:
        if not (game/"hook.json").is_file():
            raise RuntimeError("Prepare Clear with --clear-hook before recording the original")
        log["compatibility"] = json.loads((game/"hook.json").read_text("utf8"))
        hook_log = game/"clear_hook.log"
        offset = hook_log.stat().st_size if hook_log.exists() else 0
        userdir = game / "userdata"
        if userdir.exists():
            (game / "profiles").mkdir(exist_ok=True)
            userdir.rename(game / "profiles" / str(time.time_ns()))
    userdir.mkdir()
    proc = hwnd = bridge = session = None
    try:
        if le:
            proc = japanese(game, le)
        else:
            with (out/"engine.log").open("wb") as stream:
                proc = subprocess.Popen([exe, "--debug-bridge", "--game", game, "--user-data", userdir],
                                        cwd=exe.parent, stdout=stream, stderr=subprocess.STDOUT)
        log["pid"] = proc.pid
        hwnd = find(proc, "Clear.wndclass" if le else "SDL_app", 20)
        if le:
            with hook_log.open("rb") as stream:
                stream.seek(offset)
                details = stream.read()
            if (f"version.dll attached (PID={proc.pid})".encode() not in details or
                    b"acmp replaced: userdata access granted successfully" not in details):
                raise RuntimeError("No confirmation from Clear compatibility module")
        else:
            bridge = Bridge(proc.pid, 6)
        session = Session(out, proc, hwnd, bridge, log)
        if bridge:
            bridge.send("resume")
        for step in steps:
            session.event(step, templates)
    except BaseException as exc:
        log["error"] = repr(exc)
        if session and session.previous:
            session.previous.save(out/"last.png")
        raise
    finally:
        try:
            if session:
                session.close()
        except Exception as exc:
            log["error"] = repr(exc)
        finally:
            if bridge:
                bridge.pipe.close()
            if not le and hwnd and proc.poll() is None:
                send(proc, hwnd, 16)
                for _ in range(50):
                    if proc.poll() is not None:
                        break
                    time.sleep(.1)
            if proc and proc.poll() is None:
                log["left_open_pid"] = proc.pid
                if not le:
                    log["error"] = log.get("error", "") + f" Close pending PID {proc.pid}"
            if le and hook_log.exists():
                with hook_log.open("rb") as stream:
                    stream.seek(offset)
                    details = stream.read()
                (out/"clear_hook.log").write_bytes(details)
                if "font" in log:
                    log["font_loaded"] = bool(re.search(
                        rb"OUCTSfontD1\.ttf'.*added [1-9]\d* font.*Active font: OUCTSfontD1", details))
                    log["translation_loaded"] = any(b"OVERLAY_RESULT" in line and
                        b"translation\\rld\\0610a_01.rld" in line and b"error=0" in line
                        for line in details.splitlines())
            log["source_saves_unchanged"] = baseline == saves(source)
            if not log["source_saves_unchanged"]:
                log["error"] = "Source saves changed"
            (out/"events.json").write_text(json.dumps(log, indent=2), "utf8")
    if "error" in log:
        raise RuntimeError(log["error"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("game", "route", "out"):
        parser.add_argument(arg, type=Path)
    parser.add_argument("--exe", type=Path, default=ROOT/"artifacts/windows/bridge/OpenEXhibit.exe")
    parser.add_argument("--le", type=Path)
    parser.add_argument("--templates", type=Path)
    record(**{k: v.resolve() if v else None for k, v in vars(parser.parse_args()).items()})
