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

void ScriptVM::executeSystemOpcode(const RldOpcode& op) {
    switch (op.op) {
        case 0x42:
            if(op.strs.empty()||!m_textboxUI.defineDialog(op.strs[0]))std::cerr<<"[ScriptVM] Invalid dialog definition\n";
            ++m_ip;break;
        case 0x41:
            if(op.args.size()>=4)openScriptDialog(op.args[0],op.args[1],op.args[2],op.args[3]);
            else std::cerr<<"[ScriptVM] Incomplete user dialog call\n";
            ++m_ip;break;

        case 0x47: { // Clear CSV v2: high nibble is not a lite debug flag.
            const auto fields=op.strs.empty()?std::vector<std::string>{}:definitionFields(op.strs[0]);
            if(op.parameterVersion==2 && fields.size()==22) {
                try {
                    std::array<int32_t,22> definition;
                    for(size_t i=0;i<definition.size();++i)definition[i]=std::stol(fields[i]);
                    m_debugDefinition=definition;
                    if((uint32_t(definition[0])&0x0fffffff)!=0)
                        std::cerr<<"[ScriptVM] Legacy debug UI requested; definition retained, panel unavailable\n";
                } catch(const std::exception&) {std::cerr<<"[ScriptVM] Invalid debug definition\n";}
            } else std::cerr<<"[ScriptVM] Unsupported debug definition layout\n";
            ++m_ip;break;
        }
        case 0x6B: {
            const auto fields=op.strs.empty()?std::vector<std::string>{}:definitionFields(op.strs[0]);
            if(fields.size()!=48)std::cerr<<"[ScriptVM] Invalid key definition\n";
            else try {
                std::vector<KeyBinding> bindings;
                for(int i=0;i<16;++i) {
                    const int id=std::stoi(fields[3*i]);
                    SDL_Keycode key=SDLK_UNKNOWN;
                    if(id==0)key=SDLK_ESCAPE;
                    else if(id>=1&&id<=9)key=SDLK_F1+id-1;
                    else if(id==10)key=SDLK_BACKSPACE;
                    else if(id==11)key=SDLK_PAGEUP;
                    else if(id==12)key=SDLK_PAGEDOWN;
                    else if(id>=65&&id<=90)key=SDLK_a+id-65;
                    const int action=std::stoi(fields[3*i+1]),value=std::stoi(fields[3*i+2]);
                    if(key!=SDLK_UNKNOWN)bindings.push_back({key,action,value});
                }
                m_keyBindings=std::move(bindings);
            } catch(const std::exception&) {std::cerr<<"[ScriptVM] Invalid key definition\n";}
            ++m_ip;break;
        }

        case 0x0B: { // SYSTEM_CALL / EXTENSION
            if (!op.strs.empty() && m_engine) {
                std::stringstream ss(op.strs[0]);
                std::string token;
                std::vector<std::string> parts;
                while (std::getline(ss, token, ',')) parts.push_back(token);
                if (!parts.empty()) {
                    int cmd = -1;
                    try { cmd = std::stoi(parts[0]); } catch (...) {}
                    if (cmd == 47) {
                        if (!m_gameState.applyScriptTitleCommand(op.strs[0])) {
                            std::cerr << "[ScriptVM] Invalid scenario title at "
                                      << m_currentScriptPath << ':' << m_ip << '\n';
                        }
                    } else if(cmd==43 && parts.size()>=7) {
                        try {openScriptDialog(std::stoi(parts[3]),std::stoi(parts[4]),std::stoi(parts[5]),std::stoi(parts[6]));}
                        catch(const std::exception& error){std::cerr<<"[ScriptVM] Dialog call: "<<error.what()<<'\n';}
                    } else if (cmd == 46 && parts.size() == 7 && parts[3].size() > 1 &&
                               parts[4].size() > 1 && parts[3][0] == 'R' && parts[4][0] == 'R' &&
                               parts[5] == "true") {
                        try {
                            const int first = std::stoi(parts[3].substr(1));
                            const int last = std::stoi(parts[4].substr(1));
                            if (first >= 0 && last < EngineConfig::instance().storyRegisterCount)
                                for (int index = first; index <= last; ++index)
                                    m_gameState.setScriptR(index, m_gameState.evaluateScriptValue(parts[6]));
                        } catch (const std::exception& error) {
                            std::cerr << "[ScriptVM] Invalid register range: " << error.what() << '\n';
                        }
                    } else if (cmd == 39 && parts.size() >= 6) {
                        try {
                            const int domain = std::stoi(parts[3]);
                            std::stringstream ids(parts[5]);
                            std::string token;
                            while (std::getline(ids, token, '.')) {
                                int first, last;
                                if (token.empty()) continue;
                                if (token.front() == '(') {
                                    const auto dash = token.find('-');
                                    if (dash == std::string::npos) break;
                                    first = std::stoi(token.substr(1, dash - 1));
                                    last = std::stoi(token.substr(dash + 1));
                                } else {
                                    first = last = std::stoi(token);
                                }
                                if (first < 0 || last >= int(m_gameState.getAllRegisters().size())) continue;
                                for (int id = first; id <= last; ++id) m_gameState.recordExperience(domain, id);
                            }
                        } catch (const std::exception& error) {
                            std::cerr << "[ScriptVM] Invalid experience command: " << error.what() << '\n';
                        }
                    } else if(cmd==40 && parts.size()>=8){
                        // RetouchResManager::isExperience*, cmdExHIBIT case 0x28.
                        try{
                            const int domain=std::stoi(parts[3]),layer=std::stoi(parts[parts.size()-2]),item=std::stoi(parts.back());
                            std::stringstream resources(parts[4]);std::string value;bool unlocked=false;
                            while(std::getline(resources,value,'.'))if(m_gameState.hasExperiencedResource(domain,std::stoi(value))){unlocked=true;break;}
                            if(!unlocked)m_uiLayerMgr.controlButton(layer,item,2);
                        }catch(const std::exception& e){std::cerr<<"[ScriptVM] Gallery availability: "<<e.what()<<'\n';}
                    } else if(cmd==42 && parts.size()>=5){
                        try{if(std::stoi(parts[3])==1 && openGalleryViewer(parts[4])){++m_ip;return;}}
                        catch(const std::exception& e){std::cerr<<"[ScriptVM] CG viewer: "<<e.what()<<'\n';}
                    } else if(cmd==49 && parts.size()>=8){
                        try{if(m_gameState.evalCondition(parts[7]))m_uiLayerMgr.selectToggle(m_gameState.evaluateScriptValue(parts[3]),m_gameState.evaluateScriptValue(parts[4]),std::stoi(parts[5])!=0);}
                        catch(const std::exception& e){std::cerr<<"[ScriptVM] Toggle control: "<<e.what()<<'\n';}
                    } else if (cmd == 26 && parts.size() >= 7) {
                        // Command 26: Static overlay image (e.g. "powered by RETOUCH" at 24, 542, layer 85)
                        std::string imgPath = parts[3];
                        try {
                            int x = std::stoi(parts[4]);
                            int y = std::stoi(parts[5]);
                            int layerId = std::stoi(parts[6]);
                            m_uiLayerMgr.createLayer(layerId, x, y, 0, 0, imgPath, m_engine->getRenderer());
                        } catch (...) {}
                    } else if (cmd == 29 && parts.size() >= 5) {
                        // Command 29: Disable button (e.g. disable button 12 Extra or button 11 Load)
                        try {
                            int layerId = std::stoi(parts[3]);
                            int btnId = std::stoi(parts[4]);
                            m_uiLayerMgr.setButtonEnabled(layerId, btnId, false);
                        } catch (...) {}
                    } else if (cmd == 2 && parts.size() >= 3) {
                        // Original Load menu. Advance once before yielding; cancellation
                        // resumes title.rld with R=0 instead of re-executing this opcode.
                        try {
                            const int reg = std::stoi(parts[1]);
                            const int x = parts.size() > 3 ? std::stoi(parts[3]) : -12345;
                            const int y = parts.size() > 4 ? std::stoi(parts[4]) : -12345;
                            if (openSaveLoadMenu(SaveLoadMode::Load, reg, x, y)) {
                                ++m_ip;
                                return;
                            }
                            if (reg >= 0) m_gameState.setScriptR(reg, 0);
                        } catch (const std::exception& error) {
                            std::cerr << "[ScriptVM] Invalid Load menu call: " << error.what() << '\n';
                        }
                    } else if (cmd == 8) {
                        // Command 8: Open Native Settings (Config) Modal
                        std::cout << "[ScriptVM] Opening Settings (Config) Modal via Op 0x0B cmd 8" << std::endl;
                        ++m_ip; // Modal callbacks never advance the instruction pointer.
                        openConfigMenu(true);
                        return;
                    }
                }
            }
            m_ip++;
            break;
        }

        case 0x0C: { // Original automatic save: skip once after restoring this block
            if(m_scriptBlockCounter!=m_gameState.getCommittedScriptR(3)) {
                std::string error;
                const std::string* memo=op.strs.empty()||op.strs[0].empty()?nullptr:&op.strs[0];
                if(!saveOriginalAutoSlot(memo,error))
                    std::cerr<<"[AutoSave] "<<m_currentScriptPath<<':'<<m_ip<<": "<<error<<'\n';
            } else {
                std::cout<<"[AutoSave] Skipped restored block "<<m_originalBlockId<<'\n';
            }
            m_gameState.setCommittedScriptR(3,-1);
            ++m_ip;
            break;
        }

        default: break; // Dispatch assigns only this subsystem's opcodes.
    }
}
} // namespace OpenEXhibit
