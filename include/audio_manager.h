#pragma once

#include <SDL.h>
#include <SDL_mixer.h>
#include <string>
#include <vector>
#include <map>
#include <memory>
#include <cstdint>
#include <array>

namespace OpenEXhibit {

class AudioManager {
public:
    AudioManager();
    ~AudioManager();

    bool init();
    void shutdown();
    void update();
    void fadeScriptVolume(int group, int left, int right, int durationMs);
    bool isScriptVolumeFading(int group) const;
    bool hasScriptVolumeFades() const;
    void finishScriptVolumeFade(int group);
    void cancelScriptVolumeFades();

    // BGM: фоновая музыка из res/s/m/m%02d.ogg (loop = true для бесконечного повтора)
    void playBgm(int trackId, int fadeInMs = 500, int vol = 128, bool loop = true, int right = -12345, bool stream = false);
    void stopBgm(int fadeMs = 0);
    void setBgmVolume(int vol);
    int getBgmVolume() const { return m_bgmVolume; }
    int getCurrentBgmId() const { return m_currentBgmId; }
    int getTrackVolume() const { return m_trackVolume; }
    bool isBgmLooping() const { return m_loopBgm; }

    // Original logical sound descriptor, R61..R72; independent of mixer fade phase.
    const std::array<int32_t,12>& nativeSound() const { return m_nativeSound; }
    void restoreNativeSound(std::array<int32_t,12> state);

    // SFX: звуковые эффекты из res/s/e/%d.wav
    int playSfx(int sfxId, int fadeInMs = 0, int volL = 128, int volR = 128, int loop = 0, int requestedChannel = -1, bool environment = false);
    struct EnvironmentElement {int resource{-1},mode{},interval{},left{256},right{256};};
    bool defineEnvironment(const std::string& csv);
    void playEnvironment(int id,int fadeMs=0,int left=-1,int right=-1);
    void stopConfigPreview(int group);
    int playScriptEffect(int slot,int id,int left,int right);
    bool isScriptEffectPlaying(int slot) const;
    void stopScriptEffect(int slot,int fadeMs=0);
    void setEnvironmentVolume(int volume);
    void stopEnvironment(int fadeMs = 0);
    int getEnvironmentId() const { return m_environmentId; }
    int getEnvironmentLeft() const { return m_environmentLeft; }
    int getEnvironmentRight() const { return m_environmentRight; }
    void fadeOutSfx(int fadeMs = 500);
    void stopAllSfx(bool includeEnvironment = true);
    void setSfxVolume(int vol);
    int getSfxVolume() const { return m_sfxVolume; }

    // Voice: озвучка персонажей из res/s/v/%02d/%05d.v
    void playVoice(int voiceId);
    bool hasVoiceFile(int voiceId) const;
    void stopVoice();
    bool isVoicePlaying() const;
    void setVoiceVolume(int vol);
    int getVoiceVolume() const { return m_voiceVolume; }

private:
    struct EnvironmentPlayback {
        EnvironmentElement element;
        int channel{-1},left{256},right{256};
        Uint64 nextStart{};
        bool scheduled{false};
    };
    std::map<int,std::array<EnvironmentElement,4>> m_environmentDefs;
    std::array<EnvironmentPlayback,4> m_environmentPlayback{};
    void startEnvironmentElement(EnvironmentPlayback& item,int fadeMs);
    struct VolumeFade {
        bool active{false};
        int channel{-1};
        int left{256}, right{256}, fromLeft{256}, fromRight{256}, toLeft{256}, toRight{256};
        Uint64 started{0};
        int duration{0};
    };
    std::array<VolumeFade,4> m_volumeFades{};
    // FUN_10033440 + stopMusic/stopLoopEffect/stopEnv defaults.
    std::array<int32_t,12> m_nativeSound{0,-1,0,0,-1,0,0,-1,-1,-1,214,214};
    void applyScriptVolume(int group);
    bool scriptVolumeSourcePlaying(int group) const;
    std::string findBgmPath(int trackId) const;
    std::string findSfxPath(int sfxId) const;
    std::string findVoicePath(int voiceId) const;

    Mix_Chunk* loadVoiceV(const std::string& filepath);

    bool m_mixerInitialized{false};
    bool m_audioOpen{false};
    int m_currentBgmId{-1};
    Mix_Music* m_currentBgm{nullptr};
    bool m_loopBgm{false};
    bool m_fadingOut{false};
    int m_bgmVolume{192};
    int m_trackVolume{144};
    int m_sfxVolume{192};
    int m_environmentVolume{192};
    int m_environmentId{-1},m_environmentLeft{256},m_environmentRight{256};
    std::map<int, bool> m_environmentChannels;
    int m_voiceVolume{192};

    std::map<int, Mix_Chunk*> m_sfxCache;
    std::map<int, int> m_sfxTrackVolumes;
    Mix_Chunk* m_currentVoiceChunk{nullptr};

    int m_lastSfxChannel{-1};
    static constexpr int VOICE_CHANNEL = 0;
};

} // namespace OpenEXhibit
