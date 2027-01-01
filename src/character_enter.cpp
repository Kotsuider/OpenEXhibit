#include "character_manager.h"
#include "character_position.h"
#include "engine_config.h"
#include <algorithm>

namespace OpenEXhibit {
// Mirrors cmdEnterCharacter -> CharacterManager::enter -> enterEngine.
uint32_t CharacterManager::enterCharacter(const std::vector<int32_t>& args,uint32_t fadeMs,uint32_t moveMs) {
    if(args.size()<7)return 0;
    const int id=args[0],pose=args[1],face=args[2];
    const auto definition=m_poseDefs.find({id,pose});
    if(definition==m_poseDefs.end()||face<0||face>=definition->second.faceCount)return 0;
    int mode=args[4],kind=-1,value=-12345;
    if(mode==528){mode=9;kind=2;value=8;}
    if(args.size()==9||args.size()==11){kind=args[7];value=args[8];}
    auto found=m_activeChars.find(id);
    const bool present=found!=m_activeChars.end()&&found->second.visible&&
        !(found->second.isFading&&found->second.hideOnFadeComplete);
    const CharacterState old=found!=m_activeChars.end()?found->second:CharacterState{};
    int offsetX=old.enterOffsetX,offsetY=old.enterOffsetY;
    if(args.size()==11){
        if(args[9]!=-12345)offsetX=args[9];
        if(args[10]!=-12345)offsetY=args[10];
    }
    int width=800,height=600;
    if(m_renderer)SDL_RenderGetLogicalSize(m_renderer,&width,&height);
    if(width<=0)width=800;
    if(height<=0)height=600;
    const bool smallActor=EngineConfig::instance().legacyRetouch && (id==21 || id==22);
    // On first appearance an unspecified position uses the actor's home
    // slot. Subsequent changes keep the current position.
    const int defaultSlot=EngineConfig::instance().legacyRetouch
        ? (smallActor?1:(id==5?5:4)) : (width/2+50)/100;
    const int slot=args[3]==-12345?(present?old.slot:defaultSlot):args[3];
    const bool bodyChanged=!present||pose!=old.poseId;
    const bool faceChanged=present&&face!=old.faceId;
    const bool positionChanged=slot>=0&&(!present||slot!=old.slot);
    // enter stores explicit offsets even when checkUpdate reports no visual change.
    if(present&&!bodyChanged&&!faceChanged&&!positionChanged){
        found->second.enterOffsetX=offsetX;found->second.enterOffsetY=offsetY;
        return 0;
    }
    const auto oldPosition=present?characterPosition(id):std::pair<int,int>{0,0};
    const auto oldDef=m_poseDefs.find({id,old.poseId});
    const bool samePoseGroup=present&&bodyChanged&&oldDef!=m_poseDefs.end()&&
        oldDef->second.groupId>=0&&oldDef->second.groupId==definition->second.groupId;
    if(bodyChanged){
        if(mode!=255&&mode!=253&&mode!=519){
            const bool visiblePosition=CharacterPositionWord(slot).visible();
            if(!visiblePosition&&offsetX==0&&offsetY==0)mode=255;
            else {
                if(mode>25&&mode<38){
                    if(present&&CharacterPositionWord(old.slot).visible())mode=9;
                    else if(present&&old.slot==slot)mode=9;
                    else if(mode==33&&!visiblePosition)mode=9;
                }
                if(samePoseGroup)mode=1;
            }
        }
    }
    // Allocation is only consulted for a new character; an existing one retains its slot.
    setCharacter(id,pose,face,-12345,0,args[5]);
    found=m_activeChars.find(id);
    if(found==m_activeChars.end()||!found->second.visible||found->second.poseId!=pose)return 0;
    auto& current=found->second;
    current.isCrossfading=false;current.prevBodyTexture=nullptr;current.prevFaceTexture=nullptr;
    if(bodyChanged||positionChanged){
        current.isFading=false;current.isMovingSlot=false;current.isMovingOffset=false;current.movementDelayMs=0;
    }
    current.enterOffsetX=offsetX;current.enterOffsetY=offsetY;
    current.slot=slot;
    // Preserve the old surface coordinates on face-only and position-only updates.
    if(present&&!bodyChanged){
        current.currentSlotPos=old.currentSlotPos;current.offsetX=old.offsetX;current.offsetY=old.offsetY;
        current.alpha=old.alpha;
        if(!positionChanged){current.isFading=old.isFading;current.startAlpha=old.startAlpha;
            current.targetAlpha=old.targetAlpha;current.fadeDurationMs=old.fadeDurationMs;current.fadeElapsedMs=old.fadeElapsedMs;}
        current.effectKind=old.effectKind;current.effectValue=old.effectValue;
        if(current.effectKind==1)applyCharacterPalette(id,current.effectValue);
        if(positionChanged){
            const auto end=characterSlotPosition(id,slot);
            moveCharacterAbsolute(id,end.first,end.second,moveMs);
            return moveMs;
        }
        return 0;
    }
    const int group=std::clamp(current.layerGroup,0,2);
    if(present){
        std::copy(std::begin(old.surfaceBuffers),std::end(old.surfaceBuffers),std::begin(current.surfaceBuffers));
        current.surfaceBuffers[std::clamp(old.layerGroup,0,2)]=old.layerBuffer;
    }
    current.layerBuffer=current.surfaceBuffers[group]<0?0:1-current.surfaceBuffers[group];
    current.surfaceBuffers[group]=current.layerBuffer;
    current.currentSlotPos=slot>=0&&slot<20?float(slot*100)/(width/8.0f):4.0f;
    current.offsetX=current.offsetY=0;
    const auto end=characterSlotPosition(id,slot);
    moveCharacterAbsolute(id,end.first,end.second,0);
    current.filterColor=m_filterColor;
    current.filterStrength=m_filterStrength;
    current.effectKind=kind;current.effectValue=value;
    if(kind==1)applyCharacterPalette(id,value);
    const float coverage=kind==2?std::clamp(value,0,16)/16.0f:1.0f;
    current.alpha=coverage;
    uint32_t wait=0;
    if(mode==253||mode==519||(mode!=1&&mode!=9&&mode!=31&&mode!=33&&mode!=35&&mode!=255)){prepareCharacterHidden(id);}
    else if(mode==9){
        if(present&&fadeMs){
            auto retiring=old;
            retiring.isCrossfading=false;retiring.prevBodyTexture=nullptr;retiring.prevFaceTexture=nullptr;
            retiring.startAlpha=old.alpha;retiring.fadeDurationMs=fadeMs;retiring.fadeElapsedMs=0;
            m_retiringCharacters.push_back(retiring);
        }
        if(fadeMs){
            current.alpha=0;current.startAlpha=0;current.targetAlpha=coverage;
            current.fadeDurationMs=fadeMs;current.fadeElapsedMs=0;current.isFading=true;
        }
        wait=fadeMs;
    }
    else if(mode==31||mode==33||mode==35){
        auto start=present?oldPosition:
            (mode==33&&CharacterPositionWord(slot).packed()?std::make_pair(end.first,height):
             characterSlotPosition(id,mode==31?-1:(mode==35?-2:slot+20)));
        moveCharacterAbsolute(id,start.first,start.second,0);
    }
    // A newly allocated surface clears checkUpdate's position bit in enterEngine.
    // Only explicit sliding modes move the new body; position-only movement is above.
    if(mode==31||mode==33||mode==35){
        moveCharacterAbsolute(id,end.first,end.second,moveMs);
        current.movementDelayMs=wait;
        wait+=moveMs;
    }
    return wait;
}
void CharacterManager::fadeCharacterCoverage(int id,int coverage,uint32_t duration) {
    auto it=m_activeChars.find(id);if(it==m_activeChars.end()||!it->second.visible)return;
    auto& c=it->second;
    c.stillHidden=false;c.startAlpha=c.alpha;c.targetAlpha=std::clamp(coverage,0,16)/16.0f;
    c.fadeDurationMs=duration;c.fadeElapsedMs=0;c.hideOnFadeComplete=false;c.isFading=duration>0;
    if(!duration)c.alpha=c.targetAlpha;
}

}
