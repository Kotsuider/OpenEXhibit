#pragma once
#include <SDL.h>
#include <string>

namespace OpenEXhibit {

class VideoPlayer {
public:
    VideoPlayer();
    ~VideoPlayer();

    bool open(const std::string& filepath, SDL_Renderer* renderer);
    void update(float deltaMs, SDL_Renderer* renderer);
    void render(SDL_Renderer* renderer, int screenW = 800, int screenH = 600);
    void stop();
    void setVolume(int volume) { m_volume = volume < 0 ? 0 : volume > 256 ? 256 : volume; }
    void setQuality(int quality) { m_quality = quality; }

    bool isPlaying() const { return m_playing; }
    bool hasEnded() const { return m_ended; }
    bool isEnded() const { return m_ended; }
    bool isFadingOut() const { return m_isFadingOut; }
    void startFadeOut(float durationMs = 600.0f);

    int getWidth() const;
    int getHeight() const;
    double getFramerate() const;

private:
    struct Impl;
    Impl* m_impl{nullptr};
    int m_volume{220};
    int m_quality{0};
    bool m_playing{false};
    bool m_ended{false};
    bool m_isFadingOut{false};
    float m_fadeAlpha{1.0f};
    float m_fadeDurationMs{600.0f};
    float m_fadeElapsedMs{0.0f};
};

} // namespace OpenEXhibit
