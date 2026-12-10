"""Render editable Android SVG artwork. Optional resvg-py authoring dependency."""
from pathlib import Path
import resvg_py
ROOT = Path(__file__).resolve().parents[1]
ART = ROOT / "packaging/android/icons"
RES = ROOT / "android/app/src/main/res"
def render(source, destination, size):
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_bytes(resvg_py.svg_to_bytes(svg_path=str(ART / source), width=size, height=size, skip_system_fonts=True))
for density, scale in [("mdpi",1),("hdpi",1.5),("xhdpi",2),("xxhdpi",3),("xxxhdpi",4)]:
    render("openexhibit.svg", RES / f"mipmap-{density}/ic_launcher.png", int(48*scale))
    render("foreground.svg", RES / f"mipmap-{density}/ic_launcher_foreground.png", int(108*scale))
render("flower.svg", RES / "drawable-nodpi/flax_flower.png", 432)
render("openexhibit.svg", ART / "preview.png", 512)
print("Rendered Android icons (Sailfish assets unchanged)")
