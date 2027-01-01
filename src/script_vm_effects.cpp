#include "script_vm.h"
#include "script_vm_internal.h"
#include "engine.h"
#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace OpenEXhibit {
using namespace vm_detail;

void ScriptVM::LocationBadge::show(const std::string& str, uint32_t dur) {
    text = str;
    totalDurationMs = dur;
    elapsedMs = 0;
    active = true;
}

void ScriptVM::LocationBadge::update(uint32_t deltaMs) {
    if (!active) return;
    elapsedMs += deltaMs;
    if (elapsedMs >= totalDurationMs) {
        active = false;
    }
}

float ScriptVM::LocationBadge::getAlpha() const {
    if (!active || totalDurationMs == 0) return 0.0f;
    if (elapsedMs < 500) {
        return static_cast<float>(elapsedMs) / 500.0f;
    }
    uint32_t fadeOutStart = (totalDurationMs > 1000) ? totalDurationMs - 1000 : totalDurationMs / 2;
    if (elapsedMs < fadeOutStart) {
        return 1.0f;
    }
    float p = static_cast<float>(elapsedMs - fadeOutStart) / static_cast<float>(totalDurationMs - fadeOutStart);
    return std::clamp(1.0f - p, 0.0f, 1.0f);
}

// -------------------------------------------------------------
// BgTransition Implementation
// -------------------------------------------------------------
void ScriptVM::BgTransition::start(int fromBg, const SDL_Rect& fromRect, int toBg, const SDL_Rect& toRect, uint32_t dur, int mId, int transMode) {
    if (dur == 0) {
        cleanup();
        return;
    }
    active = true;
    prevBgId = fromBg;
    prevSrcRect = fromRect;
    targetBgId = toBg;
    targetSrcRect = toRect;
    durationMs = dur;
    elapsedMs = 0;
    region={};
    mode = transMode;
    maskId = mId;
    hasMask = false;
}

void ScriptVM::BgTransition::update(uint32_t deltaMs) {
    if (!active) return;
    elapsedMs += deltaMs;
    if (elapsedMs >= durationMs) {
        cleanup();
    }
}

float ScriptVM::BgTransition::getProgress() const {
    if (!active || durationMs == 0) return 1.0f;
    float p = static_cast<float>(elapsedMs) / static_cast<float>(durationMs);
    return (p > 1.0f) ? 1.0f : p;
}

void ScriptVM::BgTransition::cleanup() {
    active = false;
    hasMask = false;
    region={};
    maskId = 0;
    mode = 0;
    maskPixels.clear();
    prevPixels.clear();
    targetPixels.clear();
}

// -------------------------------------------------------------
// Fader Implementation
// -------------------------------------------------------------
void ScriptVM::Fader::startFadeIn(uint32_t dur) {
    color={0,0,0,255};
    state = State::FadeIn;
    durationMs = dur > 0 ? dur : 1;
    elapsedMs = 0;
}

void ScriptVM::Fader::startFadeOut(uint32_t dur) {
    color={0,0,0,255};
    state = State::FadeOut;
    durationMs = dur > 0 ? dur : 1;
    elapsedMs = 0;
}

void ScriptVM::Fader::update(uint32_t deltaMs) {
    if (state == State::None) return;
    elapsedMs += deltaMs;
    if (elapsedMs >= durationMs) {
        elapsedMs = durationMs;
    }
}

bool ScriptVM::Fader::isComplete() const {
    return (state != State::None) && (elapsedMs >= durationMs);
}

float ScriptVM::Fader::getBlackAlpha() const {
    if (state == State::None) return 0.0f;
    float p = static_cast<float>(elapsedMs) / static_cast<float>(durationMs);
    p = std::clamp(p, 0.0f, 1.0f);
    if (state == State::FadeIn) {
        return 1.0f - p;
    } else {
        return p;
    }
}

void ScriptVM::finishDelay() {
    m_scriptTimer.waiting=false;
    m_waitTimerMs=0;m_blockingScriptWait=false;
    if(m_pendingMessageStyle>=0) {
        const int applied=m_textboxUI.selectStyle(m_pendingMessageStyle);
        if(applied>=0)m_gameState.setScriptR(77,applied);
        else std::cerr<<"[ScriptVM] Cannot select message style "<<m_pendingMessageStyle<<'\n';
        m_pendingMessageStyle=-1;
        m_dialogue.textboxVisible=true;m_dialogue.currentAlpha=0;
    }
    m_vmState=VmState::Running;
    if(m_fader.state==Fader::State::FadeOut&&m_fader.isComplete()) {
        m_currentBgId=static_cast<int>(0x80000000);m_fader.state=Fader::State::None;
    }
}

void ScriptVM::pruneStillTextures() {
    for(auto it=m_stillTextureIds.begin();it!=m_stillTextureIds.end();){
        const int id=*it;
        if(id==m_currentBgId||(m_stillWork.active&&id==m_stillWork.background)||
           (m_handycam.state.active&&(id==m_handycam.state.sourceId||id==m_handycam.state.blendFromId))||
           (m_bgTransition.active&&(id==m_bgTransition.prevBgId||id==m_bgTransition.targetBgId))||
           (m_layerDraw.active&&id==m_layerDraw.screenImage)||
           (m_drawZoom.active&&id==m_drawZoom.background)){++it;continue;}
        const auto texture=m_bgCache.find(id);
        if(texture!=m_bgCache.end()){SDL_DestroyTexture(texture->second);m_bgCache.erase(texture);}
        m_nativeBackgrounds.erase(id);
        m_bgImageCache.erase(id);it=m_stillTextureIds.erase(it);
    }
}

bool ScriptVM::captureSceneBackup(bool pictureOnly) {
    if(!m_engine)return false;
    auto* renderer=m_engine->getRenderer();const int width=m_engine->getLogicalWidth(),height=m_engine->getLogicalHeight();
    auto* texture=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,width,height);if(!texture)return false;
    auto* previous=SDL_GetRenderTarget(renderer);SDL_Rect viewport,clip;SDL_RenderGetViewport(renderer,&viewport);SDL_RenderGetClipRect(renderer,&clip);
    const bool clipped=SDL_RenderIsClipEnabled(renderer)==SDL_TRUE;float scaleX,scaleY;SDL_RenderGetScale(renderer,&scaleX,&scaleY);
    Uint8 red,green,blue,alpha;SDL_GetRenderDrawColor(renderer,&red,&green,&blue,&alpha);SDL_BlendMode blend;SDL_GetRenderDrawBlendMode(renderer,&blend);
    if(SDL_SetRenderTarget(renderer,texture)!=0){SDL_DestroyTexture(texture);return false;}
    SDL_RenderSetScale(renderer,1,1);SDL_RenderSetViewport(renderer,nullptr);SDL_RenderSetClipRect(renderer,nullptr);
    SDL_SetRenderDrawColor(renderer,0,0,0,255);SDL_RenderClear(renderer);
    const bool previousCapture=m_capturingPicture;m_capturingPicture=pictureOnly;render(renderer);m_capturingPicture=previousCapture;
    GyuImage pixels;pixels.width=width;pixels.height=height;pixels.bpp=32;pixels.pixels.resize(size_t(width)*height*4);
    const bool ok=SDL_RenderReadPixels(renderer,nullptr,SDL_PIXELFORMAT_RGBA32,pixels.pixels.data(),width*4)==0;
    SDL_SetRenderTarget(renderer,previous);SDL_RenderSetScale(renderer,scaleX,scaleY);SDL_RenderSetViewport(renderer,&viewport);SDL_RenderSetClipRect(renderer,clipped?&clip:nullptr);
    SDL_SetRenderDrawColor(renderer,red,green,blue,alpha);SDL_SetRenderDrawBlendMode(renderer,blend);
    if(!ok){SDL_DestroyTexture(texture);return false;}
    SDL_SetTextureBlendMode(texture,SDL_BLENDMODE_NONE);
    if(m_sceneSnapshot)SDL_DestroyTexture(m_sceneSnapshot);
    m_sceneSnapshot=texture;m_sceneSnapshotPending=true;m_sceneBackupPixels=std::move(pixels);return true;
}

bool ScriptVM::composeStill(const std::vector<int32_t>& layers,bool reversible) {
    if(!m_engine||m_videoPlayer.isPlaying())return false;
    auto* renderer=m_engine->getRenderer();
    const int width=m_engine->getLogicalWidth(),height=m_engine->getLogicalHeight();
    auto* composite=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,width,height);
    if(!composite)return false;
    auto* previous=SDL_GetRenderTarget(renderer);
    SDL_Rect viewport,clip;SDL_RenderGetViewport(renderer,&viewport);SDL_RenderGetClipRect(renderer,&clip);
    const bool clipped=SDL_RenderIsClipEnabled(renderer)==SDL_TRUE;
    float scaleX,scaleY;SDL_RenderGetScale(renderer,&scaleX,&scaleY);
    Uint8 red,green,blue,alpha;SDL_GetRenderDrawColor(renderer,&red,&green,&blue,&alpha);
    SDL_BlendMode blend;SDL_GetRenderDrawBlendMode(renderer,&blend);
    if(SDL_SetRenderTarget(renderer,composite)!=0){SDL_DestroyTexture(composite);return false;}
    SDL_RenderSetScale(renderer,1,1);SDL_RenderSetViewport(renderer,nullptr);SDL_RenderSetClipRect(renderer,nullptr);
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer,0,0,0,255);SDL_RenderClear(renderer);
    if(m_panorama.hasViewport()&&!m_stillWork.active){
        m_panorama.render(renderer,width,height,0,0);
    }else if(auto* base=getBgTexture(m_currentBgId,renderer)){
        int w,h;SDL_QueryTexture(base,nullptr,nullptr,&w,&h);const auto source=m_camera.getSrcRect(w,h);
        SDL_Rect dest{0,0,width,height};SDL_RenderCopy(renderer,base,&source,&dest);
    }
    std::set<int> selected,characters;
    for(size_t i=0;i<std::min<size_t>(6,layers.size());++i)if(layers[i]>=0){
        selected.insert(layers[i]);if(layers[i]>=1000)characters.insert(layers[i]-1000);
    }
    m_charMgr.render(renderer,width,height,0,0,&characters);
    for(auto& pair:m_animations)if(selected.count(pair.second.layerId)&&pair.second.anim&&pair.second.started&&!m_uiLayerMgr.hasLayer(pair.second.layerId)){
        int x=pair.second.x,y=pair.second.y;if(const auto* layer=m_uiLayerMgr.getLayer(pair.second.layerId)){x=layer->x+layer->offsetX;y=layer->y+layer->offsetY;}
        pair.second.anim->render(renderer,x,y);
    }
    m_uiLayerMgr.render(renderer,&selected);
    GyuImage pixels;pixels.width=width;pixels.height=height;pixels.bpp=32;pixels.pixels.resize(size_t(width)*height*4);
    const bool read=SDL_RenderReadPixels(renderer,nullptr,SDL_PIXELFORMAT_RGBA32,pixels.pixels.data(),width*4)==0;
    SDL_SetRenderTarget(renderer,previous);SDL_RenderSetScale(renderer,scaleX,scaleY);
    SDL_RenderSetViewport(renderer,&viewport);SDL_RenderSetClipRect(renderer,clipped?&clip:nullptr);
    SDL_SetRenderDrawBlendMode(renderer,blend);SDL_SetRenderDrawColor(renderer,red,green,blue,alpha);
    if(!read){SDL_DestroyTexture(composite);return false;}
    SDL_SetTextureBlendMode(composite,SDL_BLENDMODE_NONE);
    const int id=m_nextStillTextureId++;
    m_bgCache[id]=composite;m_bgImageCache[id]=std::move(pixels);m_stillTextureIds.insert(id);
    // Flatten lineage: FCReg stores GraphicsInfo's resource, never composed pixels.
    if(const auto source=m_nativeBackgrounds.find(m_currentBgId);source!=m_nativeBackgrounds.end())
        m_nativeBackgrounds[id]=source->second;
    else if(!m_stillTextureIds.count(m_currentBgId))
        m_nativeBackgrounds[id]={m_currentBgId,m_camera.hasCustomViewport(),m_camera.getCurrent()};
    if(reversible){m_stillWork={};m_stillWork.active=true;m_stillWork.background=m_currentBgId;
        m_stillWork.camera=m_camera;m_stillWork.layers.assign(selected.begin(),selected.end());}
    m_currentBgId=id;m_camera.reset();
    for(int layer:selected){
        if(reversible){if(layer>=1000)m_charMgr.setStillHidden(layer-1000,true);else m_uiLayerMgr.setStillHidden(layer,true);}
        else{
            if(layer>=1000)m_charMgr.removeCharacter(layer-1000,true);
            m_uiLayerMgr.destroyLayer(layer);
            for(auto it=m_animations.begin();it!=m_animations.end();)if(it->second.layerId==layer)it=m_animations.erase(it);else ++it;
        }
    }
    pruneStillTextures();return true;
}

void ScriptVM::leaveStill(bool restore,uint32_t duration,int mode) {
    if(!m_stillWork.active)return;
    if(duration>0||mode!=-1)std::cerr<<"[ScriptVM] Still restore: timed/mode variant is not yet implemented; restoring instantly\n";
    if(restore){
        m_currentBgId=m_stillWork.background;m_camera=m_stillWork.camera;
        for(int layer:m_stillWork.layers){if(layer>=1000)m_charMgr.setStillHidden(layer-1000,false);else m_uiLayerMgr.setStillHidden(layer,false);}
    }
    m_stillWork={};pruneStillTextures();
}

void ScriptVM::update(float deltaMs) {
    if(updateModal(deltaMs))return;
    if (m_quickLoadPhase != 0) {
        m_fader.update(static_cast<uint32_t>(std::max(0.0f, deltaMs)));
        if (m_fader.isComplete()) {
            if (m_quickLoadPhase == 1) {
                m_applyingQuickLoad = true;
                quickLoad(m_pendingQuickLoadSlot);
                m_applyingQuickLoad = false;
                m_quickLoadPhase = 2;
                m_fader.startFadeIn(300);
            } else {
                m_quickLoadPhase = 0;
                m_fader.state = Fader::State::None;
            }
        }
        return;
    }

    if(m_vmState==VmState::WaitingMenu && m_menuTimeout>=0 &&
       scriptTicks()-m_menuStarted>=Uint32(m_menuTimeout))finishMenu(-2);

    // 0. Boot Loading Wait Screen
    if (m_bootWait.active) {
        m_bootWait.timerMs -= static_cast<int>(deltaMs);
        if (m_bootWait.timerMs <= 0) {
            m_bootWait.active = false;
            if (m_bootWait.texture) {
                SDL_DestroyTexture(m_bootWait.texture);
                m_bootWait.texture = nullptr;
            }
        }
        return;
    }

    m_videoPlayer.setVolume(m_gameState.getR(24) & 0xfff);
    m_videoPlayer.setQuality((m_gameState.getR(24) >> 12) & 15);
    // 0.1 Video Player Update & Synchronization
    m_videoPlayer.update(deltaMs, m_engine ? m_engine->getRenderer() : nullptr);
    if (m_vmState == VmState::WaitingVideo) {
        if (!m_videoPlayer.isPlaying()) {
            m_vmState = VmState::Running;
            m_ip++;
        }
    }

    const bool exclusiveMovie=m_videoPlayer.isPlaying()&&(m_gameState.getR(23)&1);
    if(exclusiveMovie!=m_movieExclusive&&m_engine){
        m_movieExclusive=exclusiveMovie;auto& audio=m_engine->getAudioManager();
        audio.setBgmVolume(exclusiveMovie||m_gameState.getR(31)?0:m_gameState.getR(32));
        audio.setEnvironmentVolume(exclusiveMovie||m_gameState.getR(34)?0:m_gameState.getR(35));
        audio.setSfxVolume(exclusiveMovie||m_gameState.getR(37)?0:m_gameState.getR(38));
        const bool individual=m_gameState.getR(30)&&m_currentVoiceCharacter>=0;
        audio.setVoiceVolume(exclusiveMovie||m_gameState.getR(individual?43+2*m_currentVoiceCharacter:40)?0:
            m_gameState.getR(individual?44+2*m_currentVoiceCharacter:41));
    }
    uint32_t dMs = static_cast<uint32_t>(deltaMs);
    if(m_dialogue.clearTextRemainingMs>0){
        m_dialogue.clearTextRemainingMs=std::max(0,m_dialogue.clearTextRemainingMs-int(dMs));
        if(m_dialogue.clearTextRemainingMs==0){clearDialogueText();m_dialogue.speaker.clear();}
    }
    if(!m_drawZoom.active)m_camera.update(dMs);
    m_clipView.update(dMs);
    if(m_handycam.state.active){
        m_handycamHistoryElapsed=uint32_t(std::min<uint64_t>(uint64_t(m_handycamHistoryElapsed)+dMs,UINT32_MAX));
        m_handycam.update(dMs);const auto& rect=m_handycam.state.current;
        if(m_handycam.state.active)m_camera.setViewport(rect.x,rect.y,rect.w,rect.h);else finishHandycam();
    }
    m_bgTransition.update(dMs);
    if (m_sceneLayersPendingClear && !m_bgTransition.active) {
        finishSceneLayerRetirement();
    }
    m_locationBadge.update(dMs);
    m_fader.update(dMs);
    updateWeather(dMs);
    m_uiLayerMgr.update(dMs);
    m_charMgr.update(dMs);

    if (m_screenFlash.active) {
        m_screenFlash.timerMs -= static_cast<int>(deltaMs);
        if (m_screenFlash.timerMs <= 0) {
            m_screenFlash.active = false;
        }
    }

    // Overlay animations update
    for (auto it = m_animations.begin(); it != m_animations.end(); ) {
        if (it->second.anim && it->second.started) {
            it->second.anim->update(dMs);
            if(it->second.anim->isCompleted() && !it->second.queue.empty()) advanceDeltaSequence(it->first);
            if (it->second.anim->isFadeOutComplete()) {
                if(it->second.layerId>=0)m_uiLayerMgr.setLayerCoverage(it->second.layerId,0);
                it = m_animations.erase(it);
                continue;
            }
        }
        ++it;
    }

    m_textboxUI.update(deltaMs);

    pruneStillTextures();

    // Ctrl key held detection (Hold Ctrl to skip text)
    const Uint8* keyState = SDL_GetKeyboardState(nullptr);
    bool isCtrlHeld = keyState && (keyState[SDL_SCANCODE_LCTRL] || keyState[SDL_SCANCODE_RCTRL]);

    if(m_vmState==VmState::WaitingDialogue&&!m_messageWasRead&&(m_gameState.getR(10)&0xf0)==0){
        isCtrlHeld=false;m_textboxUI.setSkipMode(false);
    }
    const bool skipAnimations = !m_blockingScriptWait&&
        (isCtrlHeld || (m_textboxUI.isSkipMode() && !m_textboxUI.isBacklogOpen()));
    if (skipAnimations) {
        // Commit terminal state before resuming script execution.
        if(m_dialogue.clearTextRemainingMs>0){
            m_dialogue.clearTextRemainingMs=0;clearDialogueText();m_dialogue.speaker.clear();
        }
        if (!m_drawZoom.active) {
            m_camera.stop(true);m_clipView.stop(true);
            m_fader.elapsedMs = m_fader.durationMs;
        }
        updateWeather(0,true);
        m_uiLayerMgr.finishFiniteAnimations();
        m_textboxUI.finishControlsFade();
        m_charMgr.finishAnimations();
        m_bgTransition.active = false;
        if (m_sceneLayersPendingClear) {
            finishSceneLayerRetirement();
        }
        if (m_vmState == VmState::WaitingDelay) {
            finishDelay();
        } else if (m_vmState == VmState::WaitingVideo) {
            m_videoPlayer.stop();
            m_vmState = VmState::Running;
            m_ip++;
        } else if (m_vmState == VmState::WaitingLayerTween) {
            if(m_waitingTweenBySlot)m_uiLayerMgr.finishTweenSlot(m_waitingLayerId);
            else m_uiLayerMgr.stopLayerTweens(m_waitingLayerId);
        }
        if (m_bgTransition.active) {
            m_bgTransition.active = false;
        }
    }

    if(m_vmState==VmState::WaitingAudioFade){
        auto* audio=m_engine?&m_engine->getAudioManager():nullptr;
        if(skipAnimations&&audio)audio->finishScriptVolumeFade(m_waitingAudioGroup);
        if(!audio||!audio->isScriptVolumeFading(m_waitingAudioGroup)){
            m_waitingAudioGroup=-1;m_vmState=VmState::Running;
        }
    }

    if(m_vmState==VmState::WaitingSoundEnd){
        auto* audio=m_engine?&m_engine->getAudioManager():nullptr;
        const bool playing=audio&&(m_waitingSoundVoice?
            (m_waitingVoiceFade?audio->isScriptVolumeFading(3):audio->isVoicePlaying()):
            audio->isScriptEffectPlaying(m_waitingSoundSlot));
        if(!playing||skipAnimations){
            if(audio){if(m_waitingSoundVoice)audio->stopVoice();else audio->stopScriptEffect(m_waitingSoundSlot);}
            m_waitingVoiceFade=false;m_vmState=VmState::Running;
        }
    }

    if(m_vmState==VmState::WaitingDeltaPause){
        const auto it=m_animations.find(m_waitingDeltaSlot);
        if(skipAnimations && it!=m_animations.end() && it->second.anim)it->second.anim->requestPause(-1);
        if(it==m_animations.end()||!it->second.anim||!it->second.anim->pausePending())m_vmState=VmState::Running;
    }
    if(m_vmState==VmState::WaitingDelta){
        const auto it=m_animations.find(m_waitingDeltaSlot);
        if(skipAnimations && it!=m_animations.end() && it->second.anim){
            if(it->second.anim->showProxy())it->second.queue.clear();
            else do{it->second.anim->finishPlayback();}while(advanceDeltaSequence(m_waitingDeltaSlot));
        }
        if(it==m_animations.end() || !it->second.anim || it->second.anim->isCompleted()){
            const int slot=m_waitingDeltaSlot;
            m_waitingDeltaSlot=-1; m_vmState=VmState::Running;
            exitDeltaAnimation(slot,m_waitingDeltaFade);
        }
    }

    if(m_vmState==VmState::WaitingHandycam){
        auto& state=m_handycam.state;
        if(skipAnimations){
            if(state.exiting){state.current=state.to;state.active=false;}
            else if(state.retargeting){state.current=state.to;state.elapsed=state.duration;m_handycam.update(0);}
            const auto& r=state.current;m_camera.setViewport(r.x,r.y,r.w,r.h);
        }
        if(!state.active){finishHandycam();m_vmState=VmState::Running;}
        else if(!state.exiting&&!state.retargeting)m_vmState=VmState::Running;
    }

    if(m_vmState==VmState::WaitingDeltaSequence)updateDeltaSequenceTransition(skipAnimations);

    if(m_vmState==VmState::WaitingDeltaFade){
        auto it=m_animations.find(m_waitingDeltaSlot);
        if(it!=m_animations.end() && it->second.anim && skipAnimations) it->second.anim->finishFade();
        if(it==m_animations.end() || !it->second.anim || !it->second.anim->isFading()){
            if(it!=m_animations.end() && it->second.anim && it->second.anim->isFadeOutComplete()) m_animations.erase(it);
            m_waitingDeltaSlot=-1; m_vmState=VmState::Running;
        }
    }

    if(m_vmState==VmState::WaitingBackgroundDraw&&updateBackgroundDraw(dMs,skipAnimations))m_vmState=VmState::Running;
    if(m_vmState==VmState::WaitingDrawZoom && updateDrawZoom(dMs,skipAnimations))m_vmState=VmState::Running;
    if(m_vmState==VmState::WaitingSceneExit && updateSceneExit(dMs,skipAnimations))m_vmState=VmState::Running;

    if(m_vmState==VmState::WaitingLayerDraw && updateLayerDraw(dMs,skipAnimations))m_vmState=VmState::Running;

    if(m_vmState==VmState::WaitingLayerFade&&!m_uiLayerMgr.isFadeGroupActive(m_waitingFadeSlot)){
        m_uiLayerMgr.exitFadeGroup(m_waitingFadeSlot,m_waitingFadeRenderLast);
        m_waitingFadeSlot=-1;m_vmState=VmState::Running;
    }

    // Layer tween wait check
    if (m_vmState == VmState::WaitingLayerTween) {
        if (!(m_waitingTweenBySlot ? m_uiLayerMgr.isTweenSlotActive(m_waitingLayerId) :
              m_uiLayerMgr.isLayerTweenActive(m_waitingLayerId))) {
            m_waitingLayerId = -1;
            m_vmState = VmState::Running;
            m_ip++;
        }
    }

    // Pause live dialogue while the player browses history or uses a popup.
    const bool dialoguePaused = m_textboxUI.isBacklogOpen() ||
        m_textboxUI.isReviewingHistory() || m_textboxUI.isPopupOpen();
    // S12 controls auto-mode waiting, not the typewriter animation.
    float charsPerSec = 50.0f;
    if (m_textboxUI.isSkipMode() || isCtrlHeld) {
        charsPerSec = 99999.0f;
    }

    if (m_vmState == VmState::WaitingDialogue && !dialoguePaused && !m_bgTransition.active && !m_dialogue.typewriterComplete) {
        if (isCtrlHeld || m_textboxUI.isSkipMode()) {
            m_dialogue.typewriterChars = static_cast<float>(m_dialogue.typewriterTotal);
            m_dialogue.typewriterComplete = true;
        } else {
            m_dialogue.typewriterChars += (deltaMs / 1000.0f) * charsPerSec;
            if (m_dialogue.typewriterChars >= static_cast<float>(m_dialogue.typewriterTotal)) {
                m_dialogue.typewriterChars = static_cast<float>(m_dialogue.typewriterTotal);
                m_dialogue.typewriterComplete = true;
            }
        }
    }

    if (m_vmState == VmState::WaitingDialogue && !dialoguePaused && m_dialogue.typewriterComplete) {
        if (isCtrlHeld) {
            m_skipTimerMs += dMs;
            if (m_skipTimerMs >= 30) {
                m_skipTimerMs = 0;
                if (m_engine) {
                    m_engine->getAudioManager().stopVoice();
                }
                advanceDialogue();
            }
        } else if (m_textboxUI.isSkipMode()) {
            m_skipTimerMs += dMs;
            if (m_skipTimerMs >= 60) {
                m_skipTimerMs = 0;
                advanceDialogue();
            }
        } else if (m_textboxUI.isAutoMode()) {
            bool voicePlaying = m_engine ? m_engine->getAudioManager().isVoicePlaying() : false;
            if (!voicePlaying) {
                m_autoTimerMs += dMs;
                const int64_t characterDelay = std::max(0, m_gameState.getR(12));
                const int64_t minimumDelay = std::max(0, m_gameState.getR(13));
                const uint64_t autoDelay = static_cast<uint64_t>(std::max(minimumDelay,
                    std::min<int64_t>(3600000, int64_t(m_dialogue.autoCharacters?m_dialogue.autoCharacters:m_dialogue.typewriterTotal) * characterDelay)));
                if (m_autoTimerMs >= static_cast<uint32_t>(autoDelay)) {
                    m_autoTimerMs = 0;
                    advanceDialogue();
                }
            } else {
                m_autoTimerMs = 0;
            }
        }
    }

    // Textbox alpha transition
    const int messageMode = m_gameState.getR(m_gameState.getR(15)+2);
    m_dialogue.textboxFadeMs = m_pendingMessageStyle>=0?m_messageStyleCloseMs:
        std::max(0,m_gameState.getR(m_dialogue.textboxVisible?21:22));
    float targetTbAlpha = (m_dialogue.textboxVisible && !m_bgTransition.active) ? 1.0f : 0.0f;
    if (messageMode == 0 || m_dialogue.textboxFadeMs == 0) m_dialogue.currentAlpha = targetTbAlpha;
    if (m_dialogue.currentAlpha < targetTbAlpha) {
        float speed = (m_dialogue.textboxFadeMs > 0) ? (deltaMs / static_cast<float>(m_dialogue.textboxFadeMs)) : 0.08f;
        m_dialogue.currentAlpha = std::min(targetTbAlpha, m_dialogue.currentAlpha + speed);
    } else if (m_dialogue.currentAlpha > targetTbAlpha) {
        float speed = (m_dialogue.textboxFadeMs > 0) ? (deltaMs / static_cast<float>(m_dialogue.textboxFadeMs)) : 0.08f;
        m_dialogue.currentAlpha = std::max(targetTbAlpha, m_dialogue.currentAlpha - speed);
    }

    // Timer delay countdown
    if (m_vmState == VmState::WaitingDelay) {
        if(m_scriptTimer.waiting){
            const Uint32 elapsed=scriptTicks()-m_scriptTimer.started;
            m_waitTimerMs=elapsed>=m_scriptTimer.deadline?0:int(m_scriptTimer.deadline-elapsed);
        }else m_waitTimerMs -= static_cast<int>(dMs);
        if (m_waitTimerMs <= 0) {
            finishDelay();
        }
    }

    // Run VM bytecode loop
    int maxSteps = 10000;
    while (m_vmState == VmState::Running && !m_saveLoadMenu.isOpen() && maxSteps-- > 0) {
#ifdef OPENEXHIBIT_DEBUG_BRIDGE
        if(m_ip==m_debugStop && m_currentScriptPath==m_debugScript){m_debugHit=true;break;}
#endif
        const auto started = SDL_GetTicks();
        const auto ip = m_ip;
        const int opcode = ip < m_script.size() ? m_script[ip].op : -1;
        stepInstruction();
        if (m_vmState == VmState::WaitingDialogue) prefetchNextPose();
        const auto elapsed = SDL_GetTicks() - started;
        if (elapsed >= 30)
            std::cerr << "[SlowOpcode] " << m_currentScriptPath << " ip=" << ip
                      << " opcode=" << std::hex << opcode << std::dec << " ms=" << elapsed << '\n';
    }
}

bool ScriptVM::advanceDeltaSequence(int slot){
    auto it=m_animations.find(slot);
    if(it==m_animations.end() || !it->second.anim || it->second.queue.empty())return false;
    auto& entry=it->second;
    auto next=std::move(entry.queue.front());entry.queue.erase(entry.queue.begin());
    next.anim->inheritPresentation(*entry.anim);
    entry.streamTag=next.animId;entry.animId=next.animId;entry.anim=std::move(next.anim);
    return true;
}

void ScriptVM::beginDeltaSequenceTransition(int slot,int from,int to){
    m_deltaSequenceSlot=slot;m_deltaSequenceFrom=from;m_deltaSequenceTo=to;m_deltaSequenceRequested=false;
    m_vmState=VmState::WaitingDeltaSequence;updateDeltaSequenceTransition(false);
}

void ScriptVM::updateDeltaSequenceTransition(bool skip){
    // Original startNotify waits on stream identifiers, then nextRequest exits a loop at its boundary.
    auto it=m_animations.find(m_deltaSequenceSlot);
    if(it==m_animations.end() || !it->second.anim || !it->second.started){
        m_deltaSequenceSlot=-1;m_vmState=VmState::Running;return;
    }
    auto& entry=it->second;
    for(size_t budget=entry.queue.size()+2;budget--;){
        const bool ended=entry.anim->isCompleted()&&entry.queue.empty();
        if(!m_deltaSequenceRequested && (entry.streamTag==m_deltaSequenceFrom||ended)){
            entry.anim->requestNext();m_deltaSequenceRequested=true;
        }
        if(m_deltaSequenceRequested && (m_deltaSequenceTo<0||entry.streamTag==m_deltaSequenceTo||ended)){
            m_deltaSequenceSlot=-1;m_vmState=VmState::Running;return;
        }
        if(!skip)return;
        entry.anim->finishPlayback();
        if(!advanceDeltaSequence(m_deltaSequenceSlot)){
            m_deltaSequenceSlot=-1;m_vmState=VmState::Running;return;
        }
    }
}

void ScriptVM::prepareDeltaSequence(int slot,const std::vector<int>& args,size_t first,bool append,bool deduplicate){
    auto it=m_animations.find(slot);
    if(it==m_animations.end()||!it->second.anim)return;
    std::vector<std::pair<int,int>> resources;
    for(size_t i=first;i<args.size()&&i<first+12;i+=2){
        if(args[i]<0)break;
        if(i+1>=args.size())throw std::runtime_error("Incomplete DLT queue pair");
        if(args[i+1]==0||args[i+1]<-1)throw std::runtime_error("Invalid queued DLT interval");
        resources.emplace_back(args[i],args[i+1]);
    }
    auto& entry=it->second;
    const int tail=resources.empty()?args[first]:resources.back().first;
    if(append&&deduplicate&&tail==entry.tailTag)return;
    if(entry.queue.size()+resources.size()>256)throw std::runtime_error("DLT queue limit exceeded");
    std::vector<QueuedDelta> staged;
    for(const auto& [id,interval]:resources){
        auto path=findDltPath(id);auto anim=std::make_unique<DeltaAnimation>();
        if(path.empty()||!anim->loadFromFile(path)||!anim->createTexture(m_engine->getRenderer()))
            throw std::runtime_error("Cannot queue DLT "+std::to_string(id));
        if(interval>0)anim->setFrameDelay(uint32_t(interval));
        staged.push_back({id,std::move(anim)});
    }
    const int previousTail=entry.tailTag;
    for(auto& next:staged)entry.queue.push_back(std::move(next));
    entry.tailTag=tail;
    if(append)beginDeltaSequenceTransition(slot,previousTail,args[first]);
}

void ScriptVM::exitDeltaAnimation(int slot, uint32_t fade) {
    auto it=m_animations.find(slot);
    if(it==m_animations.end() || !it->second.anim) return;
    if(!it->second.started){m_animations.erase(it);return;}
    // Original: layer<0 has no hide/fade; -1 keeps the last surface intact.
    if(it->second.layerId>=0 && fade!=UINT32_MAX){
        if(fade==0){m_uiLayerMgr.setLayerCoverage(it->second.layerId,0);m_animations.erase(it);return;}
        // tmFadeEngine blocks while the registered stream keeps advancing.
        it->second.anim->startFadeOut(fade);
    }else {it->second.queue.clear();it->second.anim->stopPlayback();}
    // Keys >=3 retain stopped surfaces; only 0..2 are addressable logical slots.
    int surfaceKey=3; while(m_animations.count(surfaceKey)) ++surfaceKey;
    auto node=m_animations.extract(it); node.key()=surfaceKey; m_animations.insert(std::move(node));
    if(fade!=UINT32_MAX && fade>0 && m_animations.at(surfaceKey).layerId>=0){
        m_waitingDeltaSlot=surfaceKey; m_vmState=VmState::WaitingDeltaFade;
    }
}


} // namespace OpenEXhibit
