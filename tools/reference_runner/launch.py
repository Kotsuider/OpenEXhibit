from pathlib import Path
import subprocess
import time
import xml.etree.ElementTree as ET

import psutil


def running(exe):
    for p in psutil.process_iter(["name"]):
        if (p.info["name"] or "").lower() == exe.name.lower():
            try:
                if Path(p.exe()).resolve() == exe:
                    yield p
            except (psutil.NoSuchProcess, psutil.AccessDenied):
                continue


class Child:
    def __init__(self, p):
        self.p = p
        self.pid = p.pid
        self.returncode = None

    def poll(self):
        if not self.p.is_running():
            self.returncode = 0
        return self.returncode


def japanese(game, launcher):
    exe = game / "ExHIBIT.exe"
    if list(running(exe)):
        raise RuntimeError("Copy already running")
    profiles = ET.parse(launcher.with_name("LEConfig.xml")).iter("Profile")
    guid = next((p.get("Guid") for p in profiles if p.findtext("Location") == "ja-JP"
                 and p.findtext("RunAsAdmin") == "false" and not p.findtext("Parameter")
                 and p.findtext("RunWithSuspend") == "false"), None)
    if not guid:
        raise ValueError("Need a non-admin Japanese profile")
    start = time.time()
    le = subprocess.Popen([launcher, "-runas", guid, exe], cwd=game)
    for _ in range(120):
        for child in running(exe):
            if child.ppid() == le.pid and child.create_time() >= start - .1:
                return Child(child)
        time.sleep(.1)
    raise RuntimeError(f"Locale Emulator PID {le.pid}: no matching child")
