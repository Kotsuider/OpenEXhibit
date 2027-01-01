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

void ScriptVM::executeAnimationOpcode(const RldOpcode& op) {
    switch (op.op) {
        case 0x73: { // Synchronous init -> appearance -> stream -> exit, without blocking SDL.
            if(m_syncDeltaPhase==2){m_syncDeltaPhase=0;++m_ip;break;}
            if(m_syncDeltaPhase==1){
                RldOpcode exit;exit.op=0x75;exit.args={m_syncDeltaSlot,m_syncDeltaFade,1};
                m_syncDeltaPhase=2;executeAnimationOpcode(exit);--m_ip;break;
            }
            try{
                std::vector<std::string> p;std::stringstream in(op.strs.at(0));std::string t;
                while(std::getline(in,t,','))p.push_back(t);
                const size_t count=op.parameterVersion==2?15:op.parameterVersion==1?14:13;
                if(p.size()<count)throw std::runtime_error("Incomplete synchronous DLT");
                m_syncDeltaSlot=std::stoi(p[0]);m_syncDeltaFade=std::stoi(p[12]);
                RldOpcode start;start.op=0x74;start.parameterVersion=2;
                std::string csv;for(size_t i=0;i<12;++i){if(i)csv+=',';csv+=p[i];}
                csv+=','+(count>13?p[13]:std::string("0"));
                csv+=','+(count>14&&p[14]!="-1"?p[14]:std::string("NULL"));
                start.strs={csv};
                if(m_syncDeltaSlot<0||m_syncDeltaSlot>=3)throw std::runtime_error("Invalid DLT slot");
                const auto old=m_animations.find(m_syncDeltaSlot);
                const auto* before=old==m_animations.end()?nullptr:old->second.anim.get();
                executeAnimationOpcode(start);--m_ip;
                const auto loaded=m_animations.find(m_syncDeltaSlot);
                if(loaded!=m_animations.end() && loaded->second.anim.get()==before){++m_ip;break;}
                if(!m_animations.count(m_syncDeltaSlot)){++m_ip;break;}
                m_syncDeltaPhase=1;
            }catch(const std::exception& e){std::cerr<<"[ScriptVM] ViewAnimation: "<<e.what()<<'\n';++m_ip;}
            break;
        }
        case 0x7D: {
            if(op.args.size()>=3&&op.args[0]>=0&&op.args[0]<3){const auto it=m_animations.find(op.args[0]);
                if(it!=m_animations.end()&&it->second.anim)it->second.anim->changeFrameDelay(op.args[1],uint32_t(std::max(0,op.args[2])));
            }++m_ip;break;
        }
        case 0x7E:
        case 0x7F: {
            if(!op.args.empty()&&op.args[0]>=0&&op.args[0]<3){
                const auto it=m_animations.find(op.args[0]);
                if(it!=m_animations.end()&&it->second.anim){
                    if(op.op==0x7F)it->second.anim->resumePlayback();
                    else if(op.args.size()>1){it->second.anim->requestPause(op.args[1]);
                        if(op.args[1]>=0 && it->second.anim->pausePending()){
                            m_waitingDeltaSlot=op.args[0];m_vmState=VmState::WaitingDeltaPause;
                        }
                    }
                }
            }
            ++m_ip;break;
        }
        case 0x74: { // cmdEnterAnimation: CSV v0=12, v1=13, v2=14 fields
            if (!op.strs.empty() && m_engine) {
                try {
                    std::stringstream ss(op.strs[0]);
                    std::string token; std::vector<std::string> parts;
                    while (std::getline(ss, token, ',')) parts.push_back(token);
                    const size_t count = op.parameterVersion == 2 ? 14 : op.parameterVersion == 1 ? 13 : 12;
                    if (parts.size() < count) throw std::runtime_error("Incomplete DLT CSV");
                    auto number = [&](size_t i) { return std::stoi(parts.at(i)); };
                    const int slot=number(0), source=number(1), layer=number(3);
                    if(slot<0 || slot>=3) throw std::runtime_error("DLT slot outside 0..2");
                    const int coverage=number(4), fade=number(5), interval=number(11);
                    if(fade<0 || interval==0 || interval < -1) throw std::runtime_error("Invalid DLT timing");
                    const int animId=source==0?number(2):-1;
                    const auto path=source==0?findDltPath(animId):resolvePath(parts[2]);
                    auto anim=std::make_unique<DeltaAnimation>();
                    if(path.empty() || !anim->loadFromFile(path) || !anim->createTexture(m_engine->getRenderer()))
                        throw std::runtime_error("Cannot load DLT " + parts[2]);
                    if(interval>0) anim->setFrameDelay(uint32_t(interval));
                    ensureDeltaSurface(layer,number(6),number(7),number(8),number(9),*anim);
                    const int flags=count>12?number(12):0;
                    const auto* target=m_uiLayerMgr.getLayer(layer);
                    const bool maskTarget=EngineConfig::instance().clearCS() && flags==1 &&
                        target && target->pairedSurface && !target->texture && !target->hasColor;
                    if(maskTarget)anim->setMaskTarget(true);
                    if(count>13&&parts[13]!="NULL"&&parts[13]!="-1"&&!parts[13].empty()){
                        const auto proxy=resolvePath(parts[13]);
                        if(proxy.empty()||!anim->prepareProxy(proxy))throw std::runtime_error("Cannot load DLT proxy");
                    }
                    if(layer>=0&&coverage>=0)m_uiLayerMgr.setLayerCoverage(layer,coverage);
                    if(layer>=0 && coverage>=0) anim->startFadeIn(uint32_t(fade),coverage);
                    AnimSlot entry; entry.animId=animId; entry.layerId=layer; entry.streamTag=0;entry.tailTag=animId;
                    entry.x=number(6); entry.y=number(7); entry.anim=std::move(anim);
                    // The same physical surface receives new pixels, not another overlay.
                    for(auto it=m_animations.begin();it!=m_animations.end();)
                        if(it->second.layerId==layer && (layer>=0 || it->first==slot)) it=m_animations.erase(it); else ++it;
                    exitDeltaAnimation(slot,UINT32_MAX);
                    m_animations[slot]=std::move(entry);
                    if(layer>=0 && coverage>=0 && fade>0){m_waitingDeltaSlot=slot;m_vmState=VmState::WaitingDeltaFade;}
                    if(number(10)!=-2 || (flags!=0 && !maskTarget))
                        std::cerr << "[ScriptVM] DLT surface/proxy variant is only partially supported\n";
                } catch(const std::exception& error) {
                    std::cerr << "[ScriptVM] DLT: " << error.what() << '\n';
                }
            }
            ++m_ip; break;
        }
        case 0x75:
        case 0x78: { // exitAnimation(slot, fade, wait)
            if(op.args.size()>=3 && op.args[0]>=0 && op.args[0]<3){
                const int slot=op.args[0]; const auto fade=uint32_t(op.args[1]);
                const auto it=m_animations.find(slot);
                if(op.args[2]!=0 && it!=m_animations.end() && it->second.anim && it->second.started && !it->second.anim->isCompleted()){
                    m_waitingDeltaSlot=slot; m_waitingDeltaFade=fade; m_vmState=VmState::WaitingDelta;
                }else exitDeltaAnimation(slot,fade);
            }
            ++m_ip; break;
        }

        case 0x76: { // initAnimation: load the stream without registering playback
            if(op.args.size()>=9 && m_engine){
                try{
                    const int slot=op.args[0],id=op.args[1],layer=op.args[2],interval=op.args[8];
                    if(slot<0||slot>=3||interval==0||interval < -1)throw std::runtime_error("Invalid prepared DLT slot/timing");
                    auto path=findDltPath(id);auto anim=std::make_unique<DeltaAnimation>();
                    if(path.empty()||!anim->loadFromFile(path)||!anim->createTexture(m_engine->getRenderer()))
                        throw std::runtime_error("Cannot prepare DLT "+std::to_string(id));
                    if(interval>0)anim->setFrameDelay(uint32_t(interval));
                    ensureDeltaSurface(layer,op.args[3],op.args[4],op.args[5],op.args[6],*anim);
                    AnimSlot entry;entry.animId=id;entry.layerId=layer;entry.streamTag=id;entry.tailTag=id;entry.x=op.args[3];entry.y=op.args[4];
                    entry.started=false;entry.anim=std::move(anim);
                    for(auto it=m_animations.begin();it!=m_animations.end();)
                        if(it->second.layerId==layer&&(layer>=0||it->first==slot))it=m_animations.erase(it);else ++it;
                    exitDeltaAnimation(slot,UINT32_MAX);m_animations[slot]=std::move(entry);
                    if(op.args[7]!=-2)
                        std::cerr<<"[ScriptVM] Prepared DLT surface variant is partially supported\n";
                }catch(const std::exception& error){std::cerr<<"[ScriptVM] DLT prepare: "<<error.what()<<'\n';}
            }
            ++m_ip;break;
        }
        case 0x77: { // execAnimation: begin a prepared stream, or adjust live coverage
            if(op.args.size()>=4 && op.args[0]>=0 && op.args[0]<3){
                const int slot=op.args[0],coverage=op.args[1],fade=op.args[2];
                const auto it=m_animations.find(slot);
                if(it!=m_animations.end() && it->second.anim){
                    if(op.args[3]>=0&&!it->second.anim->seekFrame(op.args[3]))std::cerr<<"[ScriptVM] DLT frame outside stream\n";
                    else if(fade>=0){
                        auto& entry=it->second;const bool first=!entry.started;entry.started=true;
                        if(entry.layerId>=0&&coverage>=0)m_uiLayerMgr.setLayerCoverage(entry.layerId,coverage);
                        if(entry.layerId>=0 && coverage>=0){
                            if(first)entry.anim->startFadeIn(uint32_t(fade),coverage);
                            else entry.anim->fadeCoverage(uint32_t(fade),coverage);
                            if(entry.anim->isFading()){m_waitingDeltaSlot=slot;m_vmState=VmState::WaitingDeltaFade;}
                        }
                    }
                }
            }
            ++m_ip;break;
        }

        case 0x79:
        case 0x7B: {
            const bool append=op.op==0x7B;const size_t first=append?2:1;
            if(op.args.size()>first && op.args[0]>=0 && op.args[0]<3){
                try{prepareDeltaSequence(op.args[0],op.args,first,append,append&&op.args[1]!=0);}
                catch(const std::exception& error){std::cerr<<"[ScriptVM] DLT queue: "<<error.what()<<'\n';}
            }
            ++m_ip;break;
        }
        case 0x7A: {
            if(op.args.size()>=3 && op.args[0]>=0 && op.args[0]<3){
                const int from=op.args[2]==-1?int(int64_t(op.args[1])-1):op.args[2];
                beginDeltaSequenceTransition(op.args[0],from,op.args[1]);
            }
            ++m_ip;break;
        }

        default: break; // Dispatch assigns only this subsystem's opcodes.
    }
}
} // namespace OpenEXhibit
