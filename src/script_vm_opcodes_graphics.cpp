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

void ScriptVM::executeGraphicsOpcode(const RldOpcode& op) {
    switch (op.op) {
        case 0x4A:
            try{beginBackgroundDraw(op);}catch(const std::exception& e){std::cerr<<"[ScriptVM] Draw: "<<e.what()<<'\n';}
            ++m_ip;break;

        case 0x4B: { // Synchronous surface copy / masked reveal.
            try {
                if(startLayerDraw(op))m_vmState=VmState::WaitingLayerDraw;
            } catch(const std::exception& error) {
                m_layerDraw={};std::cerr<<"[ScriptVM] drawLayer: "<<error.what()<<'\n';
            }
            ++m_ip;break;
        }

        case 0x4C:
            try{beginDrawZoom(op);}catch(const std::exception& e){m_drawZoom={};std::cerr<<"[ScriptVM] DrawZoom: "<<e.what()<<'\n';}
            ++m_ip;break;

        case 0x4E: {
            if(op.args.size()>=5)beginSceneExit(op);
            else std::cerr<<"[ScriptVM] Incomplete scene fade-out\n";
            ++m_ip;break;
        }

        case 0x4F: { // enterBackup: retain the current composed viewport.
            if(!captureSceneBackup())std::cerr<<"[ScriptVM] Cannot capture viewport backup: "<<SDL_GetError()<<'\n';
            m_ip++;
            break;
        }

        case 0x50: { // CAMERA_SET_VIEWPORT / CAMERA_PAN
            if (op.args.size() >= 5 && op.args[4] > 0) {
                int curve = (op.args.size() >= 7) ? op.args[6] : 0;
                uint32_t dur = static_cast<uint32_t>(op.args[4]);
                m_camera.moveTo(static_cast<float>(op.args[0]),
                                static_cast<float>(op.args[1]),
                                static_cast<float>(op.args[2]),
                                static_cast<float>(op.args[3]),
                                dur,
                                curve);
            } else if (op.args.size() >= 4) {
                m_camera.setViewport(static_cast<float>(op.args[0]),
                                     static_cast<float>(op.args[1]),
                                     static_cast<float>(op.args[2]),
                                     static_cast<float>(op.args[3]));
            }
            if (m_camera.remainingMs() > 0) {
                m_waitTimerMs = static_cast<int>(m_camera.remainingMs());
                m_vmState = VmState::WaitingDelay;
            }
            m_ip++;
            break;
        }

        case 0x51: { // CAMERA_MOVE_TO
            if (op.args.size() >= 5) {
                int curve = (op.args.size() >= 7) ? op.args[6] : 0;
                uint32_t dur = static_cast<uint32_t>(op.args[4]);
                m_camera.moveTo(static_cast<float>(op.args[0]),
                                static_cast<float>(op.args[1]),
                                static_cast<float>(op.args[2]),
                                static_cast<float>(op.args[3]),
                                dur,
                                curve);
            }
            m_ip++;
            break;
        }

        case 0x52: { // LEAVE_CLIP: finish the asynchronous magnification
            const bool interrupt = !op.args.empty() && op.args[0] != 0;
            if (interrupt) {
                m_camera.stop(false);
            } else if (m_camera.remainingMs() > 0) {
                m_waitTimerMs = static_cast<int>(m_camera.remainingMs());
                m_vmState = VmState::WaitingDelay;
            }
            m_ip++;
            break;
        }

        case 0x53: // CAMERA_RESET
            m_camera.reset();
            m_ip++;
            break;

        case 0x54:
        case 0x55:
        case 0x56: {
            try{if(m_engine)executeHandycam(op.op,op.parameterVersion,op.strs.at(0));}
            catch(const std::exception& error){std::cerr<<"[ScriptVM] Handycam: "<<error.what()<<'\n';}
            ++m_ip;break;
        }

        case 0x5E: { // UI_LAYER_CREATE
            if (!op.strs.empty() && m_engine) {
                std::stringstream ss(op.strs[0]);
                std::string token;
                std::vector<std::string> parts;
                while (std::getline(ss, token, ',')) parts.push_back(token);
                if (parts.size() >= 8) {
                    try {
                        int mode = std::stoi(parts[0]);
                        int layerId = std::stoi(parts[1]);
                        int x = std::stoi(parts[4]);
                        int y = std::stoi(parts[5]);
                        int w = std::stoi(parts[6]);
                        int h = std::stoi(parts[7]);
                        uint32_t fadeMs = 0;
                        int transType = 0;
                        if (parts.size() > 9) {
                            try {
                                transType = std::stoi(parts[9]);
                                if (transType == 9 && parts.size() > 8) {
                                    fadeMs = static_cast<uint32_t>(std::max(0, std::stoi(parts[8])));
                                }
                            } catch (...) {}
                        }

                        if (mode == 1 && parts.size() > 3) {
                            int prop = 0;
                            if (parts.size() > 18) {
                                try { prop = std::stoi(parts[18]); } catch (...) {}
                            }
                            bool isColorKeyTransparent = ((prop & 0x0F) == 1 || (prop & 0x0F) == 2);
                            if (isColorKeyTransparent) {
                                // Transparent container/canvas layer (e.g. for animations or overlay containers)
                                m_uiLayerMgr.createLayer(layerId, x, y, w, h, "", nullptr, fadeMs);
                            } else {
                                // Opaque Solid Color Billboard
                                uint32_t colorVal = static_cast<uint32_t>(std::stoul(parts[3]));
                                Uint8 r = static_cast<Uint8>((colorVal >> 16) & 0xFF);
                                Uint8 g = static_cast<Uint8>((colorVal >> 8) & 0xFF);
                                Uint8 b = static_cast<Uint8>(colorVal & 0xFF);
                                m_uiLayerMgr.createColorLayer(layerId, x, y, w, h, {r, g, b, 255}, fadeMs);
                                // A solid billboard transition must finish before
                                // a following fade can remove that same layer.
                                if (fadeMs > 0) {
                                    m_waitTimerMs = static_cast<int>(fadeMs);
                                    m_vmState = VmState::WaitingDelay;
                                }
                            }
                        } else if (parts.size() >= 21) {
                            // Mode 0: Image Layer
                            std::string tex = parts[20];
                            if ((tex.empty() || tex == "*") && parts.size() > 2) {
                                try {
                                    int imgId = std::stoi(parts[2]);
                                    if (imgId > 0) {
                                        tex = findBgPath(imgId);
                                    }
                                } catch (...) {}
                            }
                            m_uiLayerMgr.createLayer(layerId, x, y, w, h, tex, m_engine ? m_engine->getRenderer() : nullptr, fadeMs, false);
                        }
                        if(mode==1 && parts.size()>18)m_uiLayerMgr.setPairedSurface(layerId,(std::stoi(parts[18])&15)==2);
                        // Both modes enable the layer without a redraw request.
                        // 519 starts at coverage 0; 255 uses CSV[10] (0..16).
                        if(transType==0x207||transType==0xff){
                            const int coverage=transType==0x207?0:(parts.size()>10?std::stoi(parts[10]):16);
                            m_uiLayerMgr.setLayerCoverage(layerId,coverage);
                        }
                    } catch (...) {}
                }
            }
            m_ip++;
            break;
        }

        case 0x5F: { // UI_LAYER_DESTROY
            int layerId = -1;
            uint32_t fadeMs = 0;
            if (!op.args.empty()) {
                layerId = op.args[0];
                if (op.args.size() > 1 && op.args[1] > 0) {
                    fadeMs = static_cast<uint32_t>(op.args[1]);
                }
            } else if (!op.strs.empty()) {
                size_t comma = op.strs[0].find(',');
                std::string idStr = (comma != std::string::npos) ? op.strs[0].substr(0, comma) : op.strs[0];
                try {
                    layerId = std::stoi(idStr);
                    if (comma != std::string::npos) {
                        int f = std::stoi(op.strs[0].substr(comma + 1));
                        if (f > 0) fadeMs = static_cast<uint32_t>(f);
                    }
                } catch (...) {}
            }
            if (layerId >= 0) {
                m_uiLayerMgr.destroyLayer(layerId, fadeMs);
            }
            m_ip++;
            break;
        }

        case 0x61: // Flatten selected layers into the base and delete them.
        case 0x62: { // Preserve base and temporarily hide selected layers.
            if(!composeStill(op.args,op.op==0x62))std::cerr<<"[ScriptVM] Cannot compose Still: "<<SDL_GetError()<<'\n';
            ++m_ip;break;
        }
        case 0x63: {
            leaveStill(!op.args.empty()&&op.args[0]!=0,op.args.size()>1?std::max(op.args[1],0):0,op.args.size()>2?op.args[2]:-1);
            ++m_ip;break;
        }

        case 0x64: { // cmdEnterMove: one slot, up to six independent sequences.
            int preparedSlot=-1;
            try {
                std::vector<std::string> parts;std::stringstream input(op.strs.at(0));std::string token;
                while(std::getline(input,token,','))parts.push_back(token);
                if(parts.size()<2)throw std::runtime_error("Truncated move header");
                const int slot=std::stoi(parts[0]);const int duration=std::stoi(parts[1]);
                if(slot<0||slot>6)throw std::runtime_error("Invalid move slot");
                m_uiLayerMgr.beginTweenGroup(slot);preparedSlot=slot;
                auto prepareMessageLayer=[&](int id){if(id==51&&!m_uiLayerMgr.hasLayer(id))m_uiLayerMgr.createLayer(id,0,0,0,0,"",nullptr);};
                if(duration<0){
                    for(size_t at=2;at+1<parts.size()&&at<14;at+=2){
                        const int id=std::stoi(parts[at]);if(id<0)continue;
                        prepareMessageLayer(id);m_uiLayerMgr.startTween(slot,id,parts[at+1],true);
                    }
                }else{
                    if(parts.size()<4)throw std::runtime_error("Truncated simple move header");
                    const bool relative=std::stoi(parts[3])!=0;
                    for(size_t at=4;at+3<parts.size()&&at<28;at+=4){
                        const int id=m_gameState.evaluateScriptValue(parts[at]);if(id<0)continue;
                        prepareMessageLayer(id);
                        int dx=m_gameState.evaluateScriptValue(parts[at+1]),dy=m_gameState.evaluateScriptValue(parts[at+2]);
                        if(!relative){const auto pos=m_uiLayerMgr.getLayerPosition(id);dx=int32_t(uint32_t(dx)-uint32_t(pos.first));dy=int32_t(uint32_t(dy)-uint32_t(pos.second));}
                        m_uiLayerMgr.startSimpleTween(slot,id,uint32_t(duration),dx,dy,std::stoi(parts[at+3]),true);
                    }
                    if(std::stoi(parts[2])==0&&m_uiLayerMgr.isTweenSlotActive(slot)){
                        m_waitingTweenBySlot=true;m_waitingLayerId=slot;m_vmState=VmState::WaitingLayerTween;
                    }
                }
            }catch(const std::exception& error){
                if(preparedSlot>=0)m_uiLayerMgr.stopTween(preparedSlot);
                std::cerr<<"[ScriptVM] Invalid move group: "<<error.what()<<'\n';
            }
            if(m_vmState!=VmState::WaitingLayerTween)++m_ip;
            break;
        }

        case 0x65: { // EXIT_MOVE: wait=true completes the running sequence
            if (!op.args.empty()) {
                const int slot = op.args[0];
                const bool wait = op.args.size() > 1 && op.args[1] != 0;
                if (wait && m_uiLayerMgr.isTweenSlotActive(slot)) {
                    m_waitingTweenBySlot = true;
                    m_waitingLayerId = slot;
                    m_vmState = VmState::WaitingLayerTween;
                    break; // The wait handler advances IP after completion.
                }
                if (!wait) m_uiLayerMgr.stopTween(slot);
            }
            m_ip++;
            break;
        }

        case 0x66: { // cmdEnterBlink: slot plus up to three coverage cycles.
            try {
                std::vector<int> fields;std::stringstream input(op.strs.at(0));std::string token;
                while(std::getline(input,token,','))fields.push_back(std::stoi(token));
                const size_t stride=op.parameterVersion==1?8:7;
                if(fields.size()<1+3*stride)throw std::runtime_error("Truncated Blink parameters");
                std::vector<LayerBlink> layers;
                for(size_t i=0;i<3;++i){const size_t at=1+i*stride;LayerBlink b;
                    b.layerId=fields[at];b.high=fields[at+1];b.low=fields[at+2];
                    b.highMs=std::max(fields[at+3],0);b.lowMs=std::max(fields[at+4],0);
                    b.riseMs=std::max(fields[at+5],0);b.fallMs=std::max(fields[at+6],0);
                    b.delayMs=stride==8?std::max(fields[at+7],0):0;layers.push_back(b);
                }
                m_uiLayerMgr.startBlink(fields[0],layers);
            }catch(const std::exception& error){std::cerr<<"[ScriptVM] Invalid Blink: "<<error.what()<<'\n';}
            ++m_ip;break;
        }
        case 0x67: {
            const int slot=op.parameterVersion==1&&!op.args.empty()?op.args[0]:0;
            const size_t flag=op.parameterVersion==1?1:0;
            const bool destroy=op.args.size()>flag&&op.args[flag]!=0;
            const auto removed=m_uiLayerMgr.stopBlink(slot,destroy);
            for(auto it=m_animations.begin();it!=m_animations.end();)if(std::find(removed.begin(),removed.end(),it->second.layerId)!=removed.end())it=m_animations.erase(it);else ++it;
            ++m_ip;break;
        }

        case 0x69: { // cmdEnterFade: slot, async; up to eight independent goals.
            try {
                std::vector<std::string> parts;std::stringstream input(op.strs.at(0));std::string token;
                while(std::getline(input,token,','))parts.push_back(token);
                if(parts.size()<2)throw std::runtime_error("Truncated fade header");
                const int slot=std::stoi(parts[0]);const bool async=std::stoi(parts[1])!=0;
                std::vector<LayerFade> goals;
                for(size_t at=2;at+3<parts.size()&&at<34;at+=4){
                    LayerFade f;f.layerId=m_gameState.evaluateScriptValue(parts[at]);if(f.layerId<0)continue;
                    f.target=std::stoi(parts[at+1]);const int duration=std::stoi(parts[at+2]),delay=std::stoi(parts[at+3]);
                    if(duration<0||delay<0)throw std::runtime_error("Negative fade time");
                    f.duration=duration;f.delay=delay;goals.push_back(f);
                }
                m_uiLayerMgr.prepareFadeGroup(slot,goals);
                if(!async){
                    if(m_uiLayerMgr.isFadeGroupActive(slot)){m_waitingFadeSlot=slot;m_waitingFadeRenderLast=false;m_vmState=VmState::WaitingLayerFade;}
                    else m_uiLayerMgr.exitFadeGroup(slot,false);
                }
            }catch(const std::exception& error){std::cerr<<"[ScriptVM] Invalid fade group: "<<error.what()<<'\n';}
            ++m_ip;break;
        }
        case 0x6A: { // tmExitFade(slot, wait, renderLast).
            if(!op.args.empty()){
                const int slot=op.args[0];const bool wait=op.args.size()>1&&op.args[1]!=0;
                const bool last=op.parameterVersion==1&&op.args.size()>2&&op.args[2]!=0;
                if(wait&&m_uiLayerMgr.isFadeGroupActive(slot)){
                    m_waitingFadeSlot=slot;m_waitingFadeRenderLast=last;m_vmState=VmState::WaitingLayerFade;
                }else m_uiLayerMgr.exitFadeGroup(slot,last);
            }
            ++m_ip;break;
        }

        case 0x80:
        case 0x81:
        case 0x82:
        case 0x83:
            try{executeWeather(op);}catch(const std::exception& e){std::cerr<<"[ScriptVM] Weather: "<<e.what()<<'\n';}
            ++m_ip;break;

        case 0x88: { // quake2 compiles a finite AsyncSeq for each target.
            if(op.args.size()>=15 && op.args[1]==0) {
                std::vector<int> targets;
                for(size_t i=7;i<15&&op.args[i]!=-2;++i)targets.push_back(op.args[i]);
                try{m_uiLayerMgr.startQuake(op.args[0],targets,uint32_t(std::max(0,op.args[2])),op.args[3],op.args[4],op.args[5],op.args[6]);}
                catch(const std::exception& error){std::cerr<<"[ScriptVM] Quake: "<<error.what()<<'\n';}
            } else std::cerr<<"[ScriptVM] Unsupported quake layout/type\n";
            ++m_ip;break;
        }
        default: break; // Dispatch assigns only this subsystem's opcodes.
    }
}
} // namespace OpenEXhibit
