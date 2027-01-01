#include "script_vm.h"
#include "engine.h"
#include "engine_config.h"
#include <algorithm>
#include <iostream>

namespace OpenEXhibit {
void ScriptVM::beginSceneExit(const RldOpcode& op) {
    const auto& a=op.args;auto& exit=m_sceneExit;exit={};exit.active=true;
    exit.duration=uint32_t(std::max(0,a[0]));exit.flags=uint32_t(a[1]);exit.color=a[3];exit.layer=a[4];
    exit.extended=op.parameterVersion==1 && a.size()==6;
    if(exit.extended)exit.effects=uint32_t(a[5]);
    if(EngineConfig::instance().legacyRetouch)exit.closeUp=a.size()>5?a[5]:3;
    if(!op.parameterVersion && EngineConfig::instance().clearCS()){
        // ClearCS converts the legacy mask into two sets of settle flags.
        // The original layer cutoff applies before translating bit 14.
        const auto raw=exit.flags;
        exit.extended=true;
        exit.flags=0x40u | (raw&7u);
        if((raw&0x4000u) && exit.layer<=109)exit.flags|=0x80u;
        if(raw&0x800u)exit.flags|=0x20u;
        if(raw&0x10000u)exit.flags|=1u<<13; // 600
        if(raw&0x20000u)exit.flags|=1u<<8;  // 300
        if(raw&0x40000u)exit.flags|=(1u<<9)|(1u<<11); // 400 and 500
        exit.effects=(raw&0x100u?7u:0u) | (raw&0x200u?0x78u:0u) | (raw&0x400u?0x80u:0u);
    }else if(!op.parameterVersion && exit.layer>63)exit.flags&=~0x4000u;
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
        m_bgTransition.cleanup();m_drawZoom={};
        if(!exit.extended || (exit.flags&64))m_charMgr.clearAll();
        if(!exit.extended)m_uiLayerMgr.clearSceneLayers();
        else {
            if(exit.effects&1)for(int slot=0;slot<10;++slot)m_uiLayerMgr.stopTween(slot);
            if(exit.effects&2)for(int slot=0;slot<2;++slot)m_uiLayerMgr.stopBlink(slot,false);
            if(exit.effects&4)clearWeather();
            if(exit.effects&8)m_camera.reset();
            if(exit.effects&16)m_animations.clear();
            if(exit.effects&64)m_handycam.clear();
            if(exit.effects&128)m_videoPlayer.stop();
            if(exit.effects&256)m_layerDraw={};
            if(exit.flags&(1u<<24)){m_clipView.reset();m_clipLayer=256;}
            if(exit.flags&(1u<<25))removeClipMask(-1);
            if(exit.flags&(1u<<26))m_charMgr.setColorFilter(0,0,false);
            std::vector<int> remove;
            for(const auto& [id,layer]:m_uiLayerMgr.layers()){
                const unsigned bit=id>=300 && id<400?8:id>=400 && id<500?9:
                    id>=500 && id<600?11:id>=600 && id<700?13:0;
                if(bit && (exit.flags&(1u<<bit)))remove.push_back(id);
            }
            for(int id:remove)m_uiLayerMgr.destroyLayer(id,0);
        }
        if(EngineConfig::instance().legacyRetouch){
            m_dialogue.speaker.clear();
            m_uiLayerMgr.destroyLayer(35,0);
            if(exit.closeUp>=0 && exit.closeUp<127)m_uiLayerMgr.destroyLayer(exit.closeUp,0);
        }
        clearDialogueText();m_dialogue.clearTextRemainingMs=m_dialogue.clearTextDurationMs=0;
        if(exit.flags&(exit.extended?0x80:0x800)){m_dialogue.speaker.clear();m_dialogue.textboxVisible=false;m_textboxUI.setControlsView(false);}
        if(!exit.extended && (exit.flags&0x100)){
            clearWeather();for(int slot=0;slot<7;++slot)m_uiLayerMgr.stopTween(slot);
            m_uiLayerMgr.stopBlink(0,false);m_uiLayerMgr.stopBlink(1,false);m_sceneOffsetX=m_sceneOffsetY=0;
        }
        if(!exit.extended && (exit.flags&0x200)){m_animations.clear();m_handycam.clear();m_camera.reset();}
        if(!exit.extended && (exit.flags&0x400))m_videoPlayer.stop();
        if(exit.flags&0x74000)std::cerr<<"[ScriptVM] Scene fade extended viewport/print flags are partially supported\n";
    }
    if(exit.elapsed<exit.total)return false;
    if(m_engine){auto& audio=m_engine->getAudioManager();
        if(exit.flags&1)audio.stopBgm(0);if(exit.flags&2)audio.stopEnvironment(0);if(exit.flags&4)audio.fadeOutSfx(0);
    }
    m_fader.state=Fader::State::None;exit={};return true;
}

} // namespace OpenEXhibit
