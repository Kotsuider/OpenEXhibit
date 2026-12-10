"""Export an explicit public source tree. No git operations or game execution."""
import argparse
import hashlib
import json
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DIRECTORIES = ("src", "include", "docs", "Docs-ru", "tools", "android", "cmake", "packaging", "rpm", "licenses", ".vscode")
FILES = ("CMakeLists.txt", "build_msys2.ps1", "gyu_converter.bat", "OpenEXhibit.code-workspace",
         "OpenExHIBIT.ini", "README.md", "README.ru.md", "LICENSE", "THIRD_PARTY.md",
         "CONTRIBUTING.md", "AGENTS.md", ".gitignore", ".gitattributes")
EXCLUDED_PARTS = {".gradle", ".kotlin", ".cxx", ".git", "__pycache__", ".idea", ".vs"}
EXCLUDED_NAMES = {"local.properties", ".env", ".DS_Store", "Thumbs.db"}
EXCLUDED_SUFFIXES = {".exe", ".dll", ".o", ".obj", ".a", ".lib", ".pdb", ".ilk", ".pyc", ".pyo",
                     ".bak", ".orig", ".rej", ".tmp", ".log", ".apk", ".rpm", ".gyu", ".rld", ".dlt",
                     ".psd", ".psb", ".jks", ".ks", ".keystore", ".pem", ".key", ".vsix"}
EXECUTABLES = {"android/gradlew", "packaging/sailfish/openexhibit-sailfish"}


def public_files():
    candidates = [ROOT / name for name in FILES]
    for name in DIRECTORIES:
        candidates.extend(p for p in (ROOT / name).rglob("*") if p.is_file())
    for path in sorted(candidates):
        if not path.is_file():
            raise SystemExit(f"Required public file missing: {path}")
        relative = path.relative_to(ROOT)
        if any(part in EXCLUDED_PARTS for part in relative.parts):
            continue
        if relative.parts[0] == "android" and "build" in relative.parts:
            continue
        if path.name in EXCLUDED_NAMES or path.name.startswith(".env.") or path.suffix.lower() in EXCLUDED_SUFFIXES:
            continue
        if path.is_symlink():
            raise SystemExit(f"Resolve symlink explicitly before publication: {relative}")
        if path.suffix.lower() == ".jar" and relative.as_posix() != "android/gradle/wrapper/gradle-wrapper.jar":
            raise SystemExit(f"Unexpected JAR: {relative}")
        yield path, relative


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    output = args.output.resolve()
    # Do not let an export become part of a public source root on the next run.
    if output == ROOT or output in ROOT.parents:
        raise SystemExit("Output must be separate from the source checkout")
    if any(output.is_relative_to(ROOT / name) for name in DIRECTORIES):
        raise SystemExit("Output cannot be inside a public source directory")
    if output.exists() and any(output.iterdir()):
        raise SystemExit("Output is not empty; choose a fresh directory")
    archive = output.with_name(output.name + "-source.zip")
    manifest_path = output.with_name(output.name + "-manifest.json")
    if archive.exists() or manifest_path.exists():
        raise SystemExit("Archive/manifest already exists; choose a fresh output")
    selected = list(public_files())
    output.mkdir(parents=True, exist_ok=True)
    manifest = []
    for path, relative in selected:
        destination = output / relative
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(path, destination)
        data = destination.read_bytes()
        manifest.append({"path": relative.as_posix(), "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()})
    subprocess.run([sys.executable, str(output / "tools/check_docs.py"), "--root", str(output)], check=True)
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as zipped:
        for item in manifest:
            info = zipfile.ZipInfo(output.name + "/" + item["path"])
            info.create_system = 3
            info.external_attr = (0o100755 if item["path"] in EXECUTABLES else 0o100644) << 16
            info.compress_type = zipfile.ZIP_DEFLATED
            zipped.writestr(info, (output / item["path"]).read_bytes())
    report = {"files": len(manifest), "bytes": sum(item["bytes"] for item in manifest),
              "archive_sha256": hashlib.sha256(archive.read_bytes()).hexdigest(), "entries": manifest}
    manifest_path.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"Exported {len(manifest)} files ({report['bytes']} bytes) to {output}")
    print(f"ZIP: {archive}\nManifest: {manifest_path}")


if __name__ == "__main__":
    main()
