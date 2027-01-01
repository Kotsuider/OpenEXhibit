#include "engine_config.h"
#include "font_resolver.h"
#include "rld_script.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <vector>

namespace fs = std::filesystem;

namespace OpenEXhibit {

namespace {

// ─────────────────────────────────────────────────────────────────────────────
// Japanese font family names as they are stored inside .rld scripts.
// The original Japanese builds keep them in Shift-JIS; re-encoded translations
// may carry them in UTF-8. Both byte signatures are matched.
// ─────────────────────────────────────────────────────────────────────────────
constexpr const char* kSigSjisGothic = "\x83\x53\x83\x56\x83\x62\x83\x4e";    // ゴシック
constexpr const char* kSigSjisMincho  = "\x96\x7c\x8d\x91";                   // 明朝
constexpr const char* kSigSjisMeiryo  = "\x83\x81\x83\x42\x83\x8a\x83\x49";   // メイリオ
constexpr const char* kSigSjisPropP   = "\x82\x6a";                           // Ｐ (proportional)
constexpr const char* kSigUtf8PropP   = "\xef\xbc\x90";                       // Ｐ (proportional)
constexpr const char* kSigUtf8Gothic  = "\xe3\x82\xb4\xe3\x82\xb7\xe3\x83\x83\xe3\x82\xaf";
constexpr const char* kSigUtf8Mincho  = "\xe6\x98\x8e\xe6\x9c\x9d";
constexpr const char* kSigUtf8Meiryo  = "\xe3\x83\xa1\xe3\x82\xa4\xe3\x83\xaa\xe3\x82\xaa";

std::string toLowerAscii(const std::string& s) {
    std::string out = s;
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

bool contains(const std::string& haystack, const std::string& needle) {
    return haystack.find(needle) != std::string::npos;
}

bool containsIgnoreCase(const std::string& haystack, const char* needle) {
    return toLowerAscii(haystack).find(toLowerAscii(needle)) != std::string::npos;
}

bool hasJapaneseSignature(const std::string& s) {
    return contains(s, kSigSjisGothic) || contains(s, kSigSjisMincho) ||
           contains(s, kSigSjisMeiryo) || contains(s, kSigUtf8Gothic) ||
           contains(s, kSigUtf8Mincho) || contains(s, kSigUtf8Meiryo);
}

// A style-definition token that plausibly names a font (not a path, not a number).
bool looksLikeFontName(const std::string& token) {
    if (token.empty() || token.size() > 48) return false;
    if (contains(token, "/") || contains(token, "\\") || contains(token, ".")) return false;
    if (hasJapaneseSignature(token)) return true;
    return containsIgnoreCase(token, "gothic") || containsIgnoreCase(token, "mincho") ||
           containsIgnoreCase(token, "meiryo");
}

bool isFontFileName(const std::string& name) {
    const std::string lower = toLowerAscii(name);
    return contains(lower, ".ttf") || contains(lower, ".ttc") || contains(lower, ".otf");
}

std::string normalizeFamilyName(const std::string& s) {
    // Uppercase and strip spaces so "MS Gothic" == "msgothic".
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == ' ' || c == '\t') continue;
        out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    }
    return out;
}

// Maps a declared font name to the expected face family inside the system
// .ttc collections ("" when the name is not a known Japanese family).
std::string expectedFaceFamily(const std::string& name) {
    const bool proportional = contains(name, kSigSjisPropP) || contains(name, kSigUtf8PropP); // ＭＳ Ｐゴシック etc.
    if (hasJapaneseSignature(name)) {
        if (contains(name, kSigSjisGothic) || contains(name, kSigUtf8Gothic)) {
            return proportional ? "MS PGothic" : "MS Gothic";
        }
        if (contains(name, kSigSjisMincho) || contains(name, kSigUtf8Mincho)) {
            return proportional ? "MS PMincho" : "MS Mincho";
        }
        if (contains(name, kSigSjisMeiryo) || contains(name, kSigUtf8Meiryo)) {
            return "Meiryo";
        }
    }
    if (containsIgnoreCase(name, "pgothic")) return "MS PGothic";
    if (containsIgnoreCase(name, "gothic"))   return "MS Gothic";
    if (containsIgnoreCase(name, "pmincho"))  return "MS PMincho";
    if (containsIgnoreCase(name, "mincho"))   return "MS Mincho";
    if (containsIgnoreCase(name, "meiryo"))   return "Meiryo";
    return "";
}

std::string defaultResolvePath(const std::string& path) {
    return EngineConfig::instance().resolvePath(path);
}

std::vector<std::string> splitTokens(const std::string& line) {
    std::vector<std::string> tokens;
    std::stringstream ss(line);
    std::string tok;
    while (std::getline(ss, tok, ',')) tokens.push_back(tok);
    return tokens;
}

} // namespace

std::string FontResolver::findFontNameInScript(const std::string& rldPath) {
    if (rldPath.empty() || !fs::exists(rldPath)) return "";

    RldScript script;
    if (!script.loadFromFile(rldPath)) return "";

    std::string fallback;
    for (const auto& op : script.getOpcodes()) {
        if (op.op != 0x49) continue; // STYLE_DEFINE (DEFMESSAGEAREA)
        for (const auto& raw : op.strs) {
            const std::vector<std::string> tokens = splitTokens(raw);

            // DefMessageArea v0/v1/v2 have 19/21/22 header fields.
            const size_t fontAt=op.parameterVersion==5?37:op.parameterVersion>=2?22:op.parameterVersion==1?21:19;
            std::string name;
            if (tokens.size() > fontAt) {
                if (looksLikeFontName(tokens[fontAt])) {
                    name = tokens[fontAt];
                } else if (tokens.size()>fontAt+9&&looksLikeFontName(tokens[fontAt+9])) {
                    name = tokens[fontAt+9];
                }
            }
            if (name.empty()) {
                // Other layouts (backlog / config strings): take the first font-looking token.
                for (const auto& t : tokens) {
                    if (looksLikeFontName(t)) {
                        name = t;
                        break;
                    }
                }
            }
            if (name.empty()) continue;

            // Prefer style 0 (the id token may carry a leading '!' flag).
            std::string idToken = tokens[0];
            while (!idToken.empty() && (idToken.front() == '!' || idToken.front() == ' ')) {
                idToken.erase(idToken.begin());
            }
            if (idToken == "0") return name;
            if (fallback.empty()) fallback = name;
        }
    }
    return fallback;
}

bool FontResolver::isJapaneseFontName(const std::string& fontName) {
    if (fontName.empty()) return false;
    if (isFontFileName(fontName)) return false; // concrete file: assume the game/localization knows best
    if (hasJapaneseSignature(fontName)) return true;
    return containsIgnoreCase(fontName, "gothic") || containsIgnoreCase(fontName, "mincho") ||
           containsIgnoreCase(fontName, "meiryo");
}

std::string FontResolver::findBacklogFontNameInScript(const std::string& rldPath) {
    if (rldPath.empty() || !fs::exists(rldPath)) return "";

    RldScript script;
    if (!script.loadFromFile(rldPath)) return "";

    for (const auto& op : script.getOpcodes()) {
        if (op.op != 0x2B) continue; // DEFBACKLOG (backlog screen definition)
        for (const auto& raw : op.strs) {
            // Layout: plate, geometry..., scrollbar, scroll params, colors...,
            // then the font names. Take the first font-looking token.
            for (const auto& t : splitTokens(raw)) {
                if (looksLikeFontName(t)) return t;
            }
        }
    }
    return "";
}

std::string FontResolver::resolveFontNameToFile(const std::string& fontName,
                                                const PathResolver& resolvePath) {
    if (fontName.empty()) return "";
    const PathResolver resolve = resolvePath ? resolvePath : PathResolver(defaultResolvePath);

    // 1. Direct file name / path (e.g. "OUCTSfontD1.ttf", "fonts/my.ttf").
    if (isFontFileName(fontName)) {
        if (const std::string p = resolve(fontName); !p.empty()) return p;
        if (fs::exists(fontName)) return fontName;
    }

    // 2. Windows font family names -> system font collections.
    const std::string face = expectedFaceFamily(fontName);
    if (!face.empty()) {
        std::vector<std::string> candidates;
        if (containsIgnoreCase(face, "gothic")) {
            candidates = {"C:/Windows/Fonts/msgothic.ttc"};
        } else if (containsIgnoreCase(face, "mincho")) {
            candidates = {"C:/Windows/Fonts/msmincho.ttc"};
        } else if (containsIgnoreCase(face, "meiryo")) {
            candidates = {"C:/Windows/Fonts/meiryo.ttc"};
        }
        for (const auto& c : candidates) {
            if (fs::exists(c)) return c;
        }
    }
    return "";
}

TTF_Font* FontResolver::openFontByName(const std::string& fontName, int pointSize,
                                       const PathResolver& resolvePath) {
    if (fontName.empty()) return nullptr;
    const PathResolver resolve = resolvePath ? resolvePath : PathResolver(defaultResolvePath);

    // 1. Concrete file: open it directly.
    if (isFontFileName(fontName)) {
        std::string p = resolve(fontName);
        if (p.empty() && fs::exists(fontName)) p = fontName;
        if (!p.empty()) {
            if (TTF_Font* f = TTF_OpenFont(p.c_str(), pointSize)) {
                std::cout << "[FontResolver] Opened font file: " << p << std::endl;
                return f;
            }
        }
    }

    // 2. Family name: find the system collection and pick the matching face.
    const std::string file = resolveFontNameToFile(fontName, resolve);
    if (file.empty()) return nullptr;

    const std::string wantFace = expectedFaceFamily(fontName);
    const bool isTtc = containsIgnoreCase(file, ".ttc");
    if (isTtc && !wantFace.empty()) {
        const std::string wantNorm = normalizeFamilyName(wantFace);
        for (long idx = 0; idx < 8; ++idx) {
            TTF_Font* f = TTF_OpenFontIndex(file.c_str(), pointSize, idx);
            if (!f) break; // no more faces in the collection
            const char* family = TTF_FontFaceFamilyName(f);
            if (family && normalizeFamilyName(family) == wantNorm) {
                std::cout << "[FontResolver] Opened '" << wantFace << "' from " << file
                          << " (face " << idx << ")" << std::endl;
                return f;
            }
            TTF_CloseFont(f);
        }
    }

    if (TTF_Font* f = TTF_OpenFont(file.c_str(), pointSize)) {
        std::cout << "[FontResolver] Opened " << file << std::endl;
        return f;
    }
    return nullptr;
}

TTF_Font* FontResolver::openSystemJapaneseFont(int pointSize) {
    static const char* kCandidates[] = {
        "C:/Windows/Fonts/msgothic.ttc",
        "C:/Windows/Fonts/meiryo.ttc",
        "C:/Windows/Fonts/msmincho.ttc",
    };
    for (const char* path : kCandidates) {
        if (!fs::exists(path)) continue;
        if (TTF_Font* f = TTF_OpenFont(path, pointSize)) {
            std::cout << "[FontResolver] Opened system Japanese font: " << path << std::endl;
            return f;
        }
    }
    return nullptr;
}

} // namespace OpenEXhibit
