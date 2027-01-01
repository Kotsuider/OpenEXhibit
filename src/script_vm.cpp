#include "script_vm.h"
#include "script_vm_internal.h"
#include "engine.h"
#include "engine_config.h"
#include "save_storage.h"
#include "font_resolver.h"
#include "gyu_loader.h"
#include <iostream>
#include <fstream>
#include <filesystem>
#include <sstream>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <optional>

namespace fs = std::filesystem;

namespace OpenEXhibit {
using namespace vm_detail;



// -------------------------------------------------------------
// ScriptVM lifecycle and opcode execution
// -------------------------------------------------------------
ScriptVM::ScriptVM(const std::string& initialScript)
    : m_currentScriptPath(initialScript) {
}

ScriptVM::~ScriptVM() {
    shutdown();
}

void ScriptVM::scanLabels() {
    m_labels.clear();
    int id=0;
    for(size_t i=0;i<m_script.size();++i){
        const auto& op=m_script[i];
        try {
            if(op.op==5){
                const int declared=op.parameterVersion==0?op.args.at(0):std::stoi(op.strs.at(0));
                id=declared==-1?id+1:declared;
                m_labels.emplace(id,i); // Original blockId2Index returns the first match.
            }else if(op.op==0x2f&&!op.args.empty())m_labels.emplace(op.args[0],i);
        }catch(const std::exception& error){std::cerr<<"[ScriptVM] Invalid block at "<<i<<": "<<error.what()<<'\n';}
    }
    m_labels.emplace(0,0); // Original fallback when block 0 is not declared.
}

bool ScriptVM::loadScript(const std::string& scriptName) {
    std::string path = scriptName;
    if (path == "exit") {
        if (m_engine) m_engine->quit();
        m_vmState = VmState::Halted;
        return true;
    }

    if (path.rfind(".rld") == std::string::npos) {
        path += ".rld";
    }

    std::string resolved = resolvePath(path);
    if (resolved.empty()) {
        resolved = resolvePath("rld/" + path);
    }
    if (resolved.empty() && !path.empty() && std::isdigit(static_cast<unsigned char>(path[0]))) {
        const std::pair<const char*, const char*> letters[] = {{"а","a"},{"б","b"},{"с","c"},{"д","d"},{"е","e"}};
        for (const auto& letter : letters) {
            size_t position = 0;
            while ((position = path.find(letter.first, position)) != std::string::npos) {
                path.replace(position, std::strlen(letter.first), letter.second); ++position;
            }
        }
        resolved = resolvePath("rld/" + path);
    }
    if (resolved.empty()) {
        std::cerr << "[-] [ScriptVM] Script not found: " << scriptName << std::endl;
        return false;
    }

    if (!m_script.loadFromFile(resolved)) {
        std::cerr << "[-] [ScriptVM] Failed to parse script: " << resolved << std::endl;
        return false;
    }

    flushMessageReads();
    m_textboxUI.closeQuestion();
    m_gameState.flushScriptRegisters();
    m_dialogPurpose=DialogPurpose::Quit;m_dialogResultRegister=-1;
    m_handycamHistory={};m_handycamTexture.reset();m_handycamLastRect={-1,-1,-1,-1};
    m_backgroundWait={};
    m_sceneExit={};
    if(!EngineConfig::instance().clearCS()){m_clipView.reset();m_clipMasks.clear();}
    m_scriptTimer={};m_pendingSlot=-1;m_deferredLoad=false;
    m_characterEnterBatch={};
    m_sceneOffsetX=m_sceneOffsetY=0; // An enterBackup may be consumed by the next script.
    m_layerDraw={};
    m_syncDeltaPhase=0;m_syncDeltaSlot=-1;
    m_currentScriptPath = resolved;
    if(fs::path(resolved).stem()=="title"||fs::path(resolved).stem()=="start"){
        m_clipView.reset();m_clipMasks.clear();
        m_charMgr.setColorFilter(0,0,true);
        m_handycam.clear();m_galleryViewer={};
        m_stillWork={};m_uiLayerMgr.stopBlink(0,false);m_uiLayerMgr.stopBlink(1,false);
        for(int slot=0;slot<10;++slot)m_uiLayerMgr.exitFadeGroup(slot,false);
        for(const auto& pair:m_uiLayerMgr.layers())m_uiLayerMgr.setStillHidden(pair.first,false);
        for(const auto& pair:m_charMgr.getActiveCharacters())m_charMgr.setStillHidden(pair.first,false);
        m_textboxUI.restoreControlsDepth(1);
    }
    m_originalBlockId = 0;
    m_originalCheckpointValid = false;
    m_pendingMessageStyle = -1;
    m_blockingScriptWait = false;
    m_ip = 0;
    m_callstack.clear();m_callBlockCounters.clear();m_scriptBlockCounter=0;
    m_vmState = VmState::Running;
    scanLabels();
    prefetchNextPose();

    m_dialogue.speaker.clear();
    clearDialogueText();
    m_dialogue.textboxVisible = false;
    m_dialogue.currentAlpha = 0.0f;
    m_autoTimerMs = 0;
    m_skipTimerMs = 0;
    m_fader.state = Fader::State::None;
    m_sceneLayersPendingClear = false;
    m_retiredSceneLayers.clear();
    m_drawZoom = {};
    m_preparedCharacterMoves.clear();
    m_characterEnterBatch={};
    m_charMgr.clearAll();
    // The old scene's layers are discarded below, so its reversible Still
    // cannot be restored. In particular, title's 0x62 must not suppress the
    // next scenario's viewport Weather over an unrelated static background.
    m_stillWork={};
    m_uiLayerMgr.clear();
    m_videoPlayer.stop();
    clearWeather();

    if (resolved.find("start") != std::string::npos) {
        m_currentBgId = static_cast<int>(0x80FFFFFF);
    }

    if (resolved.find("title") != std::string::npos) {
        m_bgTransition.active = false;
    }

    std::cout << "[*] [ScriptVM] Loaded script: " << resolved << " (" << m_script.size() << " opcodes)" << std::endl;
    return true;
}

void ScriptVM::resetTransientSceneForLoad(){
    m_clipView.reset();m_clipMasks.clear();
    m_scriptTimer={};m_characterEnterBatch={};m_deferredLoad=false;m_pendingSlot=-1;
    m_charMgr.setColorFilter(0,0,true);
    m_dialogPurpose=DialogPurpose::Quit;m_dialogResultRegister=-1;
    m_handycamHistory={};m_handycamTexture.reset();m_handycamLastRect={-1,-1,-1,-1};
    m_backgroundWait={};
    m_sceneExit={};
    m_sceneOffsetX=m_sceneOffsetY=0;m_sceneBackupPixels={};
    m_layerDraw={};
    m_nativeBackgrounds.clear();
    m_stillWork={};
    m_syncDeltaPhase=0;m_syncDeltaSlot=-1;
    m_waitingAudioGroup=-1;m_waitingFadeSlot=-1;m_waitingDeltaSlot=-1;m_deltaSequenceSlot=-1;m_handycam.clear();m_galleryViewer={};
    if(m_engine)m_engine->getAudioManager().cancelScriptVolumeFades();
    // Loading replaces the scene even when the script filename is unchanged.
    m_animations.clear();
    m_uiLayerMgr.clear();
    m_charMgr.clearAll();
    m_camera.reset();
    m_bgTransition.cleanup();m_bgTransition.active=false;
    m_screenFlash={};m_drawZoom={};m_fader.state=Fader::State::None;
    m_preparedCharacterMoves.clear();m_characterEnterBatch={};
    m_retiredSceneLayers.clear();m_sceneLayersPendingClear=false;
    if(m_sceneSnapshot)SDL_DestroyTexture(m_sceneSnapshot);
    m_sceneSnapshot=nullptr;m_sceneSnapshotPending=false;
    clearWeather();
    m_videoPlayer.stop();
    m_textboxUI.resetTransientViews();
    m_dialogue.clearTextRemainingMs=m_dialogue.clearTextDurationMs=0;
    m_locationBadge.active=false;
    m_autoTimerMs=m_skipTimerMs=m_waitTimerMs=0;
    m_blockingScriptWait=false;
    m_waitingLayerId=-1;m_waitingTweenBySlot=false;
    m_questionResultRegister=-1;m_callstack.clear();m_callBlockCounters.clear();m_scriptBlockCounter=0;
    m_currentVoiceCharacter=-1;m_movieExclusive=false;
    if(m_engine){
        auto& audio=m_engine->getAudioManager();audio.stopVoice();audio.stopAllSfx();
        audio.setBgmVolume(m_gameState.getR(31)?0:m_gameState.getR(32));
        audio.setEnvironmentVolume(m_gameState.getR(34)?0:m_gameState.getR(35));
        audio.setSfxVolume(m_gameState.getR(37)?0:m_gameState.getR(38));
        audio.setVoiceVolume(m_gameState.getR(40)?0:m_gameState.getR(41));
    }
}

void ScriptVM::finishSceneLayerRetirement(){
    for(const auto& retired:m_retiredSceneLayers){
        const auto* current=m_uiLayerMgr.getLayer(retired.first);
        if(current&&current->generation==retired.second)m_uiLayerMgr.destroyLayer(retired.first,0);
    }
    m_retiredSceneLayers.clear();
    m_sceneLayersPendingClear=false;
}

int ScriptVM::messageReadRegister(int message) const {
    if (message < 0) return -1;
    const int64_t base=m_gameState.getR(16);
    const int64_t size=m_gameState.getAllRegisters().size();
    if(base<=0||base+4>size)return -1;
    int64_t start=base+4;
    for(int i=0;i<3;++i){int n=m_gameState.getR(base+i);if(n<0)return -1;start+=n;}
    const int words=m_gameState.getR(base+3);
    if(words<=0||message/32>=words||start+words>size)return -1;
    return int(start+message/32);
}
void ScriptVM::flushMessageReads(){
    try {

    if(m_newReadBits.empty() && m_gameState.dirtyProgress().empty())return;
    const auto& cfg=EngineConfig::instance();const auto name=cfg.className+".system.dat";
    const bool systemExists=fs::exists(cfg.getUserPath(name));
    auto bytes=systemExists?readSaveBytes(cfg.getUserPath(name)):std::vector<uint8_t>{};
    if(!systemExists){
        const auto& regs=m_gameState.getAllRegisters();uint32_t length=6,count=uint32_t(regs.size());
        bytes.resize(14+count*4);std::memcpy(bytes.data(),&length,4);std::memcpy(bytes.data()+4,"FCReg\0",6);
        std::memcpy(bytes.data()+10,&count,4);std::memcpy(bytes.data()+14,regs.data(),count*4);
    }
    if(bytes.size()<14||std::memcmp(bytes.data()+4,"FCReg\0",6))return;
    uint32_t count=0;std::memcpy(&count,bytes.data()+10,4);
    if(count>(bytes.size()-14)/4)return;
    for (const auto index : m_gameState.dirtyProgress()) {
        if (index >= count) return;
        const int32_t value = m_gameState.getR(index);
        std::memcpy(bytes.data() + 14 + index * 4, &value, 4);
    }
    for(const auto& entry:m_newReadBits){
        if(entry.first<0||unsigned(entry.first)>=count)return;
        uint32_t value=0;std::memcpy(&value,bytes.data()+14+entry.first*4,4);
        value|=entry.second;std::memcpy(bytes.data()+14+entry.first*4,&value,4);
    }
    std::string error;
    if(commitSaveIndex(cfg.userFolder,name,bytes,error)){m_newReadBits.clear();m_gameState.clearDirtyProgress();}
    else std::cerr<<"[ScriptVM] Read history save failed: "<<error<<'\n';
    }catch(const std::exception& error){std::cerr<<"[ScriptVM] Read history save failed: "<<error.what()<<'\n';}
}

bool ScriptVM::init(Engine* engine) {
    m_engine = engine;
    m_uiLayerMgr.setExternalSurfaceRenderer([this](SDL_Renderer* r,const UILayer& l,int x,int y){return renderDeltaSurface(r,l,x,y)||renderClippedLayer(r,l,x,y);});
    SDL_Renderer* renderer = m_engine->getRenderer();

    // Recover snapshot/index/S7 together before reading system registers. Reading
    // first would leave an already-rolled-back autosave cursor in memory.
    std::string saveRecovery;
    if(!recoverSaveTransaction(EngineConfig::instance().userFolder,saveRecovery)) {
        std::cerr<<"[SaveRecovery] "<<saveRecovery<<'\n';return false;
    }
    // 1. Load System Registers from Clear.system.dat
    m_gameState.loadSystemDat(EngineConfig::instance().getUserPath(EngineConfig::instance().className+".system.dat"));
    m_gameState.configureStory(EngineConfig::instance().storyRegisterCount,EngineConfig::instance().textRegisterCount);
    auto& configuredAudio = m_engine->getAudioManager();
    configuredAudio.setBgmVolume(m_gameState.getR(31) ? 0 : m_gameState.getR(32));
    configuredAudio.setEnvironmentVolume(m_gameState.getR(34) ? 0 : m_gameState.getR(35));
    configuredAudio.setSfxVolume(m_gameState.getR(37) ? 0 : m_gameState.getR(38));
    configuredAudio.setVoiceVolume(m_gameState.getR(40) ? 0 : m_gameState.getR(41));

    // 1.0 Pick random heroine for boot logo voice (Shizuru, Sayu, Hikari, Nonoka, Chisato, Yuzuru, Miyuki, etc.)
    static const int s_heroines[] = {13, 14, 15, 17, 18, 20, 21, 22};
    m_introHeroineId = s_heroines[std::rand() % 8];

    // Q0 reflects occupied original metadata or one of our own quick slots.
    const auto& cfg = EngineConfig::instance();
    refreshSaveMetadata();

    // 2. Load Character Database (defChara.rld)
    std::string defCharaPath = resolvePath("rld/defChara.rld");
    if (!defCharaPath.empty()) {
        m_charMgr.init(renderer, defCharaPath);
    }
    m_uiLayerMgr.setCharacterManager(&m_charMgr);
    m_uiLayerMgr.setExternalCoverageAccessors(
        [this](int layer){
            for(const auto& [slot,entry]:m_animations)
                if(entry.layerId==layer && entry.anim && entry.started)
                    return std::clamp(int(std::lround(entry.anim->getAlpha()*16.0f/255.0f)),0,16);
            return -1;
        },
        [this](int layer,int coverage){
            for(auto& [slot,entry]:m_animations)
                if(entry.layerId==layer && entry.anim && entry.started)
                    entry.anim->fadeCoverage(0,coverage);
        });
    m_uiLayerMgr.setExternalMotionAccessors(
        [this](int id)->std::pair<int,int>{
            if(id==-1)return {m_sceneOffsetX,m_sceneOffsetY};
            for(const auto& [slot,entry]:m_animations)if(entry.layerId==id)return {entry.x,entry.y};
            return {0,0};
        },
        [this](int id,int x,int y){
            if(id==-1){m_sceneOffsetX=x;m_sceneOffsetY=y;}
            else for(auto& [slot,entry]:m_animations)if(entry.layerId==id){entry.x=x;entry.y=y;}
        });
    m_uiLayerMgr.setMotionContext(&m_engine->getAudioManager(),m_engine->getLogicalWidth(),m_engine->getLogicalHeight());

    // 3. Load Fonts
    // Priority chain (no forced fallback to the original game font):
    //   1. Explicit override from OpenExHIBIT.ini (font=)
    //   2. Font declared by the game scripts themselves (def.rld, Op 0x49, e.g. "ＭＳ ゴシック")
    //   3. System Japanese font (MS Gothic -> Meiryo)
    //   4. Last resort only: the original game font (OUCTSfontD1.ttf)
    int fSize = (cfg.fontSize > 0) ? cfg.fontSize : 24;
    auto resolveFontPath = [this](const std::string& p) { return resolvePath(p); };

    // Font name declared by the scripts (best-effort authenticity)
    std::string defRldPath = resolvePath("rld/def.rld");
    std::string scriptFontName = FontResolver::findFontNameInScript(defRldPath);
    if (!scriptFontName.empty()) {
        std::cout << "[*] [ScriptVM] Script-declared font: " << scriptFontName << std::endl;
    }

    // 3a. Explicit override from OpenExHIBIT.ini
    if (!cfg.fontPath.empty()) {
        std::string overridePath = resolvePath(cfg.fontPath);
        if (!overridePath.empty()) {
            m_font = TTF_OpenFont(overridePath.c_str(), fSize);
        } else {
            // Allow family names ("MS Gothic") as well as file paths in the override
            m_font = FontResolver::openFontByName(cfg.fontPath, fSize, resolveFontPath);
        }
        if (!m_font) {
            std::cerr << "[-] [ScriptVM] Failed to load font override '" << cfg.fontPath
                      << "', falling back to script/system fonts" << std::endl;
        }
    }

    // 3b. Font declared by the scripts
    if (!m_font && !scriptFontName.empty()) {
        m_font = FontResolver::openFontByName(scriptFontName, fSize, resolveFontPath);
        if (m_font) {
            std::cout << "[*] [ScriptVM] Main font loaded from script declaration" << std::endl;
        }
    }

    // 3c. System Japanese default
    if (!m_font) {
        m_font = FontResolver::openSystemJapaneseFont(fSize);
    }

    // 3d. Last resort: the original game font
    if (!m_font) {
        std::string defFont = resolvePath("OUCTSfontD1.ttf");
        if (!defFont.empty()) {
            m_font = TTF_OpenFont(defFont.c_str(), fSize);
        }
    }

    if (!m_font) {
        std::cerr << "[-] [ScriptVM] Failed to load any usable font!" << std::endl;
    }

    // Optional specific dialogue font override
    if (!cfg.dialogueFontPath.empty()) {
        std::string dPath = resolvePath(cfg.dialogueFontPath);
        if (!dPath.empty()) {
            m_dialogueFont = TTF_OpenFont(dPath.c_str(), fSize);
        }
    }

    // Optional specific history/backlog font override.
    // Priority: OpenExHIBIT.ini (history_font=) > font declared in def.rld
    // (Op 0x2B DEFBACKLOG, e.g. "ＭＳ Ｐゴシック") > main font fallback.
    int hSize = (cfg.historyFontSize > 0) ? cfg.historyFontSize : fSize;
    if (!cfg.historyFontPath.empty()) {
        std::string hPath = resolvePath(cfg.historyFontPath);
        if (!hPath.empty()) {
            m_historyFont = TTF_OpenFont(hPath.c_str(), hSize);
        }
    } else if (!defRldPath.empty()) {
        std::string backlogFontName = FontResolver::findBacklogFontNameInScript(defRldPath);
        if (!backlogFontName.empty()) {
            m_historyFont = FontResolver::openFontByName(backlogFontName, hSize, resolveFontPath);
            if (m_historyFont) {
                std::cout << "[*] [ScriptVM] History font loaded from script declaration" << std::endl;
            }
        }
    }

    // Japanese-capable font for CJK glyphs: reuse the main font when the scripts
    // declare a Japanese font (e.g. MS Gothic); otherwise keep a system Japanese
    // font around so kana/kanji still render with a localized main font.
    if (m_font && FontResolver::isJapaneseFontName(scriptFontName)) {
        m_jpFont = m_font;
    } else {
        m_jpFont = FontResolver::openSystemJapaneseFont(fSize);
        if (!m_jpFont) m_jpFont = m_font;
    }

    // 4. Initialize Textbox UI Subsystem
    TTF_Font* dlgFont = m_dialogueFont ? m_dialogueFont : m_font;
    m_textboxUI.init(renderer, dlgFont, m_jpFont, &m_engine->getAudioManager(), &m_gameState, resolvePath("rld/def.rld"), m_historyFont);

    if(!EngineConfig::instance().legacyRetouch)
        m_gameState.setScriptR(77,m_textboxUI.currentStyleId());

    // Definitions are needed even when entering a scenario directly.
    RldScript definitions;
    if(definitions.loadFromFile(resolvePath("rld/def.rld"))) {
        const auto savedIp=m_ip;
        for(const auto& definition:definitions.getOpcodes()) {
            if(definition.op==0x0B && !definition.strs.empty()){
                const auto& call=definition.strs.front();
                if(call.rfind("30,",0)==0 || call.rfind("38,",0)==0)executeSystemOpcode(definition);
            }else if(definition.op==0x46)executeAudioOpcode(definition);
            else if(definition.op==0x47 || definition.op==0x6B)executeSystemOpcode(definition);
        }
        m_ip=savedIp;
    }

    // 5. Initialize Config Modal
    m_configModal.init(renderer, m_jpFont ? m_jpFont : m_font, &m_engine->getAudioManager(), &m_gameState);
    m_saveLoadMenu.init(renderer, m_jpFont ? m_jpFont : m_font, resolvePath("rld/def.rld"));
    m_saveLoadMenu.setSlotReader([this](SaveLoadMode mode, int page, int row) {
        return originalSaveSlot(mode, page, row);
    });
    m_saveLoadMenu.setSlotAction([this](SaveLoadMode mode,int page,int row,bool memo){handleOrdinarySlot(mode,page,row,memo);});
    m_saveLoadMenu.setMemoAction([this](SaveLoadMode mode,int page,int row,const std::string& text,std::string& error){return editSaveMemo(mode,page,row,text,error);});

    // 6. Load Initial Script
    if (!loadScript(m_currentScriptPath)) {
        std::cerr << "[-] [ScriptVM] Failed to initialize with script: " << m_currentScriptPath << std::endl;
        return false;
    }

    // A direct scenario entry skips the normal transition into dialogue mode.
    // Initialize once here so later script jumps retain their control depth.
    const auto entryStem = fs::path(m_currentScriptPath).stem();
    if (entryStem != "start" && entryStem != "title") {
        m_textboxUI.restoreControlsDepth(0);
    }

    // 7. Authentic Boot Loading Screen (wait.gyu)
    if (m_currentScriptPath.find("start") != std::string::npos) {
        std::string waitPath = resolvePath("res/g/gn/wait.gyu");
        if (!waitPath.empty()) {
            GyuImage waitImg;
            if (GyuLoader::loadFromFile(waitPath, waitImg)) {
                m_bootWait.texture = GyuLoader::createTexture(renderer, waitImg);
                if (m_bootWait.texture) {
                    SDL_SetTextureBlendMode(m_bootWait.texture, SDL_BLENDMODE_BLEND);
                    m_bootWait.active = true;
                    m_bootWait.x = 0;
                    m_bootWait.y = 346;
                    m_bootWait.w = waitImg.width;
                    m_bootWait.h = waitImg.height;
                    m_bootWait.timerMs = 2000;
                    m_bootWait.totalMs = 2000;
                    std::cout << "[*] [ScriptVM] Authentic boot loading screen initialized (2000ms)" << std::endl;
                }
            }
        }
    }

    return true;
}

// -------------------------------------------------------------
// Opcode Interpreter Dispatch
// -------------------------------------------------------------
void ScriptVM::prefetchNextPose() {
    for (size_t i = m_ip; i < m_script.size() && i - m_ip < 48; ++i) {
        const auto& op = m_script[i];
        if (op.op == 0x11 || op.op == 0x14 || op.op == 0x15 || op.op == 0x17) break;
        if (op.op == 0x25 && op.args.size() >= 4 && m_charMgr.prefetchPose(op.args[0], op.args[1])) break;
    }
}

void ScriptVM::stepInstruction() {
    m_blockingScriptWait=false;
    if (m_ip >= m_script.size()) {
        if (!m_callstack.empty()) {
            m_ip = m_callstack.back();
            m_callstack.pop_back();
            if(!m_callBlockCounters.empty()){m_scriptBlockCounter=m_callBlockCounters.back();m_callBlockCounters.pop_back();}
            return;
        }
        // Reached end of script
        std::string next = getNextScriptPath(m_currentScriptPath);
        if (!next.empty() && loadScript(next)) {
            return;
        } else {
            if (m_currentScriptPath.find("title") == std::string::npos) {
                // Return to title after scenario ends
                loadScript("rld/title.rld");
            } else {
                m_vmState = VmState::Halted;
            }
        }
        return;
    }

    const auto& op = m_script[m_ip];

    switch (op.op) {
        case 0x00:
        case 0x05:
        case 0x06:
        case 0x07:
        case 0x08:
        case 0x0D:
        case 0x11:
        case 0x14:
        case 0x16:
        case 0x17:
        case 0x2F:
            executeControlOpcode(op);
            return;
        case 0x0A:
        case 0x12:
        case 0x13:
        case 0x15:
        case 0x1C:
        case 0x1E:
        case 0x48:
            executeTextOpcode(op);
            return;
        case 0xC0:
        case 0xC1:
        case 0x0B:
        case 0x0C:
        case 0x41:
        case 0x42:
        case 0x47:
        case 0x6B:
            executeSystemOpcode(op);
            return;
        case 0x20:
        case 0x21:
        case 0x22:
        case 0x23:
        case 0x24:
        case 0x25:
        case 0x26:
        case 0x27:
        case 0x30:
            executeCharactersOpcode(op);
            return;
        case 0x32:
        case 0x33:
        case 0x34:
        case 0x35:
        case 0x36:
        case 0x37:
        case 0x38:
        case 0x39:
        case 0x3A:
        case 0x3B:
        case 0x3C:
        case 0x46:
            executeAudioOpcode(op);
            return;
        case 0x4A:
        case 0x4B:
        case 0x4C:
        case 0xA7:
        case 0xA0:
        case 0xA2:
        case 0x86:
        case 0x4E:
        case 0x4F:
        case 0x50:
        case 0x51:
        case 0x52:
        case 0x53:
        case 0x54:
        case 0x55:
        case 0x56:
        case 0x5E:
        case 0x5F:
        case 0x61:
        case 0x62:
        case 0x63:
        case 0x64:
        case 0x65:
        case 0x66:
        case 0x67:
        case 0x69:
        case 0x6A:
        case 0x80:
        case 0x81:
        case 0x82:
        case 0x83:
        case 0x88:
            executeGraphicsOpcode(op);
            return;
        case 0x8B:
        case 0x5A:
        case 0x5D:
        case 0x5B:
        case 0x5C:
            executeGuiOpcode(op);
            return;
        case 0x70:
        case 0x71:
        case 0x72:
            executeVideoOpcode(op);
            return;
        case 0x73:
        case 0x7D:
        case 0x7E:
        case 0x7F:
        case 0x74:
        case 0x75:
        case 0x78:
        case 0x76:
        case 0x77:
        case 0x79:
        case 0x7B:
        case 0x7A:
            executeAnimationOpcode(op);
            return;

        default:
            m_ip++;
            break;
    }
}

// -------------------------------------------------------------
// Update Loop
// -------------------------------------------------------------
void ScriptVM::shutdown() {
    m_clipTarget.reset();m_clipScratch.reset();m_clipMasks.clear();
    m_drawZoom={};m_handycamTexture.reset();m_handycamHistory={};
    flushMessageReads();
    if (m_sceneSnapshot) SDL_DestroyTexture(m_sceneSnapshot);
    m_sceneSnapshot = nullptr;
    m_sceneSnapshotPending = false;
    m_configModal.shutdown();
    m_saveLoadMenu.shutdown();
    m_textboxUI.shutdown();

    for (auto& pair : m_bgCache) {
        if (pair.second) SDL_DestroyTexture(pair.second);
    }
    m_bgCache.clear();

    // Several roles can share one font. Compare all original pointers before
    // clearing them, and release each owned font exactly once.
    TTF_Font* fonts[] = {m_font, m_dialogueFont, m_historyFont, m_jpFont};
    for (int i = 0; i < 4; ++i) {
        if (!fonts[i]) continue;
        bool alreadyClosed = false;
        for (int j = 0; j < i; ++j) {
            if (fonts[j] == fonts[i]) alreadyClosed = true;
        }
        if (!alreadyClosed) TTF_CloseFont(fonts[i]);
    }
    m_font = nullptr;
    m_dialogueFont = nullptr;
    m_historyFont = nullptr;
    m_jpFont = nullptr;

    m_animations.clear();
    m_uiLayerMgr.clear();
    if (m_bgTransition.streamingTex) {
        SDL_DestroyTexture(m_bgTransition.streamingTex);
        m_bgTransition.streamingTex = nullptr;
    }
    m_bgImageCache.clear();

    m_videoPlayer.stop();
    if (m_bootWait.texture) {
        SDL_DestroyTexture(m_bootWait.texture);
        m_bootWait.texture = nullptr;
    }
    clearWeather();
}

} // namespace OpenEXhibit
