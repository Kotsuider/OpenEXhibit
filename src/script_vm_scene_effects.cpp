#include "script_vm.h"
#include "engine.h"
#include <algorithm>
#include <iostream>

namespace OpenEXhibit {
void ScriptVM::beginSceneExit(const RldOpcode& op) {
    const auto& a=op.args;auto& exit=m_sceneExit;exit={};exit.active=true;
    exit.duration=uint32_t(std::max(0,a[0]));exit.flags=uint32_t(a[1]);exit.color=a[3];exit.layer=a[4];
    if(exit.layer>63)exit.flags&=~0x4000u;
    exit.total=(exit.flags&7)?uint32_t(std::min<uint64_t>(INT32_MAX,uint64_t(exit.duration)+uint32_t(std::max(0,a[2])))):exit.duration;
    m_fader.startFadeOut(exit.duration);m_fader.color={Uint8(uint32_t(exit.color)>>16),Uint8(uint32_t(exit.color)>>8),Uint8(exit.color),255};
    if(m_engine)for(int group=0;group<3;++group)if(exit.flags&(1u<<group))m_engine->getAudioManager().fadeScriptVolume(group,0,0,int(exit.total));
    m_vmState=VmState::WaitingSceneExit;
}
bool ScriptVM::updateSceneExit(uint32_t deltaMs,bool finish) {
    auto& exit=m_sceneExit;if(!exit.active)return true;
    exit.elapsed=finish?exit.total:uint32_t(std::min<uint64_t>(exit.total,uint64_t(exit.elapsed)+deltaMs));
    if(finish)m_fader.elapsedMs=m_fader.durationMs;
    if(!exit.committed&&exit.elapsed>=exit.duration) {
        exit.committed=true;m_currentBgId=int32_t(0x80000000u|(uint32_t(exit.color)&0xffffff));
        m_bgTransition.cleanup();m_drawZoom={};m_charMgr.clearAll();m_uiLayerMgr.clearSceneLayers();
        clearDialogueText();m_dialogue.clearTextRemainingMs=m_dialogue.clearTextDurationMs=0;
        if(exit.flags&0x800){m_dialogue.speaker.clear();m_dialogue.textboxVisible=false;m_textboxUI.setControlsView(false);}
        if(exit.flags&0x100){
            clearWeather();for(int slot=0;slot<7;++slot)m_uiLayerMgr.stopTween(slot);
            m_uiLayerMgr.stopBlink(0,false);m_uiLayerMgr.stopBlink(1,false);m_sceneOffsetX=m_sceneOffsetY=0;
        }
        if(exit.flags&0x200){m_animations.clear();m_handycam.clear();m_camera.reset();}
        if(exit.flags&0x400)m_videoPlayer.stop();
        if(exit.flags&0x74000)std::cerr<<"[ScriptVM] Scene fade extended viewport/print flags are partially supported\n";
    }
    if(exit.elapsed<exit.total)return false;
    if(m_engine){auto& audio=m_engine->getAudioManager();
        if(exit.flags&1)audio.stopBgm(0);if(exit.flags&2)audio.stopEnvironment(0);if(exit.flags&4)audio.fadeOutSfx(0);
    }
    m_fader.state=Fader::State::None;exit={};return true;
}

} // namespace OpenEXhibit
