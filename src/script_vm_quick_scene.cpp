#include "script_vm.h"
#include "engine.h"
#include "engine_config.h"
#include <algorithm>
#include <stdexcept>
namespace OpenEXhibit {
QuickSceneState ScriptVM::captureQuickScene() const {
    if(m_vmState!=VmState::WaitingDialogue&&m_vmState!=VmState::WaitingMenu&&m_vmState!=VmState::WaitingQuestion)throw std::runtime_error("Save at dialogue or a choice after a blocking effect finishes");
    if(m_videoPlayer.isPlaying()||m_fader.state!=Fader::State::None||m_screenFlash.active||(m_engine&&m_engine->getAudioManager().hasScriptVolumeFades()))throw std::runtime_error("Finish video/audio/fader transition before saving");
    for(const auto& [id,c]:m_charMgr.getActiveCharacters())if(c.isMovingSlot||c.isMovingOffset||c.isFading||c.isEmoting||c.isCrossfading)throw std::runtime_error("Finish character transition before saving");
    if(m_sceneExit.active||m_textboxUI.isQuitConfirmationOpen())throw std::runtime_error("Finish the active scene exit/dialog before Quick Save");
    for(const auto& [slot,programs]:m_uiLayerMgr.motionSnapshot())for(const auto& program:programs)
        if(program.layerId < -1)throw std::runtime_error("Finish viewport movement before Quick Save");
    if(m_sceneSnapshotPending)throw std::runtime_error("Viewport backup is pending; finish its transition before Quick Save");
    if(m_backgroundWait.active)throw std::runtime_error("Finish background draw before Quick Save");
    if(m_layerDraw.active)throw std::runtime_error("Wait for drawLayer before Quick Save");
    if(m_drawZoom.active||m_bgTransition.active)throw std::runtime_error("Finish Weather/Draw/DrawZoom before Quick Save");
    QuickSceneState s;auto& v=s.visual;v.dialogDefinitions=m_textboxUI.dialogDefinitions();v.preparedCharacters=m_preparedCharacterMoves;v.script=m_currentScriptPath;v.ip=m_ip;v.background=m_currentBgId;
    v.nativeBackgrounds=m_nativeBackgrounds;
    if(EngineConfig::instance().clearCS())v.filters=captureFilters();
    for(const auto& [id,c]:m_charMgr.stillCharacters())v.stillCharacters.push_back(c);
    v.customCamera=m_camera.hasCustomViewport();v.camera=m_camera.getCurrent();
    v.blockId=m_originalBlockId;v.scriptBlockCounter=m_scriptBlockCounter;
    v.checkpointValid=m_originalCheckpointValid;if(v.checkpointValid)v.checkpoint=m_originalCheckpoint;
    v.callstack.assign(m_callstack.begin(),m_callstack.end());v.callBlockCounters=m_callBlockCounters;
    v.strings=m_gameState.textSnapshot();
    if (m_vmState == VmState::WaitingQuestion) {
        v.question = true;
        v.questionRegister = m_questionResultRegister;
        v.options = m_textboxUI.questionOptions();
    }
    if(m_vmState==VmState::WaitingMenu){
        s.waitingMenu=true;s.menuGroup=m_uiLayerMgr.selectGroup();s.menuResultRegister=m_menuTargetReg;
        if(s.menuGroup<0||s.menuGroup>=8||s.menuResultRegister < -1||
           (s.menuResultRegister>=0&&size_t(s.menuResultRegister)>=m_gameState.storySnapshot().size()))
            throw std::runtime_error("Invalid quick menu wait");
    }
    if(m_engine){v.nativeSoundKnown=true;v.nativeSound=m_engine->getAudioManager().nativeSound();v.bgmVolume=m_engine->getAudioManager().getTrackVolume();v.bgmLoop=m_engine->getAudioManager().isBgmLooping();}
    for(const auto& p:m_charMgr.getActiveCharacters())v.characters.push_back(p.second);
    for(const auto& p:m_uiLayerMgr.layers())v.layers.push_back(p.second);
    s.stillActive=m_stillWork.active;s.stillBackground=m_stillWork.background;s.stillLayers=m_stillWork.layers;
    s.stillCustomCamera=m_stillWork.camera.hasCustomViewport();s.stillCamera=m_stillWork.camera.getCurrent();
    s.handycam=m_handycam.state;s.handycamHistory=m_handycamHistory;s.handycamLastRect=m_handycamLastRect;s.handycamHistoryElapsed=m_handycamHistoryElapsed;
    s.hasCameraPhase=true;s.cameraPhase=m_camera.snapshot();s.sceneOffsetX=m_sceneOffsetX;s.sceneOffsetY=m_sceneOffsetY;
    s.fullDialogue=m_dialogue.fullText;s.dialoguePage=uint32_t(m_dialogue.page);
    for(size_t i=0;i<2;++i){const auto& slot=m_panorama.slots[i];auto& out=s.weather[i];out.running=slot.running;out.exiting=slot.exiting;out.remaining=slot.remaining;
        for(const auto& e:slot.entries)out.entries.push_back({e.layer,e.dx,e.dy,e.coverage,e.interval,e.x,e.y,e.elapsed,e.source});}

    std::set<int> ids{m_currentBgId};if(s.handycam.active){ids.insert(s.handycam.sourceId);ids.insert(s.handycam.blendFromId); }if(s.stillActive)ids.insert(s.stillBackground);
    for(int id:ids)if(m_stillTextureIds.count(id)){
        const auto it=m_bgImageCache.find(id);if(it==m_bgImageCache.end())throw std::runtime_error("Missing Still pixels for quick save");s.images[id]=it->second;
    }
    for(const auto& [key,entry]:m_animations)if(entry.anim){
        QuickDeltaState a;a.key=key;a.animId=entry.animId;a.layerId=entry.layerId;a.x=entry.x;a.y=entry.y;
        a.started=entry.started;a.streamTag=entry.streamTag;a.tailTag=entry.tailTag;
        for(const auto& q:entry.queue)if(q.anim)a.queue.push_back({q.animId,q.anim->snapshot()});
        a.animation=entry.anim->snapshot();s.animations.push_back(std::move(a));
    }
    s.fades=m_uiLayerMgr.fadeSnapshot();s.blinks=m_uiLayerMgr.blinkSnapshot();s.motions=m_uiLayerMgr.motionSnapshot();return s;
}

std::map<int,ScriptVM::AnimSlot> ScriptVM::stageQuickAnimations(const QuickSceneState& s){
    TextboxUI dialogValidation;
    if(!s.visual.dialogDefinitions.empty()&&!dialogValidation.restoreDialogDefinitions(s.visual.dialogDefinitions))throw std::runtime_error("Invalid saved dialog registry");
    std::map<int,AnimSlot> staged;
    if(!m_engine)throw std::runtime_error("No renderer for quick DLT");
    if(s.handycam.active)for(int id:{s.handycam.sourceId,s.handycam.blendFromId}){
        if(id<0||s.images.count(id))continue;
        if(!getBgTexture(id,m_engine->getRenderer()))throw std::runtime_error("Saved Handycam image missing");
    }
    for(const auto& a:s.animations){
        AnimSlot entry;entry.animId=a.animId;entry.layerId=a.layerId;entry.x=a.x;entry.y=a.y;
        entry.started=a.started;entry.streamTag=a.streamTag;entry.tailTag=a.tailTag;
        for(const auto& q:a.queue){
            QueuedDelta next;next.animId=q.animId;next.anim=std::make_unique<DeltaAnimation>();
            if(!next.anim->restoreSnapshot(q.animation,m_engine->getRenderer()))throw std::runtime_error("Cannot restore queued DLT: "+q.animation.path);
            entry.queue.push_back(std::move(next));
        }
        entry.anim=std::make_unique<DeltaAnimation>();
        if(!entry.anim->restoreSnapshot(a.animation,m_engine->getRenderer()))
            throw std::runtime_error("Saved DLT resource changed or cannot be restored: "+a.animation.path);
        staged.emplace(a.key,std::move(entry));
    }
    return staged;
}

void ScriptVM::restoreQuickScene(const QuickSceneState& s){
    if(!m_engine)throw std::runtime_error("No renderer for quick scene");
    for(const auto& l:s.visual.layers){
        if(l.surface.pixels.empty()&&!l.texturePath.empty()&&resolvePath(l.texturePath).empty())throw std::runtime_error("Saved quick layer texture not found");
        for(const auto& b:l.buttons)if(!b.texturePath.empty()&&resolvePath(b.texturePath).empty())throw std::runtime_error("Saved quick button texture not found");
    }
    std::array<Panorama::Slot,2> weather;
    for(size_t i=0;i<2;++i){const auto& saved=s.weather[i];auto& slot=weather[i];slot.running=saved.running;slot.exiting=saved.exiting;slot.remaining=saved.remaining;
        for(const auto& e:saved.entries){Panorama::Entry entry;entry.layer=e.layer;entry.dx=e.dx;entry.dy=e.dy;entry.coverage=e.coverage;entry.interval=e.interval;entry.x=e.x;entry.y=e.y;entry.elapsed=e.elapsed;entry.source=e.source;
            entry.texture={GyuLoader::createTexture(m_engine->getRenderer(),entry.source),SDL_DestroyTexture};if(!entry.texture)throw std::runtime_error("Cannot restore Weather texture");slot.entries.push_back(std::move(entry));}}
    std::shared_ptr<SDL_Texture> historyTexture;
    if(!s.handycamHistory.pixels.empty()){historyTexture={GyuLoader::createTexture(m_engine->getRenderer(),s.handycamHistory),SDL_DestroyTexture};if(!historyTexture)throw std::runtime_error("Cannot restore Handycam history");}
    std::vector<std::pair<int,SDL_Texture*>> staged;
    try {
        for(const auto& [id,img]:s.images){auto* tex=GyuLoader::createTexture(m_engine->getRenderer(),img);if(!tex)throw std::runtime_error("Cannot restore Still texture");SDL_SetTextureBlendMode(tex,SDL_BLENDMODE_NONE);staged.emplace_back(id,tex);}
    }catch(...){for(const auto& p:staged)SDL_DestroyTexture(p.second);throw;}
    for(const auto& [id,texture]:staged){
        if(const auto it=m_bgCache.find(id);it!=m_bgCache.end())SDL_DestroyTexture(it->second);
        m_bgCache[id]=texture;m_bgImageCache[id]=s.images.at(id);m_stillTextureIds.insert(id);m_nextStillTextureId=std::max(m_nextStillTextureId,id+1);
    }
    m_handycam.state=s.handycam;m_handycamHistory=s.handycamHistory;m_handycamTexture=std::move(historyTexture);m_handycamLastRect=s.handycamLastRect;m_handycamHistoryElapsed=s.handycamHistoryElapsed;
    m_panorama.slots=std::move(weather);m_panorama.active=m_panorama.slots[0].running||m_panorama.slots[1].running;
    m_sceneOffsetX=s.sceneOffsetX;m_sceneOffsetY=s.sceneOffsetY;
    m_currentBgId=s.visual.background;m_camera.reset();if(s.visual.customCamera)m_camera.setViewport(s.visual.camera.x,s.visual.camera.y,s.visual.camera.w,s.visual.camera.h);
    m_charMgr.restoreStableCharacters(s.visual.characters);
    m_charMgr.restoreStillCharacters(s.visual.stillCharacters);
    m_nativeBackgrounds=s.visual.nativeBackgrounds;
    m_uiLayerMgr.restoreStableLayers(s.visual.layers,m_engine->getRenderer());
    m_uiLayerMgr.restoreScenePrograms(s.blinks,s.motions,s.fades);
    for(auto& slot:m_panorama.slots)for(auto& e:slot.entries)if(const auto* layer=m_uiLayerMgr.getLayer(e.layer))e.generation=layer->generation;
    if(s.hasCameraPhase)m_camera.restore(s.cameraPhase);
    m_preparedCharacterMoves=s.visual.preparedCharacters;
    m_stillWork={};m_stillWork.active=s.stillActive;m_stillWork.background=s.stillBackground;m_stillWork.layers=s.stillLayers;
    if(s.stillCustomCamera)m_stillWork.camera.setViewport(s.stillCamera.x,s.stillCamera.y,s.stillCamera.w,s.stillCamera.h);
    m_callstack.assign(s.visual.callstack.begin(),s.visual.callstack.end());m_callBlockCounters=s.visual.callBlockCounters;
    m_scriptBlockCounter=s.visual.scriptBlockCounter;m_originalBlockId=s.visual.blockId;
    m_originalCheckpointValid=s.visual.checkpointValid;if(m_originalCheckpointValid)m_originalCheckpoint=s.visual.checkpoint;
    if(!m_gameState.restoreText(s.visual.strings))throw std::runtime_error("Quick text register layout changed");
    m_lastShownLocation=s.visual.strings.size()>1?s.visual.strings[1]:"";
    if(!s.visual.dialogDefinitions.empty()&&!m_textboxUI.restoreDialogDefinitions(s.visual.dialogDefinitions))throw std::runtime_error("Invalid saved dialog registry");
    pruneStillTextures();
}
}
