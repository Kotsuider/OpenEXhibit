#include "engine_config.h"
#include "delta_animation.h"
#include "gyu_loader.h"
#include <fstream>
#include <iostream>
#include <cstring>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace OpenEXhibit {

static void decompressLzssStream(const uint8_t* src, size_t srcLen, uint8_t* dst, size_t dstLen) {
    uint8_t ring[4096];
    std::memset(ring, 0, sizeof(ring));
    uint16_t ringPos = 4096 - 18; // 0x0FEE

    size_t inIdx = 0;
    size_t outIdx = 0;

    while (inIdx < srcLen && outIdx < dstLen) {
        uint8_t flags = src[inIdx++];

        for (int i = 0; i < 8; ++i) {
            if (outIdx >= dstLen) break;

            if (flags & 1) {
                if (inIdx >= srcLen) break;
                uint8_t byteVal = src[inIdx++];
                ring[ringPos] = byteVal;
                ringPos = (ringPos + 1) & 4095;
                dst[outIdx++] = byteVal;
            } else {
                if (inIdx + 1 >= srcLen) break;
                uint8_t b1 = src[inIdx++];
                uint8_t b2 = src[inIdx++];
                uint16_t offset = b1 | ((b2 & 0xF0) << 4);
                uint16_t matchLen = (b2 & 0x0F) + 3;

                for (uint16_t k = 0; k < matchLen; ++k) {
                    if (outIdx >= dstLen) break;
                    uint8_t c = ring[offset & 4095];
                    offset++;
                    ring[ringPos] = c;
                    ringPos = (ringPos + 1) & 4095;
                    dst[outIdx++] = c;
                }
            }
            flags >>= 1;
        }
    }
}

DeltaAnimation::DeltaAnimation() = default;

DeltaAnimation::~DeltaAnimation() {
    if (m_texture) {
        SDL_DestroyTexture(m_texture);
        m_texture = nullptr;
    }
}

bool DeltaAnimation::loadFromFile(const std::string& filepath) {
    std::ifstream file(utf8Path(EngineConfig::instance().resolvePath(filepath)), std::ios::binary);
    if (!file.is_open()) {
        std::cerr << "[DeltaAnimation] Could not open file: " << filepath << std::endl;
        return false;
    }

    file.seekg(0, std::ios::end);
    size_t fileSize = static_cast<size_t>(file.tellg());
    file.seekg(0, std::ios::beg);

    if (fileSize < 32) {
        std::cerr << "[DeltaAnimation] File too small: " << filepath << std::endl;
        return false;
    }

    m_fileBuffer.resize(fileSize);
    file.read(reinterpret_cast<char*>(m_fileBuffer.data()), fileSize);
    if (!file) return false;
    m_sourcePath = filepath;
    m_sourceFingerprint = 14695981039346656037ull;
    for (uint8_t byte : m_fileBuffer) {
        m_sourceFingerprint ^= byte;
        m_sourceFingerprint *= 1099511628211ull;
    }

    // Read header magic: 0x00000101 (standard chunked DLT) or 0x00000000 (legacy alpha-delta DLT)
    m_isLegacyFormat = false;
    m_legacyBaseRgba.clear();
    m_hasAlphaStream = false;
    m_maskTarget = false;
    m_clearBackgroundIndexOne = false;
    uint32_t magic = *reinterpret_cast<const uint32_t*>(m_fileBuffer.data() + 0);
    if (magic == 0x00000000) {
        if (!parseLegacyFrames(filepath)) {
            std::cerr << "[DeltaAnimation] Invalid legacy DLT stream: " << filepath << std::endl;
            return false;
        }
        m_isLoaded = true;
        return true;
    }
    if (magic != 0x00000101) {
        std::cerr << "[DeltaAnimation] Invalid magic (expected 0x101 or legacy 0x0): " << std::hex << magic << std::endl;
        return false;
    }

    m_width = *reinterpret_cast<const int32_t*>(m_fileBuffer.data() + 4);
    m_height = *reinterpret_cast<const int32_t*>(m_fileBuffer.data() + 8);
    m_frameCount = *reinterpret_cast<const int32_t*>(m_fileBuffer.data() + 12);
    m_delayMs = *reinterpret_cast<const uint32_t*>(m_fileBuffer.data() + 20);
    m_delayMs=m_delayMs?m_delayMs:42; m_defaultDelayMs=m_delayMs;m_speedDuration=0;m_proxy.clear();
    // Original frame executor uses header bit 0 for looping.
    m_isLooping = (*reinterpret_cast<const uint32_t*>(m_fileBuffer.data() + 16) & 1) != 0;
    m_playbackStopped = false;
    m_loopExitRequested = false;

    if (m_width <= 0 || m_height <= 0) {
        std::cerr << "[DeltaAnimation] Invalid dimensions: " << m_width << "x" << m_height << std::endl;
        return false;
    }

    size_t pixelCount = static_cast<size_t>(m_width) * m_height;
    m_colorSurface.assign(pixelCount, 0);
    m_alphaSurface.assign(pixelCount, 0);
    m_rgbaBuffer.assign(pixelCount, 0);

    parseChunks();
    // ClearCS indexed overlays reserve zero for unchanged pixels. A uniform
    // black base at index one lets subsequent deltas erase the moving image.
    const auto& base=m_palette[1];
    m_clearBackgroundIndexOne=EngineConfig::instance().clearCS() && !m_hasAlphaStream &&
        !base.r && !base.g && !base.b &&
        std::all_of(m_colorSurface.begin(),m_colorSurface.end(),[](uint8_t v){return v==1;});
    m_baseColorSurface = m_colorSurface;
    m_baseAlphaSurface = m_alphaSurface;
    reset();

    m_isLoaded = true;
    return true;
}

DeltaAnimationSnapshot DeltaAnimation::snapshot() const {
    if (!m_isLoaded) throw std::runtime_error("Cannot save unloaded DLT");
    DeltaAnimationSnapshot s;
    s.maskTarget=m_maskTarget;
    s.path=m_sourcePath; s.fingerprint=m_sourceFingerprint;
    s.width=m_width; s.height=m_height; s.chunkIndex=m_currentChunkIndex;
    s.proxy=m_proxy;s.defaultDelay=m_defaultDelayMs;s.speedFrom=m_speedFrom;s.speedTarget=m_speedTarget;s.speedElapsed=m_speedElapsed;s.speedDuration=m_speedDuration;
    s.paused=m_paused;s.pauseFrame=m_pauseFrame;
    s.currentFrame=m_currentFrame; s.frameDelay=m_delayMs; s.accumulatedTime=m_accumulatedTimeMs;
    s.looping=m_isLooping; s.stopped=m_playbackStopped; s.fadingOut=m_isFadingOut;
    s.loopExitRequested=m_loopExitRequested;
    s.alpha=m_alpha; s.fadeStart=m_fadeStartAlpha; s.fadeTarget=m_fadeTargetAlpha;
    s.fadeElapsed=m_fadeElapsedMs; s.fadeDuration=m_fadeDurationMs;
    s.colors=m_colorSurface; s.alphas=m_alphaSurface;
    if(m_inheritedPresentation){
        const auto* bytes=reinterpret_cast<const uint8_t*>(m_rgbaBuffer.data());
        s.presentation.assign(bytes,bytes+m_rgbaBuffer.size()*sizeof(uint32_t));
    }
    return s;
}

bool DeltaAnimation::restoreSnapshot(const DeltaAnimationSnapshot& s, SDL_Renderer* renderer) {
    // Load into a new, unpublished instance; never advance/replay the live scene.
    if (!loadFromFile(s.path) || m_sourceFingerprint!=s.fingerprint ||
        m_width!=s.width || m_height!=s.height || s.chunkIndex>m_frameChunks.size() ||
        s.currentFrame<0 || uint64_t(s.currentFrame)>std::max<uint64_t>(m_frameChunks.size(),m_frameCount) ||
        s.colors.size()!=m_colorSurface.size() || s.alphas.size()!=m_alphaSurface.size()) return false;
    for (float value : {s.alpha,s.fadeStart,s.fadeTarget})
        if (!std::isfinite(value) || value<0 || value>255) return false;
    if (s.fadeDuration && s.fadeElapsed>=s.fadeDuration) return false;
    m_currentChunkIndex=size_t(s.chunkIndex); m_currentFrame=s.currentFrame;
    m_paused=s.paused;m_pauseFrame=s.pauseFrame;
    m_defaultDelayMs=s.defaultDelay?s.defaultDelay:std::max(1u,s.frameDelay);
    m_speedFrom=s.speedFrom;m_speedTarget=s.speedTarget;m_speedElapsed=s.speedElapsed;m_speedDuration=s.speedDuration;
    if(s.speedDuration&&(s.speedElapsed>=s.speedDuration||!s.speedTarget))return false;
    if(!s.proxy.empty()&&s.proxy.size()!=m_rgbaBuffer.size()*4)return false;m_proxy=s.proxy;
    m_delayMs=s.frameDelay; m_accumulatedTimeMs=s.accumulatedTime;
    m_isLooping=s.looping; m_playbackStopped=s.stopped; m_isFadingOut=s.fadingOut;
    m_loopExitRequested=s.loopExitRequested;
    m_alpha=s.alpha; m_fadeStartAlpha=s.fadeStart; m_fadeTargetAlpha=s.fadeTarget;
    m_fadeElapsedMs=s.fadeElapsed; m_fadeDurationMs=s.fadeDuration;
    m_colorSurface=s.colors; m_alphaSurface=s.alphas;
    m_maskTarget=s.maskTarget;
    if(!s.presentation.empty() && s.presentation.size()!=m_rgbaBuffer.size()*sizeof(uint32_t))return false;
    if(!createTexture(renderer))return false;
    if(!s.presentation.empty()){
        std::memcpy(m_rgbaBuffer.data(),s.presentation.data(),s.presentation.size());
        SDL_UpdateTexture(m_texture,nullptr,m_rgbaBuffer.data(),m_width*sizeof(uint32_t));
        m_inheritedPresentation=true;
    }
    return true;
}

bool DeltaAnimation::parseLegacyFrames(const std::string& filepath) {
    // Legacy format (no 0x00000101 magic):
    //   16-byte header: uint32 magic(0), uint32 frameCount, uint32 reserved2, uint32 reserved3
    //   Followed by frameCount frames, each:
    //     int32 x, y, w, h (16-byte dirty rect)
    //     bottom-up alpha byte stream:
    //       nonzero b -> write literal alpha byte b, advance dst by 1
    //       00 <skip> -> advance dst by skip (uint8, 1..255)
    //       00 00     -> end of frame
    const size_t fileSize = m_fileBuffer.size();
    if (fileSize < 16) return false;
    uint32_t frameCount = 0;
    std::memcpy(&frameCount, m_fileBuffer.data() + 4, 4);
    if (frameCount == 0 || frameCount > 10000) return false;

    m_frameChunks.clear();
    int32_t maxRight = 0, maxBottom = 0;
    size_t maxDstPos = 0;
    size_t pos = 16;

    for (uint32_t i = 0; i < frameCount; ++i) {
        if (pos + 16 > fileSize) return false;
        AnimationRect rect{};
        std::memcpy(&rect.x, m_fileBuffer.data() + pos + 0, 4);
        std::memcpy(&rect.y, m_fileBuffer.data() + pos + 4, 4);
        std::memcpy(&rect.width, m_fileBuffer.data() + pos + 8, 4);
        std::memcpy(&rect.height, m_fileBuffer.data() + pos + 12, 4);
        pos += 16;
        if (rect.width <= 0 || rect.height <= 0 || rect.x < 0 || rect.y < 0) return false;
        maxRight = std::max(maxRight, rect.x + rect.width);
        maxBottom = std::max(maxBottom, rect.y + rect.height);

        const size_t streamStart = pos;
        size_t dstPos = 0;
        bool terminated = false;
        while (pos < fileSize) {
            uint8_t b = m_fileBuffer[pos++];
            if (b == 0) {
                if (pos >= fileSize) return false;
                uint8_t skip = m_fileBuffer[pos++];
                if (skip == 0) {
                    terminated = true;
                    break;
                }
                dstPos += skip;
            } else {
                dstPos += 1;
            }
        }
        if (!terminated) return false;
        maxDstPos = std::max(maxDstPos, dstPos);

        AnimationChunk chunk;
        chunk.type = 0x0001; // internal sentinel for legacy alpha-delta frame
        chunk.dataOffset = static_cast<uint32_t>(streamStart);
        chunk.dataLength = static_cast<uint32_t>(pos - streamStart);
        chunk.bounds = rect;
        m_frameChunks.push_back(chunk);
    }

    // Require exact EOF to avoid misclassifying corrupt or unrelated files with magic 0.
    if (pos != fileSize) return false;

    // Resolve target canvas size from a sibling <stem>.gyu if present; otherwise derive from rects.
    int canvasW = 0, canvasH = 0;
    GyuImage companion;
    const size_t dotPos = filepath.find_last_of('.');
    const size_t slashPos = filepath.find_last_of("/\\");
    const std::string siblingGyu =
        ((dotPos != std::string::npos && (slashPos == std::string::npos || dotPos > slashPos))
             ? filepath.substr(0, dotPos)
             : filepath) + ".gyu";
    if (std::string resolved = EngineConfig::instance().resolvePath(siblingGyu);
        !resolved.empty() && GyuLoader::loadFromFile(resolved, companion) &&
        companion.width > 0 && companion.height > 0) {
        canvasW = companion.width;
        canvasH = companion.height;
        m_legacyBaseRgba.resize(static_cast<size_t>(canvasW) * canvasH);
        for (size_t i = 0; i < m_legacyBaseRgba.size(); ++i) {
            m_legacyBaseRgba[i] = static_cast<uint32_t>(companion.pixels[i * 4 + 0]) |
                                  (static_cast<uint32_t>(companion.pixels[i * 4 + 1]) << 8) |
                                  (static_cast<uint32_t>(companion.pixels[i * 4 + 2]) << 16);
        }
    } else {
        canvasW = (maxRight + 3) & ~3;
        int minH = canvasW > 0 ? static_cast<int>((maxDstPos + canvasW - 1) / canvasW) : 0;
        canvasH = std::max(maxBottom, minH);
    }
    if (canvasW <= 0 || canvasH <= 0) return false;

    m_isLegacyFormat = true;
    m_hasAlphaStream = true;
    m_width = canvasW;
    m_height = canvasH;
    m_frameCount = static_cast<int>(frameCount);
    m_delayMs = 50;
    m_defaultDelayMs = 50;
    m_speedDuration = 0;
    m_proxy.clear();
    m_isLooping = false;
    m_playbackStopped = false;
    m_loopExitRequested = false;

    size_t pixelCount = static_cast<size_t>(m_width) * m_height;
    m_colorSurface.assign(pixelCount, 0);
    m_alphaSurface.assign(pixelCount, 0);
    m_baseColorSurface.assign(pixelCount, 0);
    m_baseAlphaSurface.assign(pixelCount, 0);
    m_rgbaBuffer.assign(pixelCount, 0);
    reset();
    return true;
}

void DeltaAnimation::parseChunks() {
    m_frameChunks.clear();
    size_t pos = 32;
    const size_t fileSize = m_fileBuffer.size();

    while (pos + 8 <= fileSize) {
        uint32_t flags = *reinterpret_cast<const uint32_t*>(m_fileBuffer.data() + pos);
        uint32_t dataLen = *reinterpret_cast<const uint32_t*>(m_fileBuffer.data() + pos + 4);
        uint32_t chunkType = flags & 0x0F00;

        bool hasNoRect = (flags & 2) || (flags & 4) || (flags & 0x8000);
        bool hasAlpha = (flags & 0x4000) != 0;

        uint32_t hdrLen = ((7 - ((~(flags >> 14)) & 1)) - (hasNoRect ? 4 : 0)) * 4;
        if (pos + hdrLen > fileSize) break;

        AnimationRect rect{0, 0, m_width, m_height};
        uint32_t alphaLen = 0;

        if (!hasNoRect && pos + 24 <= fileSize) {
            rect.x = *reinterpret_cast<const int32_t*>(m_fileBuffer.data() + pos + 8);
            rect.y = *reinterpret_cast<const int32_t*>(m_fileBuffer.data() + pos + 12);
            rect.width = *reinterpret_cast<const int32_t*>(m_fileBuffer.data() + pos + 16);
            rect.height = *reinterpret_cast<const int32_t*>(m_fileBuffer.data() + pos + 20);

            if (hasAlpha && pos + 28 <= fileSize) {
                alphaLen = *reinterpret_cast<const uint32_t*>(m_fileBuffer.data() + pos + 24);
            }
        } else if (hasAlpha && pos + 12 <= fileSize) {
            alphaLen = *reinterpret_cast<const uint32_t*>(m_fileBuffer.data() + pos + 8);
        }

        AnimationChunk chunk;
        chunk.flags = flags;
        chunk.type = chunkType;
        chunk.dataOffset = static_cast<uint32_t>(pos + hdrLen);
        chunk.dataLength = dataLen;
        chunk.alphaOffset = static_cast<uint32_t>(pos + hdrLen + dataLen);
        chunk.alphaLength = alphaLen;
        chunk.bounds = rect;

        if (alphaLen > 0) {
            m_hasAlphaStream = true;
        }

        if (chunkType == 0x0E00) {
            // Palette block (256 RGBA colors)
            if (chunk.dataOffset + 1024 <= fileSize) {
                std::memcpy(m_palette, m_fileBuffer.data() + chunk.dataOffset, 1024);
            }
        } else if (chunkType == 0x0F00) {
            // Base frame block (stored in bottom-up DIB format, flip vertically for SDL)
            size_t totalBytes = static_cast<size_t>(m_width) * m_height;
            if (chunk.dataOffset + totalBytes <= fileSize) {
                for (int y = 0; y < m_height; ++y) {
                    size_t srcOffset = chunk.dataOffset + static_cast<size_t>(m_height - 1 - y) * m_width;
                    size_t dstOffset = static_cast<size_t>(y) * m_width;
                    std::memcpy(m_colorSurface.data() + dstOffset, m_fileBuffer.data() + srcOffset, m_width);
                }
            }
            if (chunk.alphaLength > 0 && chunk.alphaOffset + totalBytes <= fileSize) {
                for (int y = 0; y < m_height; ++y) {
                    size_t srcOffset = chunk.alphaOffset + static_cast<size_t>(m_height - 1 - y) * m_width;
                    size_t dstOffset = static_cast<size_t>(y) * m_width;
                    std::memcpy(m_alphaSurface.data() + dstOffset, m_fileBuffer.data() + srcOffset, m_width);
                }
            }
        } else if (chunkType == 0x0200 || chunkType == 0x0100) {
            // Delta animation frame
            m_frameChunks.push_back(chunk);
        }

        pos += hdrLen + dataLen + alphaLen;
    }
}

bool DeltaAnimation::createTexture(SDL_Renderer* renderer) {
    if (m_texture) {
        SDL_DestroyTexture(m_texture);
        m_texture = nullptr;
    }

    m_texture = SDL_CreateTexture(
        renderer,
        SDL_PIXELFORMAT_RGBA32,
        SDL_TEXTUREACCESS_STREAMING,
        m_width, m_height
    );

    if (!m_texture) {
        std::cerr << "[DeltaAnimation] Failed to create SDL_Texture: " << SDL_GetError() << std::endl;
        return false;
    }

    SDL_SetTextureBlendMode(m_texture, SDL_BLENDMODE_BLEND);
    updateSdlTexture();
    return true;
}

void DeltaAnimation::applyFrameChunk(const AnimationChunk& chunk) {
    if (chunk.type == 0x0001) {
        // Legacy alpha-delta stream: bottom-up, 1 byte/pixel, stride = m_width.
        const size_t end = std::min<size_t>(m_fileBuffer.size(), size_t(chunk.dataOffset) + chunk.dataLength);
        size_t pos = chunk.dataOffset;
        size_t dst = 0;
        const size_t total = static_cast<size_t>(m_width) * m_height;
        while (pos < end && dst < total) {
            uint8_t b = m_fileBuffer[pos++];
            if (b == 0) {
                if (pos >= end) break;
                uint8_t skip = m_fileBuffer[pos++];
                if (skip == 0) break;
                dst += skip;
            } else {
                int x = static_cast<int>(dst % static_cast<size_t>(m_width));
                int rawY = static_cast<int>(dst / static_cast<size_t>(m_width));
                int y = m_height - 1 - rawY;
                if (y >= 0 && y < m_height) {
                    m_alphaSurface[static_cast<size_t>(y) * m_width + x] = b;
                }
                dst += 1;
            }
        }
        return;
    }
    if (chunk.bounds.width <= 0 || chunk.bounds.height <= 0) return;

    size_t rectPixels = static_cast<size_t>(chunk.bounds.width) * chunk.bounds.height;
    std::vector<uint8_t> decompColor(rectPixels, 0);
    std::vector<uint8_t> decompAlpha;

    if (chunk.dataLength > 0 && chunk.dataOffset + chunk.dataLength <= m_fileBuffer.size()) {
        if (chunk.type == 0x0200 && (chunk.flags & 0x1000)) {
            std::memcpy(decompColor.data(), m_fileBuffer.data()+chunk.dataOffset,
                        std::min<size_t>(rectPixels,chunk.dataLength));
        } else decompressLzssStream(
            m_fileBuffer.data() + chunk.dataOffset,
            chunk.dataLength,
            decompColor.data(),
            rectPixels
        );
    }

    if (chunk.alphaLength > 0 && chunk.alphaOffset + chunk.alphaLength <= m_fileBuffer.size()) {
        decompAlpha.resize(rectPixels, 0);
        decompressLzssStream(
            m_fileBuffer.data() + chunk.alphaOffset,
            chunk.alphaLength,
            decompAlpha.data(),
            rectPixels
        );
    }

    // Apply rectangle over active surface
    for (int cy = 0; cy < chunk.bounds.height; ++cy) {
        int targetY = chunk.bounds.y + cy;
        for (int cx = 0; cx < chunk.bounds.width; ++cx) {
            int targetX = chunk.bounds.x + cx;
            size_t srcIdx = static_cast<size_t>(cy) * chunk.bounds.width + cx;

            if (targetX >= 0 && targetX < m_width && targetY >= 0 && targetY < m_height) {
                size_t dstIdx = static_cast<size_t>(targetY) * m_width + targetX;

                uint8_t colorIndex = decompColor[srcIdx];
                if (colorIndex != 0) {
                    m_colorSurface[dstIdx] = colorIndex;
                }
                if (!decompAlpha.empty()) {
                    uint8_t alphaVal = decompAlpha[srcIdx];
                    if (alphaVal != 0xFE) { // 0xFE (-2 signed) is ExHIBIT skip/no-op marker
                        m_alphaSurface[dstIdx] = alphaVal;
                    }
                }
            }
        }
    }
}

void DeltaAnimation::setMaskTarget(bool enabled) {
    m_maskTarget=enabled;
    updateSdlTexture();
}

void DeltaAnimation::updateSdlTexture() {
    m_inheritedPresentation=false;
    size_t pixelCount = static_cast<size_t>(m_width) * m_height;
    if (m_isLegacyFormat) {
        for (size_t i = 0; i < pixelCount; ++i) {
            uint32_t rgb = (i < m_legacyBaseRgba.size()) ? m_legacyBaseRgba[i] : 0x00FFFFFFu;
            m_rgbaBuffer[i] = rgb | (static_cast<uint32_t>(m_alphaSurface[i]) << 24);
        }
        if (m_texture) {
            SDL_UpdateTexture(m_texture, nullptr, m_rgbaBuffer.data(), m_width * sizeof(uint32_t));
        }
        return;
    }
    for (size_t i = 0; i < pixelCount; ++i) {
        uint8_t palIdx = m_colorSurface[i];
        // A black paired billboard receives the indexed stream in its alpha plane.
        if (m_maskTarget) {
            m_rgbaBuffer[i] = uint32_t(palIdx) << 24;
            continue;
        }
        const auto& col = m_palette[palIdx];
        const bool clear=palIdx==0 || (m_clearBackgroundIndexOne && palIdx==1);
        uint8_t a = m_hasAlphaStream ? m_alphaSurface[i] : (clear ? 0 : 255);

        // Format RGBA32: (R | G<<8 | B<<16 | A<<24)
        m_rgbaBuffer[i] = static_cast<uint32_t>(col.r) |
                         (static_cast<uint32_t>(col.g) << 8) |
                         (static_cast<uint32_t>(col.b) << 16) |
                         (static_cast<uint32_t>(a) << 24);
    }

    if (m_texture) {
        SDL_UpdateTexture(m_texture, nullptr, m_rgbaBuffer.data(), m_width * sizeof(uint32_t));
    }
}

bool DeltaAnimation::advanceFrame() {
    if (m_currentChunkIndex >= m_frameChunks.size()) {
        return false;
    }

    applyFrameChunk(m_frameChunks[m_currentChunkIndex]);
    m_currentChunkIndex++;
    m_currentFrame++;

    updateSdlTexture();
    return true;
}

void DeltaAnimation::reset() {
    m_currentChunkIndex = 0;
    m_currentFrame = 0;
    m_accumulatedTimeMs = 0;

    // Reset surfaces to base frame state if available
    if (!m_baseColorSurface.empty()) {
        m_colorSurface = m_baseColorSurface;
        m_alphaSurface = m_baseAlphaSurface;
    } else {
        std::fill(m_colorSurface.begin(), m_colorSurface.end(), 0);
        std::fill(m_alphaSurface.begin(), m_alphaSurface.end(), 0);
    }

    updateSdlTexture();
}

void DeltaAnimation::startFadeIn(uint32_t durationMs, int coverage) {
    const float target = std::clamp(coverage, 0, 16) * (255.0f / 16.0f);
    m_isFadingOut = false;
    if (durationMs == 0) {
        m_alpha = target;
        m_fadeDurationMs = 0;
    } else {
        m_alpha = 0.0f;
        m_fadeStartAlpha = 0.0f;
        m_fadeTargetAlpha = target;
        m_fadeElapsedMs = 0;
        m_fadeDurationMs = durationMs;
    }
}

void DeltaAnimation::startFadeOut(uint32_t durationMs) {
    m_isFadingOut = true;
    if (durationMs == 0) {
        m_alpha = 0.0f;
        m_fadeDurationMs = 0;
    } else {
        m_fadeStartAlpha = m_alpha;
        m_fadeTargetAlpha = 0.0f;
        m_fadeElapsedMs = 0;
        m_fadeDurationMs = durationMs;
    }
}

void DeltaAnimation::fadeCoverage(uint32_t durationMs, int coverage) {
    m_isFadingOut=false;
    m_fadeStartAlpha=m_alpha;
    m_fadeTargetAlpha=std::clamp(coverage,0,16)*(255.0f/16.0f);
    m_fadeElapsedMs=0;
    m_fadeDurationMs=m_alpha==m_fadeTargetAlpha?0:durationMs;
    if(!m_fadeDurationMs)m_alpha=m_fadeTargetAlpha;
}

void DeltaAnimation::update(uint32_t deltaMs) {
    if (!m_isLoaded) return;

    if(m_speedDuration){m_speedElapsed=uint32_t(std::min<uint64_t>(m_speedDuration,uint64_t(m_speedElapsed)+deltaMs));
        m_delayMs=uint32_t(std::max<int64_t>(1,int64_t(m_speedFrom)+(int64_t(m_speedTarget)-m_speedFrom)*m_speedElapsed/m_speedDuration));
        if(m_speedElapsed==m_speedDuration)m_speedDuration=0;
    }
    // Handle alpha fading
    if (m_fadeDurationMs > 0) {
        m_fadeElapsedMs += deltaMs;
        float t = static_cast<float>(m_fadeElapsedMs) / static_cast<float>(m_fadeDurationMs);
        if (t >= 1.0f) {
            t = 1.0f;
            m_alpha = m_fadeTargetAlpha;
            m_fadeDurationMs = 0;
        } else {
            m_alpha = m_fadeStartAlpha + (m_fadeTargetAlpha - m_fadeStartAlpha) * t;
        }
    }

    if (m_paused || m_playbackStopped || m_frameChunks.empty() || (!m_isLooping && isCompleted())) return;

    m_accumulatedTimeMs += deltaMs;
    uint32_t interval = (m_delayMs > 0) ? m_delayMs : 42;

    while (m_accumulatedTimeMs >= interval) {
        if(m_pauseFrame>=0 && m_currentFrame>0 && m_currentFrame-1==m_pauseFrame){m_paused=true;m_pauseFrame=-1;m_accumulatedTimeMs=0;break;}
        m_accumulatedTimeMs -= interval;
        if (!advanceFrame()) {
            if (m_isLooping && !m_loopExitRequested) {
                // Loop animation
                reset();
                advanceFrame();
            } else {
                if(m_loopExitRequested)m_playbackStopped=true;
                break;
            }
        }
    }
}

void DeltaAnimation::finishPlayback() {
    while (m_currentChunkIndex < m_frameChunks.size()) advanceFrame();
    m_currentFrame = m_frameCount;
    m_playbackStopped = true;
}

void DeltaAnimation::inheritPresentation(const DeltaAnimation& previous) {
    // Coverage belongs to the physical surface, not to a queued stream.
    m_alpha=previous.m_alpha;m_fadeStartAlpha=previous.m_fadeStartAlpha;
    m_fadeTargetAlpha=previous.m_fadeTargetAlpha;m_fadeElapsedMs=previous.m_fadeElapsedMs;
    m_fadeDurationMs=previous.m_fadeDurationMs;m_isFadingOut=previous.m_isFadingOut;
    if(m_width==previous.m_width && m_height==previous.m_height && m_texture){
        m_rgbaBuffer=previous.m_rgbaBuffer;
        SDL_UpdateTexture(m_texture,nullptr,m_rgbaBuffer.data(),m_width*sizeof(uint32_t));
        m_inheritedPresentation=true;
    }
}

void DeltaAnimation::render(SDL_Renderer* renderer, int posX, int posY) {
    if (!m_texture) return;
    uint8_t modAlpha = static_cast<uint8_t>(std::clamp(m_alpha, 0.0f, 255.0f));
    if (modAlpha == 0) return;

    // Black-backed light effects fade into the scene at their edges.
    const bool glow=m_clearBackgroundIndexOne && !m_maskTarget && !m_inheritedPresentation;
    SDL_SetTextureBlendMode(m_texture, glow ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND);
    SDL_SetTextureAlphaMod(m_texture, modAlpha);
    SDL_Rect dstRect = {posX, posY, m_width, m_height};
    SDL_RenderCopy(renderer, m_texture, nullptr, &dstRect);
}

void DeltaAnimation::changeFrameDelay(int delay,uint32_t duration){
    const uint32_t target=delay<0?m_defaultDelayMs:std::max(1,delay);
    if(!duration){m_delayMs=target;m_speedDuration=0;return;}
    m_speedFrom=m_delayMs;m_speedTarget=target;m_speedElapsed=0;m_speedDuration=duration;
}
bool DeltaAnimation::seekFrame(int frame){
    if(frame<0)return true;const size_t count=frame==0?m_frameChunks.size():size_t(frame);
    if(count>m_frameChunks.size())return false;
    reset();m_playbackStopped=false;m_paused=false;m_pauseFrame=-1;m_loopExitRequested=false;
    for(size_t i=0;i<count;++i){applyFrameChunk(m_frameChunks[i]);++m_currentChunkIndex;++m_currentFrame;}
    updateSdlTexture();return true;
}
bool DeltaAnimation::prepareProxy(const std::string& path){
    GyuImage image;if(!GyuLoader::loadFromFile(path,image))return false;
    m_proxy.assign(size_t(m_width)*m_height*4,0);
    for(int y=0;y<std::min(m_height,image.height);++y)
        std::copy_n(image.pixels.data()+size_t(y)*image.width*4,size_t(std::min(m_width,image.width))*4,m_proxy.data()+size_t(y)*m_width*4);
    return true;
}
bool DeltaAnimation::showProxy(){
    if(m_proxy.empty())return false;
    std::memcpy(m_rgbaBuffer.data(),m_proxy.data(),m_proxy.size());
    if(m_texture)SDL_UpdateTexture(m_texture,nullptr,m_proxy.data(),m_width*4);
    m_inheritedPresentation=true;m_playbackStopped=true;return true;
}
} // namespace OpenEXhibit
