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
#include <cstdlib>

namespace OpenEXhibit {
using namespace vm_detail;

// cmdExHIBIT 50: expand @expressions into digits, literal indices into individual cells.
void ScriptVM::drawSystemStrip(const std::vector<std::string>& fields) {
    const int id=m_gameState.evaluateScriptValue(fields.at(3));
    const int x=m_gameState.evaluateScriptValue(fields.at(4)), y=m_gameState.evaluateScriptValue(fields.at(5));
    const int count=std::stoi(fields.at(7));
    const auto flags=std::stoul(fields.at(8),nullptr,0);
    GyuImage strip;
    if(id<0 || count<=0 || !GyuLoader::loadFromFile(fields.at(6),strip) || strip.width<count)
        throw std::runtime_error("invalid strip");
    const int w=strip.width/count;
    std::vector<int> cells;
    std::istringstream input(fields.at(9));
    for(std::string token;std::getline(input,token,'.');){
        if(token.empty())continue;
        if(token[0]=='@'){
            const auto value=m_gameState.evaluateScriptValue(token.substr(1));
            for(char c:std::to_string(value))if(c>='0'&&c<='9')cells.push_back(c-'0');
        }else cells.push_back(std::stoi(token));
    }
    if(cells.empty() || cells.size()>8192u/unsigned(w))return;
    auto* renderer=m_engine->getRenderer();
    if(!m_uiLayerMgr.hasLayer(id))
        m_uiLayerMgr.createLayer(id,0,0,int(cells.size())*w,strip.height,"",nullptr);
    else if((flags&0x8000) && x==0 && y==0 && EngineConfig::instance().clearCS())
        m_uiLayerMgr.growClearedStrip(id,int(cells.size())*w,strip.height);
    auto* dst=m_uiLayerMgr.layerSurface(id);
    if(!dst)return;
    if(flags&0x8000)std::fill(dst->pixels.begin(),dst->pixels.end(),0);
    for(size_t i=0;i<cells.size();++i){
        if(cells[i]<0 || cells[i]>=count)continue;
        for(int row=0;row<strip.height;++row)for(int col=0;col<w;++col){
            const int64_t dx=int64_t(x)+int(i)*w+col,dy=int64_t(y)+row;
            if(dx<0 || dy<0 || dx>=dst->width || dy>=dst->height)continue;
            const auto* src=&strip.pixels[(size_t(row)*strip.width+cells[i]*w+col)*4];
            auto* out=&dst->pixels[(size_t(dy)*dst->width+dx)*4];
            std::copy_n(src,4,out);
        }
    }
    dst->sourceDepth=32;dst->indices.clear();dst->palette.clear();
    dst->hasAlphaStream=true;
    if(!m_uiLayerMgr.publishSurface(id,renderer))throw std::runtime_error("cannot publish strip");
}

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

        case 0xC0: {
            const auto c=definitionFields(op.strs.empty()?"":op.strs[0]);
            m_scriptTimer={};
            if(c.size()==3){
                m_scriptTimer.active=true;
                m_scriptTimer.started=scriptTicks();
                m_scriptTimer.interruptible=(std::strtol(c[1].c_str(),nullptr,10)&1)!=0;
                m_scriptTimer.target=c[2];
            }
            ++m_ip;break;
        }
        case 0xC1: {
            if(op.args.size()==5 && m_scriptTimer.active){
                const int low=std::max(0,op.args[1]);
                const int high=op.args[2]<0?low:op.args[2];
                const Uint32 elapsed=scriptTicks()-m_scriptTimer.started;
                const bool early=elapsed<Uint32(high);
                if(op.args[3]>=0)m_gameState.setScriptR(op.args[3],early?1:0);
                if(early && elapsed<Uint32(low)){
                    m_scriptTimer.deadline=Uint32(low);
                    m_waitTimerMs=low-int(elapsed);
                    m_scriptTimer.waiting=true;
                    m_blockingScriptWait=true;
                    m_vmState=VmState::WaitingDelay;
                }
            }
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
                    if(cmd==24){
                        const int slot=m_pendingSlot;
                        m_pendingSlot=-1;m_deferredLoad=false;
                        if(slot>=0){
                            std::string error;
                            const bool ok=(!m_pendingAuto && EngineConfig::instance().enhancedSaves)
                                ?loadEnhancedSlot(slot,error)
                                :loadOriginalSlot(m_pendingAuto?OriginalSaveKind::Auto:OriginalSaveKind::User,slot,error);
                            if(ok)return;
                            std::cerr<<"[ScriptVM] Prepared load: "<<error<<'\n';
                        }
                    }else if(cmd==27){m_textboxUI.setSkipMode(false);m_skipTimerMs=0;}
                    else if(cmd==28){m_textboxUI.setAutoMode(false);m_autoTimerMs=0;}
                    else if(cmd==30||cmd==35||cmd==38||cmd==41||cmd==50){
                        try{
                            const int index=cmd==50?0:std::stoi(parts.at(3));
                            if(cmd==30 && unsigned(index)<m_systemTargets.size())m_systemTargets[index]=parts.at(4);
                            if(cmd==35 && index==0)m_uiLayerMgr.setHoverSound(std::stoi(parts.at(4)));
                            if(cmd==38 && unsigned(index)<32){
                                const int base=m_gameState.getR(15);
                                if(base>0 && base<INT32_MAX-4){
                                    const uint32_t mask=1u<<index,old=m_gameState.getR(base+4);
                                    m_gameState.setR(base+4,m_gameState.evaluateScriptValue(parts.at(4))?(old|mask):(old&~mask));
                                }
                            }
                            if(cmd==41 && unsigned(index)<8 && std::stoi(parts.at(4))>=0)
                                m_uiLayerMgr.exitSelectGroup(index,std::stoi(parts[4]),std::max(0,std::stoi(parts.at(5))),std::min(255,std::stoi(parts.at(6))));
                            if(cmd==50)drawSystemStrip(parts);
                        }catch(const std::exception& e){std::cerr<<"[ScriptVM] "<<m_currentScriptPath<<':'<<m_ip<<" system "<<cmd<<": "<<e.what()<<'\n';}
                    }else if (cmd == 47) {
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
                            m_pendingSlot=-1;m_deferredLoad=false;
                            // A scripted Load may return a selection before the caller's
                            // cleanup subroutine. Only defer within this instruction block.
                            for(size_t n=m_ip+1;n<m_script.size();++n){
                                const auto& next=m_script[n];
                                if(next.op==0x05 || next.op==0x2F || next.op==0x11 || next.op==0x17)break;
                                if(next.op==0x0B && !next.strs.empty() && next.strs[0].rfind("24,",0)==0){
                                    m_deferredLoad=reg>=0;break;
                                }
                            }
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
