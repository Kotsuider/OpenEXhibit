#include "script_vm.h"
#include "engine.h"
#include "engine_config.h"
#include "save_storage.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>

namespace fs = std::filesystem;
namespace OpenEXhibit {

void ScriptVM::quickSave(int slot) {
    if (slot < 1) slot = 1;
    std::string userDir = EngineConfig::instance().userFolder;
    if (!fs::exists(userDir)) {
        std::error_code ec;
        fs::create_directories(userDir, ec);
    }
    std::string savePath = userDir + "/quicksave" + std::to_string(slot) + ".dat";

    std::vector<uint8_t> sceneBytes;
    try{sceneBytes=captureQuickScene().serialize();}
    catch(const std::exception& error){std::cerr<<"[ScriptVM] Cannot capture quick scene: "<<error.what()<<'\n';return;}
    std::ostringstream out(std::ios::out|std::ios::binary);

    uint32_t magic = 0x5653514F; // 'OQSV'
    out.write(reinterpret_cast<const char*>(&magic), 4);

    // Current script path & IP
    uint32_t pathLen = static_cast<uint32_t>(m_currentScriptPath.size());
    out.write(reinterpret_cast<const char*>(&pathLen), 4);
    out.write(m_currentScriptPath.data(), pathLen);

    uint64_t ipVal = static_cast<uint64_t>(m_ip);
    out.write(reinterpret_cast<const char*>(&ipVal), 8);

    // Visual & Audio state
    out.write(reinterpret_cast<const char*>(&m_currentBgId), sizeof(m_currentBgId));
    int bgmId = m_engine ? m_engine->getAudioManager().getCurrentBgmId() : -1;
    out.write(reinterpret_cast<const char*>(&bgmId), sizeof(bgmId));

    // Dialogue State
    uint32_t spkLen = static_cast<uint32_t>(m_dialogue.speaker.size());
    out.write(reinterpret_cast<const char*>(&spkLen), 4);
    out.write(m_dialogue.speaker.data(), spkLen);

    uint32_t txtLen = static_cast<uint32_t>(m_dialogue.text.size());
    out.write(reinterpret_cast<const char*>(&txtLen), 4);
    out.write(m_dialogue.text.data(), txtLen);

    out.write(reinterpret_cast<const char*>(&m_dialogue.voiceId), sizeof(m_dialogue.voiceId));
    out.write(reinterpret_cast<const char*>(&m_dialogue.textboxVisible), sizeof(m_dialogue.textboxVisible));

    // GameState Registers
    const auto& regs = m_gameState.getAllRegisters();
    uint32_t numRegs = static_cast<uint32_t>(regs.size());
    out.write(reinterpret_cast<const char*>(&numRegs), 4);
    out.write(reinterpret_cast<const char*>(regs.data()), numRegs * sizeof(int32_t));

    // Active Characters
    const auto& chars = m_charMgr.getActiveCharacters();
    uint32_t numChars = static_cast<uint32_t>(chars.size());
    out.write(reinterpret_cast<const char*>(&numChars), 4);
    for (const auto& [id, st] : chars) {
        out.write(reinterpret_cast<const char*>(&st.charId), sizeof(int));
        out.write(reinterpret_cast<const char*>(&st.poseId), sizeof(int));
        out.write(reinterpret_cast<const char*>(&st.faceId), sizeof(int));
        out.write(reinterpret_cast<const char*>(&st.slot), sizeof(int));
        bool vis = st.visible;
        out.write(reinterpret_cast<const char*>(&vis), sizeof(bool));
    }

    // Optional extension: retain the legacy prefix and add separated story R.
    const uint32_t storyMagic = 0x31545352; // RST1
    auto story = m_gameState.storySnapshot();
    if(story.size()>77)story[77]=m_textboxUI.currentStyleId();
    const uint32_t storyCount = static_cast<uint32_t>(story.size());
    out.write(reinterpret_cast<const char*>(&storyMagic), 4);
    out.write(reinterpret_cast<const char*>(&storyCount), 4);
    out.write(reinterpret_cast<const char*>(story.data()), story.size() * sizeof(int32_t));
    const uint32_t controlsMagic=0x31565443; // Optional CTV1, following RST1
    const int32_t controlsDepth=m_textboxUI.controlsDepth();
    out.write(reinterpret_cast<const char*>(&controlsMagic),4);
    out.write(reinterpret_cast<const char*>(&controlsDepth),4);
    const uint32_t blockMagic=0x31564b42; // BKV1 runtime counter, no change to legacy fields.
    out.write(reinterpret_cast<const char*>(&blockMagic),4);
    out.write(reinterpret_cast<const char*>(&m_scriptBlockCounter),4);

    const uint32_t sceneMagic=0x31584651; // Optional QFX1: pixels, layers and effect programs.
    const uint32_t sceneLength=uint32_t(sceneBytes.size());
    out.write(reinterpret_cast<const char*>(&sceneMagic),4);out.write(reinterpret_cast<const char*>(&sceneLength),4);
    out.write(reinterpret_cast<const char*>(sceneBytes.data()),sceneBytes.size());
    const auto encoded=out.str();const std::vector<uint8_t> bytes(encoded.begin(),encoded.end());std::string writeError;
    if(!commitSaveIndex(userDir,fs::path(savePath).filename().string(),bytes,writeError)){
        std::cerr<<"[ScriptVM] Cannot commit quick save: "<<writeError<<'\n';return;
    }


    // If saving slot 1, keep userdata/quicksave.dat in sync for compatibility
    if (slot == 1) {
        std::error_code ec;
        fs::copy_file(savePath, userDir + "/quicksave.dat", fs::copy_options::overwrite_existing, ec);
    }

    // Mark Q0 flag so title/menu knows save data exists
    m_gameState.setQ(0, 1);

    m_textboxUI.showQuickSaveNotice(slot);
    if (m_engine) {
        if (m_textboxUI.confirmationSound() >= 0)
            m_engine->getAudioManager().playSfx(m_textboxUI.confirmationSound());
    }
    std::cout << "[*] [ScriptVM] Quick saved to " << savePath << " (script=" << m_currentScriptPath << ", IP=" << m_ip << ")" << std::endl;
}

void ScriptVM::quickLoad(int slot) {
    std::string userDir = EngineConfig::instance().userFolder;
    std::string savePath;

    if (slot == 0) {
        // Load newest save among slots 1..3 and legacy quicksave.dat
        std::string newestPath;
        fs::file_time_type newestTime;
        bool found = false;

        for (int s = 1; s <= 3; ++s) {
            std::string p = userDir + "/quicksave" + std::to_string(s) + ".dat";
            if (fs::exists(p)) {
                auto t = fs::last_write_time(p);
                if (!found || t > newestTime) {
                    newestTime = t;
                    newestPath = p;
                    found = true;
                }
            }
        }
        if (!found) {
            std::string p = userDir + "/quicksave.dat";
            if (fs::exists(p)) {
                newestPath = p;
                found = true;
            }
        }

        if (!found) {
            std::cout << "[ScriptVM] No quicksave data found!" << std::endl;
            m_locationBadge.show("セーブデータがありません (No Save Data)", 2000);
            return;
        }
        savePath = newestPath;
    } else {
        savePath = userDir + "/quicksave" + std::to_string(slot) + ".dat";
        if (!fs::exists(savePath) && slot == 1) {
            savePath = userDir + "/quicksave.dat";
        }
    }

    if (!fs::exists(savePath)) {
        std::cout << "[ScriptVM] Save slot " << slot << " does not exist: " << savePath << std::endl;
        m_locationBadge.show("セーブデータがありません (No Save Data)", 2000);
        return;
    }

    if (!m_applyingQuickLoad) {
        if (m_quickLoadPhase != 0) return;
        m_pendingQuickLoadSlot = slot;
        m_quickLoadPhase = 1;
        m_textboxUI.closePopup();
        m_textboxUI.closeBacklog();
        m_fader.startFadeOut(300);
        return;
    }

    std::ifstream in(utf8Path(savePath), std::ios::binary);
    if (!in.is_open()) {
        std::cerr << "[-] [ScriptVM] Could not open quicksave file: " << savePath << std::endl;
        return;
    }

    uint32_t magic = 0;
    in.read(reinterpret_cast<char*>(&magic), 4);
    if (magic != 0x5653514F) {
        std::cerr << "[-] [ScriptVM] Invalid quicksave format: " << savePath << std::endl;
        return;
    }

    uint32_t pathLen = 0;
    in.read(reinterpret_cast<char*>(&pathLen), 4);
    if(!in||pathLen>1048576){std::cerr<<"[ScriptVM] Invalid quick script path\n";return;}
    std::string scriptPath(pathLen, '\0');
    in.read(&scriptPath[0], pathLen);

    uint64_t ipVal = 0;
    in.read(reinterpret_cast<char*>(&ipVal), 8);

    int bgId = -1;
    in.read(reinterpret_cast<char*>(&bgId), sizeof(bgId));

    int bgmId = -1;
    in.read(reinterpret_cast<char*>(&bgmId), sizeof(bgmId));

    uint32_t spkLen = 0;
    in.read(reinterpret_cast<char*>(&spkLen), 4);
    if(!in||spkLen>16777216)return;
    std::string speaker(spkLen, '\0');
    in.read(&speaker[0], spkLen);

    uint32_t txtLen = 0;
    in.read(reinterpret_cast<char*>(&txtLen), 4);
    if(!in||txtLen>16777216)return;
    std::string text(txtLen, '\0');
    in.read(&text[0], txtLen);

    int voiceId = -1;
    in.read(reinterpret_cast<char*>(&voiceId), sizeof(voiceId));

    bool tbVis = true;
    in.read(reinterpret_cast<char*>(&tbVis), sizeof(tbVis));

    uint32_t numRegs = 0;
    in.read(reinterpret_cast<char*>(&numRegs), 4);
    if(!in||numRegs>1000000)return;
    std::vector<int32_t> regs(numRegs);
    in.read(reinterpret_cast<char*>(regs.data()), numRegs * sizeof(int32_t));
    // System settings and unlocks are global; quick slots restore story below.
    // Keep this legacy prefix readable without rolling preferences back.

    uint32_t numChars = 0;
    in.read(reinterpret_cast<char*>(&numChars), 4);
    struct CharInfo { int cid, pid, fid, slot; bool vis; };
    if(!in||numChars>4096)return;
    std::vector<CharInfo> charList(numChars);
    for (uint32_t i = 0; i < numChars; ++i) {
        in.read(reinterpret_cast<char*>(&charList[i].cid), sizeof(int));
        in.read(reinterpret_cast<char*>(&charList[i].pid), sizeof(int));
        in.read(reinterpret_cast<char*>(&charList[i].fid), sizeof(int));
        in.read(reinterpret_cast<char*>(&charList[i].slot), sizeof(int));
        in.read(reinterpret_cast<char*>(&charList[i].vis), sizeof(bool));
    }
    if(!in){std::cerr<<"[ScriptVM] Truncated quick save prefix\n";return;}
    std::vector<int32_t> story(EngineConfig::instance().storyRegisterCount, 0);
    int32_t controlsDepth=0; // Legacy quick slots always displayed controls.
    int32_t scriptBlockCounter=0;bool hasBlockCounter=false;
    std::optional<QuickSceneState> quickScene;
    // Legacy saves mixed story values into the system array.
    std::copy_n(regs.begin(), std::min(story.size(), regs.size()), story.begin());
    if (in.peek() != std::char_traits<char>::eof()) {
        uint32_t extension = 0, count = 0;
        in.read(reinterpret_cast<char*>(&extension), 4);
        in.read(reinterpret_cast<char*>(&count), 4);
        if (extension != 0x31545352 || count != story.size()) {
            std::cerr << "[ScriptVM] Invalid story-register save extension" << std::endl;
            return;
        }
        in.read(reinterpret_cast<char*>(story.data()), story.size() * sizeof(int32_t));
        if (!in) return;
        if(in.peek()!=std::char_traits<char>::eof()) {
            uint32_t controlsMagic=0;
            in.read(reinterpret_cast<char*>(&controlsMagic),4);
            in.read(reinterpret_cast<char*>(&controlsDepth),4);
            if(!in||controlsMagic!=0x31565443||controlsDepth<0) {
                std::cerr<<"[ScriptVM] Invalid controls save extension"<<std::endl;return;
            }
            if(in.peek()!=std::char_traits<char>::eof()){
                uint32_t blockMagic=0;in.read(reinterpret_cast<char*>(&blockMagic),4);
                in.read(reinterpret_cast<char*>(&scriptBlockCounter),4);
                if(!in||blockMagic!=0x31564b42){
                    std::cerr<<"[ScriptVM] Invalid block counter extension"<<std::endl;return;
                }
                hasBlockCounter=true;
                if(in.peek()!=std::char_traits<char>::eof()){
                    uint32_t sceneMagic=0,length=0;in.read(reinterpret_cast<char*>(&sceneMagic),4);in.read(reinterpret_cast<char*>(&length),4);
                    if(!in||sceneMagic!=0x31584651||length>256u*1024*1024){std::cerr<<"[ScriptVM] Invalid quick scene extension\n";return;}
                    std::vector<uint8_t> bytes(length);in.read(reinterpret_cast<char*>(bytes.data()),length);
                    if(!in||in.peek()!=std::char_traits<char>::eof()){std::cerr<<"[ScriptVM] Truncated quick scene extension\n";return;}
                    try{quickScene=QuickSceneState::parse(bytes);}
                    catch(const std::exception& error){std::cerr<<"[ScriptVM] Invalid quick scene: "<<error.what()<<'\n';return;}
                    if(quickScene->visual.background!=bgId||quickScene->visual.script!=scriptPath||quickScene->visual.ip!=ipVal){std::cerr<<"[ScriptVM] Quick scene prefix mismatch\n";return;}
                }
            }
        }
    }
    in.close();

    if(quickScene && quickScene->waitingMenu && quickScene->menuResultRegister>=0 &&
       size_t(quickScene->menuResultRegister)>=story.size()){
        std::cerr<<"[ScriptVM] Quick menu result register is out of range\n";return;
    }
    if (quickScene && quickScene->visual.question &&
        (quickScene->waitingMenu || quickScene->visual.options.empty() ||
         size_t(quickScene->visual.questionRegister) >= story.size())) return;
    // A menu snapshot stores the continuation IP. Reject stale script layouts
    // before touching the live scene, since 5C supplies the input flags.
    if(quickScene && quickScene->waitingMenu && EngineConfig::instance().clearCS()){
        RldScript staged;
        const RldScript* script=&m_script;
        if(scriptPath!=m_currentScriptPath){
            if(!staged.loadFromFile(resolvePath(scriptPath)))return;
            script=&staged;
        }
        if(!ipVal || ipVal>script->size()){
            std::cerr<<"[ScriptVM] Invalid quick menu continuation\n";return;
        }
        const auto& menu=(*script)[size_t(ipVal)-1];
        if(menu.op!=0x5C || menu.parameterVersion!=2 || menu.args.size()!=10 ||
           menu.args[0]!=quickScene->menuGroup || menu.args[2]!=quickScene->menuResultRegister){
            std::cerr<<"[ScriptVM] Quick menu no longer matches the scenario\n";return;
        }
    }
    // Validate resources and build saved DLT textures before clearing the live scene.
    ClipMasks quickMasks;
    std::map<int,AnimSlot> quickAnimations;
    if(quickScene){
        try{quickMasks=stageMasks(quickScene->visual.filters);quickAnimations=stageQuickAnimations(*quickScene);}
        catch(const std::exception& error){std::cerr<<"[ScriptVM] Cannot restore quick scene resources: "<<error.what()<<'\n';return;}
    }

    // Restore script & IP
    if (m_currentScriptPath != scriptPath) {
        if(!loadScript(scriptPath))return;
    }
    resetTransientSceneForLoad();
    m_ip = static_cast<size_t>(ipVal);
    m_currentBgId = bgId;

    m_gameState.restoreStory(story);
    m_scriptBlockCounter=hasBlockCounter?scriptBlockCounter:story[2];
    m_originalBlockId=story[2];
    m_pendingMessageStyle=-1;
    m_textboxUI.selectStyle(story.size()>77?story[77]:0);
    m_textboxUI.restoreControlsDepth(controlsDepth);

    // Restore dialogue
    m_dialogue.speaker = speaker;
    m_dialogue.text = text;
    m_dialogue.autoCharacters=0;
    m_dialogue.voiceId = voiceId;
    m_dialogue.textboxVisible = tbVis;
    m_dialogue.currentAlpha = tbVis ? 1.0f : 0.0f;
    m_dialogue.typewriterComplete = true;
    m_dialogue.typewriterTotal = text.size();
    m_dialogue.typewriterChars = static_cast<float>(text.size());
    setDialoguePages(quickScene&&!quickScene->fullDialogue.empty()?quickScene->fullDialogue:text,quickScene?quickScene->dialoguePage:0,true);

    // Restore characters
    m_drawZoom = {};
    m_preparedCharacterMoves.clear();
    m_characterEnterBatch={};
    m_charMgr.clearAll();
    for (const auto& c : charList) {
        if (c.vis) {
            m_charMgr.setCharacter(c.cid, c.pid, c.fid, c.slot);
        }
    }

    if(quickScene){
        try{restoreQuickScene(*quickScene);applyFilters(quickScene->visual.filters,false,std::move(quickMasks));}
        catch(const std::exception& error){std::cerr<<"[ScriptVM] Cannot restore quick scene: "<<error.what()<<'\n';return;}
        m_animations=std::move(quickAnimations);
    }

    // Restore Audio
    if (m_engine) {
        if(quickScene&&quickScene->visual.nativeSoundKnown){
            m_engine->getAudioManager().restoreNativeSound(quickScene->visual.nativeSound);
        } else if (bgmId > 0) {
            m_engine->getAudioManager().playBgm(bgmId,600,quickScene?quickScene->visual.bgmVolume:144,quickScene?quickScene->visual.bgmLoop:true);
        } else {
            m_engine->getAudioManager().stopBgm(600);
        }
        if (m_textboxUI.confirmationSound() >= 0)
            m_engine->getAudioManager().playSfx(m_textboxUI.confirmationSound());
    }

    m_textboxUI.setHidden(false);
    m_textboxUI.setAutoMode(false);m_textboxUI.setSkipMode(false);
    if(quickScene && quickScene->waitingMenu){
        m_menuTargetReg=quickScene->menuResultRegister;
        m_menuTimeout=quickScene->visual.filters.menuRemaining;m_menuStarted=scriptTicks();
        m_uiLayerMgr.setSelectGroup(quickScene->menuGroup);
        m_vmState=VmState::WaitingMenu;
    } else if (quickScene && quickScene->visual.question) {
        m_questionResultRegister = quickScene->visual.questionRegister;
        m_textboxUI.openQuestion(quickScene->visual.options);
        m_vmState = VmState::WaitingQuestion;
    } else m_vmState = VmState::WaitingDialogue;

    m_locationBadge.show("クイックロードしました (Quick Loaded)", 2000);
    if(!quickScene)restoreSceneFilters();
    std::cout << "[*] [ScriptVM] Quick loaded successfully (script=" << scriptPath << ", IP=" << m_ip << ")" << std::endl;
}


} // namespace OpenEXhibit
