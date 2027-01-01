#include "script_vm.h"
#include "script_vm_internal.h"
#include "engine.h"
#include "project_paths.h"
#include "engine_config.h"
#include "save_storage.h"
#include "enhanced_save.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <optional>
#include <stdexcept>

namespace OpenEXhibit {
namespace fs=std::filesystem;
namespace {
std::string bare(const std::string& value){return value.substr(0,value.find('\0'));}
int blockIndex(const RldScript& script,int wanted) {
    int id=0;
    for(size_t i=0;i<script.size();++i){
        const auto& op=script[i];
        if(op.op==5){
            const int declared=op.parameterVersion && !op.strs.empty()?std::stoi(op.strs[0]):op.args.at(0);
            id=declared==-1?id+1:declared;
            if(id==wanted)return int(i);
        }else if(op.op==0x2f&&!op.args.empty()&&op.args[0]==wanted)return int(i);
    }
    return wanted==0?0:-1;
}
OriginalSaveDatabase writableIndex(const std::string& folder,const std::string& name,int count,bool native) {
    auto db=OriginalSaveDatabase::read((utf8Path(folder)/name).u8string(),size_t(count));
    if(db.state==OriginalSaveDatabase::State::Invalid)throw std::runtime_error("Invalid save database: "+db.error);
    if(db.state==OriginalSaveDatabase::State::Missing){
        const std::string prefix=name=="adb"?"a":"u";
        if(native)for(int i=0;i<count;++i)if(fs::exists(utf8Path(folder)/(prefix+std::to_string(i))))
            throw std::runtime_error("Save database is missing but snapshot files exist");
        db.state=OriginalSaveDatabase::State::Ready;db.entries.resize(size_t(count));
    }
    return db;
}
std::vector<uint8_t> systemRegisterUpdate(const GameState& state,size_t index,int32_t value) {
    const auto& cfg=EngineConfig::instance();
    const auto path=cfg.getUserPath(cfg.className+".system.dat");
    std::vector<uint8_t> bytes;
    auto number=[&](uint32_t n){for(int i=0;i<4;++i)bytes.push_back(uint8_t(n>>(8*i)));};
    if(fs::exists(utf8Path(path))) {
        bytes=readSaveBytes(path);
        if(bytes.size()<14||std::string(bytes.begin()+4,bytes.begin()+10)!=std::string("FCReg\0",6)||
           bytes[0]!=6||bytes[1]||bytes[2]||bytes[3])
            throw std::runtime_error("Unsupported system register file");
        const uint32_t count=uint32_t(bytes[10])|(uint32_t(bytes[11])<<8)|(uint32_t(bytes[12])<<16)|(uint32_t(bytes[13])<<24);
        if(index>=count||uint64_t(count)*4+14!=bytes.size())throw std::runtime_error("Invalid system register file length");
    } else {
        number(6);bytes.insert(bytes.end(),{'F','C','R','e','g',0});
        const auto& registers=state.getAllRegisters();
        if(index>=registers.size())throw std::runtime_error("System register out of range");
        number(uint32_t(registers.size()));for(auto n:registers)number(uint32_t(n));
    }
    // Patch only the ring cursor, preserving all other original system data.
    for(int i=0;i<4;++i)bytes[14+index*4+i]=uint8_t(uint32_t(value)>>(8*i));
    return bytes;
}
}

std::string ScriptVM::enhancedSaveFolder() const {
    return (utf8Path(EngineConfig::instance().userFolder)/"openexhibit"/"saves").u8string();
}
void ScriptVM::persistSaveSelection(int slot,bool enhanced) {
    try {
        const auto& cfg=EngineConfig::instance();std::vector<uint8_t> bytes;std::string error;
        auto number=[&](uint32_t n){for(int i=0;i<4;++i)bytes.push_back(uint8_t(n>>(8*i)));};
        if(enhanced){number(uint32_t(slot));m_enhancedLastSlot=slot;
            if(!commitSaveIndex(enhancedSaveFolder(),"last-slot",bytes,error))throw std::runtime_error(error);
        }else{
            m_gameState.setR(5,slot);
            const std::string name=cfg.className+".system.dat";
            if(fs::exists(utf8Path(cfg.getUserPath(name)))){
                bytes=readSaveBytes(cfg.getUserPath(name));
                if(bytes.size()<38||std::string(bytes.begin()+4,bytes.begin()+10)!=std::string("FCReg\0",6))throw std::runtime_error("Unsupported system register file");
                const uint32_t count=uint32_t(bytes[10])|(uint32_t(bytes[11])<<8)|(uint32_t(bytes[12])<<16)|(uint32_t(bytes[13])<<24);
                if(count<=5||uint64_t(count)*4+14!=bytes.size())throw std::runtime_error("Invalid system register file length");
                for(int i=0;i<4;++i)bytes[14+5*4+i]=uint8_t(uint32_t(slot)>>(8*i));
            }else{
                number(6);bytes.insert(bytes.end(),{'F','C','R','e','g',0});
                const auto& registers=m_gameState.getAllRegisters();number(uint32_t(registers.size()));for(auto n:registers)number(uint32_t(n));
            }
            if(!commitSaveIndex(cfg.userFolder,name,bytes,error))throw std::runtime_error(error);
        }
    }catch(const std::exception& error){std::cerr<<"[SaveSelection] "<<error.what()<<'\n';}
}

void ScriptVM::captureOriginalCheckpoint() {
    m_originalCheckpointValid=false;
    if(m_originalBlockId<=0)return;
    OriginalSaveSnapshot saved;
    std::string error;
    if(buildOriginalSnapshot(m_originalBlockId,saved,error)) {
        m_originalCheckpoint=std::move(saved);m_originalCheckpointValid=true;
    } else std::cerr<<"[OriginalSave] Cannot capture block: "<<error<<'\n';
}

bool ScriptVM::buildOriginalSnapshot(int restoreBlock,OriginalSaveSnapshot& saved,std::string& error) {
    for(const auto& [id,layer]:m_uiLayerMgr.layers())if(layer.surfaceModified&&layer.visible&&!layer.stillHidden&&layer.alpha>0) {
        error="Native save cannot represent modified layer pixels; use Quick/Enhanced";return false;
    }
    for(const auto& [slot,entry]:m_animations)if(entry.anim&&(entry.anim->isPaused()||entry.anim->pausePending())){error="Native save cannot represent paused DLT; use Quick/Enhanced";return false;}
    const auto& config=EngineConfig::instance();
    if(config.storyRegisterCount<(config.clearCS()?140:78)||config.textRegisterCount<(config.clearCS()?9:3)||restoreBlock<0) {
        error="Unsupported original register layout or block";return false;
    }
    saved={};
    saved.registers=m_gameState.storySnapshot();
    saved.strings.resize(config.textRegisterCount,std::string(1,0));
    try {
        const auto& texts=m_gameState.textSnapshot();
        for(size_t i=0;i<texts.size();++i)saved.strings[i]=saveTextToCp932(texts[i]);
        saved.strings[2]=saveTextToCp932("rld/"+utf8Path(m_currentScriptPath).filename().u8string());
        saved.module=saveTextToCp932(config.scenarioModule);saved.engine=std::string("ExHIBIT\0",8);saved.mediaName=std::string(1,0);
        auto& r=saved.registers;r[2]=restoreBlock;
        r[4]=(r[4]&~3)|(m_dialogue.textboxVisible?1:0)|(m_textboxUI.areControlsVisible()?2:0);
        std::fill(r.begin()+10,r.begin()+22,0);
        std::fill(r.begin()+61,r.begin()+77,0);
        NativeBackgroundInfo background{m_currentBgId,m_camera.hasCustomViewport(),m_camera.getCurrent()};
        if(const auto source=m_nativeBackgrounds.find(m_currentBgId);source!=m_nativeBackgrounds.end())background=source->second;
        else if(m_stillTextureIds.count(m_currentBgId))throw std::runtime_error("Missing native background provenance in older quick save");
        r[10]=background.resource==-1?0:background.resource;
        const auto camera=background.camera;
        if(background.customCamera) {r[12]=int(camera.x);r[13]=int(camera.y);r[14]=int(camera.w);r[15]=int(camera.h);}
        r[18]=r[19]=-1;
        r[21]=int32_t((uint32_t(config.viewHeight)<<16)|uint32_t(config.viewWidth));
        const int base=config.nativeActorBase(),capacity=config.nativeActorCount();
        std::fill_n(r.begin()+base,capacity*8,-1);
        const auto characters=m_charMgr.nativeCharacters();
        if(characters.size()>size_t(capacity))throw std::runtime_error("Too many native characters");
        std::ostringstream positions;
        positions<<"0;"<<characters.size();
        int at=base;std::set<int> allocations;
        for(const auto& c:characters){
            if(c.drawSlot<0||c.drawSlot>=capacity||!allocations.insert(c.drawSlot).second)
                throw std::runtime_error("Invalid native character allocation");
            r[at]=c.charId;r[at+1]=c.poseId;r[at+2]=c.faceId;r[at+3]=c.slot;
            r[at+4]=c.effectKind;r[at+5]=c.effectValue;r[at+6]=c.drawSlot;r[at+7]=-1;at+=8;
            if(config.clearCS()){
                const auto& actors=m_charMgr.getActiveCharacters();
                const auto actor=actors.find(c.charId);
                positions<<';'<<c.charId;
                if(actor!=actors.end()){
                    const auto& a=actor->second;
                    positions<<','<<a.enterOffsetX<<','<<a.enterOffsetY<<','<<a.focusX<<','<<a.focusY;
                }else positions<<",0,0,-12345,-12345";
            }
        }
        if(config.clearCS()){
            const auto f=captureFilters();
            const auto& v=f.view.current;
            const auto pack=[](int hi,int lo){return int32_t((uint32_t(hi)<<16)|uint16_t(lo));};
            r[7]=f.view.custom?pack(int(v.x),int(v.y)):0;
            r[8]=f.view.custom?pack(int(v.w),int(v.h)):pack(config.viewWidth,config.viewHeight);
            r[9]=f.layer;
            saved.strings[3]=saveTextToCp932(f.masks);
            saved.strings[4]=saveTextToCp932(f.strength?"0,"+std::to_string(f.color)+","+std::to_string(f.strength):"");
            // ClearCS has no B3-B7/BA/BB camera commands. T5 is separate
            // from both the background and the 86 viewport.
            // Encoded strings include a trailing NUL, even for an empty T5.
            if(bare(saved.strings[5]).empty())saved.strings[5]=saveTextToCp932("8,-1;;;;;;;;");
            saved.strings[8]=saveTextToCp932(positions.str());
            r[78]=0; // cmdSetMessageFrame uses the default layer group.
        }
        // Last packed kernel register has only one real coefficient (25 total).
        // Original's upper three bytes read past GraphicsInfo into its Still backup.
        r[28]&=0xff;
        r[62]=r[65]=r[68]=-1;
        r[77]=m_textboxUI.currentStyleId();
        if(m_engine){const auto& sound=m_engine->getAudioManager().nativeSound();std::copy(sound.begin(),sound.end(),r.begin()+61);}
        error.clear();return true;
    }catch(const std::exception& e){error=e.what();return false;}
}

bool ScriptVM::saveOriginalAutoSlot(const std::string* memo,std::string& error) {
    try {
        const auto& config=EngineConfig::instance();
        if(config.autoSaveCount<=0){error.clear();return true;}
        if(!m_callstack.empty())throw std::runtime_error("Autosave in a subroutine is unsupported");
        if(m_videoPlayer.isPlaying()||m_handycam.state.active||m_panorama.present()||!m_animations.empty()||
           m_backgroundWait.active||m_bgTransition.active||m_drawZoom.active||m_camera.isMoving()||m_camera.isShaking()||
           m_fader.state!=Fader::State::None||(m_engine&&m_engine->getAudioManager().hasScriptVolumeFades()))
            throw std::runtime_error("Autosave with active media or scene transition is unsupported");
        if(!recoverSaveTransaction(config.userFolder,error))return false;
        int slot=m_gameState.getR(7);
        if(slot<0||slot>=config.autoSaveCount)slot=0;
        const int next=(slot+1)%config.autoSaveCount;
        OriginalSaveSnapshot saved;
        // Autosave is a running script command, not a dialogue-menu action.
        // Build a current native snapshot without requiring WaitingDialogue or
        // overwriting the ordinary-save checkpoint. Block0 means script start.
        if(!buildOriginalSnapshot(m_originalBlockId,saved,error))return false;
        auto db=writableIndex(config.userFolder,"adb",config.autoSaveCount,true);
        auto& entry=db.entries[size_t(slot)];
        entry.timeKey=currentSaveTimeKey();
        entry.memoBytes=saveTextToCp932(memo?*memo:m_gameState.getText(1));
        const auto system=systemRegisterUpdate(m_gameState,7,next);
        if(!commitSaveFiles(config.userFolder,"a"+std::to_string(slot),saved.serialize(),"adb",db.serialize(),error,
                            config.className+".system.dat",system))return false;
        m_gameState.setR(7,next);
        refreshSaveMetadata();
        std::cout<<"[AutoSave] Saved a"<<slot<<" block="<<m_originalBlockId
                 <<" next="<<next<<" script="<<m_currentScriptPath<<'\n';
        error.clear();return true;
    }catch(const std::exception& e){error=e.what();return false;}
}

bool ScriptVM::loadOriginalSlot(OriginalSaveKind kind,int slot,std::string& error) {
    try{
        const auto& config=EngineConfig::instance();
        const int count=kind==OriginalSaveKind::User?config.userSaveCount:kind==OriginalSaveKind::Auto?config.autoSaveCount:0;
        if(slot<0||slot>=count)throw std::runtime_error("Invalid original slot");
        const auto* entry=m_originalSaves.entry(kind,size_t(slot));
        if(!entry||!entry->occupied()||!entry->snapshotPresent)throw std::runtime_error("Save data is unavailable");
        const auto name=std::string(kind==OriginalSaveKind::Auto?"a":"u")+std::to_string(slot);
        OriginalSaveSnapshot saved;
        if(!OriginalSaveSnapshot::read((utf8Path(config.userFolder)/name).u8string(),saved,error))return false;
        if(saved.registers.size()!=size_t(config.storyRegisterCount)||saved.strings.size()!=size_t(config.textRegisterCount)||saved.registers.size()<(config.clearCS()?140u:78u)||saved.strings.size()<(config.clearCS()?9u:3u))
            throw std::runtime_error("Original save register layout does not match this game");
        if(bare(saved.engine)!="ExHIBIT"||bare(saved.module)!=config.scenarioModule||saved.mediaActive)
            throw std::runtime_error("Unsupported original save profile or active external media");
        const std::string scriptName=bare(saved.strings[2]);
        const fs::path relative(scriptName);
        if(relative.is_absolute()||scriptName.find("..")!=std::string::npos)throw std::runtime_error("Invalid saved scenario path");
        std::string path=scriptName;std::replace(path.begin(),path.end(),'\\','/');
        RldScript script;
        if(!script.loadFromFile(resolvePath(path)))throw std::runtime_error("Saved scenario not found");
        const int block=blockIndex(script,saved.registers[2]);
        if(block<0||blockIndex(script,999999)>=0||!m_textboxUI.hasStyle(saved.registers[77]))throw std::runtime_error("Unsupported restore block or textbox style");
        std::vector<std::string> text;
        for(const auto& item:saved.strings)text.push_back(saveTextToUtf8(item));
        const auto& r=saved.registers;
        SceneFilters filters;
        std::map<int,std::array<int,4>> positions;
        const int base=config.nativeActorBase(),capacity=config.nativeActorCount();
        if(config.clearCS()){
            filters.known=true;filters.masks=text[3];filters.layer=r[9];
            const int x=int16_t(uint32_t(r[7])>>16),y=int16_t(r[7]);
            const int w=uint32_t(r[8])>>16,h=uint16_t(r[8]);
            if(w && h && (x||y||w!=config.viewWidth||h!=config.viewHeight)){
                filters.view.custom=true;
                filters.view.current={float(x),float(y),float(w),float(h)};
            }
            if(!text[4].empty()){
                const auto fields=vm_detail::definitionFields(text[4]);
                if(fields.size()!=3||fields[0]!="0")throw std::runtime_error("Unsupported native color filter");
                filters.color=std::stoi(fields[1]);filters.strength=std::stoi(fields[2]);
                if(filters.strength<1||filters.strength>256)throw std::runtime_error("Invalid native filter strength");
            }
            std::istringstream input(text[8]);
            std::string row;
            if(std::getline(input,row,';') && row=="0" && std::getline(input,row,';')){
                const int count=std::stoi(row);
                if(count<0||count>capacity)throw std::runtime_error("Invalid saved position count");
                for(int i=0;i<count;++i){
                    if(!std::getline(input,row,';'))throw std::runtime_error("Missing saved position");
                    const auto fields=vm_detail::definitionFields(row);
                    if(fields.size()!=5)throw std::runtime_error("Invalid saved position");
                    const int id=std::stoi(fields[0]);
                    if(id<0 || positions.count(id))throw std::runtime_error("Invalid saved actor position ID");
                    positions[id]={std::stoi(fields[1]),std::stoi(fields[2]),std::stoi(fields[3]),std::stoi(fields[4])};
                }
            }
        }
        std::set<int> savedCharacters,savedAllocations;
        for(int i=0;i<capacity;++i){const int at=base+i*8;if(r[at]<0)continue;
            if(r[at+6]<0||r[at+6]>=capacity||!savedCharacters.insert(r[at]).second||!savedAllocations.insert(r[at+6]).second)
                throw std::runtime_error("Invalid saved character allocation");
        }
        if(r[10]>=0x70000000)throw std::runtime_error("Internal texture ID is not an original background resource");
        if(r[10]>0){
            if(!getBgTexture(r[10],m_engine->getRenderer()))throw std::runtime_error("Saved background is missing");
        }
        auto masks=stageMasks(filters);
        // Validation finished before replacing the running scenario.
        if(!loadScript(path))throw std::runtime_error("Cannot load saved scenario");
        resetTransientSceneForLoad();
        m_gameState.restoreStory(saved.registers);m_gameState.restoreText(text);
        if(m_textboxUI.selectStyle(r[77])<0)throw std::runtime_error("Cannot restore textbox style");
        m_gameState.setScriptR(3,r[2]);m_gameState.flushScriptRegisters();
        m_currentBgId=r[10]==0?-1:r[10];m_camera.reset();
        if(r[14]>0&&r[15]>0)m_camera.setViewport(float(r[12]),float(r[13]),float(r[14]),float(r[15]));
        m_bgTransition.cleanup();m_bgTransition.active=false;m_fader.state=Fader::State::None;
        m_uiLayerMgr.stopBlink(0,false);m_uiLayerMgr.stopBlink(1,false);
        for(int slot=0;slot<10;++slot)m_uiLayerMgr.exitFadeGroup(slot,false);
        m_stillWork={};m_handycam.clear();m_animations.clear();m_screenFlash={};m_drawZoom={};m_locationBadge.active=false;
        if(m_sceneSnapshot){SDL_DestroyTexture(m_sceneSnapshot);m_sceneSnapshot=nullptr;}m_sceneSnapshotPending=false;
        m_charMgr.clearAll();
        for(int i=0;i<capacity;++i){const int at=base+i*8;if(r[at]<0)continue;
            const auto pos=positions.find(r[at]);
            const auto p=pos==positions.end()?std::array<int,4>{0,0,-12345,-12345}:pos->second;
            m_charMgr.enterCharacter({r[at],r[at+1],r[at+2],r[at+3],255,r[at+6],8,r[at+4],r[at+5],p[0],p[1]},0,0);
            m_charMgr.setFocus(r[at],p[2],p[3]);
        }
        std::array<int32_t,12> sound;std::copy(r.begin()+61,r.begin()+73,sound.begin());
        m_engine->getAudioManager().restoreNativeSound(sound);
        m_scriptBlockCounter=r[2];m_originalBlockId=r[2];m_originalCheckpoint=saved;m_originalCheckpointValid=true;
        m_ip=r[2]==0?0:size_t(block+1);applyFilters(filters,true,std::move(masks));m_vmState=VmState::Running;
        m_dialogue.textboxVisible=(r[4]&1)!=0;m_dialogue.currentAlpha=m_dialogue.textboxVisible?1.0f:0.0f;
        m_textboxUI.restoreControlsDepth((r[4]&2)?0:1);
        m_lastShownLocation=text[1];m_textboxUI.setHidden(false);m_textboxUI.setAutoMode(false);m_textboxUI.setSkipMode(false);
        m_textboxUI.closePopup();m_textboxUI.closeBacklog();m_textboxUI.closeQuestion();
        persistSaveSelection(kind==OriginalSaveKind::User?slot:config.userSaveCount+slot,config.enhancedSaves);
        m_saveLoadResultRegister=-1;m_saveLoadMenu.close();error.clear();return true;
    }catch(const std::exception& e){error=e.what();return false;}
}

bool ScriptVM::saveOriginalSlot(int slot,std::string& error) {
    try{
        const auto& config=EngineConfig::instance();
        if(slot<0||slot>=config.userSaveCount)throw std::runtime_error("Invalid slot");
        if(m_vmState!=VmState::WaitingDialogue&&m_vmState!=VmState::WaitingQuestion)throw std::runtime_error("Сохранение доступно во время реплики или выбора.");
        if(!m_originalCheckpointValid)throw std::runtime_error("No supported scenario checkpoint yet");
        if(!m_callstack.empty())throw std::runtime_error("Сохранение внутри подпрограммы пока недоступно в оригинальном режиме.");
        auto saved=m_originalCheckpoint;
        const auto current=m_gameState.storySnapshot();
        saved.registers=current;
        for(int i=10;i<=76;++i)saved.registers[i]=m_originalCheckpoint.registers[i];
        if(config.clearCS()){
            // The viewport and all five actor records belong to the restore block.
            const auto& checkpoint=m_originalCheckpoint.registers;
            std::copy_n(checkpoint.begin()+7,3,saved.registers.begin()+7);
            saved.registers[78]=checkpoint[78];
            const int base=config.nativeActorBase();
            std::copy_n(checkpoint.begin()+base,8*config.nativeActorCount(),saved.registers.begin()+base);
        }
        saved.registers[2]=m_originalBlockId;saved.registers[4]=m_originalCheckpoint.registers[4];
        saved.registers[77]=m_textboxUI.currentStyleId();
        saved.registers[28]&=0xff; // Canonical padding, also for checkpoints imported from original.
        const auto& texts=m_gameState.textSnapshot();
        for(size_t i=0;i<texts.size();++i){
            // Keep masks, filter, camera and actor positions with the same checkpoint.
            if(config.clearCS() && ((i>=3 && i<=5) || i==8))continue;
            saved.strings[i]=saveTextToCp932(texts[i]);
        }
        saved.strings[2]=saveTextToCp932("rld\\"+utf8Path(m_currentScriptPath).filename().u8string());
        auto db=writableIndex(config.userFolder,"udb",config.userSaveCount,true);
        auto& entry=db.entries[size_t(slot)];entry.timeKey=currentSaveTimeKey();
        entry.memoBytes=saved.strings[1];
        if(!commitSaveFiles(config.userFolder,"u"+std::to_string(slot),saved.serialize(),"udb",db.serialize(),error))return false;
        persistSaveSelection(slot,false);m_gameState.setQ(0,1);error.clear();return true;
    }catch(const std::exception& e){error=e.what();return false;}
}

bool ScriptVM::saveOrdinarySlot(int slot,std::string& error) {
    return EngineConfig::instance().enhancedSaves?saveEnhancedSlot(slot,error):saveOriginalSlot(slot,error);
}

bool ScriptVM::saveEnhancedSlot(int slot,std::string& error) {
    try{
        const auto& config=EngineConfig::instance();
        if(slot<0||slot>=config.userSaveCount)throw std::runtime_error("Invalid enhanced slot");
        if(m_vmState!=VmState::WaitingDialogue&&m_vmState!=VmState::WaitingQuestion)
            throw std::runtime_error("Сохранение доступно во время реплики или выбора.");
        const auto effects=captureQuickScene().serialize();
        EnhancedSaveState s;s.effectSnapshot=effects;
        s.script="rld/"+utf8Path(m_currentScriptPath).filename().u8string();
        s.scriptHash=EnhancedSaveState::fingerprint(readSaveBytes(resolvePath(s.script)));
        s.ip=m_ip;s.callstack.assign(m_callstack.begin(),m_callstack.end());
        s.scriptBlockCounter=m_scriptBlockCounter;s.callBlockCounters=m_callBlockCounters;
        s.registers=m_gameState.storySnapshot();s.strings=m_gameState.textSnapshot();
        if(s.registers.size()>77)s.registers[77]=m_textboxUI.currentStyleId();
        s.checkpointValid=m_originalCheckpointValid;s.checkpoint=m_originalCheckpoint;s.blockId=m_originalBlockId;
        s.background=m_currentBgId;s.bgm=m_engine->getAudioManager().getCurrentBgmId();
        s.nativeSoundKnown=true;s.nativeSound=m_engine->getAudioManager().nativeSound();
        s.bgmVolume=m_engine->getAudioManager().getTrackVolume();s.bgmLoop=m_engine->getAudioManager().isBgmLooping();
        s.speaker=m_dialogue.speaker;s.text=m_dialogue.text;s.voice=m_dialogue.voiceId;
        s.question=m_vmState==VmState::WaitingQuestion;s.questionRegister=m_questionResultRegister;
        s.textboxVisible=m_dialogue.textboxVisible;s.hidden=m_textboxUI.isHidden();
        s.controlsDepth=m_textboxUI.controlsDepth();
        s.customCamera=m_camera.hasCustomViewport();s.camera=m_camera.getCurrent();
        s.dialogDefinitions=m_textboxUI.dialogDefinitions();s.preparedCharacters=m_preparedCharacterMoves;
        s.nativeBackgrounds=m_nativeBackgrounds;
        for(const auto& [id,c]:m_charMgr.stillCharacters())s.stillCharacters.push_back(c);
        for(const auto& c:m_charMgr.getActiveCharacters())s.characters.push_back(c.second);
        for(const auto& l:m_uiLayerMgr.layers())s.layers.push_back(l.second);
        if(s.question)s.options=m_textboxUI.questionOptions();
        auto db=writableIndex(enhancedSaveFolder(),"index",config.userSaveCount,false);
        auto& entry=db.entries[size_t(slot)];entry.timeKey=currentSaveTimeKey();
        entry.memoBytes=m_lastShownLocation+char(0);
        if(!commitSaveFiles(enhancedSaveFolder(),"u"+std::to_string(slot)+".oes",s.serialize(),"index",db.serialize(),error))return false;
        persistSaveSelection(slot,true);m_gameState.setQ(0,1);error.clear();return true;
    }catch(const std::exception& e){error=e.what();return false;}
}

bool ScriptVM::loadEnhancedSlot(int slot,std::string& error) {
    try{
        const auto& config=EngineConfig::instance();
        if(slot<0||slot>=config.userSaveCount)throw std::runtime_error("Invalid enhanced slot");
        auto s=EnhancedSaveState::parse(readSaveBytes((utf8Path(enhancedSaveFolder())/("u"+std::to_string(slot)+".oes")).u8string()));
        if(fs::path(s.script).is_absolute()||s.script.find("..")!=std::string::npos)throw std::runtime_error("Invalid scenario path");
        const auto path=resolvePath(s.script);RldScript script;
        if(path.empty()||!script.loadFromFile(path))throw std::runtime_error("Saved scenario not found");
        if(s.scriptHash!=EnhancedSaveState::fingerprint(readSaveBytes(path)))throw std::runtime_error("Сценарий изменён после сохранения. Точная позиция больше не совпадает.");
        if(s.ip>script.size()||s.registers.size()!=size_t(config.storyRegisterCount)||s.strings.size()!=size_t(config.textRegisterCount))throw std::runtime_error("Invalid enhanced save state");
        if(s.registers.size()>77&&!m_textboxUI.hasStyle(s.registers[77]))throw std::runtime_error("Unknown saved textbox style");
        if(s.checkpointValid&&(s.checkpoint.registers.size()!=s.registers.size()||s.checkpoint.strings.size()!=s.strings.size()))throw std::runtime_error("Invalid enhanced checkpoint layout");
        for(auto ip:s.callstack)if(ip>script.size())throw std::runtime_error("Invalid saved return address");
        if(s.question&&(s.options.empty()||s.questionRegister<0||size_t(s.questionRegister)>=s.registers.size()))throw std::runtime_error("Invalid saved question");
        std::optional<QuickSceneState> effects;std::map<int,AnimSlot> effectAnimations;
        if(!s.effectSnapshot.empty()){
            effects=QuickSceneState::parse(s.effectSnapshot);
            if(effects->visual.background!=s.background||effects->visual.ip!=s.ip||fs::path(effects->visual.script).filename()!=fs::path(s.script).filename()||!effects->visual.effectSnapshot.empty())throw std::runtime_error("Effect snapshot prefix mismatch");
            effectAnimations=stageQuickAnimations(*effects);
        }
        const auto& filters=effects?effects->visual.filters:s.filters;
        auto masks=stageMasks(filters);
        if(s.background>0&&(!effects||!effects->images.count(s.background))&&!getBgTexture(s.background,m_engine->getRenderer()))throw std::runtime_error("Saved background not found");
        for(const auto& layer:s.layers){
            if(layer.surface.pixels.empty()&&!layer.texturePath.empty()&&resolvePath(layer.texturePath).empty())throw std::runtime_error("Saved layer texture not found");
            for(const auto& b:layer.buttons)if(!b.texturePath.empty()&&resolvePath(b.texturePath).empty())throw std::runtime_error("Saved button texture not found");
        }
        TextboxUI dialogValidation;
        if(!s.dialogDefinitions.empty()&&!dialogValidation.restoreDialogDefinitions(s.dialogDefinitions))throw std::runtime_error("Invalid saved dialog registry");
        if(!loadScript(s.script))throw std::runtime_error("Cannot load scenario");
        resetTransientSceneForLoad();
        m_gameState.restoreStory(s.registers);m_gameState.restoreText(s.strings);
        if(m_textboxUI.selectStyle(s.registers.size()>77?s.registers[77]:0)<0)throw std::runtime_error("Cannot restore textbox style");
        m_lastShownLocation=s.strings.size()>1?s.strings[1]:"";
        m_ip=size_t(s.ip);m_callstack.assign(s.callstack.begin(),s.callstack.end());
        m_scriptBlockCounter=s.scriptBlockCounter;m_callBlockCounters=s.callBlockCounters;
        m_currentBgId=s.background;m_camera.reset();if(s.customCamera)m_camera.setViewport(s.camera.x,s.camera.y,s.camera.w,s.camera.h);
        m_stillWork={};m_handycam.clear();m_bgTransition.cleanup();m_bgTransition.active=false;m_animations.clear();m_screenFlash={};m_locationBadge.active=false;
        if(m_sceneSnapshot){SDL_DestroyTexture(m_sceneSnapshot);m_sceneSnapshot=nullptr;}m_sceneSnapshotPending=false;
        m_charMgr.restoreStableCharacters(s.characters);
        m_charMgr.restoreStillCharacters(s.stillCharacters);m_nativeBackgrounds=s.nativeBackgrounds;m_preparedCharacterMoves=s.preparedCharacters;m_uiLayerMgr.restoreStableLayers(s.layers,m_engine->getRenderer());
        if(!s.dialogDefinitions.empty()&&!m_textboxUI.restoreDialogDefinitions(s.dialogDefinitions))throw std::runtime_error("Invalid saved dialog registry");
        m_dialogue.speaker=s.speaker;m_dialogue.text=s.text;m_dialogue.autoCharacters=0;m_dialogue.voiceId=s.voice;
        m_dialogue.textboxVisible=s.textboxVisible;m_dialogue.currentAlpha=s.textboxVisible?1.0f:0.0f;
        m_dialogue.typewriterOffsets.clear();m_dialogue.typewriterOffsets.push_back(0);
        for(size_t i=0;i<s.text.size();){const auto c=static_cast<unsigned char>(s.text[i]);i+=c<128?1:c<224?2:c<240?3:4;i=std::min(i,s.text.size());m_dialogue.typewriterOffsets.push_back(i);}
        m_dialogue.typewriterTotal=m_dialogue.typewriterOffsets.size()-1;
        m_dialogue.typewriterChars=float(m_dialogue.typewriterTotal);m_dialogue.typewriterComplete=true;
        if(effects){restoreQuickScene(*effects);m_animations=std::move(effectAnimations);}
        applyFilters(filters,false,std::move(masks));
        setDialoguePages(effects&&!effects->fullDialogue.empty()?effects->fullDialogue:s.text,effects?effects->dialoguePage:0,true);
        m_textboxUI.closePopup();m_textboxUI.closeBacklog();m_textboxUI.setHidden(s.hidden);m_textboxUI.setAutoMode(false);m_textboxUI.setSkipMode(false);m_textboxUI.setVoiceId(s.voice);
        m_textboxUI.restoreControlsDepth(s.controlsDepth);
        if(s.question){m_questionResultRegister=s.questionRegister;m_textboxUI.openQuestion(s.options);m_vmState=VmState::WaitingQuestion;}
        else m_vmState=VmState::WaitingDialogue;
        auto& audio=m_engine->getAudioManager();audio.stopVoice();audio.stopAllSfx();audio.stopBgm(0);
        if(s.nativeSoundKnown)audio.restoreNativeSound(s.nativeSound);
        else if(s.bgm>0)audio.playBgm(s.bgm,0,s.bgmVolume,s.bgmLoop);
        m_originalCheckpoint=std::move(s.checkpoint);m_originalCheckpointValid=s.checkpointValid;m_originalBlockId=s.blockId;
        persistSaveSelection(slot,true);m_saveLoadResultRegister=-1;m_saveLoadMenu.close();error.clear();return true;
    }catch(const std::exception& e){error=e.what();return false;}
}

void ScriptVM::handleOrdinarySlot(SaveLoadMode mode,int page,int row,bool editMemo) {
    if(editMemo)return; // Memo editor is connected separately from loading/writing snapshots.
    const bool autoPage=mode==SaveLoadMode::Load&&page==m_saveLoadMenu.pageCount()-1;
    const int slot=autoPage?row:page*m_saveLoadMenu.rowCount()+row;
    const auto info=originalSaveSlot(mode,page,row);
    if(mode==SaveLoadMode::Save&&info.occupied){
        const SDL_MessageBoxButtonData buttons[]={{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT,0,"Отмена"},
            {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT,1,"Перезаписать"}};
        const SDL_MessageBoxData box{SDL_MESSAGEBOX_WARNING,m_engine->getWindow(),"Сохранение","Перезаписать выбранное сохранение?",2,buttons,nullptr};
        int answer=0;if(SDL_ShowMessageBox(&box,&answer)!=0||answer!=1)return;
    }
    std::string error;
    bool ok=false;
    if(mode==SaveLoadMode::Save)ok=saveOrdinarySlot(slot,error);
    else if(m_deferredLoad && m_saveLoadResultRegister>=0){
        if(!info.occupied)return;
        m_pendingSlot=slot;m_pendingAuto=autoPage;
        m_gameState.setScriptR(m_saveLoadResultRegister,1);
        m_saveLoadResultRegister=-1;m_saveLoadMenu.close();
        return;
    }
    else if(!autoPage&&EngineConfig::instance().enhancedSaves)ok=loadEnhancedSlot(slot,error);
    else ok=loadOriginalSlot(autoPage?OriginalSaveKind::Auto:OriginalSaveKind::User,slot,error);
    if(!ok){std::cerr<<"[SaveLoad] "<<error<<'\n';SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"Сохранение / загрузка",error.c_str(),m_engine->getWindow());return;}
    refreshSaveMetadata();
    if(mode==SaveLoadMode::Save)m_saveLoadMenu.savedSlot(slot);
    if(m_textboxUI.confirmationSound()>=0)m_engine->getAudioManager().playSfx(m_textboxUI.confirmationSound());
}
bool ScriptVM::editSaveMemo(SaveLoadMode mode,int page,int row,const std::string& text,std::string& error) {
    try{
        const auto& config=EngineConfig::instance();
        const bool autoPage=mode==SaveLoadMode::Load&&page==m_saveLoadMenu.pageCount()-1;
        const bool enhanced=!autoPage&&config.enhancedSaves;
        const int slot=autoPage?row:page*m_saveLoadMenu.rowCount()+row;
        auto db=enhanced?m_enhancedDb:m_originalSaves.database(autoPage?OriginalSaveKind::Auto:OriginalSaveKind::User);
        if(slot<0||!db.ready()||size_t(slot)>=db.entries.size()||!db.entries[slot].occupied())throw std::runtime_error("Комментарий доступен только для занятого слота.");
        const auto encoded=enhanced?text+char(0):saveTextToCp932(text);
        if(!enhanced&&encoded.size()>size_t(m_saveLoadMenu.memoLimit())*2+1)throw std::runtime_error("Комментарий слишком длинный для оригинального формата.");
        db.entries[slot].memoBytes=encoded;
        if(!commitSaveIndex(enhanced?enhancedSaveFolder():config.userFolder,enhanced?"index":autoPage?"adb":"udb",db.serialize(),error))return false;
        refreshSaveMetadata();error.clear();return true;
    }catch(const std::exception& e){error=e.what();return false;}
}
SaveLoadMenu::Slot ScriptVM::originalSaveSlot(SaveLoadMode mode, int page, int row) const {
    SaveLoadMenu::Slot slot;
    if (page < 0 || page >= m_saveLoadMenu.pageCount() || row < 0 || row >= m_saveLoadMenu.rowCount()) return slot;
    const bool autoPage = mode == SaveLoadMode::Load && page == m_saveLoadMenu.pageCount()-1;
    const size_t index = autoPage ? size_t(row) : size_t(page)*m_saveLoadMenu.rowCount()+row;
    const auto* entry = m_originalSaves.entry(autoPage ? OriginalSaveKind::Auto : OriginalSaveKind::User, index);
    if(!autoPage && EngineConfig::instance().enhancedSaves)
        entry=m_enhancedDb.ready()&&index<m_enhancedDb.entries.size()?&m_enhancedDb.entries[index]:nullptr;
    if(!entry && mode==SaveLoadMode::Save && index<size_t(EngineConfig::instance().userSaveCount) &&
       m_originalSaves.database(OriginalSaveKind::User).state==OriginalSaveDatabase::State::Missing) {
        slot.known=true;return slot;
    }
    if (!entry) return slot;
    slot.known = true; slot.occupied = entry->occupied();
    slot.memo=entry->textValid?entry->memo:"";
    if (slot.occupied) {
        slot.title = entry->timeValid ? entry->timestamp : "--/--/-- --:--:--";
        slot.title += "       ";
        slot.title += entry->textValid ? EngineConfig::instance().remapText(entry->memo) : "[?]";
    }
    return slot;
}

void ScriptVM::refreshSaveMetadata() {
    const auto& config = EngineConfig::instance();
    std::string recovery;
    if(!recoverSaveTransaction(config.userFolder,recovery)) std::cerr<<"[SaveRecovery] "<<recovery<<'\n';
    if(!recoverSaveTransaction(enhancedSaveFolder(),recovery)) std::cerr<<"[SaveRecovery] "<<recovery<<'\n';
    m_originalSaves.reload(config.userFolder, config.userSaveCount, config.autoSaveCount, config.originalQuickSaveCount);
    m_enhancedDb=OriginalSaveDatabase::read(enhancedSaveFolder()+"/index",config.userSaveCount);
    m_enhancedLastSlot=-1;
    try {const auto bytes=readSaveBytes(enhancedSaveFolder()+"/last-slot");if(bytes.size()==4){
        const auto index=uint32_t(bytes[0])|(uint32_t(bytes[1])<<8)|(uint32_t(bytes[2])<<16)|(uint32_t(bytes[3])<<24);
        if(index<uint32_t(config.userSaveCount+config.autoSaveCount))m_enhancedLastSlot=int(index);
    }} catch(const std::exception&) {}
    if(m_enhancedDb.state==OriginalSaveDatabase::State::Missing){m_enhancedDb.state=OriginalSaveDatabase::State::Ready;m_enhancedDb.entries.resize(config.userSaveCount);}
    for (auto kind : {OriginalSaveKind::User, OriginalSaveKind::Auto, OriginalSaveKind::Quick}) {
        const auto& db = m_originalSaves.database(kind);
        if (db.state == OriginalSaveDatabase::State::Invalid)
            std::cerr << "[OriginalSaves] " << db.path << ": " << db.error << '\n';
        for (size_t i=0; i<db.entries.size(); ++i) {
            const auto& entry = db.entries[i];
            if (entry.occupied() && (!entry.timeValid || !entry.textValid || !entry.snapshotPresent))
                std::cerr << "[OriginalSaves] " << db.path << " slot " << i
                          << ": time=" << entry.timeValid << ", text=" << entry.textValid
                          << ", snapshot=" << entry.snapshotPresent << '\n';
        }
    }
    bool ownQuickSave = false;
    for (const char* name : {"quicksave.dat", "quicksave1.dat", "quicksave2.dat", "quicksave3.dat"}) {
        std::error_code error;
        ownQuickSave |= fs::is_regular_file(config.getUserPath(name), error);
    }
    bool enhancedUsed=false;for(const auto& entry:m_enhancedDb.entries)enhancedUsed|=entry.occupied();
    m_gameState.setQ(0, m_originalSaves.hasUsedSlot() || ownQuickSave || (config.enhancedSaves&&enhancedUsed) ? 1 : 0);
}

bool ScriptVM::openSaveLoadMenu(SaveLoadMode mode, int resultRegister, int x, int y) {
    refreshSaveMetadata();
    m_saveLoadMenu.configureEffects(m_gameState.getR(m_gameState.getR(15)+1),m_gameState.getR(21),m_gameState.getR(22));
    if (!m_saveLoadMenu.open(mode, EngineConfig::instance().enhancedSaves?m_enhancedLastSlot:m_gameState.getR(5), x, y)) return false;
    m_saveLoadResultRegister = resultRegister;
    m_textboxUI.setAutoMode(false);
    m_textboxUI.setSkipMode(false);
    m_autoTimerMs = m_skipTimerMs = 0;
    return true;
}


}
