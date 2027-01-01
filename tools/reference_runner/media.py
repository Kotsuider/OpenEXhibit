"""Silent real-time streams and event-aligned replay."""
import subprocess

import imageio_ffmpeg as ffmpeg
from PIL import Image, ImageDraw

FPS = 30


class Movie:
    def __init__(self, path, size):
        self.count = 0
        self.proc = subprocess.Popen([
            ffmpeg.get_ffmpeg_exe(), "-nostdin", "-loglevel", "error", "-n",
            "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", "%dx%d" % size,
            "-r", str(FPS), "-i", "-", "-an", "-c:v", "libx264",
            "-preset", "veryfast", "-crf", "16", "-pix_fmt", "yuv420p",
            "-vf", "pad=ceil(iw/2)*2:ceil(ih/2)*2", str(path)],
            stdin=subprocess.PIPE, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))

    def write(self, image):
        self.proc.stdin.write(image.tobytes())
        self.count += 1

    def close(self):
        self.proc.stdin.close()
        if self.proc.wait(timeout=15):
            raise RuntimeError("Video encoding failed")


def decode(path):
    frames = ffmpeg.read_frames(str(path), pix_fmt="rgb24")
    size = next(frames)["size"]
    for data in frames:
        yield Image.frombytes("RGB", size, data).resize((800, 600))


def parallel(left, right, output):
    sources = [decode(path) for path, _ in (left, right)]
    movie = Movie(output, (1600, 632))
    frames = [None, None]
    positions = [-1, -1]
    try:
        for a, b in zip(left[1], right[1]):
            ends = [a["frame"], b["frame"]]
            if a["id"] != b["id"]:
                break
            while positions != ends:
                image = Image.new("RGB", (1600, 632))
                draw = ImageDraw.Draw(image)
                for i, label in enumerate(("Clear", "OpenEXhibit")):
                    held = positions[i] == ends[i]
                    if not held:
                        frames[i] = next(sources[i])
                        positions[i] += 1
                    image.paste(frames[i], (800*i, 32))
                    draw.text((800*i+12, 8), f"{label}    {a['id']}    {positions[i]/FPS:.2f}s"
                              + ("    HOLD" if held else ""), fill="orange" if held else "white")
                movie.write(image)
    finally:
        for stream in sources:
            stream.close()
        movie.close()
