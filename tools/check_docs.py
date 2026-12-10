"""Static documentation/link inventory. Does not launch the engine or scenarios."""
import argparse
import json
import re
from pathlib import Path
from urllib.parse import unquote


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[1])
    root = parser.parse_args().root.resolve()
    pages = list((root / "docs").rglob("*.md"))
    pages += list((root / "Docs-ru").rglob("*.md"))
    pages += list(root.glob("*.md"))
    pages += list((root / "packaging").rglob("*.md"))
    problems = []
    for page in pages:
        text = page.read_text(encoding="utf-8")
        # Ignore code fences: examples may deliberately contain invented paths.
        visible = re.sub(r"(?ms)^```[^\n]*\n.*?^```\s*$", "", text)
        for target in re.findall(r"!?\[[^\]\n]*\]\(([^)\n]+)\)", visible):
            target = target.strip().strip("<>")
            if re.match(r"^[a-zA-Z][\w+.-]*:|^#", target):
                continue
            path = unquote(target.split("#", 1)[0])
            if path and not (page.parent / path).exists():
                problems.append(f"{page.relative_to(root)}: broken link {target}")
        if page.is_relative_to(root / "docs/opcodes"):
            if re.search(r"_check\.rld|_entry\.rld|\buser confirmed\b|\bmanual (?:test|verification) report", text, re.I):
                problems.append(f"{page.relative_to(root)}: verification history in opcode reference")
        if page.is_relative_to(root / "docs") and re.search(r"[\u0400-\u04ff]", text):
            problems.append(f"{page.relative_to(root)}: untranslated Cyrillic documentation")
        if text.count("```") % 2:
            problems.append(f"{page.relative_to(root)}: unbalanced code fence")
    catalog = json.loads((root / "docs/opcodes/catalog.json").read_text(encoding="utf-8"))
    entries = catalog["opcodes"]
    codes = {entry["code"] for entry in entries}
    actual = {page.stem for page in (root / "docs/opcodes").glob("*.md") if re.fullmatch(r"[0-9A-F]{2}", page.stem)}
    if codes != actual or len(codes) != len(entries):
        problems.append("Opcode catalog/pages differ or duplicate codes exist")
    for item in entries:
        if item.get("handler") and not (root / item["handler"]).is_file():
            problems.append("Missing handler source: " + item["handler"])
    if problems:
        raise SystemExit("\n".join(problems))
    print(f"Documentation inventory passed: {len(pages)} Markdown files, {len(codes)} opcode cards")


if __name__ == "__main__":
    main()
