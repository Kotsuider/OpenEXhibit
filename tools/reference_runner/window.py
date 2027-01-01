"""Only operate on windows owned by the child process."""
import ctypes as c
from ctypes import wintypes as w
import time

user = c.WinDLL("user32", use_last_error=True)
user.SetProcessDpiAwarenessContext(c.c_void_p(-4))
user.GetForegroundWindow.restype = w.HWND
user.GetWindow.restype = w.HWND
user.GetDlgItem.restype = w.HWND


def owner(hwnd):
    pid = w.DWORD()
    user.GetWindowThreadProcessId(hwnd, c.byref(pid))
    return pid.value


def info(hwnd):
    rect = w.RECT()
    user.GetClientRect(hwnd, c.byref(rect))
    title, cls = c.create_unicode_buffer(256), c.create_unicode_buffer(128)
    user.GetClassNameW(hwnd, cls, len(cls))
    user.GetWindowTextW(hwnd, title, len(title))
    return cls.value, title.value, rect.right, rect.bottom


def windows(proc):
    if proc.poll() is not None:
        raise RuntimeError(f"Child exited ({proc.returncode})")
    result = {}

    @c.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
    def visit(hwnd, _):
        if owner(hwnd) == proc.pid and user.IsWindowVisible(hwnd):
            result[hwnd] = info(hwnd)
        return True

    user.EnumWindows(visit, 0)
    return result


def send(proc, hwnd, msg, wp=0, lp=0):
    if proc.poll() is not None or owner(hwnd) != proc.pid:
        raise RuntimeError("Window no longer belongs to child")
    if not user.PostMessageW(hwnd, msg, wp, lp):
        raise c.WinError(c.get_last_error())


def find(proc, cls, timeout=12):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        current = windows(proc)
        for hwnd, (name, title, width, height) in current.items():
            if name == cls and width and height:
                return hwnd
        time.sleep(.05)
    raise TimeoutError(f"Missing {cls}: {current}")
