#pragma once

#include <string>
#include <vector>
#include <cstdint>
#include <SDL.h>

namespace OpenEXhibit {

struct GyuImage {
    int width{0};
    int height{0};
    int bpp{0};
    int sourceDepth{0}; // Encoded GYU depth; decoded pixels are always RGBA32.
    bool hasAlphaStream{false};
    std::vector<uint8_t> pixels; // 32-bit RGBA
    std::vector<uint8_t> indices; // Optional original 8-bit surface, top-down.
    std::vector<uint8_t> palette; // Optional 256-entry RGBA palette.
};

class GyuLoader {
public:
    static bool loadFromFile(const std::string& filepath, GyuImage& outImage, uint32_t seedOverride = 0);
    static SDL_Texture* createTexture(SDL_Renderer* renderer, const GyuImage& img);
};

} // namespace OpenEXhibit
