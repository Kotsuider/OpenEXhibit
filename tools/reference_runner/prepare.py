"""Prepare a fresh local Clear workspace. Never reuse an installation in place."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil

FILES = ("ExHIBIT.exe ExHIBIT.ini resident.dll sc00.dll ogg.dll vorbis.dll "
         "Microsoft.VC80.CRT.manifest msvcp80.dll msvcr80.dll").split()
SUFFIXES = {"res": ".gyu .dlt .tte .v .ogg .wav .mpg".split(), "rld": [".rld"]}


def sha(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def saves(game):
    folder = game / "userdata"
    return {str(p.relative_to(folder)): sha(p) for p in folder.rglob("*") if p.is_file()}


def check_ini(game):
    lines = (game / "ExHIBIT.ini").read_text("cp932").lower().splitlines()
    for key, expected in {"user_folder": "userdata\\", "scenario": "sc00.dll",
                          "class": "clear", "w_view": "800", "h_view": "600"}.items():
        if [v.strip() for k, _, v in map(lambda line: line.partition("="), lines)
                if k.strip() == key] != [expected]:
            raise ValueError(f"Unexpected Clear setting {key}")


def files(game):
    yield from FILES
    for folder, suffixes in SUFFIXES.items():
        for p in sorted((game / folder).rglob("*")):
            if p.is_file() and p.suffix.lower() in suffixes:
                yield str(p.relative_to(game))


def configure_hook(source, target):
    """Use the installed Clear compatibility module only in the private copy."""
    if target.is_relative_to(source) or not (target / "reference.json").is_file():
        raise ValueError("Expected a prepared copy")
    if Path(json.loads((target / "reference.json").read_text("utf8"))["source"]) != source:
        raise ValueError("Wrong source")
    dll = source / "version.dll"
    if not (source / "HOOK/safe_acmp.h").is_file() or b"acmp replaced: userdata access granted successfully" not in dll.read_bytes():
        raise ValueError("Missing Clear compatibility module")
    with (target / "version.dll").open("xb") as output:
        output.write(dll.read_bytes())
    with (target / "fontconf.ini").open("x", encoding="ascii") as output:
        output.write("[Font]\nFONT=MS Gothic\n")
    with (target / "hook.json").open("x", encoding="utf8") as output:
        json.dump({n: sha(target / n) for n in ("version.dll", "fontconf.ini")}, output)


def translated_files(game):
    yield from ("fontconf.ini", "OpenExHIBIT.ini", "OUCTSfontD1.ttf")
    for path in sorted((game / "translation").rglob("*")):
        if path.is_file():
            if path.suffix.lower() not in (".rld", ".gyu"):
                raise ValueError(f"Unexpected translation file {path}")
            yield str(path.relative_to(game))


def russian(target):
    manifest = json.loads((target / "reference.json").read_text("utf8"))
    source = Path(manifest["source"]).resolve(strict=True)
    if target.is_relative_to(source) or not (target / "hook.json").is_file():
        raise ValueError("Expected a separate Clear copy with its compatibility module")
    if any(p.is_symlink() or p.is_junction() for p in target.iterdir()):
        raise ValueError("Unexpected link in copy")
    if not (source / "translation/rld/0610a_01.rld").is_file():
        raise ValueError("Missing translation")
    old = target / "profiles" / "before-ru"
    old.mkdir(parents=True)
    for name in ("fontconf.ini", "hook.json"):
        (target / name).rename(old / name)
    hashes = {}
    for name in translated_files(source):
        dst = target / name
        dst.parent.mkdir(parents=True, exist_ok=True)
        with dst.open("xb") as output:
            output.write((source / name).read_bytes())
        hashes[name] = sha(source / name)
        if sha(dst) != hashes[name]:
            raise ValueError(f"Copy mismatch: {name}")
    with (target / "hook.json").open("x", encoding="utf8") as stream:
        json.dump(dict(json.loads((old / "hook.json").read_text("utf8")),
                       **{"fontconf.ini": hashes["fontconf.ini"]}), stream)
    with (target / "ru.json").open("x", encoding="utf8") as stream:
        json.dump(hashes, stream, sort_keys=True)


def prepare(source, target, clear_hook=False):
    check_ini(source)
    if target.is_relative_to(source):
        raise ValueError("Choose a directory outside the installation")
    target.mkdir(parents=True)
    data = {"source": str(source), "saves": saves(source), "files": {}}
    for name in files(source):
        src, dst = source / name, target / name
        dst.parent.mkdir(exist_ok=True, parents=True)
        shutil.copyfile(src, dst)
        data["files"][name] = sha(src)
    (target / "reference.json").write_text(json.dumps(data, sort_keys=True), "utf8")
    if clear_hook:
        configure_hook(source, target)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("target", type=Path)
    parser.add_argument("--clear-hook", action="store_true")
    parser.add_argument("--russian", action="store_true")
    args = parser.parse_args()
    prepare(args.source.resolve(strict=True), args.target.resolve(), args.clear_hook or args.russian)
    if args.russian:
        russian(args.target.resolve())
