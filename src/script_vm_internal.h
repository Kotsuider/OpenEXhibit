#pragma once
#include <SDL.h>
#include <string>
#include <vector>
#include <sstream>

// Private helpers shared by VM translation units; not a public engine API.
namespace OpenEXhibit::vm_detail {
inline std::vector<std::string> definitionFields(const std::string& text) {
    std::vector<std::string> fields;
    std::stringstream stream(text);
    std::string value;
    while (std::getline(stream, value, ',')) fields.push_back(value);
    if (!text.empty() && text.back() == ',') fields.emplace_back();
    return fields;
}
std::string findBgPath(int id);
std::string findDltPath(int id);
std::string findMoviePath(int id);

inline bool isColorBg(int bgId) {
    return (static_cast<uint32_t>(bgId) >> 24) == 0x80;
}

inline bool isValidBg(int bgId) {
    return bgId > 0 || isColorBg(bgId);
}

inline SDL_Color getBgColor(int bgId) {
    uint32_t val = static_cast<uint32_t>(bgId);
    return {
        static_cast<Uint8>((val >> 16) & 0xFF),
        static_cast<Uint8>((val >> 8) & 0xFF),
        static_cast<Uint8>(val & 0xFF),
        255
    };
}

}
