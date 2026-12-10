#pragma once

#include <SDL_ttf.h>

#include <functional>
#include <string>

namespace OpenEXhibit {

// Resolves font names declared by the game scripts (e.g. the Shift-JIS name
// "ＭＳ ゴシック" stored in rld/def.rld, Op 0x49 STYLE_DEFINE) to concrete font
// files and opens them with SDL_ttf.
//
// Engine font priority chain:
//   1. Explicit override from OpenExHIBIT.ini (font= / dialogue_font= / history_font=)
//   2. Font declared by the game scripts themselves (rld/def.rld)
//   3. System Japanese font (MS Gothic -> Meiryo)
//   4. Last resort: the original font shipped with the game (e.g. OUCTSfontD1.ttf)
class FontResolver {
public:
    // Resolves a relative path against the working directory and the game directory.
    using PathResolver = std::function<std::string(const std::string&)>;

    // Scans an .rld script (typically rld/def.rld) for the font name declared in its
    // style definitions (Op 0x49 STYLE_DEFINE, style 0 preferred). Returns the raw
    // declared name (bytes exactly as stored in the script: Shift-JIS or UTF-8),
    // or an empty string when nothing usable is found.
    static std::string findFontNameInScript(const std::string& rldPath);

    // Scans an .rld script for the backlog/history font declared by Op 0x2B
    // (DEFBACKLOG: "...colors...,ＭＳ Ｐゴシック,..."). Returns the raw declared
    // name or "" when not found.
    static std::string findBacklogFontNameInScript(const std::string& rldPath);

    // True when the declared font name refers to a Japanese-capable font
    // (MS Gothic / MS PGothic / MS Mincho / Meiryo, in any encoding).
    static bool isJapaneseFontName(const std::string& fontName);

    // Resolves a declared font name to a concrete file path ("" if unresolved).
    // Accepts file names ("OUCTSfontD1.ttf"), relative paths and Windows font
    // family names ("ＭＳ ゴシック", "ＭＳ Ｐゴシック", "MS Gothic", "Meiryo", ...).
    static std::string resolveFontNameToFile(const std::string& fontName,
                                             const PathResolver& resolvePath = nullptr);

    // Opens a font by declared name. File names/paths are opened directly;
    // Windows family names are matched against the faces of the corresponding
    // system .ttc collection (msgothic.ttc, msmincho.ttc, meiryo.ttc).
    // Returns nullptr if the font could not be resolved or opened.
    static TTF_Font* openFontByName(const std::string& fontName, int pointSize,
                                    const PathResolver& resolvePath = nullptr);

    // Opens the default system Japanese font (MS Gothic, then Meiryo).
    static TTF_Font* openSystemJapaneseFont(int pointSize);
};

} // namespace OpenEXhibit
