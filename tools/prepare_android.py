"""Fetch pinned Android-only dependencies; never edits desktop dependencies."""
from pathlib import Path
import shutil
import subprocess
ROOT = Path(__file__).resolve().parents[1]
PINS = {'SDL': ('https://github.com/libsdl-org/SDL.git', '8236e01a9f758d15927624925c6043f84d8a261f'), 'SDL_ttf': ('https://github.com/libsdl-org/SDL_ttf.git', '4a318f8dfaa1bb6f10e0c5e54052e25d3c7f3440'), 'SDL_mixer': ('https://github.com/libsdl-org/SDL_mixer.git', 'a37e09f85d321a13dfcf0d4432827ee09beeb623'), 'freetype': ('https://github.com/freetype/freetype.git', '42608f77f20749dd6ddc9e0536788eaad70ea4b5')}
def run(*args, cwd=None):
    return subprocess.check_output(args, cwd=cwd, text=True).strip()
def main():
    deps = ROOT / "deps/android"
    deps.mkdir(parents=True, exist_ok=True)
    for name, (url, commit) in PINS.items():
        target = deps / name
        if not (target / ".git").exists():
            target.mkdir(exist_ok=True)
            run("git", "init", str(target))
            run("git", "remote", "add", "origin", url, cwd=target)
            run("git", "fetch", "--depth", "1", "origin", commit, cwd=target)
            run("git", "checkout", "--detach", "FETCH_HEAD", cwd=target)
        if run("git", "rev-parse", "HEAD", cwd=target) != commit:
            raise SystemExit(f"Unexpected revision in {target}; keep local work and resolve explicitly")
        print(name, commit)
    sdl_patch = ROOT / "packaging/android/SDL2-gles2-scale-cache.patch"
    sdl_source = deps / "SDL"
    check = subprocess.run(["git", "apply", "--check", str(sdl_patch)], cwd=sdl_source, capture_output=True)
    if check.returncode == 0:
        run("git", "apply", str(sdl_patch), cwd=sdl_source)
    else:
        reverse = subprocess.run(["git", "apply", "--reverse", "--check", str(sdl_patch)], cwd=sdl_source, capture_output=True)
        if reverse.returncode:
            raise SystemExit("SDL GLES2 patch cannot be applied or verified; preserve local changes and inspect")
    print("SDL GLES2 scale-cache patch verified")
    destination = deps / "SDL_ttf/external/freetype"
    if not (destination / "CMakeLists.txt").exists():
        shutil.copytree(deps / "freetype", destination, dirs_exist_ok=True, ignore=shutil.ignore_patterns(".git"))
    notices = ROOT / "android/app/src/main/assets/licenses"
    notices.mkdir(parents=True, exist_ok=True)
    for name, source in {
        "SDL2.txt": deps / "SDL/LICENSE.txt",
        "SDL2_ttf.txt": deps / "SDL_ttf/LICENSE.txt",
        "SDL2_mixer.txt": deps / "SDL_mixer/LICENSE.txt",
        "FreeType.txt": deps / "freetype/docs/FTL.TXT",
        "FreeType-GPL.txt": deps / "freetype/docs/GPLv2.TXT",
        "dr_libs.txt": deps / "SDL_mixer/src/codecs/dr_libs/LICENSE",
        "stb_vorbis.h.txt": deps / "SDL_mixer/src/codecs/stb_vorbis/stb_vorbis.h",
    }.items():
        shutil.copyfile(source, notices / name)
if __name__ == "__main__":
    main()
