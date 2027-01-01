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

void ScriptVM::executeControlOpcode(const RldOpcode& op) {
    switch (op.op) {
        case 0x00: // NOP
            m_ip++;
            break;

        case 0x05: { // Original block entry / conditional block dispatch.
            try {
                int declared=-1,flags=0,target=-1;
                std::string title,condition="*";
                const bool csv=op.parameterVersion==1;
                if(csv){
                    // splitParam(...,5,",",true): retain commas in the final title.
                    const auto& raw=op.strs.at(0);std::vector<std::string> fields;
                    size_t begin=0;
                    for(int i=0;i<4;++i){const auto comma=raw.find(',',begin);
                        if(comma==std::string::npos)throw std::runtime_error("Incomplete block CSV");
                        fields.push_back(raw.substr(begin,comma-begin));begin=comma+1;}
                    title=raw.substr(begin);declared=std::stoi(fields[0]);flags=std::stoi(fields[1]);
                    target=std::stoi(fields[2]);condition=fields[3];
                }else{
                    declared=op.args.at(0);flags=op.args.at(1);
                    if(!op.strs.empty())title=op.strs[0];
                }
                const bool accepted=!csv||m_gameState.evalCondition(condition);
                const bool enter=csv?(flags&1)==0:flags==0;
                if(!accepted){
                    if(target==-1){
                        if(enter)m_scriptBlockCounter=declared==-1?m_scriptBlockCounter+1:declared;
                        target=m_scriptBlockCounter+1;
                    }
                    const auto found=m_labels.find(target);
                    if(found!=m_labels.end()){m_ip=found->second;return;}
                    std::cerr<<"[ScriptVM] Missing block target "<<target<<" at "<<m_currentScriptPath<<':'<<m_ip<<'\n';
                    // Original reports liteRuntimeError and continues after the command.
                }else if(enter){
                    m_scriptBlockCounter=declared==-1?m_scriptBlockCounter+1:declared;
                    m_originalBlockId=m_scriptBlockCounter;
                    m_gameState.setScriptR(2,m_originalBlockId);m_gameState.setText(1,title);
                    m_gameState.flushScriptRegisters();
                    captureOriginalCheckpoint();
                    if(!title.empty()&&title!="*"){
                        const auto loc=EngineConfig::instance().remapText(title);
                        if(loc!=m_lastShownLocation){m_lastShownLocation=loc;m_locationBadge.show(loc,3500);}
                    }
                }
            }catch(const std::exception& error){std::cerr<<"[ScriptVM] Invalid block at "<<m_ip<<": "<<error.what()<<'\n';}
            ++m_ip;break;
        }

        case 0x06:
        case 0x07:
        case 0x08: {
            if (!m_gameState.applyScriptAssignment(op.op, op.args, op.strs)) {
                std::cerr << "[ScriptVM] Unsupported assignment at " << m_currentScriptPath << ":" << m_ip << std::endl;
            }
            m_ip++;
            break;
        }

        case 0x0D: { // WAIT_TIME
            if (!op.args.empty() && op.args[0] > 0) {
                const auto* keys=SDL_GetKeyboardState(nullptr);
                const bool skipping=m_textboxUI.isSkipMode()||(keys&&(keys[SDL_SCANCODE_LCTRL]||keys[SDL_SCANCODE_RCTRL]));
                if(skipping){++m_ip;break;}
                m_waitTimerMs = op.args[0];
                m_blockingScriptWait=op.args.size()>1&&op.args[1]!=0;
                m_vmState = VmState::WaitingDelay;
            }
            m_ip++;
            break;
        }

        case 0x11: { // JUMP_SCRIPT
            std::string target;
            std::string condition;
            if (op.parameterVersion == 2 && !op.strs.empty()) {
                // CSV form: target,condition,field2 (field2 semantics unrecovered).
                const std::string& raw = op.strs[0];
                const size_t c1 = raw.find(',');
                if (c1 == std::string::npos) {
                    target = raw;
                } else {
                    target = raw.substr(0, c1);
                    const size_t c2 = raw.find(',', c1 + 1);
                    condition = (c2 == std::string::npos)
                        ? raw.substr(c1 + 1)
                        : raw.substr(c1 + 1, c2 - c1 - 1);
                }
            } else {
                target = op.strs.empty() ? "" : op.strs[0];
                if (op.strs.size() > 1) condition = op.strs[1];
            }
            if (!condition.empty() && !m_gameState.evalCondition(condition)) {
                m_ip++;
                break;
            }
            if (target == "exit") {
                if (m_engine) m_engine->quit();
                m_vmState = VmState::Halted;
                return;
            }
            if (target.empty() || !loadScript(target)) {
                std::cerr << "[ScriptVM] Failed to switch scenario '" << target
                          << "' at " << m_currentScriptPath << ":" << m_ip << "; advancing\n";
                m_ip++;
                return;
            }
            return;
        }

        case 0x14: { // CONDITIONAL_JUMP
            // The original dispatch selects CMD_DATA conditions only for v0.
            bool shouldJump = op.parameterVersion == 0
                ? m_gameState.evalInstructionConditions(op.args,op.strs) : true;
            if (op.parameterVersion != 0 && !op.strs.empty() && op.strs[0] != "*" && !op.strs[0].empty() && op.strs[0] != "0") {
                shouldJump = m_gameState.evalCondition(op.strs[0]);
            }
            if (shouldJump && !op.args.empty()) {
                int targetLabel = op.args[0];
                auto it = m_labels.find(targetLabel);
                if (it != m_labels.end()) {
                    m_ip = it->second;
                    return;
                }
            }
            m_ip++;
            break;
        }

        case 0x16: { // CALL_SUBROUTINE
            const bool callOk = m_gameState.evalInstructionConditions(op.args,op.strs);

            if (callOk && !op.args.empty()) {
                int target = op.args[0];
                auto it = m_labels.find(target);
                if (it != m_labels.end()) {
                    m_callstack.push_back(m_ip + 1);
                    m_callBlockCounters.push_back(m_scriptBlockCounter);
                    m_ip = it->second;
                    return;
                }
            }
            m_ip++;
            break;
        }

        case 0x17: { // RET
            if (m_gameState.evalInstructionConditions(op.args,op.strs)&&!m_callstack.empty()) {
                m_ip = m_callstack.back();
                m_callstack.pop_back();
            if(!m_callBlockCounters.empty()){m_scriptBlockCounter=m_callBlockCounters.back();m_callBlockCounters.pop_back();}
                return;
            }
            m_ip++;
            break;
        }

        case 0x2F: // SUBROUTINE_LABEL
            m_ip++;
            break;

        default: break; // Dispatch assigns only this subsystem's opcodes.
    }
}
} // namespace OpenEXhibit
