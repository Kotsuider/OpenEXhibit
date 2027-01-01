#include "engine_config.h"
#include "gyu_loader.h"
#include <fstream>
#include <iostream>
#include <cstring>
#include <algorithm>

namespace OpenEXhibit {

// ─────────────────────────────────────────────────────────────────────────────
// Original 1997 Mersenne Twister (Matsumoto & Nishimura, multiplier 69069)
// ─────────────────────────────────────────────────────────────────────────────
class MT1997 {
public:
    void init(uint32_t seed) {
        uint32_t s = seed;
        for (int i = 0; i < 624; ++i) {
            uint32_t v1 = s & 0xFFFF0000UL;
            s = (69069UL * s + 1UL);
            uint32_t v2 = (s & 0xFFFF0000UL) >> 16;
            s = (69069UL * s + 1UL);
            mt[i] = v1 | v2;
        }
        mti = 624;
    }

    uint32_t next() {
        static const uint32_t mag01[2] = {0x0UL, 0x9908B0DFUL};

        if (mti >= 624) {
            int kk;
            for (kk = 0; kk < 624 - 397; ++kk) {
                uint32_t y = (mt[kk] & 0x80000000UL) | (mt[kk + 1] & 0x7FFFFFFFUL);
                mt[kk] = mt[kk + 397] ^ (y >> 1) ^ mag01[y & 1];
            }
            for (; kk < 623; ++kk) {
                uint32_t y = (mt[kk] & 0x80000000UL) | (mt[kk + 1] & 0x7FFFFFFFUL);
                mt[kk] = mt[kk + (397 - 624)] ^ (y >> 1) ^ mag01[y & 1];
            }
            uint32_t y = (mt[623] & 0x80000000UL) | (mt[0] & 0x7FFFFFFFUL);
            mt[623] = mt[396] ^ (y >> 1) ^ mag01[y & 1];
            mti = 0;
        }

        uint32_t y = mt[mti++];
        y ^= (y >> 11);
        y ^= (y << 7) & 0x9D2C5680UL;
        y ^= (y << 15) & 0xEFC60000UL;
        y ^= (y >> 18);
        return y;
    }

private:
    uint32_t mt[624];
    int mti{625};
};

static void unscramble(uint8_t* buff, size_t len, uint32_t seed) {
    if (len == 0 || seed == 0 || seed == 0xFFFFFFFF) return;
    MT1997 mt;
    mt.init(seed);

    for (int i = 0; i < 10; ++i) {
        size_t idx1 = mt.next() % len;
        size_t idx2 = mt.next() % len;
        std::swap(buff[idx1], buff[idx2]);
    }
}

// ─────────────────────────────────────────────────────────────────────────────
// BitBuff & UNGYU decompression (for TYPE_GYU_COMPRESSION 0x0800)
// ─────────────────────────────────────────────────────────────────────────────
class BitBuff {
public:
    BitBuff(const uint8_t* buf, size_t len)
        : m_buf(buf), m_end(buf + len), m_savedBits(0), m_savedCount(0) {}

    uint32_t getBits(uint32_t bits) {
        while (bits > m_savedCount && m_buf < m_end) {
            m_savedBits = (m_savedBits << 8) | *m_buf++;
            m_savedCount += 8;
        }
        uint32_t extra = m_savedCount >= bits ? (m_savedCount - bits) : 0;
        uint32_t mask = 0xFFFFFFFFUL << extra;
        uint32_t val = (m_savedBits & mask) >> extra;
        m_savedBits &= ~mask;
        m_savedCount -= bits;
        return val;
    }

    uint8_t getNextByte() {
        return (m_buf < m_end) ? *m_buf++ : 0;
    }

private:
    const uint8_t* m_buf;
    const uint8_t* m_end;
    uint32_t m_savedBits;
    uint32_t m_savedCount;
};

static void ungyu(const uint8_t* buff, size_t len, uint8_t* out_buff, size_t out_len) {
    uint8_t* out_start = out_buff;
    uint8_t* out_end = out_buff + out_len;
    BitBuff bits(buff, len);

    *out_buff++ = bits.getNextByte();

    while (out_buff < out_end) {
        if (bits.getBits(1)) {
            *out_buff++ = bits.getNextByte();
        } else {
            uint32_t n = 0;
            int32_t p = 0;

            if (bits.getBits(1)) {
                n = 0xFFFF0000UL | (bits.getNextByte() << 8) | bits.getNextByte();
                p = (int32_t)((n >> 3) | 0xFFFFE000UL);
                n &= 7;

                if (n) {
                    n++;
                } else {
                    n = bits.getNextByte();
                    if (!n) break;
                }
            } else {
                n = bits.getBits(2) + 1;
                p = (int32_t)(bits.getNextByte() | 0xFFFFFF00UL);
            }

            n++;
            while (n-- && out_buff < out_end) {
                if (out_buff + p >= out_start) {
                    *out_buff = *(out_buff + p);
                } else {
                    *out_buff = 0;
                }
                out_buff++;
            }
        }
    }
}

// ─────────────────────────────────────────────────────────────────────────────
// Exact as::unlzss implementation from gyu2bmp.exe
// ─────────────────────────────────────────────────────────────────────────────
static void unlzss(const uint8_t* in, size_t in_len, uint8_t* out, size_t out_len) {
    uint8_t ring[4096];
    std::memset(ring, 0, sizeof(ring));
    uint16_t rPos = 4096 - 18; // 0x0FEE

    size_t inIdx = 0;
    size_t outIdx = 0;

    while (inIdx < in_len && outIdx < out_len) {
        uint8_t flags = in[inIdx++];

        for (int i = 0; i < 8; ++i) {
            if (outIdx >= out_len) break;

            if (flags & 1) {
                if (inIdx >= in_len) break;
                uint8_t b = in[inIdx++];
                ring[rPos] = b;
                rPos = (rPos + 1) & 4095;
                out[outIdx++] = b;
            } else {
                if (inIdx + 1 >= in_len) break;
                uint8_t b1 = in[inIdx++];
                uint8_t b2 = in[inIdx++];
                uint16_t offset = b1 | ((b2 & 0xF0) << 4);
                uint16_t len = (b2 & 0x0F) + 3;

                for (uint16_t k = 0; k < len; ++k) {
                    if (outIdx >= out_len) break;
                    uint8_t c = ring[offset & 4095];
                    offset++;
                    ring[rPos] = c;
                    rPos = (rPos + 1) & 4095;
                    out[outIdx++] = c;
                }
            }

            flags >>= 1;
        }
    }
}

#pragma pack(push, 1)
struct GyuHeaderRaw {
    uint8_t  signature[4];      // "GYU\x1A"
    uint16_t flags;
    uint16_t type;
    uint32_t obfuscation_seed;
    uint32_t depth;
    uint32_t width;
    uint32_t height;
    uint32_t rgb_length;
    uint32_t alpha_length;
    uint32_t pal_length;
};
#pragma pack(pop)

bool GyuLoader::loadFromFile(const std::string& filepath, GyuImage& outImage, uint32_t seedOverride) {
    const auto& config=EngineConfig::instance();
    const auto resolved=config.resolvePath(filepath);
    if(config.legacyRetouch && !seedOverride){
        const auto it=config.layerImages.find(resolved);
        if(it!=config.layerImages.end())seedOverride=it->second;
    }
    std::ifstream file(utf8Path(resolved), std::ios::binary);
    if (!file.is_open()) {
        std::cerr << "[GyuLoader] Failed to open: " << filepath << std::endl;
        return false;
    }

    file.seekg(0, std::ios::end);
    size_t fileSize = static_cast<size_t>(file.tellg());
    file.seekg(0, std::ios::beg);

    if (fileSize < sizeof(GyuHeaderRaw)) return false;

    GyuHeaderRaw hdr;
    file.read(reinterpret_cast<char*>(&hdr), sizeof(hdr));

    static const uint8_t expectedMagic[4] = {'G', 'Y', 'U', 0x1A};
    if (std::memcmp(hdr.signature, expectedMagic, 4) != 0) {
        std::cerr << "[GyuLoader] Invalid GYU signature in: " << filepath << std::endl;
        return false;
    }

    // Palette (if pal_length > 0)
    std::vector<uint8_t> pal(hdr.pal_length * 4);
    if (hdr.pal_length > 0) {
        file.read(reinterpret_cast<char*>(pal.data()), pal.size());
    }

    // RGB compressed buffer
    std::vector<uint8_t> rgb_buff(hdr.rgb_length);
    file.read(reinterpret_cast<char*>(rgb_buff.data()), hdr.rgb_length);

    // Unscramble using 1997 Mersenne Twister
    unscramble(rgb_buff.data(), rgb_buff.size(), seedOverride?seedOverride:hdr.obfuscation_seed);

    uint32_t depthBytes = hdr.depth / 8;
    if (depthBytes == 0) depthBytes = 1;

    uint32_t outStride = (hdr.width * depthBytes + 3) & ~3;
    uint32_t outLen = hdr.height * outStride;
    std::vector<uint8_t> outBuff(outLen, 0);

    if (hdr.rgb_length == outLen) {
        std::memcpy(outBuff.data(), rgb_buff.data(), outLen);
    } else {
        if (hdr.type == 0x0800) {
            ungyu(rgb_buff.data() + 4, rgb_buff.size() - 4, outBuff.data(), outLen);
        } else {
            unlzss(rgb_buff.data(), rgb_buff.size(), outBuff.data(), outLen);
        }
    }

    // Alpha / Mask stream (if present)
    std::vector<uint8_t> outMskBuff;
    uint32_t outMskStride = (hdr.width + 3) & ~3;
    if (hdr.alpha_length > 0) {
        std::vector<uint8_t> msk_buff(hdr.alpha_length);
        file.read(reinterpret_cast<char*>(msk_buff.data()), hdr.alpha_length);

        uint32_t outMskLen = hdr.height * outMskStride;
        outMskBuff.assign(outMskLen, 0);

        if (hdr.alpha_length == outMskLen) {
            std::memcpy(outMskBuff.data(), msk_buff.data(), outMskLen);
        } else {
            unlzss(msk_buff.data(), msk_buff.size(), outMskBuff.data(), outMskLen);
        }
    }

    // Assemble into 32-bit RGBA pixels
    // Note: GYU raw uncompressed lines are bottom-up (like standard Windows DIB/BMP),
    // so we flip Y coordinate so SDL receives top-down image.
    outImage.width = hdr.width;
    outImage.height = hdr.height;
    outImage.bpp = 32;
    outImage.sourceDepth = hdr.depth;
    outImage.hasAlphaStream = hdr.alpha_length > 0;
    outImage.pixels.resize(hdr.width * hdr.height * 4);
    outImage.indices.clear();outImage.palette.clear();
    if(hdr.depth==8) {
        outImage.indices.resize(size_t(hdr.width)*hdr.height);
        outImage.palette.assign(1024,255);
        for(size_t i=0;i<std::min<size_t>(256,pal.size()/4);++i) {
            outImage.palette[4*i]=pal[4*i+2];outImage.palette[4*i+1]=pal[4*i+1];outImage.palette[4*i+2]=pal[4*i];
        }
        for(uint32_t y=0;y<hdr.height;++y)
            std::copy_n(outBuff.data()+(hdr.height-1-y)*outStride,hdr.width,outImage.indices.data()+size_t(y)*hdr.width);
    }

    bool hasMask = (hdr.alpha_length > 0 && !outMskBuff.empty());
    bool wideAlpha = (hdr.flags == 0x0003);

    const bool isSyAsset = (filepath.find("/sy/") != std::string::npos ||
                                  filepath.find("\\sy\\") != std::string::npos ||
                                  filepath.find("/sy") != std::string::npos ||
                                  filepath.find("\\sy") != std::string::npos);
    // Old indexed UI sheets reserve the green palette entry at index zero.
    // Keep real whites and explicit mask streams intact.
    const bool legacyUI = isSyAsset && EngineConfig::instance().legacyRetouch;
    const bool zeroKey = legacyUI && pal.size()>=4 &&
        ((pal[0]<4 && pal[1]>=245 && pal[2]<4) ||
         filepath.find("qsel.gyu")!=std::string::npos);
    const bool whiteKey = !zeroKey && isSyAsset && pal.size() >= 1024 &&
                    pal[255 * 4 + 0] >= 250 && pal[255 * 4 + 1] >= 250 && pal[255 * 4 + 2] >= 250 &&
                    (pal[0] != pal[255 * 4 + 0] || pal[1] != pal[255 * 4 + 1] || pal[2] != pal[255 * 4 + 2]);
    for (uint32_t y = 0; y < hdr.height; ++y) {
        // Source is bottom-up (row 0 is bottom)
        uint32_t srcY = hdr.height - 1 - y;
        const uint8_t* rgb_line = outBuff.data() + srcY * outStride;
        const uint8_t* msk_line = hasMask ? (outMskBuff.data() + srcY * outMskStride) : nullptr;
        uint8_t* dst_line = outImage.pixels.data() + y * hdr.width * 4;

        for (uint32_t x = 0; x < hdr.width; ++x) {
            uint8_t r = 0, g = 0, b = 0, a = 255;

            if (depthBytes == 1 && !pal.empty()) {
                uint8_t idx = rgb_line[x];
                b = pal[idx * 4 + 0];
                g = pal[idx * 4 + 1];
                r = pal[idx * 4 + 2];
            } else if (depthBytes >= 3) {
                b = rgb_line[x * 3 + 0];
                g = rgb_line[x * 3 + 1];
                r = rgb_line[x * 3 + 2];
            }

            if (hasMask && msk_line) {
                uint8_t m = msk_line[x];
                if (wideAlpha) {
                    a = m;
                } else {
                    a = (m == 16) ? 255 : (m * 16);
                }
            } else if (depthBytes == 1) {
                uint8_t idx = rgb_line[x];
                a = ((zeroKey && idx==0) || (whiteKey && idx==255)) ? 0 : 255;
            }

            dst_line[x * 4 + 0] = r;
            dst_line[x * 4 + 1] = g;
            dst_line[x * 4 + 2] = b;
            dst_line[x * 4 + 3] = a;
        }
    }

    return true;
}

SDL_Texture* GyuLoader::createTexture(SDL_Renderer* renderer, const GyuImage& img) {
    if (img.width <= 0 || img.height <= 0 || img.pixels.empty()) return nullptr;

    SDL_Surface* surf = SDL_CreateRGBSurfaceWithFormatFrom(
        const_cast<uint8_t*>(img.pixels.data()),
        img.width, img.height, 32,
        img.width * 4,
        SDL_PIXELFORMAT_RGBA32
    );

    if (!surf) return nullptr;

    SDL_Texture* tex = SDL_CreateTextureFromSurface(renderer, surf);
    SDL_FreeSurface(surf);
    if (tex) {
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    }
    return tex;
}

} // namespace OpenEXhibit
