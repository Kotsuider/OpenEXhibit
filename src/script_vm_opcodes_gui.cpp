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

void ScriptVM::executeGuiOpcode(const RldOpcode& op) {
    switch (op.op) {
        case 0x8B: {
            if(op.args.size()>=4)m_uiLayerMgr.controlLayerInput(op.args[0],op.args[1],op.args[2]!=0,op.args[3]!=0);
            ++m_ip;break;
        }
        case 0x5A: { // cmdCtrlSelectItem: id expression,layer,flags,condition
            try{
                std::vector<std::string> fields;std::stringstream input(op.strs.at(0));std::string field;
                while(std::getline(input,field,','))fields.push_back(field);
                if(fields.size()<3)throw std::runtime_error("Incomplete select control");
                const int id=m_gameState.evaluateScriptValue(fields[0]),layer=std::stoi(fields[1]);
                const uint32_t flags=uint32_t(std::stoul(fields[2]));
                if(fields.size()>3&&!fields[3].empty()&&fields[3]!="*"&&!m_gameState.evalCondition(fields[3])){++m_ip;break;}
                if(flags&0xf0000)std::cerr<<"[ScriptVM] Select control bulk scope is not implemented\n";
                else m_uiLayerMgr.controlButton(layer,id,flags);
            }catch(const std::exception& error){std::cerr<<"[ScriptVM] Select control: "<<error.what()<<'\n';}
            ++m_ip;break;
        }
        case 0x5D: { // Retire the selected SelectItemManager group (0..7).
            if(!op.args.empty()&&op.args[0]>=0&&op.args[0]<8)m_uiLayerMgr.exitSelectGroup(op.args[0]);
            ++m_ip;break;
        }

        case 0x5B: { // UI_BUTTON_ADD
            if (!op.strs.empty() && m_engine) {
                std::stringstream ss(op.strs[0]);
                std::string token;
                std::vector<std::string> parts;
                while (std::getline(ss, token, ',')) parts.push_back(token);
                if (parts.size() >= 8) {
                    try {
                        int layerId = std::stoi(parts[2]);
                        int btnId = std::stoi(parts[3]);
                        int offX = std::stoi(parts[4]);
                        int offY = std::stoi(parts[5]);
                        std::string tex = parts[7];
                        m_uiLayerMgr.addButton(layerId, btnId, offX, offY, tex, m_engine->getRenderer(),std::stoi(parts[0]),std::stoi(parts[1]));
                    } catch (...) {}
                }
            }
            m_ip++;
            break;
        }

        case 0x5C: { // UI_MENU_WAIT
            m_uiLayerMgr.setSelectGroup(op.args.empty()?0:op.args[0]);
            m_menuTargetReg = (op.args.size() >= 3) ? op.args[2] : 1300;
            m_menuTimeout=op.parameterVersion==2 && op.args.size()>=10 && (op.args[9]&0x80)?op.args[1]:-1;
            m_menuStarted=scriptTicks();
            m_vmState = VmState::WaitingMenu;
            m_ip++;
            break;
        }

        default: break; // Dispatch assigns only this subsystem's opcodes.
    }
}
} // namespace OpenEXhibit
