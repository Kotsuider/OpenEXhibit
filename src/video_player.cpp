#include "engine_config.h"
#define PL_MPEG_IMPLEMENTATION
#include "pl_mpeg.h"
#include "video_player.h"
#include <iostream>
#include <vector>
#include <algorithm>
#include <fstream>

namespace OpenEXhibit {

struct VideoPlayer::Impl {
    plm_t* program{nullptr};
    plm_t* audioProgram{nullptr};
    SDL_AudioDeviceID audioDevice{0};
    plm_buffer_t* buffer{nullptr};
    plm_video_t* video{nullptr};
    SDL_Texture* texture{nullptr};
    int width{0};
    int height{0};
    double framerate{30.0};
    double timeAccumulator{0.0};
    std::vector<uint8_t> argbBuffer;
};

VideoPlayer::VideoPlayer() : m_impl(new Impl()) {}

VideoPlayer::~VideoPlayer() {
    stop();
    delete m_impl;
}

int VideoPlayer::getWidth() const { return m_impl ? m_impl->width : 0; }
int VideoPlayer::getHeight() const { return m_impl ? m_impl->height : 0; }
double VideoPlayer::getFramerate() const { return m_impl ? m_impl->framerate : 0.0; }

bool VideoPlayer::open(const std::string& filepath, SDL_Renderer* renderer) {
    stop();

    if (!renderer) {
        std::cerr << "[-] [VideoPlayer] Renderer is null" << std::endl;
        return false;
    }

    const std::string resolvedPath = EngineConfig::instance().resolvePath(filepath);
    std::ifstream input(resolvedPath, std::ios::binary);
    unsigned char header[4]{};
    input.read(reinterpret_cast<char*>(header), 4);
    const bool programStream = header[0] == 0 && header[1] == 0 && header[2] == 1 && header[3] == 0xBA;
    if (programStream) {
        m_impl->program = plm_create_with_filename(resolvedPath.c_str());
        if (!m_impl->program) return false;
        plm_set_audio_enabled(m_impl->program, FALSE);
        m_impl->audioProgram = plm_create_with_filename(resolvedPath.c_str());
        if (m_impl->audioProgram) {
            plm_set_video_enabled(m_impl->audioProgram, FALSE);
            const int rate = plm_get_samplerate(m_impl->audioProgram);
            if (rate > 0) {
                SDL_AudioSpec desired{};
                desired.freq = rate;
                desired.format = AUDIO_F32SYS;
                desired.channels = 2;
                desired.samples = 1024;
                m_impl->audioDevice = SDL_OpenAudioDevice(nullptr, 0, &desired, nullptr, 0);
                if (m_impl->audioDevice) SDL_PauseAudioDevice(m_impl->audioDevice, 0);
                else std::cerr << "[VideoPlayer] Movie audio unavailable: " << SDL_GetError() << std::endl;
            }
        }
        m_impl->width = plm_get_width(m_impl->program);
        m_impl->height = plm_get_height(m_impl->program);
        m_impl->framerate = plm_get_framerate(m_impl->program);
    } else {
        m_impl->buffer = plm_buffer_create_with_filename(resolvedPath.c_str());
        if (!m_impl->buffer) return false;
        m_impl->video = plm_video_create_with_buffer(m_impl->buffer, TRUE);
        if (!m_impl->video) { plm_buffer_destroy(m_impl->buffer); m_impl->buffer = nullptr; return false; }
        m_impl->width = plm_video_get_width(m_impl->video);
        m_impl->height = plm_video_get_height(m_impl->video);
        m_impl->framerate = plm_video_get_framerate(m_impl->video);
    }
    if (m_impl->width <= 0 || m_impl->height <= 0) { stop(); return false; }
    if (m_impl->framerate <= 0.0) m_impl->framerate = 30.0;

    std::cout << "[*] [VideoPlayer] Opened " << filepath << " ("
              << m_impl->width << "x" << m_impl->height << " @ "
              << m_impl->framerate << " fps)" << std::endl;

    m_impl->argbBuffer.assign(m_impl->width * m_impl->height * 4, 0xFF);
    m_impl->texture = SDL_CreateTexture(
        renderer,
        SDL_PIXELFORMAT_ARGB8888,
        SDL_TEXTUREACCESS_STREAMING,
        m_impl->width,
        m_impl->height
    );

    if (!m_impl->texture) {
        std::cerr << "[-] [VideoPlayer] Failed to create streaming texture: " << SDL_GetError() << std::endl;
        stop();
        return false;
    }

    SDL_SetTextureBlendMode(m_impl->texture, SDL_BLENDMODE_NONE);

    // Decode and display first frame immediately
    plm_frame_t* firstFrame = (m_impl->program ? plm_decode_video(m_impl->program) : plm_video_decode(m_impl->video));
    if (firstFrame) {
        plm_frame_to_bgra(firstFrame, m_impl->argbBuffer.data(), m_impl->width * 4);
        SDL_UpdateTexture(m_impl->texture, nullptr, m_impl->argbBuffer.data(), m_impl->width * 4);
    }

    m_impl->timeAccumulator = 0.0;
    m_playing = true;
    m_ended = false;
    m_isFadingOut = false;
    m_fadeAlpha = 1.0f;
    return true;
}

void VideoPlayer::startFadeOut(float durationMs) {
    if (m_impl && m_impl->texture) {
        m_isFadingOut = true;
        m_fadeDurationMs = (durationMs > 0.0f) ? durationMs : 600.0f;
        m_fadeElapsedMs = 0.0f;
        m_fadeAlpha = 1.0f;
    } else {
        stop();
    }
}

void VideoPlayer::update(float deltaMs, SDL_Renderer* renderer) {
    if (m_impl && m_impl->texture) SDL_SetTextureScaleMode(m_impl->texture, m_quality == 0 ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
    if (m_isFadingOut) {
        m_fadeElapsedMs += deltaMs;
        m_fadeAlpha = 1.0f - (m_fadeElapsedMs / m_fadeDurationMs);
        if (m_fadeAlpha <= 0.0f) {
            m_fadeAlpha = 0.0f;
            m_isFadingOut = false;
            stop();
        }
        return;
    }

    if (!m_playing || !m_impl || (!m_impl->video && !m_impl->program)) return;

    if (m_impl->audioDevice && m_impl->audioProgram) {
        // Keep a small queue of decoded stereo float samples.
        const uint32_t targetBytes = static_cast<uint32_t>(plm_get_samplerate(m_impl->audioProgram) * 2 * sizeof(float) / 10);
        while (SDL_GetQueuedAudioSize(m_impl->audioDevice) < targetBytes) {
            plm_samples_t* samples = plm_decode_audio(m_impl->audioProgram);
            if (!samples) break;
            std::vector<float> scaled(samples->interleaved, samples->interleaved + samples->count * 2);
            const float volume = m_volume / 256.0f;
            for (auto& value : scaled) value *= volume;
            SDL_QueueAudio(m_impl->audioDevice, scaled.data(), scaled.size() * sizeof(float));
        }
    }
    m_impl->timeAccumulator += deltaMs / 1000.0;
    double frameDuration = 1.0 / m_impl->framerate;

    // Prevent runaway accumulation
    if (m_impl->timeAccumulator > frameDuration * 5.0) {
        m_impl->timeAccumulator = frameDuration * 2.0;
    }

    int decodedFrames = 0;
    while (m_impl->timeAccumulator >= frameDuration && decodedFrames < 5) {
        plm_frame_t* frame = (m_impl->program ? plm_decode_video(m_impl->program) : plm_video_decode(m_impl->video));
        m_impl->timeAccumulator -= frameDuration;
        decodedFrames++;

        if (!frame) {
            m_playing = false;
            m_ended = true;
            startFadeOut(800.0f);
            return;
        }

        if (m_impl->texture) {
            plm_frame_to_bgra(frame, m_impl->argbBuffer.data(), m_impl->width * 4);
            SDL_UpdateTexture(m_impl->texture, nullptr, m_impl->argbBuffer.data(), m_impl->width * 4);
        }
    }

    if (m_playing && (m_impl->program ? plm_has_ended(m_impl->program) : plm_video_has_ended(m_impl->video))) {
        m_playing = false;
        m_ended = true;
        startFadeOut(800.0f);
    }
}

void VideoPlayer::render(SDL_Renderer* renderer, int screenW, int screenH) {
    if ((!m_playing && !m_isFadingOut) || !m_impl || !m_impl->texture) return;

    SDL_Rect dst = {0, 0, screenW, screenH};
    if (m_isFadingOut) {
        SDL_SetTextureBlendMode(m_impl->texture, SDL_BLENDMODE_BLEND);
        Uint8 alphaByte = static_cast<Uint8>(std::clamp(m_fadeAlpha, 0.0f, 1.0f) * 255.0f);
        SDL_SetTextureAlphaMod(m_impl->texture, alphaByte);
        SDL_RenderCopy(renderer, m_impl->texture, nullptr, &dst);
        SDL_SetTextureAlphaMod(m_impl->texture, 255);
    } else {
        SDL_RenderCopy(renderer, m_impl->texture, nullptr, &dst);
    }
}

void VideoPlayer::stop() {
    m_isFadingOut = false;
    m_fadeAlpha = 0.0f;
    if (m_impl) {
        if (m_impl->audioDevice) {
            SDL_ClearQueuedAudio(m_impl->audioDevice);
            SDL_CloseAudioDevice(m_impl->audioDevice);
            m_impl->audioDevice = 0;
        }
        if (m_impl->audioProgram) {
            plm_destroy(m_impl->audioProgram);
            m_impl->audioProgram = nullptr;
        }
        if (m_impl->texture) {
            SDL_DestroyTexture(m_impl->texture);
            m_impl->texture = nullptr;
        }
        if (m_impl->program) {
            plm_destroy(m_impl->program);
            m_impl->program = nullptr;
        }
        if (m_impl->video) {
            plm_video_destroy(m_impl->video);
            m_impl->video = nullptr;
        }
        m_impl->buffer = nullptr;
        m_impl->argbBuffer.clear();
        m_impl->timeAccumulator = 0.0;
    }
    m_playing = false;
    m_ended = true;
}

} // namespace OpenEXhibit
