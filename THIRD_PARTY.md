# Third-party components

The project LICENSE covers original OpenEXhibit code and documentation only.
Upstream code, fonts, game files and dependency binaries retain their own licenses.

| Component | Use | License / notices |
|---|---|---|
| SDL2 | Window, input, rendering, audio device | zlib; [notice](android/app/src/main/assets/licenses/SDL2.txt) |
| SDL2_ttf | Text rendering | zlib; [notice](android/app/src/main/assets/licenses/SDL2_ttf.txt) |
| SDL2_mixer | Audio formats/mixing | zlib; [notice](android/app/src/main/assets/licenses/SDL2_mixer.txt) |
| FreeType | Font rasterization | FreeType License or GPLv2; [FTL](android/app/src/main/assets/licenses/FreeType.txt), [GPL](android/app/src/main/assets/licenses/FreeType-GPL.txt) |
| dr_libs | Android MP3/audio decoding | [upstream terms](android/app/src/main/assets/licenses/dr_libs.txt) |
| stb_vorbis | Android Vorbis decoding | [upstream dual-license text](android/app/src/main/assets/licenses/stb_vorbis.h.txt) |
| pl_mpeg, Dominic Szablewski | Embedded MPEG-1/MP2 decoder | MIT; [source and attribution](include/pl_mpeg.h), [license](licenses/pl_mpeg.txt) |
| Gradle wrapper | Android build infrastructure | Apache-2.0; notices preserved in wrapper scripts |
| AndroidX / Jetpack Compose | Android launcher | Upstream AndroidX licenses; resolved by Gradle |

Android native dependency revisions are pinned in `tools/prepare_android.py`;
that script copies upstream notices for the chosen revisions. The local SDL2
patch remains separate in `packaging/android/`.

Windows/MSYS2 and Sailfish link additional transitive packages, including
font shaping, compression and audio codecs. Their exact set and license terms
depend on the selected packages. The MSYS2 static SDL_ttf chain can include
LGPL components such as GLib/libintl; licensing the engine under MIT does not
relicense these dependencies. A public static binary release needs the
corresponding notices, sources/relinking materials where required, and an
inventory of its actual dependency versions. The source export is not that
binary release bundle.

Game resources, original engine binaries/decompilations, translation assets
and game fonts are not distributed. User-supplied fonts and covers must be
handled under their own permissions/licenses. Official engine/game names
remain with their respective rights holders.
