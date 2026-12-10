#include "script_vm.h"
#include "script_vm_internal.h"
#include "engine.h"
#include "engine_config.h"
#include "save_storage.h"
#include "gyu_loader.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace OpenEXhibit {
using namespace vm_detail;

void ScriptVM::executeAudioOpcode(const RldOpcode& op) {
    switch (op.op) {
        case 0x46:
            if(m_engine && (op.strs.empty() || !m_engine->getAudioManager().defineEnvironment(op.strs[0])))
                std::cerr<<"[ScriptVM] Invalid ENV definition at "<<m_ip<<'\n';
            ++m_ip;break;

        case 0x32: { // BGM_PLAY
            if (!op.args.empty() && m_engine) {
                int trackId = op.args[0];
                if (trackId > 0) {
                m_gameState.recordExperience(1, trackId);
                    int fade = (op.args.size() > 1) ? op.args[1] : 500;
                    int vol = (op.args.size() > 2) ? op.args[2] : 144;
                    bool loop = (op.args.size() > 4) ? (op.args[4] != 0) : true;
                    m_engine->getAudioManager().playBgm(trackId, fade, vol, loop, op.args.size()>3?op.args[3]:vol, op.args.size()>5&&op.args[5]!=0);
                } else {
                    m_engine->getAudioManager().stopBgm(500);
                }
            }
            m_ip++;
            break;
        }

        case 0x33: { // BGM_FADE_OUT
            if (!op.args.empty() && m_engine) {
                m_engine->getAudioManager().stopBgm(op.args[0]);
            }
            m_ip++;
            break;
        }

        case 0x34: { // Original environment loop, separate from effects.
            if (!op.args.empty() && m_engine) {
                m_engine->getAudioManager().playEnvironment(op.args[0], op.args.size()>1?op.args[1]:0,
                    op.args.size()>2?op.args[2]:-1, op.args.size()>3?op.args[3]:-1);
            }
            ++m_ip; break;
        }
        case 0x35: {
            if (m_engine) m_engine->getAudioManager().stopEnvironment(op.args.empty()?0:op.args[0]);
            ++m_ip; break;
        }

        case 0x36: { // SFX_PLAY_LOOP
            if (!op.args.empty() && m_engine) {
                int id = op.args[0];
                int p1 = (op.args.size() > 1) ? op.args[1] : 0;
                int p2 = (op.args.size() > 2) ? op.args[2] : 144;
                int p3 = (op.args.size() > 3) ? op.args[3] : 144;
                m_engine->getAudioManager().playSfx(id, p1, p2, p3, -1);
            }
            m_ip++;
            break;
        }

        case 0x37: { // SFX_FADE_OUT
            if (m_engine) {
                int dur = (!op.args.empty()) ? op.args[0] : 500;
                m_engine->getAudioManager().fadeOutSfx(dur);
            }
            m_ip++;
            break;
        }

        case 0x38: { // Asynchronous effect/voice (cmdPlaySE true).
            if(!op.args.empty()&&m_engine){
                auto& audio=m_engine->getAudioManager();
                if(op.parameterVersion!=0&&op.args.size()>4&&op.args[4]==1)audio.playVoice(op.args[0]);
                else audio.playScriptEffect(op.args.size()>3?op.args[3]:0,op.args[0],
                    op.args.size()>1?op.args[1]:256,op.args.size()>2?op.args[2]:256);
            }
            ++m_ip;break;
        }

        case 0x39: { // leaveEffect, or v1 voice wait/fade/stop.
            if(!op.args.empty()&&m_engine){
                auto& audio=m_engine->getAudioManager();
                const int duration=op.args[0];
                const bool voice=op.parameterVersion==1&&op.args.size()>2&&op.args[2]==1;
                const int slot=op.args.size()>1?op.args[1]:0;
                const auto* keys=SDL_GetKeyboardState(nullptr);
                const bool skip=m_textboxUI.isSkipMode()||(keys&&(keys[SDL_SCANCODE_LCTRL]||keys[SDL_SCANCODE_RCTRL]));
                if(voice){
                    if(duration<0||skip)audio.stopVoice();
                    else if(audio.isVoicePlaying()){
                        if(duration>0)audio.fadeScriptVolume(3,0,0,duration);
                        m_waitingSoundVoice=true;m_waitingVoiceFade=duration>0;
                        m_vmState=VmState::WaitingSoundEnd;
                    }
                }else{
                    if(duration<0||skip)audio.stopScriptEffect(slot);
                    else if(audio.isScriptEffectPlaying(slot)){
                        if(duration>0)audio.stopScriptEffect(slot,duration);
                        m_waitingSoundVoice=false;m_waitingVoiceFade=false;m_waitingSoundSlot=slot;
                        m_vmState=VmState::WaitingSoundEnd;
                    }
                }
            }
            ++m_ip;break;
        }

        case 0x3A: { // SFX_PLAY_CHANNEL / VOICE_SYNC
            if (!op.args.empty() && m_engine) {
                int id = op.args[0];
                int isVoice = (op.parameterVersion!=0&&op.args.size()>=5&&op.args[4]==1)?1:0;
                if (isVoice != 0 || (m_currentScriptPath.find("start") != std::string::npos && (id == 129 || id == 135))) {
                    std::cout << "[*] [ScriptVM] Playing voice channel: " << id 
                              << ((id == 129) ? " (Moonstone)" : (id == 135) ? " (Clear)" : "") << std::endl;
                    m_engine->getAudioManager().playVoice(id);
                } else {
                    int volL = (op.args.size() > 1) ? op.args[1] : 192;
                    int volR = (op.args.size() > 2) ? op.args[2] : 192;
                    m_engine->getAudioManager().playScriptEffect(op.args.size()>3?op.args[3]:0,id,volL,volR);
                }
            }
            if(m_engine&&!op.args.empty()){
                m_waitingSoundVoice=op.parameterVersion!=0&&op.args.size()>=5&&op.args[4]==1;
                if(m_currentScriptPath.find("start")!=std::string::npos&&!op.args.empty()&&(op.args[0]==129||op.args[0]==135))m_waitingSoundVoice=true;
                m_waitingVoiceFade=false;m_waitingSoundSlot=op.args.size()>3?op.args[3]:0;
                if(m_waitingSoundVoice?m_engine->getAudioManager().isVoicePlaying():m_engine->getAudioManager().isScriptEffectPlaying(m_waitingSoundSlot))
                    m_vmState=VmState::WaitingSoundEnd;
            }
            m_ip++;
            break;
        }

        case 0x3B: { // Original logical audio group, stereo target, duration, async flag.
            if(op.args.size()>=4&&m_engine){
                const auto* keys=SDL_GetKeyboardState(nullptr);
                const bool skip=m_textboxUI.isSkipMode()||(keys&&(keys[SDL_SCANCODE_LCTRL]||keys[SDL_SCANCODE_RCTRL]));
                auto& audio=m_engine->getAudioManager();
                const int group=op.args[0];
                audio.fadeScriptVolume(group,op.args[1],op.args[2],skip?0:op.args[3]);
                if(op.args.size()>4&&op.args[4]!=0&&audio.isScriptVolumeFading(group)){
                    m_waitingAudioGroup=group;m_vmState=VmState::WaitingAudioFade;
                }
            }
            ++m_ip;break;
        }

        case 0x3C: { // Wait for volume fade; never stop playback.
            if(!op.args.empty()&&m_engine&&m_engine->getAudioManager().isScriptVolumeFading(op.args[0])){
                m_waitingAudioGroup=op.args[0];m_vmState=VmState::WaitingAudioFade;
            }
            ++m_ip;break;
        }

        default: break; // Dispatch assigns only this subsystem's opcodes.
    }
}
} // namespace OpenEXhibit
