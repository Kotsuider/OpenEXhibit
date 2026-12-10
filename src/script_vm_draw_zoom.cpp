#include "script_vm.h"
#include "engine.h"
#include "image_operations.h"
#include <algorithm>
#include <cmath>
#include <sstream>
#include <stdexcept>
#include <iostream>

namespace OpenEXhibit {
void ScriptVM::beginDrawZoom(const RldOpcode& op) {
    if(op.strs.empty()||!m_engine)return;
    std::stringstream csv(op.strs[0]);std::string part;std::vector<int> c;
    while(std::getline(csv,part,','))c.push_back(std::stoi(part));
    if(c.size()<(op.parameterVersion==1?30u:21u))throw std::runtime_error("incomplete v0/v1 layout");
    if(op.parameterVersion==0){c.resize(30);c[21]=0x100;c[22]=c[26]=-1;c[23]=c[24]=c[27]=c[28]=256;}
    auto rect=[&](size_t i){if(c[i+2]<=0||c[i+3]<=0)throw std::runtime_error("invalid zoom rectangle");
        return CameraRect{float(c[i]),float(c[i+1]),float(c[i+2]),float(c[i+3])};};
    const auto out=rect(2),start=rect(11),end=rect(15);
    if(!captureSceneBackup(true))throw std::runtime_error("Cannot capture DrawZoom scene");
    m_sceneSnapshotPending=false;
    m_drawZoom={};auto& d=m_drawZoom;d.outgoingPicture=m_sceneBackupPixels;
    for(const auto& [id,l]:m_uiLayerMgr.layers())if(id>=100)d.capturedLayers[id]=l.generation;
    m_camera.reset();d.active=true;d.background=c[0];
    d.outgoingMs=uint32_t(std::max(0,c[1]));d.incomingMs=uint32_t(std::max(0,c[10]));
    d.plane=c[8];d.color=c[9];d.outCurve=c[7];d.inCurve=c[20];d.outBlur=c[6];d.inBlur=c[19];d.releaseFlags=c[21];
    d.outSound=c[22];d.outLeft=c[23];d.outRight=c[24];d.outLeave=c[25];
    d.inSound=c[26];d.inLeft=c[27];d.inRight=c[28];d.inLeave=c[29];d.incomingStart=start;d.incomingEnd=end;

    m_bgTransition.cleanup();
    m_camera.moveTo(out.x,out.y,out.w,out.h,d.outgoingMs,d.outCurve);
    if(d.outSound>=0)m_engine->getAudioManager().playScriptEffect(1,d.outSound,d.outLeft,d.outRight);
    m_vmState=VmState::WaitingDrawZoom;
    updateDrawZoom(0);
}
bool ScriptVM::updateDrawZoom(uint32_t deltaMs,bool finish) {
    auto& d=m_drawZoom;if(!d.active)return true;d.blurElapsed=uint32_t(std::min<uint64_t>(uint64_t(d.blurElapsed)+deltaMs,UINT32_MAX));auto& audio=m_engine->getAudioManager();
    auto removePlane=[&]{const auto* l=m_uiLayerMgr.getLayer(d.plane);
        if(d.planeStarted&&l&&l->generation==d.planeGeneration)m_uiLayerMgr.destroyLayer(d.plane,0);};
    // A bounded state machine; the elapsed frame crosses stage boundaries without an extra script tick.
    for(int pass=0;pass<8;++pass){
        if(d.stage==0){
            const uint32_t total=d.plane>=0?std::max(300u,d.outgoingMs):d.outgoingMs;
            const uint32_t step=finish?total-d.elapsed:std::min(deltaMs,total-d.elapsed);
            m_camera.update(step);d.elapsed+=step;deltaMs-=std::min(deltaMs,step);
            const uint32_t fadeStart=d.outgoingMs>300?d.outgoingMs-300:0;
            if(d.plane>=0&&!d.planeStarted&&d.elapsed>=fadeStart){
                m_uiLayerMgr.createColorLayer(d.plane,0,0,m_engine->getLogicalWidth(),m_engine->getLogicalHeight(),
                    {Uint8(uint32_t(d.color)>>16),Uint8(uint32_t(d.color)>>8),Uint8(d.color),255},0);
                d.planeStarted=true;if(const auto* l=m_uiLayerMgr.getLayer(d.plane))d.planeGeneration=l->generation;
            }
            if(d.planeStarted)m_uiLayerMgr.setLayerCoverage(d.plane,int(std::min(300u,d.elapsed-fadeStart)*16/300));
            if(d.elapsed<total)return false;
            if(d.planeStarted)m_uiLayerMgr.setLayerCoverage(d.plane,16);
            d.stage=1;d.soundLeaving=false;
        }
        if(d.stage==1||d.stage==3){
            const int sound=d.stage==1?d.outSound:d.inSound,leave=d.stage==1?d.outLeave:d.inLeave;
            if(sound>=0){
                if(!d.soundLeaving){d.soundLeaving=true;if(leave<0||finish)audio.stopScriptEffect(1);
                    else if(leave>0)audio.stopScriptEffect(1,leave);}
                if(finish)audio.stopScriptEffect(1);
                if(audio.isScriptEffectPlaying(1))return false;
            }
            if(d.stage==3){d={};return true;}
            if(d.background>=256||d.plane>=0)m_camera.reset();
            if(d.plane>=0)m_currentBgId=int32_t(0x80000000u|(uint32_t(d.color)&0xffffff));
            if(d.inSound>=0)audio.playScriptEffect(1,d.inSound,d.inLeft,d.inRight);
            if(d.background>=256){m_currentBgId=d.background;
                const auto a=d.incomingStart,b=d.incomingEnd;
                m_camera.setViewport(a.x,a.y,a.w,a.h);
                m_camera.moveTo(b.x,b.y,b.w,b.h,d.incomingMs,d.inCurve);
                d.outgoingPicture={};d.capturedLayers.clear();
                d.stage=2;d.elapsed=0;d.previousFrame.clear();d.lastRect={-1,-1,-1,-1};
            }else {
                if(d.plane<0){
                    const auto rect=m_camera.getSrcRect(d.outgoingPicture.width,d.outgoingPicture.height);
                    m_currentBgId=storeGeneratedImage(image_ops::crop(d.outgoingPicture,rect,m_engine->getLogicalWidth(),m_engine->getLogicalHeight()));
                    for(const auto& [id,g]:d.capturedLayers)if(const auto* l=m_uiLayerMgr.getLayer(id);l&&l->generation==g)m_uiLayerMgr.setStillHidden(id,true);
                    for(const auto& [id,c]:m_charMgr.getActiveCharacters())m_charMgr.setStillHidden(id,true);
                    for(auto& [id,a]:m_animations)if(auto* l=m_uiLayerMgr.getLayer(a.layerId))m_uiLayerMgr.setStillHidden(a.layerId,true);
                }
                m_camera.reset();d.outgoingPicture={};d.capturedLayers.clear();d.stage=3;
            }
            removePlane();d.soundLeaving=false;
        }
        if(d.stage==2){
            const uint32_t step=finish?d.incomingMs-d.elapsed:std::min(deltaMs,d.incomingMs-d.elapsed);
            m_camera.update(step);d.elapsed+=step;deltaMs-=std::min(deltaMs,step);
            if(d.elapsed<d.incomingMs)return false;
            if(!(d.releaseFlags&0x10000))freezeBackground();
            d.stage=3;d.soundLeaving=false;
        }
    }
    return !d.active;
}
bool ScriptVM::renderDrawZoom(SDL_Renderer* renderer,const SDL_Rect& dest) {
    auto& d=m_drawZoom;
    const int blur=d.stage<2?d.outBlur:d.inBlur;
    const bool outgoing=d.stage<2&&!d.outgoingPicture.pixels.empty();
    if(d.stage==3||(!outgoing&&blur<=0))return false;
    GyuImage source;
    if(outgoing)source=d.outgoingPicture;else source=getBgImage(m_currentBgId);
    if(source.width<=0||source.height<=0)return false;
    const auto& image=source;const auto rect=m_camera.getSrcRect(image.width,image.height);
    const int w=m_engine->getLogicalWidth(),h=m_engine->getLogicalHeight();
    if(!d.texture){d.texture={SDL_CreateTexture(renderer,SDL_PIXELFORMAT_ARGB8888,SDL_TEXTUREACCESS_STREAMING,w,h),SDL_DestroyTexture};if(!d.texture)return false;}
    if(d.stage==1||m_camera.isMoving()||rect.x!=d.lastRect.x||rect.y!=d.lastRect.y||rect.w!=d.lastRect.w||rect.h!=d.lastRect.h){
        const auto viewport=m_camera.hasCustomViewport()?m_camera.getCurrent():CameraRect{float(rect.x),float(rect.y),float(rect.w),float(rect.h)};
        const auto sampled=image_ops::cropSmooth(image,{viewport.x,viewport.y,viewport.w,viewport.h},w,h);
        std::vector<uint32_t> current(size_t(w)*h);
        const int previousWeight=d.stage==1?0:int(std::pow(std::clamp(blur,0,16)/16.f,std::max(1u,d.blurElapsed)*.06f)*256);
        const bool blend=d.previousFrame.size()==current.size();
        for(size_t b=0;b<current.size();++b){uint32_t color=0xff000000;
            for(int c=0;c<3;++c){const int shift=16-8*c;
                const int value=blend?(int(sampled.pixels[b*4+c])*(256-previousWeight)+int((d.previousFrame[b]>>shift)&255)*previousWeight)/256:sampled.pixels[b*4+c];
                color|=uint32_t(value)<<shift;
            }current[b]=color;
        }
        d.blurElapsed=0;
        SDL_UpdateTexture(d.texture.get(),nullptr,current.data(),w*4);d.previousFrame=std::move(current);d.lastRect=rect;
    }
    SDL_RenderCopy(renderer,d.texture.get(),nullptr,&dest);return true;
}
} // namespace OpenEXhibit
