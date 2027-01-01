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

namespace {

std::string cleanFurigana(const std::string& input) {
    std::string out;
    size_t i = 0;
    while (i < input.size()) {
        if (input.substr(i, 3) == "《") {
            i += 3;
            size_t colon = input.find(':', i);
            size_t close = input.find("》", i);
            if (colon != std::string::npos && close != std::string::npos && colon < close) {
                out += input.substr(i, colon - i);
                i = close + 3;
                continue;
            }
        }
        out += input[i++];
    }
    return out;
}

bool isNarrationSpeaker(const std::string& speaker) {
    if (speaker.empty()) return true;
    // UTF-8 "記述" (\xE8\xA8\x98\xE8\xBF\xB0)
    if (speaker.find("記述") != std::string::npos) return true;
    // Shift-JIS / CP932 "記述" (\x8B\x4C\x8F\x71)
    static const std::string sjisKijutsu = "\x8B\x4C\x8F\x71";
    if (speaker.find(sjisKijutsu) != std::string::npos) return true;
    return false;
}

std::vector<size_t> getUtf8CharOffsets(const std::string& str) {
    std::vector<size_t> offsets;
    offsets.push_back(0);
    size_t i = 0;
    while (i < str.size()) {
        unsigned char c = static_cast<unsigned char>(str[i]);
        if ((c & 0x80) == 0) {
            i += 1;
        } else if ((c & 0xE0) == 0xC0) {
            i += 2;
        } else if ((c & 0xF0) == 0xE0) {
            i += 3;
        } else if ((c & 0xF8) == 0xF0) {
            i += 4;
        } else {
            i += 1;
        }
        if (i <= str.size()) {
            offsets.push_back(i);
        }
    }
    return offsets;
}

} // anonymous namespace

void ScriptVM::executeTextOpcode(const RldOpcode& op) {
    switch (op.op) {
        case 0x0A: { // liteSetReg: string register T, legacy and CSV v1
            if (!m_gameState.applyScriptTextAssignment(op.args, op.strs, op.parameterVersion)) {
                std::cerr << "[ScriptVM] Unsupported text assignment at "
                          << m_currentScriptPath << ':' << m_ip << '\n';
            }
            ++m_ip;
            break;
        }

        case 0x12: { // TEXTBOX_VISIBILITY
            if (!op.args.empty()) {
                m_dialogue.textboxVisible = (op.args[0] != 0);
                m_dialogue.textboxFadeMs = (op.args.size() > 1) ? op.args[1] : 0;
            }
            m_ip++;
            break;
        }

        case 0x13: { // cmdCtrlView -> UxLocalCtrl::enter/leave (nested)
            if (!op.args.empty()) m_textboxUI.setControlsView(op.args[0] != 0);
            m_ip++;
            break;
        }

        case 0x15: { // CMD_QUESTION: register, flags, default, option IDs...
            std::vector<std::pair<int, std::string>> options;
            for (size_t i = 0; i < 9 && i + 3 < op.args.size() && i < op.strs.size(); ++i) {
                if (op.args[i + 3] > 0 && op.strs[i] != "*" && !op.strs[i].empty())
                    options.emplace_back(op.args[i + 3], EngineConfig::instance().remapText(op.strs[i]));
            }
            if (!op.args.empty() && !options.empty()) {
                m_questionResultRegister = op.args[0];
                m_textboxUI.openQuestion(options);
                m_vmState = VmState::WaitingQuestion;
            } else {
                std::cerr << "[ScriptVM] Empty or unsupported question at " << m_ip << std::endl;
            }
            m_ip++;
            break;
        }

        case 0x1C: { // DIALOGUE
            // v3 supplies the sixth print parameter explicitly. All observed
            // records keep the same sentinel used implicitly by v1 and v2.
            if(op.parameterVersion==3 && (op.args.size()!=13 || op.args[12]!=-1))
                std::cerr<<"[ScriptVM] "<<m_currentScriptPath<<':'<<m_ip<<" unsupported 1C v3 print extension\n";
            std::string spk = (op.strs.empty() || isNarrationSpeaker(op.strs[0])) ? "" : op.strs[0];
            std::string txt = (op.strs.size() > 1) ? cleanFurigana(op.strs[1]) : "";
            int voiceId = (op.args.size() > 1) ? op.args[1] : -1;
            if(EngineConfig::instance().legacyRetouch)voiceId=-1; // message numbers only in this unvoiced release
            if(!m_charMgr.isVoiceAllowed(op.args.empty()?-1:op.args[0]))voiceId=-1;

            const auto encoding = EngineConfig::instance().rldEncodingFor(m_currentScriptPath);
            if (encoding == RldEncoding::Auto || encoding == RldEncoding::Cp932) {
                // The original counts CP932 units before translation-font remapping.
                try { m_dialogue.autoCharacters = saveTextToCp932(txt).size() - 1; }
                catch (...) { m_dialogue.autoCharacters = getUtf8CharOffsets(txt).size() - 1; }
            } else {
                m_dialogue.autoCharacters = getUtf8CharOffsets(txt).size() - 1;
            }
            spk = EngineConfig::instance().remapText(spk);
            txt = EngineConfig::instance().remapText(txt);

            m_dialogue.clearTextRemainingMs=m_dialogue.clearTextDurationMs=0;
            m_dialogue.speaker = spk;
            // ClearCS prints a name followed by a newline in styles without
            // a separate name area. Keep history and read tracking independent.
            if(EngineConfig::instance().clearCS() && !spk.empty() && m_textboxUI.inlineSpeaker())
                setDialoguePages(spk+"\n"+txt);
            else setDialoguePages(txt);
            m_dialogue.voiceId = voiceId;
            m_dialogue.textboxVisible = true;

            m_autoTimerMs = 0;
            m_skipTimerMs = 0;
            m_textboxUI.setVoiceId(voiceId);
            m_textboxUI.addBacklogEntry(spk, txt, voiceId);

            const int message = op.args.size()>1?op.args[1]:-1;
            const int readRegister=messageReadRegister(message);
            m_messageWasRead=false;
            if(readRegister>=0){
                const uint32_t bit=1u<<(message&31);
                const uint32_t value=m_gameState.getR(readRegister);
                m_messageWasRead=(value&bit)!=0;
                if(!m_messageWasRead){m_gameState.setR(readRegister,value|bit);m_newReadBits[readRegister]|=bit;}
            }
            const bool allowSkip=m_messageWasRead||(m_gameState.getR(10)&0xf0)!=0;
            if(!allowSkip)m_textboxUI.setSkipMode(false);
            const Uint8* kState = SDL_GetKeyboardState(nullptr);
            bool isCtrl = allowSkip && kState && (kState[SDL_SCANCODE_LCTRL] || kState[SDL_SCANCODE_RCTRL]);

            if (m_textboxUI.isSkipMode() || isCtrl) {
                m_dialogue.typewriterChars = static_cast<float>(m_dialogue.typewriterTotal);
                m_dialogue.typewriterComplete = true;
            }

            if (voiceId > 0 && m_engine && !isCtrl && !m_textboxUI.isSkipMode() && m_charMgr.isVoiceAllowed(op.args.empty()?-1:op.args[0])) {
                const int character = op.args.empty() ? -1 : op.args[0];
                m_currentVoiceCharacter=character;
                const bool individual = m_gameState.getR(30) != 0 && character >= 0;
                const int mute = m_gameState.getR(individual ? 43 + character * 2 : 40);
                const int volume = m_gameState.getR(individual ? 44 + character * 2 : 41);
                m_engine->getAudioManager().setVoiceVolume(mute ? 0 : volume);
                m_engine->getAudioManager().playVoice(voiceId);
            }

            m_vmState = VmState::WaitingDialogue;
            m_ip++;
            break;
        }

        case 0x1E: { // RetouchPrintManager::clear(bool, duration)
            const int duration=op.args.size()>1?std::max(0,op.args[1]):0;
            m_dialogue.clearTextDurationMs=duration;
            m_dialogue.clearTextRemainingMs=duration;
            if(duration>0){
                m_waitTimerMs=duration;
                m_vmState=VmState::WaitingDelay;
            }else{
                clearDialogueText();
                if(!op.args.empty()&&op.args[0]!=0)m_dialogue.speaker.clear();
            }
            ++m_ip;
            break;
        }

        case 0x48: { // messageFrame: change definition, retain font override
            int requested=-1, closeOverride=-1;
            if(op.parameterVersion==2 && !op.strs.empty()){
                try {
                    const auto fields=vm_detail::definitionFields(op.strs[0]);
                    if(fields.size()!=2)throw std::runtime_error("expected two style fields");
                    requested=m_gameState.evaluateScriptValue(fields[0]);
                    closeOverride=std::stoi(fields[1]);
                }catch(const std::exception& e){
                    std::cerr<<"[ScriptVM] "<<m_currentScriptPath<<':'<<m_ip<<" 48 v2: "<<e.what()<<'\n';
                    ++m_ip;break;
                }
            }else if(!op.args.empty()){
                requested=op.args[0];
                if(op.parameterVersion>=1 && op.args.size()>1)closeOverride=op.args[1];
            }else{++m_ip;break;}
            {
                const int style=m_textboxUI.resolveStyleId(requested);
                if(EngineConfig::instance().legacyRetouch && op.args.size()>2 && op.args[2])
                    m_textboxUI.setPreferredStyle(style);
                const bool showing=m_dialogue.textboxVisible;
                // Original does nothing for a visible frame already using the
                // requested id; -1 explicitly refreshes the current definition.
                if(!showing||requested==-1||requested!=m_textboxUI.currentStyleId()) {
                    if(showing) {
                        m_dialogue.speaker.clear();clearDialogueText();
                        m_dialogue.clearTextRemainingMs=m_dialogue.clearTextDurationMs=0;
                    }
                    const int closeMs=closeOverride>=0?closeOverride:std::max(0,m_gameState.getR(22));
                    if(showing&&closeMs>0) {
                        m_pendingMessageStyle=style;
                        m_messageStyleCloseMs=closeMs;
                        m_dialogue.textboxVisible=false;
                        m_waitTimerMs=closeMs;m_vmState=VmState::WaitingDelay;
                    } else {
                        const int applied=m_textboxUI.selectStyle(style);
                        if(applied>=0)m_gameState.setScriptR(77,applied);
                        else std::cerr<<"[ScriptVM] Cannot select message style "<<style<<'\n';
                        if(showing)m_dialogue.currentAlpha=0;
                    }
                }
            }
            ++m_ip;
            break;
        }

        default: break; // Dispatch assigns only this subsystem's opcodes.
    }
}
void ScriptVM::setDialoguePages(const std::string& text,size_t page,bool showAll){
    m_dialogue.fullText=text;m_dialogue.pages=m_textboxUI.paginateDialogue(text);
    m_dialogue.page=std::min(page,m_dialogue.pages.size()-1);m_dialogue.text=m_dialogue.pages[m_dialogue.page];
    m_dialogue.typewriterOffsets=getUtf8CharOffsets(m_dialogue.text);
    m_dialogue.typewriterTotal=m_dialogue.typewriterOffsets.empty()?0:m_dialogue.typewriterOffsets.size()-1;
    m_dialogue.typewriterChars=showAll?float(m_dialogue.typewriterTotal):0.f;
    m_dialogue.typewriterComplete=showAll||!m_dialogue.typewriterTotal;
    if(m_dialogue.pages.size()>1)m_dialogue.autoCharacters=m_dialogue.typewriterTotal;
    m_autoTimerMs=m_skipTimerMs=0;
}
void ScriptVM::advanceDialogue(){
    if(!m_dialogue.typewriterComplete){m_dialogue.typewriterChars=float(m_dialogue.typewriterTotal);m_dialogue.typewriterComplete=true;return;}
    if(m_dialogue.page+1<m_dialogue.pages.size()){
        const auto full=m_dialogue.fullText;setDialoguePages(full,m_dialogue.page+1);return;
    }
    m_vmState=VmState::Running;
}
} // namespace OpenEXhibit
