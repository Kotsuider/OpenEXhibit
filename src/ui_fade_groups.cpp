#include "ui_layer_manager.h"
#include "character_manager.h"
#include "engine_config.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace OpenEXhibit {
int UILayerManager::currentCoverage(int id) const {
    if(m_readExternalCoverage){const int coverage=m_readExternalCoverage(id);if(coverage>=0)return coverage;}
    if(id>=1000&&m_charMgr){const auto& chars=m_charMgr->getActiveCharacters();const auto it=chars.find(id-1000);return it==chars.end()?-1:std::clamp(int(std::lround(it->second.alpha*16)),0,16);}
    const auto* l=getLayer(id);return l?std::clamp(int(std::lround(l->alpha*16)),0,16):-1;
}
void UILayerManager::applyCoverage(int id,int value){
    if(m_writeExternalCoverage)m_writeExternalCoverage(id,value);
    if(id>=1000&&m_charMgr)m_charMgr->setBlinkCoverage(id-1000,value);
    else if(auto it=m_layers.find(id);it!=m_layers.end())it->second.alpha=std::clamp(value,0,16)/16.0f;
}
void UILayerManager::prepareFadeGroup(int slot,const std::vector<LayerFade>& goals){
    if(slot<0||slot>9)throw std::runtime_error("Invalid fade slot");
    // TmAsyncFade::prepare captures the initial coverage before delay starts.
    for(auto f:goals){
        if(f.layerId<0)continue;
        f.from=currentCoverage(f.layerId);if(f.from<0)continue;
        f.target=std::clamp(f.target,0,16);f.elapsed=0;f.active=f.from!=f.target;
        if(f.layerId>=1000&&m_charMgr)m_charMgr->cancelSurfaceFade(f.layerId-1000);
        else if(auto it=m_layers.find(f.layerId);it!=m_layers.end())it->second.isFading=false;
        m_fades[slot].push_back(f);
    }
}
void UILayerManager::updateFadeGroups(uint32_t deltaMs){
    for(auto& group:m_fades)for(auto& f:group.second){
        if(!f.active)continue;
        f.elapsed+=deltaMs;
        const int actual=currentCoverage(f.layerId);
        auto layer=m_layers.find(f.layerId);
        const bool smooth=EngineConfig::instance().modernAnimation&&f.layerId<1000&&layer!=m_layers.end()&&
            (!m_readExternalCoverage||m_readExternalCoverage(f.layerId)<0);
        if(actual<0||(!smooth&&actual==f.target)){f.active=false;continue;}
        if(f.elapsed<f.delay)continue;
        const uint64_t elapsed=f.elapsed-f.delay;
        const uint64_t t=std::min<uint64_t>(elapsed,f.duration);
        if(smooth){
            const double p=f.duration?double(t)/f.duration:1.;
            layer->second.alpha=float((f.from+(f.target-f.from)*p)/16.);
            if(t==f.duration)f.active=false;
            continue;
        }
        const int value=!f.duration?f.target:int((int64_t(f.from)*(f.duration-t)+int64_t(f.target)*t)/int64_t(f.duration));
        applyCoverage(f.layerId,value);
        if(value==f.target)f.active=false;
    }
}
bool UILayerManager::isFadeGroupActive(int slot) const {
    const auto it=m_fades.find(slot);if(it==m_fades.end())return false;
    for(const auto& f:it->second)if(f.active)return true;return false;
}
bool UILayerManager::hasActiveFadeGroups() const {for(const auto& g:m_fades)if(isFadeGroupActive(g.first))return true;return false;}
void UILayerManager::exitFadeGroup(int slot,bool renderLast){
    const auto it=m_fades.find(slot);if(it==m_fades.end())return;
    if(renderLast)for(const auto& f:it->second)applyCoverage(f.layerId,f.target);
    m_fades.erase(it);
}
void UILayerManager::finishFadeGroups(){
    for(auto& group:m_fades)for(auto& f:group.second)if(f.active){applyCoverage(f.layerId,f.target);f.active=false;}
}
void UILayerManager::stopLayerFades(int id){
    for(auto& group:m_fades){auto& goals=group.second;goals.erase(std::remove_if(goals.begin(),goals.end(),[&](const auto& f){return f.layerId==id;}),goals.end());}
}
}
