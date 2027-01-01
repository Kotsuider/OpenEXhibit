import ctypes as c
from ctypes import wintypes as w
import time

from PIL import Image
from windows_capture import WindowsCapture
from window import user, info, owner


class Capture:
    """WGC frames belong to the callback. Copy client pixels before returning."""
    def __init__(self, proc, hwnd):
        self.latest = None
        self.error = None
        self.size = info(hwnd)[2:]
        self.hwnd = hwnd
        self.proc = proc
        if owner(hwnd) != proc.pid:
            raise RuntimeError("Wrong capture window")
        capture = WindowsCapture(window_hwnd=hwnd, cursor_capture=False)

        @capture.event
        def on_frame_arrived(frame, control):
            now = time.monotonic()
            try:
                if self.latest and now - self.latest[0] < .025:
                    return
                if owner(hwnd) != proc.pid:
                    raise RuntimeError("Lost capture window")
                origin, bounds = w.POINT(), w.RECT()
                if not user.ClientToScreen(hwnd, c.byref(origin)):
                    raise RuntimeError("No client origin")
                if c.windll.dwmapi.DwmGetWindowAttribute(hwnd, 9, c.byref(bounds), 16):
                    raise RuntimeError("No DWM bounds")
                size = frame.width, frame.height
                if size == self.size:
                    x = y = 0
                else:
                    if size != (bounds.right-bounds.left, bounds.bottom-bounds.top):
                        if not user.GetWindowRect(hwnd, c.byref(bounds)) or size != (
                                bounds.right-bounds.left, bounds.bottom-bounds.top):
                            raise RuntimeError(f"Unexpected WGC frame {size}, client {self.size}")
                    x, y = origin.x-bounds.left, origin.y-bounds.top
                width, height = self.size
                if min(x, y) < 0 or x+width > frame.width or y+height > frame.height:
                    raise RuntimeError("Invalid client bounds")
                buf = frame.frame_buffer[y:y+height, x:x+width].tobytes()
                self.latest = now, Image.frombytes("RGB", self.size, buf, "raw", "BGRX")
            except Exception as exc:
                self.error = exc
                control.stop()

        @capture.event
        def on_closed():
            self.error = RuntimeError("Capture closed")

        self.control = capture.start_free_threaded()

    def close(self):
        if not self.control.is_finished():
            self.control.stop()
