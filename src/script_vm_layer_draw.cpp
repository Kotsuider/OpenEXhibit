#include "script_vm.h"
#include "script_vm_internal.h"
#include "engine.h"
#include "image_operations.h"
#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace OpenEXhibit {
namespace {
void checkImageSize(int width,int height) {
    if(width<=0||height<=0||width>8192||height>8192||uint64_t(width)*height>16777216)
        throw std::runtime_error("Invalid drawLayer surface dimensions");
}
}
bool ScriptVM::startLayerDraw(const RldOpcode& op) {
    if(!m_engine||op.args.size()<(op.parameterVersion?18u:17u))
        throw std::runtime_error("Unsupported drawLayer layout");
    const auto& a=op.args;m_layerDraw={};auto& draw=m_layerDraw;
    draw.destination=a[6];
    if(draw.destination<0)return startScreenLayerDraw(op);
    const auto* destination=m_uiLayerMgr.getLayer(draw.destination);
    if(!destination)throw std::runtime_error("drawLayer requires an existing UI destination");
    draw.destinationGeneration=destination->generation;
    auto* target=m_uiLayerMgr.layerSurface(draw.destination);
    if(!target)throw std::runtime_error("Cannot read drawLayer destination");
    draw.destinationRect={a[7],a[8],a[9]==-1?target->width:a[9],a[10]==-1?target->height:a[10]};
    draw.mode=a[2];draw.duration=uint32_t(std::max(0,a[3]));draw.flags=a[5]&7;
    draw.value=op.parameterVersion?a[17]:255;
    if(draw.value==-1)draw.value=(draw.mode==9||draw.mode==0x208)?16:0;
    int kind=(uint32_t(a[5])>>8)&15;if(kind==0)kind=a[0]<256?2:1;
    if(kind==1) {
        const auto path=vm_detail::findBgPath(a[0]);
        if(path.empty()||!GyuLoader::loadFromFile(path,draw.source,uint32_t(a[4])))
            throw std::runtime_error("Cannot load drawLayer CG");
        m_gameState.recordExperience(0,a[0]);
    } else if(kind==2) {
        auto& source=draw.source;
        source.width=a[13]==-1?draw.destinationRect.w:a[13];source.height=a[14]==-1?draw.destinationRect.h:a[14];
        checkImageSize(source.width,source.height);source.bpp=32;source.sourceDepth=8;
        source.indices.assign(size_t(source.width)*source.height,uint8_t(a[0]));
        source.palette.resize(1024);source.pixels.resize(source.indices.size()*4);
        for(int i=0;i<256;++i){source.palette[4*i]=source.palette[4*i+1]=source.palette[4*i+2]=i;source.palette[4*i+3]=255;}
        for(size_t i=0;i<source.indices.size();++i){source.pixels[4*i]=source.pixels[4*i+1]=source.pixels[4*i+2]=uint8_t(a[0]);source.pixels[4*i+3]=255;}
    } else if(kind==3) {
        draw.sourceLayer=a[0];const auto* layer=m_uiLayerMgr.getLayer(a[0]);
        if(!layer||!m_uiLayerMgr.layerSurface(a[0]))throw std::runtime_error("Missing drawLayer source layer");
        draw.sourceGeneration=layer->generation;
    } else throw std::runtime_error("Unsupported drawLayer source kind");
    const auto* source=draw.sourceLayer>=0?m_uiLayerMgr.layerSurface(draw.sourceLayer):&draw.source;
    draw.sourceRect={a[11],a[12],a[13]==-1?source->width:a[13],a[14]==-1?source->height:a[14]};
    if(draw.mode==518&&a[1]>=0) {
        char name[32];snprintf(name,sizeof(name),"res/g/gn/m/%04d.gyu",a[1]);
        if(!GyuLoader::loadFromFile(resolvePath(name),draw.mask))
            throw std::runtime_error("Cannot load drawLayer mask");
        if(draw.mask.indices.empty())throw std::runtime_error("drawLayer mask must be indexed");
        draw.tileMask=(draw.flags&1)&&(draw.mask.width<target->width||draw.mask.height<target->height);
    }
    // a15/a16 apply only to the screen branch, not this layer executor.
    draw.active=true;return true;
}

bool ScriptVM::updateLayerDraw(uint32_t deltaMs,bool finish) {
    auto& draw=m_layerDraw;if(!draw.active)return true;
    if(draw.screenImage>=0){
        draw.elapsed=uint32_t(std::min<uint64_t>(uint64_t(draw.elapsed)+deltaMs,UINT32_MAX));
        if(!finish&&draw.elapsed<draw.duration&&m_bgTransition.active)return false;
        m_bgTransition.cleanup();draw={};return true;
    }
    const auto* layer=m_uiLayerMgr.getLayer(draw.destination);
    const auto* sourceLayer=draw.sourceLayer>=0?m_uiLayerMgr.getLayer(draw.sourceLayer):nullptr;
    if(!layer||layer->generation!=draw.destinationGeneration||
       (draw.sourceLayer>=0&&(!sourceLayer||sourceLayer->generation!=draw.sourceGeneration))) {
        std::cerr<<"[ScriptVM] drawLayer cancelled: surface removed or replaced\n";draw={};return true;
    }
    auto* destination=m_uiLayerMgr.layerSurface(draw.destination);
    const auto* source=draw.sourceLayer>=0?m_uiLayerMgr.layerSurface(draw.sourceLayer):&draw.source;
    if(!destination||!source){draw={};return true;}
    const int64_t dx=draw.destinationRect.x,dy=draw.destinationRect.y,sx=draw.sourceRect.x,sy=draw.sourceRect.y;
    const int64_t left=std::max({int64_t(0),-dx,-sx}),top=std::max({int64_t(0),-dy,-sy});
    const int64_t right=std::min({int64_t(draw.destinationRect.w),int64_t(draw.sourceRect.w),destination->width-dx,source->width-sx});
    const int64_t bottom=std::min({int64_t(draw.destinationRect.h),int64_t(draw.sourceRect.h),destination->height-dy,source->height-sy});
    if(right<=left||bottom<=top){draw={};return true;}
    if(!draw.initialized){draw.initialized=true;return false;}
    draw.elapsed=uint32_t(std::min<uint64_t>(uint64_t(draw.elapsed)+deltaMs,UINT32_MAX));
    const bool indexed=destination->indices.size()==size_t(destination->width)*destination->height &&
                       source->indices.size()==size_t(source->width)*source->height;
    if(!indexed&&!destination->indices.empty()) {
        destination->indices.clear();destination->palette.clear();destination->sourceDepth=32;
    }
    if((draw.flags&2)&&indexed&&source->palette.size()==1024) {
        destination->palette=source->palette;
        for(size_t i=0;i<destination->indices.size();++i)
            std::copy_n(destination->palette.data()+size_t(destination->indices[i])*4,3,destination->pixels.data()+i*4);
        draw.flags&=~2; // The original copies the palette once, before the first work phase.
    }
    const bool masked=draw.mode==518&&!draw.mask.indices.empty()&&!finish&&draw.elapsed<draw.duration;
    const uint32_t threshold=masked?uint32_t(uint32_t(draw.value)*draw.elapsed)/draw.duration:0;
    const bool interval=masked&&int32_t(threshold)<draw.value;
    const bool paired=(draw.flags&4)&&destination->hasAlphaStream&&source->hasAlphaStream;
    // Preserve original byte-copy order for a borrowed source, including overlap.
    for(int64_t y=bottom-1;y>=top;--y)for(int64_t x=left;x<right;++x) {
        if(interval) {
            int64_t mx=x-left,my=y-top;
            if(draw.tileMask){mx%=draw.mask.width;my%=draw.mask.height;}
            else if(mx>=draw.mask.width||my>=draw.mask.height)continue;
            const auto mask=draw.mask.indices[size_t(my)*draw.mask.width+size_t(mx)];
            if(mask<draw.previousThreshold || mask>=uint8_t(threshold))continue;
        }
        const size_t from=size_t(sy+y)*source->width+size_t(sx+x),to=size_t(dy+y)*destination->width+size_t(dx+x);
        if(indexed&&destination->palette.size()==1024) {
            const auto index=source->indices[from];destination->indices[to]=index;
            std::copy_n(destination->palette.data()+size_t(index)*4,3,destination->pixels.data()+to*4);
        } else {
            // RGBA is an intentional extension for modern true-colour surfaces.
            for(int component=0;component<3;++component)destination->pixels[to*4+component]=source->pixels[from*4+component];
        }
        if(paired || !destination->hasAlphaStream)
            destination->pixels[to*4+3]=paired||!source->hasAlphaStream?source->pixels[from*4+3]:255;
    }
    if(!m_uiLayerMgr.publishSurface(draw.destination,m_engine->getRenderer())) {
        std::cerr<<"[ScriptVM] Cannot upload drawLayer surface\n";draw={};return true;
    }
    if(interval){draw.previousThreshold=uint8_t(threshold);return false;}
    draw={};return true;
}
bool ScriptVM::startScreenLayerDraw(const RldOpcode& op){
    const auto& a=op.args;auto& draw=m_layerDraw;
    draw.screenInitial=displayedBackground();auto target=draw.screenInitial;
    const int w=target.width,h=target.height;
    draw.destinationRect={a[7],a[8],a[9]==-1?w:a[9],a[10]==-1?h:a[10]};
    draw.mode=a[2];draw.duration=uint32_t(std::max(0,a[3]));draw.flags=a[5]&7;
    draw.value=op.parameterVersion?a[17]:255;
    if(draw.value==-1)draw.value=(draw.mode==9||draw.mode==520)?16:0;
    draw.maskX=a[15];draw.maskY=a[16];
    int kind=(uint32_t(a[5])>>8)&15;if(!kind)kind=a[0]<256?2:1;
    if(kind==1){const auto path=vm_detail::findBgPath(a[0]);
        if(path.empty()||!GyuLoader::loadFromFile(path,draw.source,uint32_t(a[4])))throw std::runtime_error("Cannot load screen draw CG");
        m_gameState.recordExperience(0,a[0]);
    }else if(kind==2){
        auto& src=draw.source;src.width=a[13]<0?draw.destinationRect.w:a[13];src.height=a[14]<0?draw.destinationRect.h:a[14];
        checkImageSize(src.width,src.height);src.sourceDepth=32;src.bpp=32;src.pixels.resize(size_t(src.width)*src.height*4);
        for(size_t i=0;i<src.pixels.size();i+=4){src.pixels[i]=uint32_t(a[0])>>16;src.pixels[i+1]=uint32_t(a[0])>>8;src.pixels[i+2]=a[0];src.pixels[i+3]=255;}
    }else if(kind==3){const auto* src=m_uiLayerMgr.layerSurface(a[0]);if(!src)throw std::runtime_error("Missing screen draw source layer");draw.source=*src;
    }else throw std::runtime_error("Unknown screen draw source kind");
    draw.sourceRect={a[11],a[12],a[13]<0?draw.source.width:a[13],a[14]<0?draw.source.height:a[14]};
    const int left=std::max({0,-draw.destinationRect.x,-draw.sourceRect.x}),top=std::max({0,-draw.destinationRect.y,-draw.sourceRect.y});
    const int right=std::min({draw.destinationRect.w,draw.sourceRect.w,w-draw.destinationRect.x,draw.source.width-draw.sourceRect.x});
    const int bottom=std::min({draw.destinationRect.h,draw.sourceRect.h,h-draw.destinationRect.y,draw.source.height-draw.sourceRect.y});
    if(right<=left||bottom<=top){draw={};return false;}
    const SDL_Rect region{draw.destinationRect.x+left,draw.destinationRect.y+top,right-left,bottom-top};
    image_ops::copy(target,draw.source,{draw.sourceRect.x+left,draw.sourceRect.y+top,region.w,region.h},region.x,region.y,true);
    if(draw.mode==518){char path[64];snprintf(path,sizeof(path),"res/g/gn/m/%04d.gyu",a[1]);
        if(a[1]<0||!GyuLoader::loadFromFile(resolvePath(path),draw.mask)||draw.mask.indices.empty()){draw={};throw std::runtime_error("Missing indexed screen draw mask");}}
    const int previous=m_currentBgId;const int id=storeGeneratedImage(target);m_currentBgId=id;m_camera.reset();draw.screenImage=id;
    m_bgTransition.cleanup();
    const bool animated=draw.mode==9||draw.mode==518||draw.mode==520||draw.mode==11||draw.mode==13||draw.mode==15||draw.mode==17||draw.mode==18||draw.mode==19||draw.mode==20||draw.mode==31||draw.mode==33||draw.mode==35||draw.mode==37||(draw.mode>=81&&draw.mode<=88);
    if(!animated||!draw.duration){draw={};return false;}
    auto& d=m_bgTransition;d.start(previous,{0,0,w,h},id,{0,0,w,h},draw.duration,0,draw.mode==518?-1:draw.mode==520?9:draw.mode);
    d.value=draw.value;d.canvasW=w;d.canvasH=h;d.region=region;
    auto argb=[](const GyuImage& im){std::vector<uint32_t> out(size_t(im.width)*im.height);
        for(size_t i=0;i<out.size();++i)out[i]=0xff000000u|(uint32_t(im.pixels[i*4])<<16)|(uint32_t(im.pixels[i*4+1])<<8)|im.pixels[i*4+2];return out;};
    d.prevPixels=argb(draw.screenInitial);d.targetPixels=argb(target);
    if(draw.mode==518){
        d.maskPixels.assign(size_t(w)*h,255);d.hasMask=true;
        for(int y=0;y<region.h;++y)for(int x=0;x<region.w;++x){
            int mx=draw.maskX+x,my=draw.maskY+y;
            if(draw.flags&1){mx=(mx%draw.mask.width+draw.mask.width)%draw.mask.width;my=(my%draw.mask.height+draw.mask.height)%draw.mask.height;}
            if(mx>=0&&my>=0&&mx<draw.mask.width&&my<draw.mask.height)d.maskPixels[size_t(region.y+y)*w+region.x+x]=draw.mask.indices[size_t(my)*draw.mask.width+mx];
        }
    }
    draw.active=true;return true;
}
} // namespace OpenEXhibit
