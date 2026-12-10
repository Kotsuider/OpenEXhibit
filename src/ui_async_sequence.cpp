#include "ui_layer_manager.h"
#include "character_manager.h"
#include <algorithm>
#include <cmath>
#include <sstream>
#include <stdexcept>
#include <iostream>

namespace OpenEXhibit {
namespace {
int add(int a,int b){return int32_t(uint32_t(a)+uint32_t(b));}
int number(const std::string& text){size_t used=0;const int n=std::stoi(text,&used);if(text.find_first_not_of(" \t\r\n",used)!=std::string::npos)throw std::runtime_error("Invalid AsyncSeq integer");return n;}
double curve(uint64_t elapsed,uint32_t duration,int easing){
    if(!duration||elapsed>=duration)return 1;
    const double t=double(elapsed)/duration;
    switch(easing){case 0:return t;case 1:return t*t;case 2:return std::sqrt(t);
        case 3:return std::log1p(double(elapsed))/std::log1p(double(duration));
        default:return 0;}
}
}

std::pair<int,int> UILayerManager::motionPosition(int id) const {
    if(id>=1000&&m_charMgr){const auto& chars=m_charMgr->getActiveCharacters();const auto it=chars.find(id-1000);
        if(it!=chars.end()){const auto& c=it->second;return {int(c.currentSlotPos*(m_motionWidth/8.0f)-c.bodyW/2.0f)+c.offsetX+c.poseCorrectX,m_motionHeight-c.bodyH+c.offsetY+c.poseCorrectY};}}
    if(const auto* l=getLayer(id))return {l->x+l->offsetX,l->y+l->offsetY};
    return m_readExternalMotion?m_readExternalMotion(id):std::pair<int,int>{0,0};
}

void UILayerManager::applyMotionPosition(int id,int x,int y){
    if(id>=1000&&m_charMgr){const auto& chars=m_charMgr->getActiveCharacters();const auto it=chars.find(id-1000);
        if(it!=chars.end()){const auto& c=it->second;m_charMgr->setCharacterOffset(id-1000,x-int(c.currentSlotPos*(m_motionWidth/8.0f)-c.bodyW/2.0f)-c.poseCorrectX,y-(m_motionHeight-c.bodyH)-c.poseCorrectY);}
    }else if(auto it=m_layers.find(id);it!=m_layers.end()){it->second.x=x;it->second.y=y;it->second.offsetX=it->second.offsetY=0;}
    else if(m_writeExternalMotion)m_writeExternalMotion(id,x,y);
}

std::pair<float,float> UILayerManager::motionRemainder(int id) const {
    std::pair<float,float> result{0,0};
    for(const auto& group:m_tweens)for(const auto& tw:group.second){
        if(tw.layerId!=id||!tw.active||!tw.segmentStarted||tw.pc>=tw.commands.size())continue;
        const auto& c=tw.commands[tw.pc];
        if(c.kind!=LayerTween::Command::Move&&c.kind!=LayerTween::Command::DynamicMove)continue;
        const double p=curve(tw.segmentMs,c.duration,c.easing);
        const double dx=(int64_t(tw.toX)-tw.fromX)*p,dy=(int64_t(tw.toY)-tw.fromY)*p;
        // The script/save position stays integer; only presentation keeps the fraction.
        result={float(dx-int(dx)),float(dy-int(dy))};
    }
    return result;
}

void UILayerManager::beginTweenGroup(int slot){
    // tmPrepareMove appends to a live TmAsyncMove; tmExitMove releases the slot.
    if(!isTweenSlotActive(slot))m_tweens.erase(slot);
}
void UILayerManager::startQuake(int slot,const std::vector<int>& targets,uint32_t duration,int cycles,int amplitudeX,int amplitudeY,int easing) {
    if(slot<0||slot>6||easing<0||easing>3||cycles>4096)throw std::runtime_error("Unsupported quake slot/curve/cycle count");
    beginTweenGroup(slot);
    for(const int id:targets) {
        LayerTween tween;tween.slot=slot;tween.layerId=id;
        const auto origin=motionPosition(id);
        const int left=add(origin.first,int32_t(0u-uint32_t(amplitudeX))),top=add(origin.second,int32_t(0u-uint32_t(amplitudeY)));
        const int right=add(origin.first,amplitudeX),bottom=add(origin.second,amplitudeY);
        auto move=[&](int x,int y,int targetX,int targetY,uint32_t time) {
            LayerTween::Command command;command.fromX=x;command.fromY=y;command.toX=targetX;command.toY=targetY;
            command.duration=time;command.easing=easing;tween.commands.push_back(command);
        };
        move(origin.first,origin.second,left,top,duration>>2);
        for(int i=1;i<std::max(1,cycles);++i){move(left,top,right,bottom,duration>>1);move(right,bottom,left,top,duration>>1);}
        move(left,top,right,bottom,duration>>1);move(right,bottom,origin.first,origin.second,duration>>2);
        m_tweens[slot].push_back(std::move(tween));
    }
}

void UILayerManager::startSimpleTween(int slot,int id,uint32_t duration,int dx,int dy,int easing,bool append){
    if(easing<0||easing>3)throw std::runtime_error("Unsupported motion curve");
    LayerTween tw;tw.slot=slot;tw.layerId=id;const auto pos=motionPosition(id);
    LayerTween::Command c;c.fromX=pos.first;c.fromY=pos.second;c.toX=add(c.fromX,dx);c.toY=add(c.fromY,dy);c.duration=duration;c.easing=easing;
    tw.commands.push_back(c);if(!append)beginTweenGroup(slot);m_tweens[slot].push_back(std::move(tw));
}

void UILayerManager::startTween(int slot,int id,const std::string& spec,bool append){
    std::vector<std::string> tokens;std::stringstream input(spec);std::string token;
    while(std::getline(input,token,'.')){if(token.find_first_not_of(" \t\r\n")!=std::string::npos)tokens.push_back(token);}
    LayerTween tw;tw.slot=slot;tw.layerId=id;size_t at=0;int x=0,y=0;
    auto next=[&](){if(at==tokens.size())throw std::runtime_error("Truncated AsyncSeq");return number(tokens[at++]);};
    while(at<tokens.size()){
        const int cmd=next();LayerTween::Command c;
        switch(cmd){
        case 0:tw.commands.clear();tw.infinite=false;x=y=0;continue;
        case 1:c.kind=LayerTween::Command::Capture;break;
        case 2:{x=next();y=next();const auto p=motionPosition(id);if(x==-12345)x=p.first;if(y==-12345)y=p.second;continue;}
        case 3:case 4:{const int duration=next();if(duration<0)throw std::runtime_error("Negative AsyncSeq duration");c.duration=duration;
            const int dx=next(),dy=next();c.easing=next();if(c.easing<0||c.easing>3)throw std::runtime_error("Unsupported motion curve");
            if(cmd==3){c.fromX=x;c.fromY=y;x=add(x,dx);y=add(y,dy);c.toX=x;c.toY=y;}
            else{c.kind=LayerTween::Command::DynamicMove;c.toX=dx;c.toY=dy;}
            break;}
        case 5:c.kind=LayerTween::Command::BeginRepeat;break;
        case 6:case 8:c.kind=cmd==6?LayerTween::Command::Repeat:LayerTween::Command::Restart;c.count=next();if(c.count<0)tw.infinite=true;break;
        case 7:c.kind=LayerTween::Command::Sound;c.soundSlot=next();c.soundId=next();break;
        case 255:c.kind=LayerTween::Command::End;break;
        default:throw std::runtime_error("Unsupported AsyncSeq command "+std::to_string(cmd));
        }
        tw.commands.push_back(c);
    }
    tw.infinite=false;
    for(const auto& c:tw.commands){if(c.kind==LayerTween::Command::End)break;
        if((c.kind==LayerTween::Command::Repeat||c.kind==LayerTween::Command::Restart)&&c.count<0)tw.infinite=true;}
    if(!append)beginTweenGroup(slot);
    if(!tw.commands.empty())m_tweens[slot].push_back(std::move(tw));
}

void UILayerManager::advanceTween(LayerTween& tw,uint32_t deltaMs){
    tw.pendingMs+=deltaMs;
    // Bound work per frame, not the number of repetitions. Unconsumed time remains.
    for(int work=0;tw.active&&work<4096;++work){
        if(tw.pc>=tw.commands.size()){tw.active=false;break;}
        const auto& c=tw.commands[tw.pc];
        if(c.kind==LayerTween::Command::Move||c.kind==LayerTween::Command::DynamicMove){
            if(!tw.segmentStarted){
                tw.fromX=c.fromX;tw.fromY=c.fromY;tw.toX=c.toX;tw.toY=c.toY;
                if(c.kind==LayerTween::Command::DynamicMove){const auto pos=motionPosition(tw.layerId);tw.fromX=pos.first;tw.fromY=pos.second;tw.toX=add(pos.first,c.toX);tw.toY=add(pos.second,c.toY);}
                tw.segmentStarted=true;tw.segmentMs=0;
            }
            const uint64_t consume=tw.finishing?c.duration:std::min<uint64_t>(tw.pendingMs,c.duration-tw.segmentMs);
            if(!tw.finishing)tw.pendingMs-=consume;
            tw.segmentMs=tw.finishing?c.duration:tw.segmentMs+consume;
            const double p=curve(tw.segmentMs,c.duration,c.easing);
            const int x=add(tw.fromX,int((int64_t(tw.toX)-tw.fromX)*p));
            const int y=add(tw.fromY,int((int64_t(tw.toY)-tw.fromY)*p));
            applyMotionPosition(tw.layerId,x,y);
            if(tw.segmentMs<c.duration)return;
            tw.segmentStarted=false;++tw.pc;continue;
        }
        switch(c.kind){
        case LayerTween::Command::BeginRepeat:tw.repeatStart=tw.pc+1;++tw.pc;break;
        case LayerTween::Command::Repeat:case LayerTween::Command::Restart:{
            const size_t begin=c.kind==LayerTween::Command::Restart?0:tw.repeatStart;
            auto& repeated=tw.repeats[tw.pc];
            bool replay=c.count<0||repeated<uint64_t(c.count);
            if(tw.finishing&&replay&&c.count>=0){
                // Static paths return to the same endpoint on every pass.
                const bool dynamic=std::any_of(tw.commands.begin()+begin,tw.commands.begin()+tw.pc,[](const auto& op){return op.kind==LayerTween::Command::DynamicMove;});
                if(!dynamic)replay=false;
            }
            if(replay){++repeated;tw.pc=begin;}else{tw.repeats.erase(tw.pc);++tw.pc;}
            break;}
        case LayerTween::Command::Sound:if(!tw.finishing&&m_motionAudio)m_motionAudio->playScriptEffect(c.soundSlot,c.soundId,256,256);++tw.pc;break;
        case LayerTween::Command::End:tw.active=false;break;
        default:++tw.pc;break;
        }
    }
}

void UILayerManager::updateTweens(uint32_t deltaMs){
    for(auto group=m_tweens.begin();group!=m_tweens.end();){auto& targets=group->second;
        for(auto& tw:targets)if(tw.active)advanceTween(tw,deltaMs);
        targets.erase(std::remove_if(targets.begin(),targets.end(),[](const auto& tw){return !tw.active;}),targets.end());
        if(targets.empty())group=m_tweens.erase(group);else ++group;
    }
}
void UILayerManager::stopTween(int slot){m_tweens.erase(slot);} // Positions were already committed.
void UILayerManager::stopLayerTweens(int id){
    for(auto group=m_tweens.begin();group!=m_tweens.end();){auto& targets=group->second;
        targets.erase(std::remove_if(targets.begin(),targets.end(),[&](const auto& tw){return tw.layerId==id;}),targets.end());
        if(targets.empty())group=m_tweens.erase(group);else ++group;
    }
}
void UILayerManager::finishTweenSlot(int slot){
    const auto it=m_tweens.find(slot);if(it==m_tweens.end())return;
    for(auto& tw:it->second){if(tw.infinite)tw.active=false;else{tw.finishing=true;advanceTween(tw,0);}}
    updateTweens(0);
}
}
