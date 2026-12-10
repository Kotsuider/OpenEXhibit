#include "script_vm.h"
#include "engine.h"
#include "image_operations.h"
#include "render_viewport.h"
#include <cmath>
#include <sstream>
#include <iostream>
#include <stdexcept>
namespace OpenEXhibit {
void ScriptVM::executeHandycam(int opcode,int version,const std::string& csv){
    std::stringstream input(csv);std::vector<int> values;std::string part;
    while(std::getline(input,part,','))values.push_back(std::stoi(part));
    if(opcode==0x54){
        if(values.size()<17)throw std::runtime_error("Incomplete enterHandycam");
        auto* texture=getBgTexture(m_currentBgId,m_engine->getRenderer());
        if(!texture)throw std::runtime_error("No Handycam source background");
        int w,h;SDL_QueryTexture(texture,nullptr,nullptr,&w,&h);
        std::array<int32_t,17> parameters;std::copy_n(values.begin(),17,parameters.begin());
        if(parameters[16]&32){const auto clip=m_camera.getSrcRect(w,h);
            if(m_camera.hasCustomViewport()&&clip.x>=parameters[4]&&clip.y>=parameters[5]&&
               clip.x+parameters[2]<=parameters[4]+parameters[6]&&clip.y+parameters[3]<=parameters[5]+parameters[7]){
                parameters[0]=clip.x;parameters[1]=clip.y;
            }
        }
        m_handycamHistory={};m_handycamTexture.reset();m_handycamLastRect={-1,-1,-1,-1};
        m_handycam.enter(parameters,m_currentBgId,m_engine->getLogicalWidth(),m_engine->getLogicalHeight(),w,h);
        if(parameters[16]&~63)std::cerr<<"[ScriptVM] Handycam blur/extended flags are partially supported\n";
    }else if(opcode==0x55){
        if(values.size()<3)throw std::runtime_error("Incomplete leaveHandycam");
        if(!m_handycam.state.active)return;
        m_handycam.leave();if(m_handycam.state.active)m_vmState=VmState::WaitingHandycam;else {finishHandycam();return;}
    }else if(version>=1&&!values.empty()&&values[0]==1){
        if(values.size()<6)throw std::runtime_error("Incomplete drawHandycam");
        if(!m_handycam.state.active)return;
        auto& state=m_handycam.state;
        auto incoming=getBgImage(values[1]);
        if(incoming.width<=0||incoming.height<=0)throw std::runtime_error("Handycam replacement image missing");
        auto previous=getBgImage(state.sourceId);
        if(state.blendFromId!=-1&&state.blendDuration)
            previous=image_ops::blend(getBgImage(state.blendFromId),previous,float(state.blendElapsed)/state.blendDuration);
        const int oldId=storeGeneratedImage(previous);
        const SDL_Rect crop{values[2],values[3],values[4]>0?values[4]:incoming.width,values[5]>0?values[5]:incoming.height};
        const auto& bounds=state.bounds;
        const int width=std::max(1,int(std::lround(bounds.w))),height=std::max(1,int(std::lround(bounds.h)));
        auto patch=image_ops::crop(incoming,crop,width,height);
        auto work=previous;
        image_ops::copy(work,patch,{0,0,width,height},int(std::lround(bounds.x)),int(std::lround(bounds.y)));
        state.blendFromId=oldId;state.sourceId=storeGeneratedImage(std::move(work));
        state.blendElapsed=0;state.blendDuration=300;m_currentBgId=state.sourceId;
        m_gameState.recordExperience(0,values[1]);
    }else{
        if(!m_handycam.state.active)return;
        const size_t first=version>=1?1:0;
        if(values.size()<first+19)throw std::runtime_error("Incomplete ctrlHandycam");
        std::array<int32_t,19> parameters;std::copy_n(values.begin()+first,19,parameters.begin());
        m_handycam.control(parameters);
        if(parameters[16]&~7)std::cerr<<"[ScriptVM] Handycam control blur/extended flags are partially supported\n";
        if(parameters[17]>0)m_vmState=VmState::WaitingHandycam;
    }
    const auto& s=m_handycam.state;
    if(s.current.w>0&&s.current.h>0)m_camera.setViewport(s.current.x,s.current.y,s.current.w,s.current.h);
}
void ScriptVM::renderHandycam(SDL_Renderer* renderer,const SDL_Rect& destination){
    const auto& s=m_handycam.state;
    auto draw=[&](int id,Uint8 alpha){
        auto* texture=getBgTexture(id,renderer);if(!texture)return;
        int w,h;SDL_QueryTexture(texture,nullptr,nullptr,&w,&h);const auto src=m_camera.getSrcRect(w,h);
        SDL_BlendMode blend;Uint8 oldAlpha;SDL_ScaleMode scale;
        SDL_GetTextureBlendMode(texture,&blend);SDL_GetTextureAlphaMod(texture,&oldAlpha);SDL_GetTextureScaleMode(texture,&scale);
        SDL_SetTextureBlendMode(texture,SDL_BLENDMODE_BLEND);SDL_SetTextureAlphaMod(texture,alpha);SDL_SetTextureScaleMode(texture,SDL_ScaleModeLinear);
        renderTextureViewport(renderer,texture,s.current,destination,alpha);
        SDL_SetTextureBlendMode(texture,blend);SDL_SetTextureAlphaMod(texture,oldAlpha);SDL_SetTextureScaleMode(texture,scale);
    };
    if(s.config[15]>0){
        auto source=getBgImage(s.sourceId);
        if(s.blendFromId!=-1&&s.blendDuration)source=image_ops::blend(getBgImage(s.blendFromId),source,float(s.blendElapsed)/s.blendDuration);
        const auto r=m_camera.getSrcRect(source.width,source.height);
        const bool moved=r.x!=m_handycamLastRect.x||r.y!=m_handycamLastRect.y||r.w!=m_handycamLastRect.w||r.h!=m_handycamLastRect.h;
        if(m_capturingPicture&&m_handycamTexture){SDL_RenderCopy(renderer,m_handycamTexture.get(),nullptr,&destination);return;}
        if(m_handycamHistoryElapsed||moved||s.blendFromId!=-1||m_handycamHistory.pixels.empty()){
            const auto rect=s.current;
            auto frame=image_ops::cropSmooth(source,{rect.x,rect.y,rect.w,rect.h},destination.w,destination.h);
            if(!m_handycamHistory.pixels.empty())frame=image_ops::blend(frame,m_handycamHistory,std::pow(std::clamp(s.config[15],0,16)/16.f,std::max(1u,m_handycamHistoryElapsed)*.06f));
            m_handycamHistoryElapsed=0;m_handycamHistory=std::move(frame);m_handycamLastRect=r;
            if(!m_handycamTexture)m_handycamTexture={SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STREAMING,destination.w,destination.h),SDL_DestroyTexture};
            if(m_handycamTexture)SDL_UpdateTexture(m_handycamTexture.get(),nullptr,m_handycamHistory.pixels.data(),destination.w*4);
        }
        if(m_handycamTexture)SDL_RenderCopy(renderer,m_handycamTexture.get(),nullptr,&destination);
    }else if(s.blendFromId!=-1&&s.blendDuration){
        draw(s.blendFromId,255);const auto alpha=std::min<uint64_t>(255,uint64_t(s.blendElapsed)*255/s.blendDuration);
        draw(s.sourceId,Uint8(alpha));
    }else draw(s.sourceId,255);
}
void ScriptVM::finishHandycam(){
    auto& state=m_handycam.state;if(state.sourceId==-1)return;
    auto source=getBgImage(state.sourceId);
    if(state.blendFromId!=-1&&state.blendDuration)source=image_ops::blend(getBgImage(state.blendFromId),source,float(state.blendElapsed)/state.blendDuration);
    const auto r=state.current;
    if(source.width>0&&source.height>0)m_currentBgId=storeGeneratedImage(image_ops::crop(source,{int(std::lround(r.x)),int(std::lround(r.y)),int(std::lround(r.w)),int(std::lround(r.h))},m_engine->getLogicalWidth(),m_engine->getLogicalHeight()));
    state={};m_camera.reset();m_handycamHistory={};m_handycamTexture.reset();m_handycamLastRect={-1,-1,-1,-1};
}

}
