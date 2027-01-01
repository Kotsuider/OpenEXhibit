#pragma once

#include <SDL.h>
#include <string>
#include <vector>
#include <cstdint>

namespace OpenEXhibit {

struct AnimationColor {
    uint8_t b{0};
    uint8_t g{0};
    uint8_t r{0};
    uint8_t a{0};
};

struct AnimationRect {
    int32_t x{0};
    int32_t y{0};
    int32_t width{0};
    int32_t height{0};
};

struct AnimationChunk {
    uint32_t flags{0};
    uint32_t type{0};
    uint32_t dataOffset{0};
    uint32_t dataLength{0};
    uint32_t alphaOffset{0};
    uint32_t alphaLength{0};
    AnimationRect bounds{};
};

// CPU state only: no SDL pointers and no replay of script commands on load.
struct DeltaAnimationSnapshot {
    bool maskTarget{false};
    std::string path;
    uint64_t fingerprint{0}, chunkIndex{0};
    int width{0}, height{0}, currentFrame{0};
    uint32_t frameDelay{0}, accumulatedTime{0};
    bool looping{false}, stopped{false}, fadingOut{false};
    bool paused{false}; int pauseFrame{-1};
    bool loopExitRequested{false};
    float alpha{255}, fadeStart{255}, fadeTarget{255};
    uint32_t fadeElapsed{0}, fadeDuration{0};
    std::vector<uint8_t> colors, alphas;
    std::vector<uint8_t> presentation,proxy;
    uint32_t defaultDelay{0},speedFrom{0},speedTarget{0},speedElapsed{0},speedDuration{0};
};

class DeltaAnimation {
public:
    DeltaAnimation();
    ~DeltaAnimation();

    // Загрузка файла .dlt
    bool loadFromFile(const std::string& filepath);

    // Подготовка SDL-текстуры
    bool createTexture(SDL_Renderer* renderer);
    DeltaAnimationSnapshot snapshot() const;
    bool restoreSnapshot(const DeltaAnimationSnapshot& state, SDL_Renderer* renderer);

    // Обновление анимации по таймеру
    void update(uint32_t deltaMs);

    // Переход к следующему кадру вручную
    bool advanceFrame();

    // Сброс анимации к началу
    void reset();

    // Отрисовка на экран
    void render(SDL_Renderer* renderer, int posX = 0, int posY = 0);
    void setMaskTarget(bool enabled);
    bool isMaskTarget() const { return m_maskTarget; }

    // Управление плавным затуханием (fade-in / fade-out)
    void startFadeIn(uint32_t durationMs, int coverage = 16);
    void fadeCoverage(uint32_t durationMs, int coverage);
    void stopPlayback() { m_playbackStopped = true; }
    void requestPause(int frame) { if(frame<0){m_paused=true;m_pauseFrame=-1;}else m_pauseFrame=frame; }
    void resumePlayback() { m_paused=false;m_pauseFrame=-1;m_accumulatedTimeMs=0; }
    bool pausePending() const { return m_pauseFrame>=0 && !isCompleted(); }
    bool isPaused() const { return m_paused; }
    void finishPlayback();
    void requestNext() { m_loopExitRequested = true; }
    void inheritPresentation(const DeltaAnimation& previous);
    void setFrameDelay(uint32_t delay) { if (delay) m_defaultDelayMs=m_delayMs=delay; }
    void changeFrameDelay(int delay,uint32_t duration);
    bool seekFrame(int frame);
    bool prepareProxy(const std::string& path);
    bool showProxy();
    void startFadeOut(uint32_t durationMs);
    bool isFading() const { return m_fadeDurationMs > 0; }
    void finishFade() { m_alpha=m_fadeTargetAlpha; m_fadeDurationMs=0; }
    bool isFadingOut() const { return m_isFadingOut; }
    bool isFadeOutComplete() const { return m_isFadingOut && m_fadeDurationMs == 0 && m_alpha <= 0.0f; }
    float getAlpha() const { return m_alpha; }

    // Геттеры и сеттеры
    void setLooping(bool loop) { m_isLooping = loop; }
    bool isLooping() const { return m_isLooping; }
    int getWidth() const { return m_width; }
    int getHeight() const { return m_height; }
    int getFrameCount() const { return m_frameCount; }
    uint32_t getFrameDelay() const { return m_delayMs; }
    bool isLoaded() const { return m_isLoaded; }
    bool isCompleted() const { return m_playbackStopped || (!m_isLooping && m_currentChunkIndex >= m_frameChunks.size()); }

private:
    bool parseLegacyFrames(const std::string& filepath);
    void parseChunks();
    void applyFrameChunk(const AnimationChunk& chunk);
    void updateSdlTexture();

    std::vector<uint8_t> m_fileBuffer;
    std::string m_sourcePath;
    uint64_t m_sourceFingerprint{0};
    int m_width{0};
    int m_height{0};
    int m_frameCount{0};
    uint32_t m_delayMs{42},m_defaultDelayMs{42},m_speedFrom{},m_speedTarget{},m_speedElapsed{},m_speedDuration{};
    std::vector<uint8_t> m_proxy;
    bool m_isLoaded{false};
    bool m_isLegacyFormat{false};
    bool m_hasAlphaStream{false};
    bool m_maskTarget{false};
    bool m_clearBackgroundIndexOne{false};
    bool m_isLooping{true};
    bool m_playbackStopped{false};
    bool m_paused{false}; int m_pauseFrame{-1};
    bool m_loopExitRequested{false};
    bool m_inheritedPresentation{false};

    AnimationColor m_palette[256]{};
    std::vector<uint8_t> m_colorSurface;
    std::vector<uint8_t> m_alphaSurface;
    std::vector<uint8_t> m_baseColorSurface;
    std::vector<uint8_t> m_baseAlphaSurface;
    std::vector<uint32_t> m_legacyBaseRgba;
    std::vector<uint32_t> m_rgbaBuffer;

    std::vector<AnimationChunk> m_frameChunks;
    size_t m_currentChunkIndex{0};
    int m_currentFrame{0};
    uint32_t m_accumulatedTimeMs{0};

    SDL_Texture* m_texture{nullptr};
    float m_alpha{255.0f};
    float m_fadeStartAlpha{255.0f};
    float m_fadeTargetAlpha{255.0f};
    uint32_t m_fadeElapsedMs{0};
    uint32_t m_fadeDurationMs{0};
    bool m_isFadingOut{false};
};

} // namespace OpenEXhibit
