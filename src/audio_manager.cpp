#include "engine_config.h"
#include "audio_manager.h"
#include "script_vm_internal.h"
#include <iostream>
#include <fstream>
#include <filesystem>
#include <cstring>
#include <algorithm>
#include <cmath>

namespace fs = std::filesystem;

namespace OpenEXhibit {

static const int IMA_INDEX_TABLE[16] = {
    -1, -1, -1, -1, 2, 4, 6, 8,
    -1, -1, -1, -1, 2, 4, 6, 8
};

static const int IMA_STEP_TABLE[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
    50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230,
    253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963,
    1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327,
    3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487,
    12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
};

AudioManager::AudioManager() = default;

AudioManager::~AudioManager() {
    shutdown();
}

bool AudioManager::init() {
    if (m_audioOpen) return true;
    if (m_mixerInitialized) shutdown();
    m_mixerInitialized = true;
    int flags = MIX_INIT_OGG;
    if ((Mix_Init(flags) & flags) != flags) {
        std::cerr << "[AudioManager] Mix_Init warning: " << Mix_GetError() << std::endl;
    }

    if (Mix_OpenAudio(44100, MIX_DEFAULT_FORMAT, 2, 2048) < 0) {
        std::cerr << "[AudioManager] Mix_OpenAudio failed: " << Mix_GetError() << std::endl;
        return false;
    }

    m_audioOpen = true;
    Mix_AllocateChannels(16);
    // Reserve channel 0 for voice acting
    Mix_ReserveChannels(9); // Voice 0, previews 1/2, ENV 3/6/7/8, script SE 4/5.

    std::cout << "[AudioManager] Audio subsystem initialized successfully." << std::endl;
    return true;
}

void AudioManager::shutdown() {
    if (!m_mixerInitialized) return;
    if (m_audioOpen) {
        stopVoice();
        // Shutdown cannot leave a fade and a live Mix_Music behind.
        stopBgm(0);
        stopAllSfx();
    }

    for (auto& pair : m_sfxCache) {
        if (pair.second) {
            Mix_FreeChunk(pair.second);
        }
    }
    m_sfxCache.clear();

    if (m_audioOpen) {
        Mix_CloseAudio();
        m_audioOpen = false;
    }
    Mix_Quit();
    m_mixerInitialized = false;
}

std::string AudioManager::findBgmPath(int trackId) const {
    char buf[32];
    snprintf(buf, sizeof(buf), "m%02d.ogg", trackId);
    std::string name(buf);

    std::vector<std::string> candidates = {
        "res/s/m/" + name,
    };
    for (const auto& p : candidates) {
        if (auto resolved = EngineConfig::instance().resolvePath(p); !resolved.empty()) return resolved;
    }
    return "";
}

std::string AudioManager::findSfxPath(int sfxId) const {
    char buf3[32], bufd[32];
    snprintf(buf3, sizeof(buf3), "%03d.wav", sfxId);
    snprintf(bufd, sizeof(bufd), "%d.wav", sfxId);

    std::vector<std::string> candidates = {
        std::string("res/s/e/") + buf3,
        std::string("res/s/e/") + bufd,
    };
    for (const auto& p : candidates) {
        if (auto resolved = EngineConfig::instance().resolvePath(p); !resolved.empty()) return resolved;
    }
    return "";
}

bool AudioManager::hasVoiceFile(int voiceId) const {
    return voiceId >= 0 && !findVoicePath(voiceId).empty();
}

std::string AudioManager::findVoicePath(int voiceId) const {
    char folderBuf[16], fileBuf[32];
    snprintf(folderBuf, sizeof(folderBuf), "%02d", voiceId / 1000);
    snprintf(fileBuf, sizeof(fileBuf), "%05d.v", voiceId);

    std::vector<std::string> candidates = {
        std::string("res/s/v/") + folderBuf + "/" + fileBuf,
    };
    for (const auto& p : candidates) {
        if (auto resolved = EngineConfig::instance().resolvePath(p); !resolved.empty()) return resolved;
    }
    return "";
}

void AudioManager::restoreNativeSound(std::array<int32_t,12> state) {
    stopVoice();stopAllSfx();stopBgm(0);
    if(state[7]>=0)playEnvironment(state[7],0,state[8],state[9]);
    if(state[4]>=0)playSfx(state[4],0,state[5],state[6],-1);
    if(state[1]>=0)playBgm(state[1],0,state[2],(state[0]&1)!=0,state[3],(state[0]&2)!=0);
    // Preserve opaque final fields and raw values, including inactive groups.
    m_nativeSound=state;
}

void AudioManager::playBgm(int trackId, int fadeInMs, int vol, bool loop, int right, bool stream) {
    if(right==-12345)right=vol;
    m_nativeSound[0]=(loop?1:0)|(stream?2:0);
    m_nativeSound[1]=trackId;m_nativeSound[2]=vol;m_nativeSound[3]=right;
    const int leftGain=std::clamp(vol,0,256),rightGain=std::clamp(right<0?vol:right,0,256);
    const int playbackVolume=(leftGain+rightGain)/2;
    m_volumeFades[0]={};
    m_volumeFades[0].left=leftGain;m_volumeFades[0].right=rightGain;
    if (trackId == m_currentBgmId && m_currentBgm && Mix_PlayingMusic() && loop == m_loopBgm) {
        m_trackVolume=playbackVolume;
        setBgmVolume(m_bgmVolume);
        return;
    }

    m_fadingOut = false;
    m_loopBgm = false;
    if (m_currentBgm) {
        Mix_HaltMusic();
        Mix_FreeMusic(m_currentBgm);
        m_currentBgm = nullptr;
    }
    m_currentBgmId = -1;

    std::string path = findBgmPath(trackId);
    if (path.empty()) {
        std::cerr << "[AudioManager] BGM track not found: " << trackId << std::endl;
        return;
    }

    m_currentBgm = Mix_LoadMUS(path.c_str());
    if (!m_currentBgm) {
        std::cerr << "[AudioManager] Failed to load BGM: " << path << " (" << Mix_GetError() << ")" << std::endl;
        return;
    }

    const int scaledVol = playbackVolume * std::clamp(m_bgmVolume, 0, 256) * 128 / (256 * 256);
    Mix_VolumeMusic(scaledVol);

    int loops = loop ? -1 : 0;
    const int result = fadeInMs > 0 ? Mix_FadeInMusic(m_currentBgm, loops, fadeInMs)
                                    : Mix_PlayMusic(m_currentBgm, loops);
    if (result < 0) {
        std::cerr << "[AudioManager] Failed to start BGM: " << path << " (" << Mix_GetError() << ")" << std::endl;
        Mix_FreeMusic(m_currentBgm);
        m_currentBgm = nullptr;
        return;
    }
    m_currentBgmId = trackId;
    m_trackVolume = playbackVolume;
    m_loopBgm = loop;
    std::cout << "[AudioManager] Playing BGM track: " << trackId << " (" << path << "), loops=" << loops << ", fadeInMs=" << fadeInMs << std::endl;
}

bool AudioManager::scriptVolumeSourcePlaying(int group) const {
    if(group<0||group>3)return false;
    if(group==0)return Mix_PlayingMusic()!=0;
    const int ch=m_volumeFades[group].channel;
    return ch>=0&&Mix_Playing(ch)!=0;
}

void AudioManager::applyScriptVolume(int group) {
    auto& f=m_volumeFades[group];
    if(group==0) {
        m_trackVolume=(f.left+f.right)/2;
        setBgmVolume(m_bgmVolume);
        return;
    }
    if(f.channel<0)return;
    const int peak=std::max(f.left,f.right);
    const int master=group==1?m_environmentVolume:group==2?m_sfxVolume:m_voiceVolume;
    Mix_Volume(f.channel,peak*master*128/(256*256));
    Mix_SetPanning(f.channel,peak?f.left*255/peak:255,peak?f.right*255/peak:255);
    m_sfxTrackVolumes[f.channel]=peak;
    if(group==1){m_environmentLeft=f.left;m_environmentRight=f.right;}
}

void AudioManager::fadeScriptVolume(int group,int left,int right,int durationMs) {
    if(group<0||group>3)return;
    update(); // A replacement fade starts at the current interpolated value.
    auto& f=m_volumeFades[group];
    if(!scriptVolumeSourcePlaying(group)){f.active=false;return;}
    // Original volumeMusic/Env/LoopEffect store the target immediately.
    if(group<3&&m_nativeSound[group==0?1:group==1?7:4]>=0){const int at=group==0?2:group==1?8:5;
        m_nativeSound[at]=left;m_nativeSound[at+1]=right<0?left:right;
    }
    f.fromLeft=f.left;f.fromRight=f.right;
    f.toLeft=std::clamp(left,0,256);
    f.toRight=right<0?f.toLeft:std::clamp(right,0,256);
    f.duration=std::max(durationMs,0);f.started=SDL_GetTicks64();
    f.active=f.duration>0;
    if(!f.active){f.left=f.toLeft;f.right=f.toRight;applyScriptVolume(group);}
}

bool AudioManager::isScriptVolumeFading(int group) const {
    return group>=0&&group<4&&m_volumeFades[group].active&&scriptVolumeSourcePlaying(group);
}

bool AudioManager::hasScriptVolumeFades() const {
    for(int group=0;group<4;++group)if(isScriptVolumeFading(group))return true;
    return false;
}

void AudioManager::finishScriptVolumeFade(int group) {
    if(group<0||group>3)return;
    auto& f=m_volumeFades[group];
    if(!f.active)return;
    f.active=false;f.left=f.toLeft;f.right=f.toRight;
    if(scriptVolumeSourcePlaying(group))applyScriptVolume(group);
}

void AudioManager::cancelScriptVolumeFades() {
    for(auto& f:m_volumeFades)f.active=false;
}

void AudioManager::update() {
    const auto now=SDL_GetTicks64();
    for(auto& item:m_environmentPlayback) {
        if(!item.scheduled)continue;
        if(item.nextStart==0 && !Mix_Playing(item.channel))
            item.nextStart=now+Uint64(std::max(1,item.element.interval))*1000;
        else if(item.nextStart!=0 && now>=item.nextStart)startEnvironmentElement(item,0);
    }
    for(int group=0;group<4;++group){
        auto& f=m_volumeFades[group];
        if(!f.active)continue;
        if(!scriptVolumeSourcePlaying(group)){f.active=false;continue;}
        const auto elapsed=std::min<Uint64>(now-f.started,f.duration);
        f.left=f.fromLeft+int((int64_t(f.toLeft)-f.fromLeft)*int64_t(elapsed)/f.duration);
        f.right=f.fromRight+int((int64_t(f.toRight)-f.fromRight)*int64_t(elapsed)/f.duration);
        if(elapsed>=Uint64(f.duration))f.active=false;
        applyScriptVolume(group);
    }
    if (m_fadingOut) {
        if (!Mix_PlayingMusic()) {
            if (m_currentBgm) {
                Mix_FreeMusic(m_currentBgm);
                m_currentBgm = nullptr;
            }
            m_currentBgmId = -1;
            m_fadingOut = false;
        }
    }
}

void AudioManager::setBgmVolume(int vol) {
    m_bgmVolume = std::clamp(vol, 0, 256);
    const int scaledVol = std::clamp(m_trackVolume, 0, 256) * std::clamp(m_bgmVolume, 0, 256) * 128 / (256 * 256);
    Mix_VolumeMusic(scaledVol);
}

void AudioManager::setSfxVolume(int vol) {
    m_sfxVolume = std::clamp(vol, 0, 256);
    int scaledVol = m_sfxVolume * 128 / 256;
    for (int i = 1; i < 16; ++i) {
        if (m_environmentChannels[i]) continue;
        const auto it = m_sfxTrackVolumes.find(i);
        const int track = it == m_sfxTrackVolumes.end() ? 256 : it->second;
        Mix_Volume(i, scaledVol * track / 256);
    }
}

bool AudioManager::defineEnvironment(const std::string& csv) {
    const auto fields=vm_detail::definitionFields(csv);
    if(fields.size()!=21)return false;
    try {
        const int id=std::stoi(fields[0]);if(id<0)return false;
        std::array<EnvironmentElement,4> elements;
        for(int i=0;i<4;++i) {
            const int at=1+5*i;
            elements[i]={std::stoi(fields[at]),std::stoi(fields[at+1]),std::stoi(fields[at+2]),
                         std::stoi(fields[at+3]),std::stoi(fields[at+4])};
        }
        m_environmentDefs[id]=elements;
        return true;
    } catch(const std::exception&) {return false;}
}

void AudioManager::startEnvironmentElement(EnvironmentPlayback& item,int fadeMs) {
    item.nextStart=0;
    const int loops=(item.element.mode&2)?-1:0;
    if(playSfx(item.element.resource,fadeMs,item.left,item.right,loops,item.channel,true)<0)
        item.scheduled=false;
}

void AudioManager::playEnvironment(int id,int fadeMs,int left,int right) {
    stopEnvironment(0);
    const auto found=m_environmentDefs.find(id);
    if(found==m_environmentDefs.end()) {
        std::cerr<<"[AudioManager] Undefined environment: "<<id<<'\n';return;
    }
    static constexpr int channels[]{3,6,7,8};
    for(int i=0;i<4;++i) {
        auto& item=m_environmentPlayback[i];item={};item.channel=channels[i];item.element=found->second[i];
        if(item.element.resource<0)continue;
        if(item.element.mode!=0 && item.element.mode!=2 && item.element.mode!=4) {
            std::cerr<<"[AudioManager] Unsupported ENV mode: "<<item.element.mode<<'\n';continue;
        }
        item.left=std::clamp(i==0&&left>=0?left:item.element.left,0,256);
        item.right=std::clamp(i==0&&right>=0?right:item.element.right,0,256);
        item.scheduled=item.element.mode==4;
        if(item.scheduled) {
            // FCWaveChannel uses seconds; initial delay is interval%10+1.
            const auto interval=std::max(1,item.element.interval);
            item.nextStart=SDL_GetTicks64()+Uint64(interval%10+1)*1000;
        } else startEnvironmentElement(item,i==0?std::max(0,fadeMs):0);
    }
    m_environmentId=id;
    m_nativeSound[7]=id;m_nativeSound[8]=left;m_nativeSound[9]=right;
}

void AudioManager::setEnvironmentVolume(int volume) {
    m_environmentVolume = std::clamp(volume, 0, 256);
    for (const auto& pair : m_environmentChannels) {
        if (pair.second) Mix_Volume(pair.first, m_environmentVolume * m_sfxTrackVolumes[pair.first] * 128 / (256 * 256));
    }
}
void AudioManager::stopEnvironment(int fadeMs) {
    m_nativeSound[7]=m_nativeSound[8]=m_nativeSound[9]=-1;
    m_volumeFades[1].active=false;
    for(auto& item:m_environmentPlayback) {
        item.scheduled=false;
        if(item.channel<0)continue;
        if(item.channel==3 && item.element.mode!=4 && fadeMs>0)Mix_FadeOutChannel(item.channel,fadeMs);
        else Mix_HaltChannel(item.channel);
    }
    m_environmentId=-1;
}

void AudioManager::setVoiceVolume(int vol) {
    m_voiceVolume = std::clamp(vol, 0, 256);
    int scaledVol = m_voiceVolume * 128 / 256;
    Mix_Volume(VOICE_CHANNEL, scaledVol);
    if(m_volumeFades[3].channel==VOICE_CHANNEL)applyScriptVolume(3);
}

void AudioManager::stopBgm(int fadeMs) {
    m_nativeSound[0]=0;m_nativeSound[1]=-1;m_nativeSound[2]=m_nativeSound[3]=0;
    m_volumeFades[0].active=false;
    m_loopBgm = false;
    if (m_currentBgm) {
        if (fadeMs > 0 && Mix_PlayingMusic()) {
            Mix_FadeOutMusic(fadeMs);
            m_fadingOut = true;
        } else {
            Mix_HaltMusic();
            Mix_FreeMusic(m_currentBgm);
            m_currentBgm = nullptr;
            m_fadingOut = false;
            m_currentBgmId = -1;
        }
    } else {
        m_currentBgmId = -1;
    }
}

int AudioManager::playSfx(int sfxId, int fadeInMs, int volL, int volR, int loop, int requestedChannel, bool environment) {

    if(!environment&&loop!=0&&requestedChannel<0){m_nativeSound[4]=sfxId;m_nativeSound[5]=volL;m_nativeSound[6]=volR;}
    Mix_Chunk* chunk = nullptr;
    if (m_sfxCache.count(sfxId)) {
        chunk = m_sfxCache[sfxId];
    } else {
        std::string path = findSfxPath(sfxId);
        if (path.empty()) {
            std::cerr << "[AudioManager] SFX not found: " << sfxId << std::endl;
            return -1;
        }
        chunk = Mix_LoadWAV(path.c_str());
        if (!chunk) {
            std::cerr << "[AudioManager] Failed to load SFX: " << path << std::endl;
            return -1;
        }
        m_sfxCache[sfxId] = chunk;
    }

    const int leftGain=std::clamp(volL<0?256:volL,0,256);
    const int rightGain=std::clamp(volR<0?leftGain:volR,0,256);
    const int rawAvg=environment?std::max(leftGain,rightGain):(leftGain+rightGain)/2;
    const int vol = rawAvg * std::clamp(environment ? m_environmentVolume : m_sfxVolume, 0, 256) * 128 / (256 * 256);

    int channel = -1;
    if (fadeInMs > 0) {
        channel = Mix_FadeInChannel(requestedChannel, chunk, loop, fadeInMs);
    } else {
        channel = Mix_PlayChannel(requestedChannel, chunk, loop);
    }

    if (channel != -1) {
        // Reusing an SDL channel must not inherit an old volume animation.
        for(auto& f:m_volumeFades)if(f.channel==channel)f.active=false;
        if((environment&&channel==3)|| (!environment&&loop!=0&&requestedChannel<0)) {
            auto& f=m_volumeFades[environment?1:2];f={};f.channel=channel;
            f.left=std::clamp(volL<0?256:volL,0,256);
            f.right=std::clamp(volR<0?f.left:volR,0,256);
        }
        m_sfxTrackVolumes[channel] = rawAvg;
        m_environmentChannels[channel] = environment;
        if (environment && channel == 3) {m_environmentLeft=volL<0?256:volL;m_environmentRight=volR<0?256:volR;}
        Mix_Volume(channel, vol);
        if(environment) {
            const int peak=std::max(leftGain,rightGain);
            Mix_SetPanning(channel,peak?leftGain*255/peak:255,peak?rightGain*255/peak:255);
        } else if (volL != volR && (volL > 0 || volR > 0)) {
            Uint8 panL = static_cast<Uint8>(std::clamp(volL * 255 / 128, 0, 255));
            Uint8 panR = static_cast<Uint8>(std::clamp(volR * 255 / 128, 0, 255));
            Mix_SetPanning(channel, panL, panR);
        } else {
            Mix_SetPanning(channel, 255, 255);
        }
        if (loop != 0 && requestedChannel < 0) {
            m_lastSfxChannel = channel;
        }
        if((environment&&channel==3) || (!environment&&loop!=0&&requestedChannel<0))applyScriptVolume(environment?1:2);
    }
    return channel;
}

int AudioManager::playScriptEffect(int slot,int id,int left,int right) {
    const int channel=slot==1?5:4;
    if(id<0)return -1;
    Mix_HaltChannel(channel);
    return playSfx(id,0,left,right,0,channel);
}

bool AudioManager::isScriptEffectPlaying(int slot) const {
    return Mix_Playing(slot==1?5:4)!=0;
}

void AudioManager::stopScriptEffect(int slot,int fadeMs) {
    const int channel=slot==1?5:4;
    if(fadeMs>0)Mix_FadeOutChannel(channel,fadeMs);
    else Mix_HaltChannel(channel);
}

void AudioManager::stopConfigPreview(int group) {
    if (group == 1 || group == 2) Mix_HaltChannel(group);
}

void AudioManager::fadeOutSfx(int fadeMs) {
    m_nativeSound[4]=-1;m_nativeSound[5]=m_nativeSound[6]=0;
    m_volumeFades[2].active=false;
    if (m_lastSfxChannel != -1 && Mix_Playing(m_lastSfxChannel)) {
        if(fadeMs>0)Mix_FadeOutChannel(m_lastSfxChannel, fadeMs);
        else Mix_HaltChannel(m_lastSfxChannel);
    }
}

void AudioManager::stopAllSfx(bool includeEnvironment) {
    m_nativeSound[4]=-1;m_nativeSound[5]=m_nativeSound[6]=0;
    if(includeEnvironment)stopEnvironment(0);
    m_volumeFades[2].active=false;
    if(includeEnvironment)m_volumeFades[1].active=false;
    for (int i = 1; i < 16; ++i) {
        if (includeEnvironment || !m_environmentChannels[i]) Mix_HaltChannel(i);
    }
    m_lastSfxChannel = -1;
}

Mix_Chunk* AudioManager::loadVoiceV(const std::string& filepath) {
    std::ifstream file(utf8Path(EngineConfig::instance().resolvePath(filepath)), std::ios::binary);
    if (!file.is_open()) return nullptr;

    file.seekg(0, std::ios::end);
    size_t fileSize = static_cast<size_t>(file.tellg());
    file.seekg(0, std::ios::beg);

    if (fileSize < 16) return nullptr;

    std::vector<uint8_t> data(fileSize);
    file.read(reinterpret_cast<char*>(data.data()), fileSize);

    uint16_t totalBlocks = *reinterpret_cast<const uint16_t*>(data.data() + 4);
    uint16_t lastSamples = *reinterpret_cast<const uint16_t*>(data.data() + 6);

    std::vector<int16_t> pcmSamples;
    pcmSamples.reserve(totalBlocks * 2048);

    size_t pos = 8;
    int valprev = 0;
    int index = 0;

    for (uint16_t b = 0; b < totalBlocks && pos < fileSize; ++b) {
        uint8_t btype = data[pos++];
        bool isLast = (b == totalBlocks - 1);

        if (btype == 0) {
            // Silence block: reset ADPCM state and output digital silence (matches original FCWaveDecoder_V)
            int numSamples = isLast ? lastSamples : 2048;
            pcmSamples.insert(pcmSamples.end(), numSamples, 0);
            valprev = 0;
            index = 0;
        } else if (btype == 7) {
            // Standard 44.1 kHz IMA-ADPCM block (1024 bytes -> 2048 samples)
            int numSamples = isLast ? lastSamples : 2048;
            size_t byteCount = static_cast<size_t>((numSamples + 1) / 2);
            if (pos + byteCount > fileSize) {
                byteCount = fileSize - pos;
            }

            int samplesDecoded = 0;
            for (size_t i = 0; i < byteCount && samplesDecoded < numSamples; ++i) {
                uint8_t byteVal = data[pos++];
                // Authentic FCWaveDecoder_V: High nibble first, then Low nibble
                uint8_t nibbles[2] = {
                    static_cast<uint8_t>((byteVal >> 4) & 0x0F),
                    static_cast<uint8_t>(byteVal & 0x0F)
                };

                for (uint8_t nibble : nibbles) {
                    if (samplesDecoded >= numSamples) break;

                    int step = IMA_STEP_TABLE[index];
                    index += IMA_INDEX_TABLE[nibble];
                    if (index < 0) index = 0;
                    else if (index > 88) index = 88;

                    int diff = step >> 3;
                    if (nibble & 4) diff += step;
                    if (nibble & 2) diff += (step >> 1);
                    if (nibble & 1) diff += (step >> 2);
                    if (nibble & 8) diff = -diff;

                    valprev += diff;
                    if (valprev > 32767) valprev = 32767;
                    else if (valprev < -32768) valprev = -32768;

                    pcmSamples.push_back(static_cast<int16_t>(valprev));
                    samplesDecoded++;
                }
            }
        } else if (btype == 1) {
            // 22.05 kHz IMA-ADPCM block with 2x linear interpolation (rare legacy format)
            int numSamples = isLast ? lastSamples : 1024;
            size_t byteCount = static_cast<size_t>((numSamples + 1) / 2);
            if (pos + byteCount > fileSize) {
                byteCount = fileSize - pos;
            }

            int prev_sample = valprev;
            int samplesDecoded = 0;
            for (size_t i = 0; i < byteCount && samplesDecoded < numSamples; ++i) {
                uint8_t byteVal = data[pos++];
                uint8_t nibbles[2] = {
                    static_cast<uint8_t>((byteVal >> 4) & 0x0F),
                    static_cast<uint8_t>(byteVal & 0x0F)
                };

                for (uint8_t nibble : nibbles) {
                    if (samplesDecoded >= numSamples) break;

                    int step = IMA_STEP_TABLE[index];
                    index += IMA_INDEX_TABLE[nibble];
                    if (index < 0) index = 0;
                    else if (index > 88) index = 88;

                    int diff = step >> 3;
                    if (nibble & 4) diff += step;
                    if (nibble & 2) diff += (step >> 1);
                    if (nibble & 1) diff += (step >> 2);
                    if (nibble & 8) diff = -diff;

                    valprev += diff;
                    if (valprev > 32767) valprev = 32767;
                    else if (valprev < -32768) valprev = -32768;

                    int mid = (valprev + prev_sample) / 2;
                    pcmSamples.push_back(static_cast<int16_t>(mid));
                    pcmSamples.push_back(static_cast<int16_t>(valprev));
                    prev_sample = valprev;
                    samplesDecoded++;
                }
            }
        } else {
            // Other block types: skip if unknown
            break;
        }
    }

    if (pcmSamples.empty()) return nullptr;

    // Synthesize standard 44.1 kHz 16-bit mono WAV header for SDL_mixer
    uint32_t dataBytes = static_cast<uint32_t>(pcmSamples.size() * sizeof(int16_t));
    uint32_t sampleRate = 44100;
    uint16_t channels = 1;
    uint16_t bitsPerSample = 16;
    uint32_t byteRate = sampleRate * channels * (bitsPerSample / 8);
    uint16_t blockAlign = channels * (bitsPerSample / 8);

    std::vector<uint8_t> wavBuffer(44 + dataBytes);
    uint8_t* p = wavBuffer.data();

    // RIFF chunk
    std::memcpy(p + 0, "RIFF", 4);
    uint32_t chunkSize = 36 + dataBytes;
    std::memcpy(p + 4, &chunkSize, 4);
    std::memcpy(p + 8, "WAVE", 4);

    // fmt subchunk
    std::memcpy(p + 12, "fmt ", 4);
    uint32_t subchunk1Size = 16;
    std::memcpy(p + 16, &subchunk1Size, 4);
    uint16_t audioFormat = 1; // PCM
    std::memcpy(p + 20, &audioFormat, 2);
    std::memcpy(p + 22, &channels, 2);
    std::memcpy(p + 24, &sampleRate, 4);
    std::memcpy(p + 28, &byteRate, 4);
    std::memcpy(p + 32, &blockAlign, 2);
    std::memcpy(p + 34, &bitsPerSample, 2);

    // data subchunk
    std::memcpy(p + 36, "data", 4);
    std::memcpy(p + 40, &dataBytes, 4);
    std::memcpy(p + 44, pcmSamples.data(), dataBytes);

    SDL_RWops* rw = SDL_RWFromMem(wavBuffer.data(), static_cast<int>(wavBuffer.size()));
    if (!rw) return nullptr;

    Mix_Chunk* chunk = Mix_LoadWAV_RW(rw, 1);
    return chunk;
}

void AudioManager::playVoice(int voiceId) {
    stopVoice();

    std::string path = findVoicePath(voiceId);
    if (path.empty()) {
        return; // Character has no voice file (e.g. narrator lines)
    }

    m_currentVoiceChunk = loadVoiceV(path);
    if (m_currentVoiceChunk) {
        int scaledVol = std::clamp(m_voiceVolume, 0, 256) * 128 / 256;
        Mix_Volume(VOICE_CHANNEL, scaledVol);
        Mix_SetPanning(VOICE_CHANNEL, 255, 255);
        Mix_PlayChannel(VOICE_CHANNEL, m_currentVoiceChunk, 0);
        m_volumeFades[3].channel=VOICE_CHANNEL;
    }
}

void AudioManager::stopVoice() {
    m_volumeFades[3]={};
    Mix_HaltChannel(VOICE_CHANNEL);
    if (m_currentVoiceChunk) {
        Mix_FreeChunk(m_currentVoiceChunk);
        m_currentVoiceChunk = nullptr;
    }
}

bool AudioManager::isVoicePlaying() const {
    return Mix_Playing(VOICE_CHANNEL) != 0;
}

} // namespace OpenEXhibit
