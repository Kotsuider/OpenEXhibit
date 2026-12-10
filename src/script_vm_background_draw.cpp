#include "script_vm.h"
#include "script_vm_internal.h"
#include "engine.h"
#include "engine_config.h"
#include "image_operations.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace OpenEXhibit {
namespace {
float fraction(int curve,uint32_t t,uint32_t duration) {
    const float p=duration?std::min(1.f,float(t)/duration):1.f;
    switch(curve){case 0:return p;case 1:return p*p;case 2:return std::sqrt(p);
        case 3:return duration>1?std::log(float(std::max(1u,t)))/std::log(float(duration)):1.f;
        default:return 1.f;}
}
std::vector<uint32_t> sample(const GyuImage& image,SDL_Rect rect,int w,int h) {
    std::vector<uint32_t> pixels(size_t(w)*h,0xff000000);
    if(image.width<=0||image.height<=0)return pixels;
    if(rect.w<=0||rect.h<=0)rect={0,0,image.width,image.height};
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){
        const size_t a=(size_t(std::clamp(rect.y+y*rect.h/h,0,image.height-1))*image.width+
                        std::clamp(rect.x+x*rect.w/w,0,image.width-1))*4;
        pixels[size_t(y)*w+x]=0xff000000u|(uint32_t(image.pixels[a])<<16)|(uint32_t(image.pixels[a+1])<<8)|image.pixels[a+2];
    }return pixels;
}
}
void ScriptVM::beginBackgroundDraw(const RldOpcode& op) {
    if(op.args.empty()||!m_engine)return;const auto& a=op.args;auto n=[&](size_t i,int fallback=0){return i<a.size()?a[i]:fallback;};
    const int w=m_engine->getLogicalWidth(),h=m_engine->getLogicalHeight();auto* renderer=m_engine->getRenderer();
    const int requestedMode=n(1);
    const uint32_t lifecycle=a.size()>=16?uint32_t(n(15)):(a.size()==15&&requestedMode>=0?uint32_t(n(14)):0u);
    if(requestedMode==-2||requestedMode==-3){
        const int mode=n(14);if(mode!=529&&!((mode>=10&&mode<=23)||(mode>=26&&mode<=37))){std::cerr<<"[ScriptVM] Invalid flashback mode "<<mode<<'\n';return;}
        int sound=n(11);if(sound<0)sound=mode==529?216:26;
        if(sound)m_engine->getAudioManager().playScriptEffect(1,sound,256,256);
        BackgroundWait wait;wait.active=true;wait.waitSound=sound!=0;wait.flags=requestedMode==-3?lifecycle:0;
        wait.replacement=op;auto& r=wait.replacement.args;r.resize(16);r[1]=mode==529?255:mode;
        r[3]=mode==529?0:(n(3)==-1?500:std::max(0,n(3)));r[4]=r[5]=r[6]=0;r[11]=r[12]=-1;r[14]=0;r[15]=int(wait.flags);
        if(mode==529){
            wait.flash=true;wait.duration=n(3)==-1?100:uint32_t(std::max(0,n(3)));
            wait.incoming=n(12)==-1?1200:uint32_t(std::max(0,n(12)));
            const uint32_t rgb=requestedMode==-2?0xffffffu:uint32_t(n(2));
            wait.color={Uint8(rgb>>16),Uint8(rgb>>8),Uint8(rgb),255};
            m_fader.startFadeOut(wait.duration);m_fader.color=wait.color;
        }else {beginBackgroundDraw(wait.replacement);wait.duration=m_backgroundWait.duration;}
        m_backgroundWait=std::move(wait);m_vmState=VmState::WaitingBackgroundDraw;return;
    }
    int id=a[0];if(id==-1){if(!captureSceneBackup(true))throw std::runtime_error("cannot capture redraw source");id=storeGeneratedImage(m_sceneBackupPixels);}
    const int outgoingId=m_currentBgId;
    const bool backup=m_sceneSnapshotPending;m_sceneSnapshotPending=false;
    if(!backup&&m_sceneSnapshot){SDL_DestroyTexture(m_sceneSnapshot);m_sceneSnapshot=nullptr;}
    GyuImage old=backup?m_sceneBackupPixels:getBgImage(m_currentBgId);
    const auto oldRect=backup?SDL_Rect{0,0,old.width,old.height}:m_camera.getSrcRect(old.width,old.height);
    auto oldCanvas=image_ops::crop(old,oldRect,w,h);
    const int mode=requestedMode,duration=std::max(0,n(3));const unsigned filters=unsigned(n(13));
    m_gameState.recordExperience(0,a[0]);
    GyuImage source;
    if(n(4)&&a[0]>=0){const auto path=vm_detail::findBgPath(a[0]);if(path.empty()||!GyuLoader::loadFromFile(path,source,uint32_t(n(4))))throw std::runtime_error("Cannot load CG with draw seed");}
    else source=getBgImage(id);
    if(source.width<=0||source.height<=0)throw std::runtime_error("Cannot load draw source");
    const bool hasRect=n(9)>0&&n(10)>0;SDL_Rect input=hasRect?SDL_Rect{n(7),n(8),n(9),n(10)}:SDL_Rect{0,0,std::min(w,source.width),std::min(h,source.height)};
    if(hasRect&&(filters&0x30)){
        const int oldW=source.width,oldH=source.height;
        const bool cw=(filters&0x10)!=0;image_ops::rotate(source,cw);
        input=cw?SDL_Rect{oldH-input.y-input.h,input.x,input.h,input.w}:SDL_Rect{input.y,oldW-input.x-input.w,input.h,input.w};
    }
    image_ops::filter(source,filters&0xcfc);
    if(hasRect&&(filters&0x400))input.y=source.height-input.y-input.h;
    if(hasRect&&(filters&0x800))input.x=source.width-input.x-input.w;
    const int outW=hasRect&&n(11)>0?n(11):w,outH=hasRect&&n(12)>0?n(12):h;
    auto prepared=image_ops::crop(source,input,outW,outH);image_ops::filter(prepared,filters&0x303);
    auto targetCanvas=oldCanvas;image_ops::copy(targetCanvas,prepared,{0,0,prepared.width,prepared.height},n(5),n(6),source.hasAlphaStream);
    const bool retain=hasRect&&(filters&0x10000)&&n(5)==0&&n(6)==0&&outW==w&&outH==h;
    if(retain){
        if((filters&0xfff)||n(4)){
            auto patch=image_ops::crop(prepared,{0,0,prepared.width,prepared.height},input.w,input.h);
            image_ops::copy(source,patch,{0,0,patch.width,patch.height},input.x,input.y);id=storeGeneratedImage(std::move(source));
        }
        m_camera.setViewport(float(input.x),float(input.y),float(input.w),float(input.h));
    }else{
        m_camera.reset();
        if(hasRect||(filters&0xfff)||n(4)||n(5)||n(6)||source.hasAlphaStream)id=storeGeneratedImage(targetCanvas);
    }
    m_bgTransition.cleanup();
    const bool supported=mode==9||mode==-1||mode==520||mode==11||mode==13||mode==15||mode==17||mode==18||mode==19||mode==20||mode==31||mode==33||mode==35||mode==37||(mode>=81&&mode<=88);
    const int left=std::max(0,n(5)),top=std::max(0,n(6));
    const SDL_Rect effectRegion{left,top,std::max(0,std::min(w,n(5)+outW)-left),std::max(0,std::min(h,n(6)+outH)-top)};
    const bool animated=duration>0&&supported&&effectRegion.w>0&&effectRegion.h>0;
    if(animated){auto& d=m_bgTransition;d.start(m_currentBgId,oldRect,id,{0,0,w,h},uint32_t(duration),mode==-1?n(14):0,mode==520?9:mode);
        d.value=n(2);if(d.mode==9&&(d.value==0||d.value==-1))d.value=16;
        d.canvasW=w;d.canvasH=h;d.region=effectRegion;d.prevPixels=sample(oldCanvas,{0,0,w,h},w,h);d.targetPixels=sample(targetCanvas,{0,0,w,h},w,h);
        if(mode==-1){char path[64];snprintf(path,sizeof(path),"res/g/gn/m/%04d.gyu",n(14));GyuImage mask;
            if(GyuLoader::loadFromFile(resolvePath(path),mask)&&!mask.indices.empty()){
                d.maskPixels.resize(size_t(w)*h);
                for(int y=0;y<h;++y)for(int x=0;x<w;++x)d.maskPixels[size_t(y)*w+x]=mask.indices[size_t(y%mask.height)*mask.width+x%mask.width];d.hasMask=true;
            }else {d.cleanup();throw std::runtime_error("Missing indexed draw mask");}
        }
        if(d.streamingTex){int tw,th;SDL_QueryTexture(d.streamingTex,nullptr,nullptr,&tw,&th);if(tw!=w||th!=h){SDL_DestroyTexture(d.streamingTex);d.streamingTex=nullptr;}}
        if(!d.streamingTex)d.streamingTex=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_ARGB8888,SDL_TEXTUREACCESS_STREAMING,w,h);
        if(!d.streamingTex){d.cleanup();throw std::runtime_error(SDL_GetError());}
    }else if(mode!=1&&mode!=255&&mode!=0)std::cerr<<"[ScriptVM] Draw mode "<<mode<<" follows native copy fallback\n";
    m_retiredSceneLayers.clear();
    if(m_currentScriptPath.find("start")==std::string::npos)for(const auto& entry:m_uiLayerMgr.layers())
        if(entry.first>=300&&entry.first<500&&entry.second.buttons.empty())m_retiredSceneLayers[entry.first]=entry.second.generation;
    m_sceneLayersPendingClear=!m_retiredSceneLayers.empty();if(!animated)finishSceneLayerRetirement();
    if(m_videoPlayer.isEnded()&&!m_videoPlayer.isFadingOut())m_videoPlayer.stop();
    if((filters&0x20000)||(lifecycle&0x2000))m_charMgr.clearAll();
    // One record per draw, not per frame: diagnose stale outgoing pictures on mobile.
    std::cout << "[DrawTrace] script=" << m_currentScriptPath << " ip=" << m_ip
              << " from=" << outgoingId << " requested=" << a[0] << " published=" << id
              << " mode=" << mode << " duration=" << duration << " backup=" << backup
              << " oldRect=" << oldRect.x << ',' << oldRect.y << ',' << oldRect.w << ',' << oldRect.h
              << " still=" << m_stillWork.active << " weather=" << m_panorama.hasViewport()
              << " layers=" << m_uiLayerMgr.layers().size() << '\n';
    m_currentBgId=id;
    m_backgroundWait={};auto& wait=m_backgroundWait;wait.active=animated||(lifecycle&7);wait.flags=lifecycle;
    wait.clearMessage=(lifecycle&0x4000)!=0;wait.duration=uint32_t(animated?duration:0);
    if(lifecycle&7){wait.duration=uint32_t(std::min<uint64_t>(INT32_MAX,uint64_t(duration)+400));
        for(int group=0;group<3;++group)if(lifecycle&(1u<<group))m_engine->getAudioManager().fadeScriptVolume(group,0,0,int(wait.duration));}
    if(wait.clearMessage){clearDialogueText();m_dialogue.speaker.clear();}
    if(wait.active)m_vmState=VmState::WaitingBackgroundDraw;
}
bool ScriptVM::updateBackgroundDraw(uint32_t delta,bool finish){
    auto& d=m_backgroundWait;if(!d.active)return true;
    d.elapsed=finish?d.duration:uint32_t(std::min<uint64_t>(d.duration,uint64_t(d.elapsed)+delta));
    if(d.flash){
        if(d.elapsed<d.duration)return false;
        if(!d.swapped){
            auto next=d;next.swapped=true;next.elapsed=0;next.duration=next.incoming;
            beginBackgroundDraw(next.replacement);m_backgroundWait=std::move(next);
            m_fader.startFadeIn(d.duration);m_fader.color=d.color;
            if(!finish&&d.duration)return false;
        }
        if(d.elapsed<d.duration&&!finish)return false;
        m_fader.state=Fader::State::None;
    }else if(d.elapsed<d.duration&&!finish)return false;
    if(finish)m_bgTransition.cleanup();
    auto& audio=m_engine->getAudioManager();
    if(d.waitSound){if(finish)audio.stopScriptEffect(1);if(audio.isScriptEffectPlaying(1))return false;}
    if(d.flags&1)audio.stopBgm(0);if(d.flags&2)audio.stopEnvironment(0);if(d.flags&4)audio.fadeOutSfx(0);
    if(d.clearMessage){clearDialogueText();m_dialogue.speaker.clear();}
    d={};return true;
}
void ScriptVM::renderBackgroundTransition(SDL_Renderer* renderer,const SDL_Rect& destination) {
    auto& d=m_bgTransition;
    // Both background draws and screen-target drawLayer feed this renderer.
    // The first animated 4B can arrive before any 4A has allocated its texture.
    if(d.streamingTex){int width=0,height=0;
        if(SDL_QueryTexture(d.streamingTex,nullptr,nullptr,&width,&height)!=0||width!=d.canvasW||height!=d.canvasH){
            SDL_DestroyTexture(d.streamingTex);d.streamingTex=nullptr;
        }
    }
    if(!d.streamingTex)d.streamingTex=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_ARGB8888,SDL_TEXTUREACCESS_STREAMING,d.canvasW,d.canvasH);
    if(!d.streamingTex){
        std::cerr<<"[ScriptVM] Cannot allocate transition texture: "<<SDL_GetError()<<'\n';
        if(auto* finalTexture=getBgTexture(m_currentBgId,renderer))SDL_RenderCopy(renderer,finalTexture,nullptr,&destination);
        return;
    }
    void* memory=nullptr;int pitch=0;
    if(SDL_LockTexture(d.streamingTex,nullptr,&memory,&pitch)!=0)return;
    const int canvasW=d.canvasW,canvasH=d.canvasH;
    const SDL_Rect region=d.region.w>0&&d.region.h>0?d.region:SDL_Rect{0,0,canvasW,canvasH};
    const int w=region.w,h=region.h;const int mode=d.mode;
    const float p=fraction(d.value,d.elapsedMs,d.durationMs);
    const int nx=int(p*w),ny=int(p*h),left=(w-nx)/2,top=(h-ny)/2;
    const int threshold=int(p*255);
    const int alpha=mode==9?std::clamp(int(16.0*double(d.value)*d.elapsedMs/d.durationMs),0,256):
        std::clamp(int(256*d.getProgress()),0,256);
    auto pixel=[&](bool incoming,int x,int y){return (incoming?d.targetPixels:d.prevPixels)[size_t(region.y+std::clamp(y,0,h-1))*canvasW+region.x+std::clamp(x,0,w-1)];};
    for(int screenY=0;screenY<canvasH;++screenY){auto* out=reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(memory)+size_t(screenY)*pitch);
        for(int screenX=0;screenX<canvasW;++screenX){
            const int x=screenX-region.x,y=screenY-region.y;
            if(x<0||y<0||x>=w||y>=h){out[screenX]=d.prevPixels[size_t(screenY)*canvasW+screenX];continue;}
            uint32_t color=pixel(false,x,y);bool take=false;int sx=x,sy=y;
            switch(mode){
            case 11:case 31:take=x<nx;if(take)sx=w-nx+x;else if(mode==31)sx=x-nx;break;
            case 15:case 35:take=x>=w-nx;if(take)sx=x-(w-nx);else if(mode==35)sx=x+nx;break;
            case 13:case 33:take=y>=h-ny;if(take)sy=y-(h-ny);else if(mode==33)sy=y+ny;break;
            case 17:case 37:take=y<ny;if(take)sy=h-ny+y;else if(mode==37)sy=y-ny;break;
            case 18:take=y>=top&&y<top+ny;if(!take)sy=y<top?y+ny/2:y-ny/2;break;
            case 19:take=x>=left&&x<left+nx;if(!take)sx=x<left?x+nx/2:x-nx/2;break;
            case 20:take=x>=left&&x<left+nx&&y>=top&&y<top+ny;break;
            case 81:take=x<nx;sx=take?(nx?x*w/nx:0):(w==nx?0:(x-nx)*w/(w-nx));break;
            case 82:take=x>=w-nx;sx=take?(nx?(x-w+nx)*w/nx:0):(w==nx?0:x*w/(w-nx));break;
            case 83:take=y<ny;sy=take?(ny?y*h/ny:0):(h==ny?0:(y-ny)*h/(h-ny));break;
            case 84:take=y>=h-ny;sy=take?(ny?(y-h+ny)*h/ny:0):(h==ny?0:y*h/(h-ny));break;
            case 85:take=x<nx;if(!take)sx=x-nx;break;
            case 86:take=y>=h-ny;if(!take)sy=y+ny;break;
            case 87:take=x>=w-nx;if(!take)sx=x+nx;break;
            case 88:take=y<ny;if(!take)sy=y-ny;break;
            case -1:if(d.hasMask){
                const int mask=d.maskPixels[size_t(screenY)*canvasW+screenX];
                if(EngineConfig::instance().modernRule){
                    // Sweep a soft 64-level edge through the same mask. Exact
                    // endpoints keep both the initial and final image intact.
                    const float edge=std::clamp((p*319.f-mask)/64.f,0.f,1.f);
                    const int coverage=int(std::lround(edge*edge*(3.f-2.f*edge)*256.f));
                    const uint32_t a=pixel(false,x,y),b=pixel(true,x,y);
                    color=0xff000000u;
                    for(int shift:{0,8,16})color|=uint32_t((int((a>>shift)&255)*(256-coverage)+int((b>>shift)&255)*coverage)/256)<<shift;
                    out[screenX]=color;continue;
                }
                take=mask<=threshold;break;
            }[[fallthrough]];
            default:{const uint32_t a=pixel(false,x,y),b=pixel(true,x,y);color=0xff000000u;
                for(int shift:{0,8,16})color|=uint32_t(((int((a>>shift)&255)*(256-alpha)+int((b>>shift)&255)*alpha)/256))<<shift;
                out[screenX]=color;continue;}
            }
            out[screenX]=pixel(take,sx,sy);
        }
    }
    SDL_UnlockTexture(d.streamingTex);SDL_RenderCopy(renderer,d.streamingTex,nullptr,&destination);
}
} // namespace OpenEXhibit
