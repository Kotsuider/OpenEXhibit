# Android flax icon

Editable openexhibit.svg: full square teal gradient, centred flower enlarged
1.23x from the original Sailfish artwork. No stem/leaves. Sailfish SVG/PNGs
remain independent and unchanged.

foreground.svg: transparent108-unit adaptive foreground, flower inside the
central safe region. Android supplies the actual launcher mask. v26 adaptive
XML separates background/foreground; v33 adds monochrome support. The legacy
PNGs are full squares at48/72/96/144/192px. flax_flower.png is a separate
ordinary drawable for Compose (painterResource cannot load AdaptiveIconDrawable).

Regenerate with optional resvg-py installed:

```powershell
python tools/render_android_icons.py
```

PNG assets are committed; the ordinary APK build does not need resvg-py.
Official adaptive-icon specification:
https://developer.android.com/develop/ui/compose/system/icon_design_adaptive
