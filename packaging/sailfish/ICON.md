# Launcher icon

Original vector artwork: a five-petal blue flax flower, centred without leaves,
stem or lettering, on a dark teal Sailfish-style base. Edit `openexhibit.svg`.
The transparent canvas and opposite rounded corners follow the platform's
family of base shapes rather than a generic rounded square.

References: [Sailfish icon design](https://sailfishos.org/design/icons/) and
[supported launcher sizes](https://sailfishos.org/develop/docs/silica/sailfish-application-scalability.html/).
Ship PNG sizes 86, 108, 128 and 172 in hicolor, plus the scalable SVG.

To regenerate PNGs, install the optional authoring package `resvg-py` and run
`python tools/render_sailfish_icons.py` from the repository. Normal builds use
the committed PNGs and require no image rendering package.
