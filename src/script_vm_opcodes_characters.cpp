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

void ScriptVM::bakeCharactersToBackground(const std::vector<int>& ids) {
    std::vector<int32_t> layers;
    for(int id:ids){auto it=m_charMgr.getActiveCharacters().find(id);
        if(it!=m_charMgr.getActiveCharacters().end()&&it->second.visible)layers.push_back(1000+id);}
    if(!layers.empty()&&!composeStill(layers,false))std::cerr<<"[ScriptVM] Cannot bake departing character layers\n";
}

void ScriptVM::executeCharactersOpcode(const RldOpcode& op) {
    const auto correctedTime = [&](int duration) -> uint32_t {
        const auto* keys=SDL_GetKeyboardState(nullptr);
        bool ctrl=keys&&(keys[SDL_SCANCODE_LCTRL]||keys[SDL_SCANCODE_RCTRL]);
        if(m_vmState==VmState::WaitingDialogue&&!m_messageWasRead&&(m_gameState.getR(10)&0xf0)==0)ctrl=false;
        const bool skip=!m_blockingScriptWait&&(ctrl||(m_textboxUI.isSkipMode()&&!m_textboxUI.isBacklogOpen()));
        return skip?0u:static_cast<uint32_t>(std::max(0,duration));
    };
    const uint32_t enterMoveMs=correctedTime(300),leaveMoveMs=correctedTime(400);
    const auto waitForMove = [&](uint32_t duration) {
        if(duration){m_waitTimerMs=static_cast<int>(duration);m_vmState=VmState::WaitingDelay;}
    };
    const auto executePreparedMove = [&](const PreparedCharacterMove& move) {
        auto it=m_charMgr.getActiveCharacters().find(move.character);
        if(it==m_charMgr.getActiveCharacters().end()||!it->second.visible)return;
        const auto& c=it->second;
        if(c.drawSlot!=move.drawSlot||c.layerGroup!=move.layerGroup||c.layerBuffer!=move.layerBuffer)return;
        const auto program="0.2."+std::to_string(move.startX)+"."+std::to_string(move.startY)+
            ".3."+std::to_string(move.duration)+"."+std::to_string(move.targetX-move.startX)+"."+
            std::to_string(move.targetY-move.startY)+"."+std::to_string(move.curve)+".255";
        m_uiLayerMgr.startTween(3,1000+move.character,program,true);
    };
    const auto prepareMove = [&](int id, int slot, int curve, uint32_t duration) {
        const auto& chars=m_charMgr.getActiveCharacters();
        auto it=chars.find(id);
        if(it==chars.end()||!it->second.visible)return;
        auto start=m_charMgr.characterPosition(id);
        auto end=m_charMgr.characterSlotPosition(id,slot);
        m_charMgr.setLogicalPosition(id,slot);
        if(start!=end){
            PreparedCharacterMove move{id,slot,curve,duration,start.first,start.second,end.first,end.second,
                it->second.drawSlot,it->second.layerGroup,it->second.layerBuffer};
            // Original tmPrepareMove appends to an already enabled group without pausing it.
            if(m_uiLayerMgr.isTweenSlotActive(3))executePreparedMove(move);
            else m_preparedCharacterMoves.push_back(move);
        }
    };
    switch (op.op) {
        case 0x30:
            if(op.strs.empty() || !m_charMgr.defineCharacter(op.strs[0]))
                std::cerr<<"[ScriptVM] Invalid character definition at "<<m_ip<<'\n';
            ++m_ip;break;

        case 0x20: { // Four v0 groups or five v1 groups after flags: character,pose,face,position,effect,value,offsetX,offsetY.
            auto& batch=m_characterEnterBatch;
            if(!batch.active){
                batch={};batch.active=true;
                if(!op.strs.empty()){
                    std::stringstream input(op.strs[0]);std::string field;
                    try{while(std::getline(input,field,','))batch.fields.push_back(std::stoi(field));}
                    catch(const std::exception& e){std::cerr<<"[ScriptVM] Invalid C_ENTER batch: "<<e.what()<<'\n';batch={};++m_ip;break;}
                }else batch.fields.assign(op.args.begin(),op.args.end());
            }
            bool moving=false;
            const bool extended=op.parameterVersion==1;
            if(extended && batch.fields.size()!=41){
                std::cerr<<"[ScriptVM] "<<m_currentScriptPath<<':'<<m_ip<<" invalid 20 v1\n";
                batch={};++m_ip;break;
            }
            if(extended && !batch.next){m_charMgr.enableFiveActorBatch();batch.next=1;}
            const bool instant=extended && (batch.fields[0]&1);
            while(batch.next+7<batch.fields.size()&&batch.next<(extended?41u:32u)){
                const auto at=batch.next;batch.next+=8;
                const int id=batch.fields[at];if(id<0)continue;
                const std::vector<int32_t> enter={id,batch.fields[at+1],batch.fields[at+2],batch.fields[at+3],
                    instant?1:253,-1,0,batch.fields[at+4],batch.fields[at+5],batch.fields[at+6],batch.fields[at+7]};
                const auto duration=m_charMgr.enterCharacter(enter,0,enterMoveMs);
                const auto it=m_charMgr.getActiveCharacters().find(id);
                if(!instant&&it!=m_charMgr.getActiveCharacters().end()&&it->second.visible){
                    batch.ids.push_back(id);batch.coverage.push_back(batch.fields[at+4]==2?batch.fields[at+5]:16);
                }
                // The original prepares sequentially, then fades all selected surfaces together.
                if(duration){waitForMove(duration);moving=true;break;}
            }
            if(moving)break; // Resume this opcode after the preparation movement.
            const auto fade=correctedTime(m_gameState.getR(17));
            for(size_t i=0;i<batch.ids.size();++i)m_charMgr.fadeCharacterCoverage(batch.ids[i],batch.coverage[i],fade);
            const bool any=!batch.ids.empty();batch={};++m_ip;if(any)waitForMove(fade);
            break;
        }

        case 0x21: { // Four IDs plus flags; bit7 carries a 16-bit duration in bits8..23.
            std::vector<int> ids;
            for(size_t i=0;i<std::min<size_t>(4,op.args.size());++i){
                const auto declarations=m_charMgr.nativeCharacters();
                if(std::any_of(declarations.begin(),declarations.end(),[&](const auto& c){return c.charId==op.args[i];}))ids.push_back(op.args[i]);
            }
            if(EngineConfig::instance().legacyRetouch && op.args.size()==5 &&
               std::all_of(op.args.begin(),op.args.begin()+4,[](int id){return id==-1;})){
                for(const auto& pair:m_charMgr.getActiveCharacters())
                    if(pair.second.visible)ids.push_back(pair.first);
            }
            const uint32_t flags=op.args.size()>4?uint32_t(op.args[4]):0;
            if(!(flags&1)&&(flags&2))bakeCharactersToBackground(ids);
            const auto fade=(flags&3)?0u:correctedTime(flags&0x80?int((flags>>8)&0xffff):m_gameState.getR(18));
            for(int id:ids){m_uiLayerMgr.stopLayerTweens(1000+id);m_charMgr.hideCharacter(id,fade);}
            ++m_ip;if(!ids.empty())waitForMove(fade);
            break;
        }

        case 0x22: { // PREPARE_MOVE_CHARACTERS: duration, character, slot, curve
            if (op.args.size() >= 4 && op.args[1] >= 0) {
                prepareMove(op.args[1], op.args[2], op.args[3], correctedTime(op.args[0]));
            }
            m_ip++;
            break;
        }

        case 0x23: { // Execute group3, shared with 64/65; a0 is async.
            if(op.parameterVersion==1)for(size_t i=1;i+3<op.args.size()&&i<17;i+=4)
                if(op.args[i]>=0)prepareMove(op.args[i],op.args[i+1],op.args[i+2],correctedTime(op.args[i+3]));
            if(!m_preparedCharacterMoves.empty())m_uiLayerMgr.beginTweenGroup(3);
            for(const auto& move:m_preparedCharacterMoves)executePreparedMove(move);
            m_preparedCharacterMoves.clear();
            if((op.args.empty()||op.args[0]==0)&&m_uiLayerMgr.isTweenSlotActive(3)){
                m_waitingTweenBySlot=true;m_waitingLayerId=3;m_vmState=VmState::WaitingLayerTween;
                break;
            }
            ++m_ip;break;
        }

        case 0x24: { // Waiting/releasing the same group3 also covers programs started by64.
            const bool wait=!op.args.empty()&&op.args[0]!=0;
            m_preparedCharacterMoves.clear();
            if(wait&&m_uiLayerMgr.isTweenSlotActive(3)){
                m_waitingTweenBySlot=true;m_waitingLayerId=3;m_vmState=VmState::WaitingLayerTween;break;
            }
            m_uiLayerMgr.stopTween(3);m_preparedCharacterMoves.clear();++m_ip;break;
        }

        case 0x25: { // CMD_C_ENTER: all 7/9/11-int layouts are decoded by CharacterManager.
            const int fade=op.parameterVersion==1 && op.args.size()>=7 && op.args[4]==9 && op.args[6]>=0
                ?op.args[6]:m_gameState.getR(17);
            waitForMove(m_charMgr.enterCharacter(op.args,correctedTime(fade),enterMoveMs));
            m_ip++;
            break;
        }

        case 0x26: { // CHARACTER_LEAVE (CMD_C_LEAVE)
            if (!op.args.empty()) {
                int charId = op.args[0];
                const auto active=m_charMgr.getActiveCharacters().find(charId);
                if(active==m_charMgr.getActiveCharacters().end()||!active->second.visible){m_charMgr.hideCharacter(charId,0);++m_ip;break;}
                m_uiLayerMgr.stopLayerTweens(1000+charId);
                const bool backupLeave = op.args.size() > 1 && op.args[1] == 521;
                if(backupLeave)bakeCharactersToBackground({charId});
                const int leaveMode = op.args.size() > 1 ? op.args[1] : 9;
                const bool expanded=op.parameterVersion==1 && op.args.size()>=6;
                const auto fadeMs=correctedTime(expanded && op.args[4]>=0?op.args[4]:m_gameState.getR(18));
                if (leaveMode == 31 || leaveMode == 33 || leaveMode == 35) {
                    const auto moveMs=expanded && op.args[3]>=0?correctedTime(op.args[3]):leaveMoveMs;
                    m_charMgr.slideCharacterOut(charId, leaveMode == 31 ? -1 : (leaveMode == 35 ? -2 : -3), moveMs,
                        expanded?op.args[5]:0,expanded && (op.args[2]&1)?int(fadeMs):-1);
                    waitForMove(moveMs);
                } else {
                    const bool fading=leaveMode==9 || (EngineConfig::instance().legacyRetouch && leaveMode==0);
                    const auto fade=fading&&!backupLeave?fadeMs:0u;
                    m_charMgr.hideCharacter(charId,fade);waitForMove(fade);
                }
            }
            m_ip++;
            break;
        }

        case 0x27: { // CHARACTER_MOVE (CMD_C_MOVE)
            if (op.args.size() >= 7) {
                int charId = op.args[0];
                auto active=m_charMgr.getActiveCharacters().find(charId);
                if(active==m_charMgr.getActiveCharacters().end()||!active->second.visible){m_charMgr.hideCharacter(charId,0);++m_ip;break;}
                uint32_t durMs = correctedTime(op.args[1]);
                int easing = (op.args.size() > 2) ? op.args[2] : 0;
                bool isRelative = (op.args.size() > 3) ? (op.args[3] != 0) : false;
                bool isCoordMove = (op.args.size() > 5) ? (op.args[5] != 0) : false;
                int targetXorSlot = op.args[6];
                int targetY = (op.args.size() > 7) ? op.args[7] : 0;

                if (isCoordMove) {
                    if (isRelative) {
                        auto pos=m_charMgr.characterPosition(charId);
                        targetXorSlot+=pos.first; targetY+=pos.second;
                    }
                    m_charMgr.moveCharacterAbsolute(charId,targetXorSlot,targetY,durMs,easing);
                    waitForMove(durMs);
                } else {
                    if (isRelative) {
                        const auto& chars = m_charMgr.getActiveCharacters();
                        auto it = chars.find(charId);
                        if (it != chars.end()) {
                            const int previous = it->second.slot;
                            if (previous == -2) targetXorSlot = targetXorSlot >= 0 ? -2 : 7;
                            else if (previous == -1 && targetXorSlot <= 0) targetXorSlot = -1;
                            else if(previous==-12345)targetXorSlot=4;
                            else targetXorSlot += previous;
                            if (targetXorSlot < -2 || targetXorSlot >= 40) targetXorSlot = 4;
                        }
                    }
                    const bool virtualMove=op.args.size()>4&&op.args[4]!=0;
                    if(!virtualMove){
                        auto target=m_charMgr.characterSlotPosition(charId,targetXorSlot);
                        m_charMgr.moveCharacterAbsolute(charId,target.first,target.second,durMs,easing);
                        waitForMove(durMs);
                    }
                    m_charMgr.setLogicalPosition(charId,targetXorSlot);
                }
            }
            m_ip++;
            break;
        }

        default: break; // Dispatch assigns only this subsystem's opcodes.
    }
}
} // namespace OpenEXhibit
