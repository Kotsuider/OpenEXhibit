#include "script_vm.h"
#include "engine.h"
#include "engine_config.h"
#include "script_vm_internal.h"
#include <algorithm>
#include <cstring>
#include <sstream>
#include <stdexcept>

namespace OpenEXhibit {
namespace {
int wrap(int64_t value,int size) { return int((value%size+size)%size); }
GyuImage scrollFrame(const GyuImage& source,int x,int y,int w,int h) {
    GyuImage out;out.width=w;out.height=h;out.sourceDepth=source.sourceDepth;
    out.palette=source.palette;out.hasAlphaStream=source.hasAlphaStream;
    out.pixels.resize(size_t(w)*h*4);
    if(!source.indices.empty())out.indices.resize(size_t(w)*h);
    for(int row=0;row<h;++row)for(int col=0;col<w;++col){
        const size_t a=size_t(wrap(row+y,source.height))*source.width+wrap(col+x,source.width);
        const size_t b=size_t(row)*w+col;
        std::memcpy(out.pixels.data()+b*4,source.pixels.data()+a*4,4);
        if(!out.indices.empty())out.indices[b]=source.indices[a];
    }
    return out;
}
}
void ScriptVM::Panorama::render(SDL_Renderer* renderer,int w,int h,int ox,int oy) {
    for(const auto& slot:slots)if(slot.running)for(const auto& entry:slot.entries) {
        if(entry.layer>=0||!entry.texture)continue;
        const int sw=entry.source.width,sh=entry.source.height;
        // Tile in both axes at native pixel size, including sources smaller than the viewport.
        for(int y=0;y<h;){const int sy=wrap(y+entry.y,sh),dh=std::min(sh-sy,h-y);
            for(int x=0;x<w;){const int sx=wrap(x+entry.x,sw),dw=std::min(sw-sx,w-x);
                SDL_Rect src{sx,sy,dw,dh},dst{x+ox,y+oy,dw,dh};
                SDL_RenderCopy(renderer,entry.texture.get(),&src,&dst);x+=dw;
            }y+=dh;
        }
    }
}
void ScriptVM::clearWeather(int index,bool freeze) {
    if(index<0||index>=2)return;auto& slot=m_panorama.slots[index];
    if(slot.running)for(const auto& e:slot.entries){
        if(e.layer>=0){const auto* layer=m_uiLayerMgr.getLayer(e.layer);
            if(layer&&layer->generation==e.generation)m_uiLayerMgr.destroyLayer(e.layer,0);
        }else if(freeze&&m_engine){
            auto image=scrollFrame(e.source,e.x,e.y,m_engine->getLogicalWidth(),m_engine->getLogicalHeight());
            auto* texture=GyuLoader::createTexture(m_engine->getRenderer(),image);
            if(texture){const int id=m_nextStillTextureId++;m_bgCache[id]=texture;m_bgImageCache[id]=std::move(image);
                m_stillTextureIds.insert(id);m_currentBgId=id;m_camera.reset();}
        }
    }
    slot={};m_panorama.active=m_panorama.slots[0].running||m_panorama.slots[1].running;
}
void ScriptVM::clearWeather() {clearWeather(0,false);clearWeather(1,false);}
void ScriptVM::executeWeather(const RldOpcode& op) {
    if(op.op==0x81){
        if(op.strs.empty()||!m_engine)return;
        std::vector<std::string> f;std::stringstream stream(op.strs[0]);std::string part;
        while(std::getline(stream,part,','))f.push_back(part);
        if(f.size()<(op.parameterVersion==1?13u:12u))throw std::runtime_error("incomplete prepare CSV");
        auto n=[&](size_t i){return std::stoi(f.at(i));};const int index=n(0);
        if(index<0||index>=2)return;auto& slot=m_panorama.slots[index];if(slot.running)return;
        Panorama::Entry e;e.layer=n(1);e.dx=n(3);e.dy=n(4);e.interval=std::max(1,n(5));e.coverage=n(6);
        if(!GyuLoader::loadFromFile(resolvePath(f[2]),e.source)||e.source.width<=0||e.source.height<=0)
            throw std::runtime_error("cannot load scroll source: "+f[2]);
        // ClearCS uses a low-range coverage plane for indexed scrolling fog.
        // Expand only the private scroll image, never the cached GYU.
        if(EngineConfig::instance().clearCS() && e.layer==0 && e.source.sourceDepth==8 && e.source.hasAlphaStream){
            auto& pixels=e.source.pixels;
            int peak=0;
            for(size_t i=3;i<pixels.size();i+=4)peak=std::max(peak,int(pixels[i]));
            if(peak>0 && peak<=19)
                for(size_t i=3;i<pixels.size();i+=4)pixels[i]=uint8_t(std::min(255,16*pixels[i]));
        }
        e.texture={GyuLoader::createTexture(m_engine->getRenderer(),e.source),SDL_DestroyTexture};
        if(!e.texture)throw std::runtime_error(SDL_GetError());
        if(e.layer>=0){
            if(!m_uiLayerMgr.hasLayer(e.layer)){
                const int w=n(10)>0?n(10):m_engine->getLogicalWidth(),h=n(11)>0?n(11):m_engine->getLogicalHeight();
                if(f[7]!="NULL"&&f[7]!="-1"&&f[7]!="-2"&&f[7]!="-3")
                    m_uiLayerMgr.createLayer(e.layer,n(8),n(9),w,h,resolvePath(f[7]),m_engine->getRenderer(),0,true);
                else m_uiLayerMgr.createColorLayer(e.layer,n(8),n(9),w,h,{0,0,0,255});
            }
            const auto* layer=m_uiLayerMgr.getLayer(e.layer);if(!layer)throw std::runtime_error("cannot create scroll layer");
            e.generation=layer->generation;m_uiLayerMgr.setLayerCoverage(e.layer,0);
            if(auto* surface=m_uiLayerMgr.layerSurface(e.layer)){
                *surface=scrollFrame(e.source,0,0,layer->width,layer->height);
                m_uiLayerMgr.publishSurface(e.layer,m_engine->getRenderer());
            }
        }
        slot.entries.push_back(std::move(e));return;
    }
    if(op.args.empty())return;const int index=op.args[0];if(index<0||index>=2)return;
    auto& slot=m_panorama.slots[index];
    if(op.op==0x80){clearWeather(index);return;}
    const uint32_t duration=op.args.size()>1?uint32_t(std::max(0,op.args[1])):0;
    if(op.op==0x82){if(slot.running||slot.entries.empty())return;slot.running=true;slot.exiting=false;
        for(auto& e:slot.entries)e.elapsed=0;
    }else{if(!slot.running)return;slot.exiting=true;}
    m_panorama.active=true;slot.remaining=duration;
    std::vector<LayerFade> fades;
    for(const auto& e:slot.entries)if(e.layer>=0)fades.push_back({e.layer,-1,slot.exiting?0:e.coverage,duration,0,0,true});
    if(!fades.empty()){m_uiLayerMgr.prepareFadeGroup(8,fades);if(!duration)m_uiLayerMgr.update(0);if(duration){m_waitTimerMs=int(duration);m_vmState=VmState::WaitingDelay;}}
    if(fades.empty())slot.remaining=0;
    if(slot.exiting&&!slot.remaining)clearWeather(index);
}
void ScriptVM::updateWeather(uint32_t deltaMs,bool finish) {
    for(int index=0;index<2;++index){auto& slot=m_panorama.slots[index];if(!slot.running)continue;
        for(auto& e:slot.entries){
            if(e.layer>=0){const auto* l=m_uiLayerMgr.getLayer(e.layer);if(!l||l->generation!=e.generation)continue;}
            e.elapsed+=deltaMs;
            // Native InfiniteScroll uses elapsed time to select a source origin; positive dx crops further right.
            const int x=wrap(int64_t(e.dx)*int64_t(e.elapsed)/e.interval,e.source.width);
            const int y=wrap(int64_t(e.dy)*int64_t(e.elapsed)/e.interval,e.source.height);
            if(x==e.x&&y==e.y)continue;e.x=x;e.y=y;
            if(e.layer>=0&&m_engine){const auto* layer=m_uiLayerMgr.getLayer(e.layer);
                if(auto* surface=m_uiLayerMgr.layerSurface(e.layer)){
                    *surface=scrollFrame(e.source,x,y,layer->width,layer->height);
                    m_uiLayerMgr.publishSurface(e.layer,m_engine->getRenderer());
                }
            }
        }
        if(slot.remaining){slot.remaining=finish||deltaMs>=slot.remaining?0:slot.remaining-deltaMs;}
        if(slot.exiting&&!slot.remaining)clearWeather(index);
    }
}
} // namespace OpenEXhibit
