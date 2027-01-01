"""Rebuild the public opcode index using only public catalog metadata."""
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def main():
    base = ROOT / "docs/opcodes"
    catalog = json.loads((base / "catalog.json").read_text(encoding="utf-8"))
    entries = catalog["opcodes"]
    codes = [item["code"] for item in entries]
    if len(codes) != len(set(codes)):
        raise SystemExit("Duplicate opcode code")
    entries = sorted(entries, key=lambda item: int(item["code"], 16))
    for item in entries:
        if not (base / (item["code"] + ".md")).is_file():
            raise SystemExit("Missing opcode page: " + item["code"])
    lines = [
        "# Retouch / ExHIBIT opcode reference", "",
        "[Project documentation](../README.md) · [Format and field order](FORMAT.md)", "",
        "[Clear Crystal Stories (2008)](ClearCS.md)", "",
        "The primary profile is Clear 2007. SDK 2011 differences are identified explicitly.",
        "This reference describes instruction purpose, record forms, parameters and algorithms;",
        "verification scenarios and observation histories are kept outside the reference.", "",
        f"The catalog contains {len(entries)} opcodes in numeric order.",
        "Not every command has a handler or a complete independent contract. Implementation",
        "status does not establish compatibility with every version, mode or parameter combination.", "",
        "## Reading the reference", "",
        "`aN` denotes an int32 argument, `sN` a string, and `cN` a CSV field; indexing starts at zero.",
        "See [FORMAT.md](FORMAT.md) for the record layout. Each card identifies its purpose,",
        "implementation entry point, known forms, recovered behavior and limitations.",
        "An unrecovered field must remain explicitly unknown rather than being assigned a guess.", "",
        "System subcommands: [0x0B / SYSTEM_CALLS.md](SYSTEM_CALLS.md).", "",
        "## All commands", "",
        "| Code | Purpose | Category | Implementation |",
        "|---|---|---|---|",
    ]
    for item in entries:
        title = item["name"].replace("|", "\\|")
        status = item["implementation"].replace("|", "\\|")
        lines.append(f'| 0x{item["code"]} | [{title}]({item["code"]}.md) | {item["category"]} | {status} |')
    lines += ["", "## Shared mechanisms", ""]
    for page in sorted((base / "mechanisms").glob("*.md")):
        title = page.read_text(encoding="utf-8").splitlines()[0].lstrip("# ")
        lines.append(f"- [{title}](mechanisms/{page.name})")
    lines += ["", "## Maintaining the reference", "",
              "Cards are maintained as Markdown. `catalog.json` is the public machine-readable index;",
              "`python tools/update_opcode_index.py` updates this page without rewriting the cards.",
              "No game, decompilation or local research report is needed to regenerate the index.", ""]
    (base / "README.md").write_text("\n".join(lines), encoding="utf-8")
    print(f"Indexed {len(entries)} opcodes")


if __name__ == "__main__":
    main()
