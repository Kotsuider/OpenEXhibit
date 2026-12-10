"""Render the editable Sailfish SVG to committed PNG sizes (requires resvg-py).

This is an asset authoring helper, not a build/runtime dependency.
"""
from pathlib import Path
import resvg_py

root = Path(__file__).resolve().parents[1] / "packaging" / "sailfish"
for size in (86, 108, 128, 172):
    target = root / "icons" / f"{size}x{size}" / "openexhibit.png"
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(resvg_py.svg_to_bytes(
        svg_path=str(root / "openexhibit.svg"), width=size, height=size,
        skip_system_fonts=True,
    ))
    print(target)
