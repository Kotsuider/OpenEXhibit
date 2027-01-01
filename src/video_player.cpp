#include "engine_config.h"
#include "engine.h"
#define PL_MPEG_IMPLEMENTATION
#include "pl_mpeg.h"
#include "video_player.h"
#include <iostream>
#include <vector>
#include <algorithm>
#include <fstream>
#include <array>
#include <mutex>

namespace OpenEXhibit {

struct VideoPlayer::Impl {
    plm_t* program{nullptr};
    plm_t* audioProgram{nullptr};
    SDL_AudioStream* audioStream{nullptr};
    std::mutex audioMutex;
    Uint16 mixerFormat{};
    int mixerFrameBytes{};
    int targetAudioBytes{};
    bool audioEnded{false};
    bool audioHooked{false};
    plm_buffer_t* buffer{nullptr};
    plm_video_t* video{nullptr};
    SDL_Texture* texture{nullptr};
    int width{0};
    int height{0};
    double framerate{30.0};
    double timeAccumulator{0.0};
    std::vector<uint8_t> argbBuffer;

    static void SDLCALL mixMovieAudio(void* userdata, Uint8* output, int length) {
        auto& video = *static_cast<Impl*>(userdata);
        std::lock_guard<std::mutex> lock(video.audioMutex);
        alignas(float) std::array<Uint8, 4096> samples;
        while (length >= video.mixerFrameBytes) {
            int request = std::min(length, static_cast<int>(samples.size()));
            request -= request % video.mixerFrameBytes;
            const int received = SDL_AudioStreamGet(video.audioStream, samples.data(), request);
            if (received <= 0) return;
            SDL_MixAudioFormat(output, samples.data(), video.mixerFormat, received, SDL_MIX_MAXVOLUME);
            output += received;
            length -= received;
        }
    }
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
    std::ifstream input(utf8Path(resolvedPath), std::ios::binary);
    unsigned char header[4]{};
    input.read(reinterpret_cast<char*>(header), 4);
    const bool programStream = header[0] == 0 && header[1] == 0 && header[2] == 1 && header[3] == 0xBA;
    auto openPlm = [&](bool program) -> plm_t* {
#ifdef _WIN32
        FILE* fp = _wfopen(utf8Path(resolvedPath).c_str(), L"rb");
        if (!fp) return nullptr;
        return program ? plm_create_with_file(fp, 1) : nullptr;
#else
        return program ? plm_create_with_filename(resolvedPath.c_str()) : nullptr;
#endif
    };
    if (programStream) {
        m_impl->program = openPlm(true);
        if (!m_impl->program) return false;
        plm_set_audio_enabled(m_impl->program, FALSE);
        m_impl->audioProgram = openPlm(true);
        if (m_impl->audioProgram) {
            plm_set_video_enabled(m_impl->audioProgram, FALSE);
            const int rate = plm_get_samplerate(m_impl->audioProgram);
            if (rate > 0) {
                int mixerRate, mixerChannels;
                if (Mix_QuerySpec(&mixerRate, &m_impl->mixerFormat, &mixerChannels)) {
                    m_impl->audioStream = SDL_NewAudioStream(AUDIO_F32SYS, 2, rate,
                        m_impl->mixerFormat, mixerChannels, mixerRate);
                    m_impl->mixerFrameBytes = mixerChannels * SDL_AUDIO_BITSIZE(m_impl->mixerFormat) / 8;
                    m_impl->targetAudioBytes = (mixerRate / 10) * m_impl->mixerFrameBytes;
                    if (!m_impl->audioStream) {
                        std::cerr << "[VideoPlayer] Movie audio conversion unavailable: " << SDL_GetError() << std::endl;
                    }
                } else {
                    std::cerr << "[VideoPlayer] Movie audio unavailable: SDL_mixer is closed" << std::endl;
                }
            }
        }
        m_impl->width = plm_get_width(m_impl->program);
        m_impl->height = plm_get_height(m_impl->program);
        m_impl->framerate = plm_get_framerate(m_impl->program);
    } else {
#ifdef _WIN32
        FILE* fp = _wfopen(utf8Path(resolvedPath).c_str(), L"rb");
        m_impl->buffer = fp ? plm_buffer_create_with_file(fp, 1) : nullptr;
#else
        m_impl->buffer = plm_buffer_create_with_filename(resolvedPath.c_str());
#endif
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

    if (m_impl->audioStream) {
        Mix_SetPostMix(Impl::mixMovieAudio, m_impl);
        m_impl->audioHooked = true;
        std::cout << "[VideoPlayer] Movie audio connected to SDL_mixer" << std::endl;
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

    if (m_impl->audioStream && !m_impl->audioEnded) {
        // Keep about 100 ms of converted PCM queued. Decoding runs outside the audio lock.
        for (int batch = 0; batch < 8; ++batch) {
            {
                std::lock_guard<std::mutex> lock(m_impl->audioMutex);
                if (SDL_AudioStreamAvailable(m_impl->audioStream) >= m_impl->targetAudioBytes) break;
            }
            plm_samples_t* samples = plm_decode_audio(m_impl->audioProgram);
            if (!samples) {
                std::lock_guard<std::mutex> lock(m_impl->audioMutex);
                SDL_AudioStreamFlush(m_impl->audioStream);
                m_impl->audioEnded = true;
                break;
            }
            std::array<float, PLM_AUDIO_SAMPLES_PER_FRAME * 2> scaled;
            const int sampleCount = samples->count * 2;
            const float volume = m_volume / 256.0f;
            std::transform(samples->interleaved, samples->interleaved + sampleCount, scaled.begin(),
                           [volume](float value) { return value * volume; });
            std::lock_guard<std::mutex> lock(m_impl->audioMutex);
            if (SDL_AudioStreamPut(m_impl->audioStream, scaled.data(), sampleCount * sizeof(float)) < 0) {
                std::cerr << "[VideoPlayer] Cannot queue movie audio: " << SDL_GetError() << std::endl;
                m_impl->audioEnded = true;
                break;
            }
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

    const auto scaleMode = m_quality == 0 || Engine::usesLinearPresentation(renderer)
        ? SDL_ScaleModeLinear : SDL_ScaleModeNearest;
    SDL_SetTextureScaleMode(m_impl->texture, scaleMode);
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
        if (m_impl->audioHooked) {
            // SDL_mixer locks the device while removing the callback.
            Mix_SetPostMix(nullptr, nullptr);
            m_impl->audioHooked = false;
        }
        if (m_impl->audioStream) {
            SDL_FreeAudioStream(m_impl->audioStream);
            m_impl->audioStream = nullptr;
        }
        m_impl->audioEnded = false;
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
