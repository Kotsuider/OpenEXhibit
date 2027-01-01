#include "engine_config.h"
#include "ui_layer_manager.h"
#include "character_manager.h"
#include "gyu_loader.h"
#include "ui_compositing.h"
#include <iostream>
#include <sstream>
#include <cmath>
#include <filesystem>
#include <algorithm>
#include <stdexcept>

namespace fs = std::filesystem;

namespace OpenEXhibit {
void UILayerManager::growClearedStrip(int id,int width,int height) {
    auto it=m_layers.find(id);
    if(it==m_layers.end() || width<=0 || width>8192 || height<=0 || height>8192 ||
       int64_t(width)*height>16777216)return;
    auto& layer=it->second;
    // Preserve layer identity, position and ongoing fades across counter updates.
    if(!layer.texturePath.empty() || !layer.buttons.empty() || !layer.surfaceModified ||
       layer.pairedSurface || layer.height!=height || layer.width>=width)return;
    layer.width=width;
    layer.surface={};
}

GyuImage* UILayerManager::layerSurface(int id) {
    auto it=m_layers.find(id);if(it==m_layers.end())return nullptr;
    auto& layer=it->second;auto& image=layer.surface;
    if(!image.pixels.empty())return &image;
    if(!layer.texturePath.empty()) {
        if(!GyuLoader::loadFromFile(layer.texturePath,image))return nullptr;
        return &image;
    }
    if(layer.width<=0||layer.height<=0||layer.width>8192||layer.height>8192||uint64_t(layer.width)*layer.height>16777216)return nullptr;
    image.width=layer.width;image.height=layer.height;image.bpp=32;image.sourceDepth=8;
    image.hasAlphaStream=layer.pairedSurface;
    image.pixels.resize(size_t(image.width)*image.height*4);
    image.indices.assign(size_t(image.width)*image.height,0);image.palette.resize(1024);
    for(int i=0;i<256;++i){image.palette[4*i]=image.palette[4*i+1]=image.palette[4*i+2]=i;image.palette[4*i+3]=255;}
    for(size_t i=0;i<image.pixels.size();i+=4){image.pixels[i]=layer.hasColor?layer.color.r:0;image.pixels[i+1]=layer.hasColor?layer.color.g:0;image.pixels[i+2]=layer.hasColor?layer.color.b:0;image.pixels[i+3]=layer.hasColor?layer.color.a:0;}
    if(layer.hasColor){image.indices.clear();image.palette.clear();image.sourceDepth=32;}
    return &image;
}

bool UILayerManager::publishSurface(int id,SDL_Renderer* renderer) {
    auto it=m_layers.find(id);if(it==m_layers.end()||!renderer)return false;
    auto& layer=it->second;const auto& image=layer.surface;
    if(layer.ownedTexture && layer.ownedTexture.use_count()==1) {
        int width=0,height=0;SDL_QueryTexture(layer.ownedTexture.get(),nullptr,nullptr,&width,&height);
        if(width==image.width&&height==image.height) {
            if(SDL_UpdateTexture(layer.ownedTexture.get(),nullptr,image.pixels.data(),image.width*4)!=0)return false;
            layer.texture=layer.ownedTexture.get();layer.hasColor=false;layer.surfaceModified=true;return true;
        }
    }
    auto* texture=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STREAMING,image.width,image.height);
    if(!texture)return false;
    if(SDL_UpdateTexture(texture,nullptr,image.pixels.data(),image.width*4)!=0){SDL_DestroyTexture(texture);return false;}
    SDL_SetTextureBlendMode(texture,SDL_BLENDMODE_BLEND);
    layer.ownedTexture=std::shared_ptr<SDL_Texture>(texture,SDL_DestroyTexture);
    layer.texture=texture;layer.hasColor=false;layer.surfaceModified=true;
    return true;
}

void UILayerManager::restoreStableLayers(const std::vector<UILayer>& layers,SDL_Renderer* renderer) {
    clear();
    for(auto layer:layers){
        layer.generation=++m_generationCounter;
        layer.ownedTexture.reset();
        layer.texture=layer.texturePath.empty()?nullptr:getOrCreateTexture(layer.texturePath,renderer);
        for(auto& button:layer.buttons){
            button.isHovered=false;button.isPressed=false;
            if(button.isEnabled!=(button.enabledDepth>=0))button.enabledDepth=button.isEnabled?0:-1;
            button.texture=button.texturePath.empty()?nullptr:getOrCreateButtonTexture(layer,button,renderer);
        }
        const int id=layer.layerId;
        m_layers[id]=std::move(layer);
        if(!m_layers[id].surface.pixels.empty()) {
            const bool modified=m_layers[id].surfaceModified;
            if(!publishSurface(id,renderer))throw std::runtime_error("Cannot restore layer surface");
            m_layers[id].surfaceModified=modified;
        }
    }
}

void UILayerManager::controlLayerInput(int a,int b,bool release,bool invert){
    for(auto& [id,layer]:m_layers){
        // Logical ranges used by Clear preserve order within the same layer family.
        bool selected;
        if(a==-1&&b==-1)selected=invert?false:id>0;
        else if(a==-1)selected=invert?id>b+1:id<b;
        else if(b==-1)selected=invert?id<a-1:id>a;
        else if(a==b)selected=invert?id!=a:id==a;
        else selected=invert?(id<a||id>b):(id>=a&&id<=b);
        if(!selected)continue;
        if(release)layer.inputBlockDepth=std::max(0,layer.inputBlockDepth-1);
        else if(layer.inputBlockDepth<1000000)++layer.inputBlockDepth;
        if(layer.inputBlockDepth)for(auto& button:layer.buttons){button.isHovered=false;button.isPressed=false;}
    }
}
UILayerManager::UILayerManager() = default;

UILayerManager::~UILayerManager() {
    clear();
}

std::string UILayerManager::resolvePath(const std::string& relPath) const {
    return EngineConfig::instance().resolvePath(relPath);
}

SDL_Texture* UILayerManager::getOrCreateTexture(const std::string& relPath, SDL_Renderer* renderer) {
    std::string resolved = resolvePath(relPath);
    if (resolved.empty()) return nullptr;

    auto it = m_textureCache.find(resolved);
    if (it != m_textureCache.end()) {
        return it->second;
    }

    GyuImage img;
    if (GyuLoader::loadFromFile(resolved, img)) {
        SDL_Texture* tex = GyuLoader::createTexture(renderer, img);
        if (tex) {
            SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
        }
        m_textureCache[resolved] = tex;
        return tex;
    }

    m_textureCache[resolved] = nullptr;
    return nullptr;
}

// Button strips can omit alpha: the containing image supplies the shared
// coverage mask. Keep this texture separate from the unmasked asset cache.
SDL_Texture* UILayerManager::getOrCreateButtonTexture(const UILayer& layer, UIButton& button, SDL_Renderer* renderer) {
    button.replacesParentArea=false;
    GyuImage image,parent;
    if(!GyuLoader::loadFromFile(button.texturePath,image))return nullptr;
    const bool checkPlaceholder=EngineConfig::instance().clearCS() && button.kind==1;
    if(image.hasAlphaStream && !checkPlaceholder)return getOrCreateTexture(button.texturePath,renderer);
    const bool parentLoaded=!layer.texturePath.empty()&&GyuLoader::loadFromFile(layer.texturePath,parent)&&
        parent.width==layer.width&&parent.height==layer.height;
    if(image.hasAlphaStream){
        // ClearCS uses opaque white placeholders under transparent label strips.
        // Keep real panel artwork visible, including partially white regions.
        const int x=button.offsetX,y=button.offsetY,w=button.width,h=button.height;
        if(parentLoaded && parent.hasAlphaStream && x>=0 && y>=0 && w>0 && h>0 &&
           x<=parent.width-w && y<=parent.height-h){
            button.replacesParentArea=true;
            for(int row=y;row<y+h;++row){
                const auto start=parent.pixels.begin()+4*(size_t(row)*parent.width+x);
                if(!std::all_of(start,start+4*w,[](uint8_t v){return v==255;})){
                    button.replacesParentArea=false;
                    break;
                }
            }
        }
        return getOrCreateTexture(button.texturePath,renderer);
    }
    button.replacesParentArea=prepareButtonCoverage(image,parentLoaded?&parent:nullptr,
        {button.offsetX,button.offsetY,button.width,button.height});
    const std::string key="button-coverage:"+layer.texturePath+":"+button.texturePath+":"+
        std::to_string(button.offsetX)+":"+std::to_string(button.offsetY)+":"+std::to_string(button.width);
    if(auto cached=m_textureCache.find(key);cached!=m_textureCache.end())return cached->second;
    auto* texture = GyuLoader::createTexture(renderer, image);
    m_textureCache[key] = texture;
    return texture;
}

void UILayerManager::createLayer(int layerId, int x, int y, int w, int h, const std::string& texPath, SDL_Renderer* renderer, uint32_t fadeInMs, bool forceCustomSize) {
    UILayer layer;
    layer.layerId = layerId;
    layer.generation = ++m_generationCounter;
    layer.x = x;
    layer.y = y;
    layer.width = w;
    layer.height = h;
    layer.texture = getOrCreateTexture(texPath, renderer);
    layer.texturePath = texPath;
    layer.visible = true;

    if (fadeInMs > 0) {
        layer.alpha = 0.0f;
        layer.isFading = true;
        layer.destroyOnFade = false;
        layer.startAlpha = 0.0f;
        layer.targetAlpha = 1.0f;
        layer.fadeDurationMs = fadeInMs;
        layer.fadeElapsedMs = 0;
    } else {
        layer.alpha = 1.0f;
        layer.isFading = false;
        layer.destroyOnFade = false;
        layer.fadeDurationMs = 0;
        layer.fadeElapsedMs = 0;
    }

    if (layer.texture && !forceCustomSize) {
        int tw = 0, th = 0;
        SDL_QueryTexture(layer.texture, nullptr, nullptr, &tw, &th);
        layer.width = tw;
        layer.height = th;
    }

    m_layers[layerId] = std::move(layer);
}

void UILayerManager::createColorLayer(int layerId, int x, int y, int w, int h, SDL_Color color, uint32_t fadeInMs) {
    UILayer layer;
    layer.layerId = layerId;
    layer.generation = ++m_generationCounter;
    layer.x = x;
    layer.y = y;
    layer.width = w;
    layer.height = h;
    layer.hasColor = true;
    layer.color = color;
    layer.visible = true;

    if (fadeInMs > 0) {
        layer.alpha = 0.0f;
        layer.isFading = true;
        layer.destroyOnFade = false;
        layer.startAlpha = 0.0f;
        layer.targetAlpha = 1.0f;
        layer.fadeDurationMs = fadeInMs;
        layer.fadeElapsedMs = 0;
    } else {
        layer.alpha = 1.0f;
        layer.isFading = false;
        layer.destroyOnFade = false;
        layer.fadeDurationMs = 0;
        layer.fadeElapsedMs = 0;
    }

    m_layers[layerId] = std::move(layer);
}

void UILayerManager::addButton(int layerId, int buttonId, int offX, int offY, const std::string& texPath, SDL_Renderer* renderer,int groupId,int kind) {
    auto it = m_layers.find(layerId);
    if (it == m_layers.end()) {
        UILayer dummy;
        dummy.layerId = layerId;
        m_layers[layerId] = dummy;
        it = m_layers.find(layerId);
    }

    UIButton btn;
    btn.buttonId = buttonId;btn.groupId=groupId;btn.kind=kind;
    btn.offsetX = offX;
    btn.offsetY = offY;
    btn.texture = getOrCreateTexture(texPath, renderer);
    btn.texturePath = texPath;

    if (btn.texture) {
        int tw = 0, th = 0;
        SDL_QueryTexture(btn.texture, nullptr, nullptr, &tw, &th);
        // ExHIBIT buttons use 3 horizontal frames: Normal, Hover, Pressed
        const int frames=kind==0xc002?6:3;
        if (tw >= th * frames) {
            btn.width = tw / frames;
            btn.height = th;
        } else {
            btn.width = tw;
            btn.height = th;
        }
    } else {
        btn.width = 156;
        btn.height = 44;
    }

    btn.texture = getOrCreateButtonTexture(it->second, btn, renderer);
    auto& buttons=it->second.buttons;
    buttons.erase(std::remove_if(buttons.begin(),buttons.end(),[&](const auto& b){return b.buttonId==buttonId;}),buttons.end());
    buttons.push_back(btn);
}

void UILayerManager::selectToggle(int layerId,int buttonId,bool selected){
    auto it=m_layers.find(layerId);if(it==m_layers.end())return;
    for(auto& b:it->second.buttons)if(b.kind==0xc002&&b.buttonId==buttonId)b.selected=selected;
}

void UILayerManager::controlButton(int layerId,int buttonId,uint32_t flags){
    auto it=m_layers.find(layerId);if(it==m_layers.end())return;
    for(auto& b:it->second.buttons)if(b.buttonId==buttonId){
        auto step=[](int& value,int delta){value=int(std::clamp<int64_t>(int64_t(value)+delta,INT32_MIN,INT32_MAX));};
        if(flags&1)step(b.enabledDepth,1);else if(flags&2)step(b.enabledDepth,-1);
        if(flags&4)step(b.visibleDepth,1);else if(flags&8)step(b.visibleDepth,-1);
        b.isEnabled=b.enabledDepth>=0;
        if(!b.isEnabled||b.visibleDepth<0){b.isHovered=false;b.isPressed=false;}
    }
}
void UILayerManager::exitSelectGroup(int groupId,int lid,int first,int last){
    for(auto& [id,layer]:m_layers)for(auto& b:layer.buttons)if(b.groupId==groupId &&
        (lid<0 || (id==lid && b.buttonId>=first && b.buttonId<=last))){
        // Retire controls without deleting the layer's already displayed pixels.
        b.registered=false;b.isHovered=false;b.isPressed=false;
    }
}

void UILayerManager::destroyLayer(int layerId, uint32_t fadeMs) {
    if (fadeMs == 0) {
            m_layers.erase(layerId);
        stopLayerTweens(layerId);stopLayerFades(layerId);
    } else {
        auto it = m_layers.find(layerId);
        if (it != m_layers.end()) {
            it->second.visible = true;
            it->second.isFading = true;
            it->second.destroyOnFade = true;
            it->second.startAlpha = it->second.alpha;
            it->second.targetAlpha = 0.0f;
            it->second.fadeDurationMs = fadeMs;
            it->second.fadeElapsedMs = 0;
        }
    }
}

void UILayerManager::setLayerVisible(int layerId, bool visible, uint32_t fadeMs) {
    if (layerId >= 1000 && m_charMgr) {
        m_charMgr->fadeCharacterSurface(layerId - 1000, visible, fadeMs);
        return;
    }

    auto it = m_layers.find(layerId);
    if (it == m_layers.end()) return;

    if(visible)it->second.stillHidden=false;
    if (fadeMs == 0) {
        it->second.visible = visible;
        it->second.alpha = visible ? 1.0f : 0.0f;
        it->second.isFading = false;
        it->second.destroyOnFade = false;
    } else {
        it->second.visible = true; // Keep visible while fading
        it->second.isFading = true;
        it->second.destroyOnFade = false;
        // Creation visibility comes from the billboard command. Fade from the
        // current coverage; showing an already visible surface is not a flash.
        it->second.startAlpha = it->second.alpha;
        it->second.targetAlpha = visible ? 1.0f : 0.0f;
        it->second.fadeDurationMs = fadeMs;
        it->second.fadeElapsedMs = 0;
    }
}

void UILayerManager::setButtonEnabled(int layerId, int buttonId, bool enabled) {
    auto it = m_layers.find(layerId);
    if (it != m_layers.end()) {
        for (auto& btn : it->second.buttons) {
            if (btn.buttonId == buttonId) {
                btn.isEnabled = enabled;btn.enabledDepth=enabled?0:-1;
                if (!enabled) {
                    btn.isHovered = false;
                    btn.isPressed = false;
                }
                break;
            }
        }
    }
}

void UILayerManager::startBlink(int slot,const std::vector<LayerBlink>& layers) {
    if(slot<0||slot>1)return;
    m_blinks.erase(slot);
    std::vector<LayerBlink> valid;
    for(auto b:layers){
        if(b.layerId<0)continue;
        if(uint64_t(b.highMs)+b.lowMs==0)continue;
        b.elapsed=0;valid.push_back(b);
    }
    if(!valid.empty())m_blinks[slot]=std::move(valid);
}

std::vector<int> UILayerManager::stopBlink(int slot,bool destroy) {
    std::vector<int> removed;
    auto it=m_blinks.find(slot);if(it==m_blinks.end())return removed;
    if(destroy)for(const auto& b:it->second){
        if(b.layerId>=1000&&m_charMgr)m_charMgr->removeCharacter(b.layerId-1000);
        destroyLayer(b.layerId);removed.push_back(b.layerId);
    }
    m_blinks.erase(it);return removed;
}

void UILayerManager::finishFiniteAnimations() {
    finishFadeGroups();
    for(auto& group:m_tweens)for(auto& tw:group.second)if(!tw.infinite){tw.finishing=true;advanceTween(tw,0);}
    updateTweens(0);
    for (auto it = m_layers.begin(); it != m_layers.end();) {
        auto& layer = it->second;
        if (layer.isFading) {
            layer.alpha = layer.targetAlpha;
            layer.isFading = false;
            if (layer.destroyOnFade) { it = m_layers.erase(it); continue; }
            layer.visible = layer.alpha > 0.01f;
        }
        ++it;
    }
}
void UILayerManager::update(uint32_t deltaMs) {
    // 1. Update layer fades
    std::vector<int> toDestroy;
    for (auto& pair : m_layers) {
        auto& layer = pair.second;
        if (layer.isFading && layer.fadeDurationMs > 0) {
            layer.fadeElapsedMs += deltaMs;
            float t = static_cast<float>(layer.fadeElapsedMs) / static_cast<float>(layer.fadeDurationMs);
            if (t >= 1.0f) {
                t = 1.0f;
                layer.alpha = layer.targetAlpha;
                layer.isFading = false;
                if (layer.destroyOnFade) {
                    toDestroy.push_back(pair.first);
                } else if (layer.targetAlpha <= 0.01f) {
                    layer.visible = false;
                }
            } else {
                layer.alpha = layer.startAlpha + (layer.targetAlpha - layer.startAlpha) * t;
            }
        }
    }
    for (int id : toDestroy) {
        destroyLayer(id, 0);
    }

    updateFadeGroups(deltaMs);
    updateTweens(deltaMs);
    for(auto& slot:m_blinks)for(auto& b:slot.second){
        b.elapsed+=deltaMs;if(b.elapsed<b.delayMs)continue;
        const uint64_t rise=std::min(b.highMs,b.riseMs),fall=std::min(b.lowMs,b.fallMs);
        const uint64_t highHold=b.highMs> b.riseMs?b.highMs-b.riseMs:0;
        const uint64_t lowHold=b.lowMs>b.fallMs?b.lowMs-b.fallMs:0;
        const uint64_t cycle=rise+highHold+fall+lowHold;
        if(!cycle)continue;
        const uint64_t phase=(b.elapsed-b.delayMs)%cycle;
        int coverage;
        if(phase<rise)coverage=b.low+int((int64_t(b.high)-b.low)*int64_t(phase)/int64_t(rise));
        else if(phase<rise+highHold)coverage=b.high;
        else if(phase<rise+highHold+fall)coverage=b.high+int((int64_t(b.low)-b.high)*int64_t(phase-rise-highHold)/int64_t(fall));
        else coverage=b.low;
        coverage=std::clamp(coverage,0,16);
        if(b.layerId>=1000&&m_charMgr)m_charMgr->setBlinkCoverage(b.layerId-1000,coverage);
        else if(auto it=m_layers.find(b.layerId);it!=m_layers.end())it->second.alpha=coverage/16.0f;
    }
}

void UILayerManager::clear() {
    m_inputGroup=-1;
    m_fades.clear();
    m_blinks.clear();
    m_layers.clear();
    m_tweens.clear();
    for (auto& pair : m_textureCache) {
        if (pair.second) {
            SDL_DestroyTexture(pair.second);
        }
    }
    m_textureCache.clear();
}

void UILayerManager::clearSceneLayers() {
    for (auto it = m_layers.begin(); it != m_layers.end();) {
        if (it->first >= 300 && it->first < 500 && it->second.buttons.empty()) {
            stopLayerFades(it->first);it = m_layers.erase(it);
        } else {
            ++it;
        }
    }
    for(auto& group:m_tweens){auto& targets=group.second;
        targets.erase(std::remove_if(targets.begin(),targets.end(),[](const LayerTween& t){return t.layerId>=300&&t.layerId<500;}),targets.end());}

}

bool UILayerManager::hasLayer(int layerId) const {
    return m_layers.find(layerId) != m_layers.end();
}

const UILayer* UILayerManager::getLayer(int layerId) const {
    auto it = m_layers.find(layerId);
    if (it != m_layers.end()) {
        return &it->second;
    }
    return nullptr;
}

uint32_t UILayerManager::remainingFadeMs() const {
    uint32_t remaining = 0;
    for (const auto& item : m_layers) {
        const auto& layer = item.second;
        if (layer.isFading) remaining = std::max(remaining, layer.fadeDurationMs - std::min(layer.fadeDurationMs, layer.fadeElapsedMs));
    }
    if (m_charMgr) {
        for (const auto& item : m_charMgr->getActiveCharacters()) {
            const auto& character = item.second;
            if (character.isFading) remaining = std::max(remaining, character.fadeDurationMs - std::min(character.fadeDurationMs, character.fadeElapsedMs));
        }
    }
    for(const auto& group:m_fades)for(const auto& f:group.second)if(f.active){
        const uint64_t end=uint64_t(f.duration)+f.delay;
        remaining=std::max(remaining,uint32_t(std::min<uint64_t>(end>f.elapsed?end-f.elapsed:0,UINT32_MAX)));
    }
    return remaining;
}

bool UILayerManager::isTweenSlotActive(int slot) const {
    const auto it=m_tweens.find(slot);if(it==m_tweens.end())return false;
    for(const auto& t:it->second)if(t.active)return true;return false;
}

bool UILayerManager::isLayerTweenActive(int layerId) const {
    for(const auto& group:m_tweens)for(const auto& t:group.second)if(t.active&&t.layerId==layerId)return true;
    return false;
}

bool UILayerManager::handleMouseMotion(int mx, int my, AudioManager& audioMgr) {
    bool stateChanged = false;

    for (auto& pair : m_layers) {
        auto& layer = pair.second;
        if (!layer.visible||layer.stillHidden||layer.inputBlockDepth>0) continue;

        for (auto& btn : layer.buttons) {
            if (!btn.isEnabled||btn.visibleDepth<0||!btn.registered||(m_inputGroup>=0&&btn.groupId!=m_inputGroup)) continue;

            SDL_Rect r = btn.getScreenRect(layer.x+layer.offsetX, layer.y+layer.offsetY);
            bool inside = (mx >= r.x && mx < r.x + r.w && my >= r.y && my < r.y + r.h);

            if (inside && !btn.isHovered) {
                btn.isHovered = true;
                stateChanged = true;
                // Play hover sound: 993.wav is the short cursor tick (~87ms).
                // 994.wav is the longer confirm sample played on selection
                // (Op 0x38 in title.rld) and must NOT be used for hover.
                std::cout << "[*] [UILayerManager] Button " << btn.buttonId
                          << " hovered -> SFX 993 (cursor tick)" << std::endl;
                if(m_hoverSound>=0)audioMgr.playSfx(m_hoverSound, 0, 144, 144, 0);
            } else if (!inside && btn.isHovered) {
                btn.isHovered = false;
                stateChanged = true;
            }
        }
    }

    return stateChanged;
}

bool UILayerManager::handleMouseDown(int mx, int my) {
    bool pressed = false;

    for (auto& pair : m_layers) {
        auto& layer = pair.second;
        if (!layer.visible||layer.stillHidden||layer.inputBlockDepth>0) continue;

        for (auto& btn : layer.buttons) {
            if (!btn.isEnabled||btn.visibleDepth<0||!btn.registered||(m_inputGroup>=0&&btn.groupId!=m_inputGroup)) continue;

            SDL_Rect r = btn.getScreenRect(layer.x+layer.offsetX, layer.y+layer.offsetY);
            if (mx >= r.x && mx < r.x + r.w && my >= r.y && my < r.y + r.h) {
                btn.isPressed = true;
                pressed = true;
            } else {
                btn.isPressed = false;
            }
        }
    }

    return pressed;
}

bool UILayerManager::handleMouseUp(int mx, int my, int& outClickedButtonId) {
    outClickedButtonId = -1;

    for (auto& pair : m_layers) {
        auto& layer = pair.second;
        if (!layer.visible||layer.stillHidden||layer.inputBlockDepth>0) continue;

        for (auto& btn : layer.buttons) {
            if (!btn.isEnabled||btn.visibleDepth<0||!btn.registered||(m_inputGroup>=0&&btn.groupId!=m_inputGroup)) continue;

            if (btn.isPressed) {
                btn.isPressed = false;
                SDL_Rect r = btn.getScreenRect(layer.x+layer.offsetX, layer.y+layer.offsetY);
                if (mx >= r.x && mx < r.x + r.w && my >= r.y && my < r.y + r.h) {
                    if(btn.kind==0xc002)btn.selected=!btn.selected;
                    outClickedButtonId = btn.buttonId;
                    return true;
                }
            }
        }
    }

    return false;
}

void UILayerManager::setLayerCoverage(int id,int coverage) {
    auto it=m_layers.find(id);if(it==m_layers.end())return;
    auto& layer=it->second;layer.visible=true;layer.stillHidden=false;
    layer.alpha=std::clamp(coverage,0,16)/16.0f;layer.isFading=false;layer.destroyOnFade=false;
}

void UILayerManager::setStillHidden(int id,bool hidden) {
    auto it=m_layers.find(id);if(it==m_layers.end())return;
    const bool wasHidden=it->second.stillHidden;it->second.stillHidden=hidden;
    if(!hidden&&wasHidden)it->second.visible=true;
    for(auto& b:it->second.buttons){b.isHovered=false;b.isPressed=false;}
}

void UILayerManager::render(SDL_Renderer* renderer,const std::set<int>* selected,int offsetX,int offsetY) {
    for (const auto& pair : m_layers) {
        const auto& layer = pair.second;
        if (!layer.visible || layer.alpha <= 0.01f || (selected?!selected->count(layer.layerId):layer.stillHidden)) continue;

        Uint8 alphaByte = static_cast<Uint8>(std::clamp(layer.alpha, 0.0f, 1.0f) * 255.0f);
        const auto fraction=EngineConfig::instance().modernAnimation?motionRemainder(layer.layerId):std::pair<float,float>{0,0};

        const bool external=m_externalSurfaceRenderer&&m_externalSurfaceRenderer(renderer,layer,offsetX,offsetY);
        // 0. Draw Solid Color Layer (Billboard Mode 1)
        if (!external&&layer.hasColor && layer.width > 0 && layer.height > 0) {
            SDL_Rect dstRect = { layer.x + layer.offsetX + offsetX, layer.y + layer.offsetY + offsetY, layer.width, layer.height };
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer, layer.color.r, layer.color.g, layer.color.b, Uint8(unsigned(alphaByte)*layer.color.a/255));
            SDL_FRect precise{float(dstRect.x)+fraction.first,float(dstRect.y)+fraction.second,float(dstRect.w),float(dstRect.h)};
            SDL_RenderFillRectF(renderer, &precise);
        }

        // 1. Draw Layer Background Container Texture
        if (!external&&layer.texture && layer.width > 0 && layer.height > 0) {
            SDL_Rect dstRect = { layer.x + layer.offsetX + offsetX, layer.y + layer.offsetY + offsetY, layer.width, layer.height };
            SDL_ScaleMode previousScale=SDL_ScaleModeNearest;
            SDL_GetTextureScaleMode(layer.texture,&previousScale);
            if(fraction.first!=0||fraction.second!=0)SDL_SetTextureScaleMode(layer.texture,SDL_ScaleModeLinear);
            SDL_SetTextureAlphaMod(layer.texture, alphaByte);
            // A masked button replaces its region of the parent image. Drawing
            // both would apply antialiased coverage twice and leave a bright rim.
            std::vector<SDL_Rect> cuts;
            for(const auto& button:layer.buttons)
                if(button.texture&&button.replacesParentArea&&button.visibleDepth>=0)
                    cuts.push_back({button.offsetX,button.offsetY,button.width,button.height});
            if(cuts.empty()&&EngineConfig::instance().modernAnimation){
                SDL_FRect precise{float(dstRect.x)+fraction.first,float(dstRect.y)+fraction.second,float(dstRect.w),float(dstRect.h)};
                SDL_RenderCopyF(renderer,layer.texture,nullptr,&precise);
            }else renderUiParent(renderer,layer.texture,dstRect,layer.width,layer.height,cuts);
            SDL_SetTextureAlphaMod(layer.texture, 255);
            SDL_SetTextureScaleMode(layer.texture,previousScale);
        }

        // 2. Draw Layer Buttons
        for (const auto& btn : layer.buttons) {
            if (!btn.texture||btn.visibleDepth<0) continue;

            // FCLSIPanel2: normal0, hover1, disabled2; TogglePanel has two such triples.
            const int frame=(btn.kind==0xc002&&btn.selected?3:0)+(!btn.isEnabled?2:btn.isHovered||btn.isPressed?1:0);
            SDL_SetTextureColorMod(btn.texture,255,255,255);
            SDL_SetTextureAlphaMod(btn.texture,alphaByte);

            SDL_Rect srcRect = { frame * btn.width, 0, btn.width, btn.height };
            SDL_Rect dstRect = btn.getScreenRect(layer.x + layer.offsetX + offsetX, layer.y + layer.offsetY + offsetY);

            SDL_FRect precise{float(dstRect.x)+fraction.first,float(dstRect.y)+fraction.second,float(dstRect.w),float(dstRect.h)};
            SDL_RenderCopyF(renderer, btn.texture, &srcRect, &precise);
            SDL_SetTextureColorMod(btn.texture, 255, 255, 255);
            SDL_SetTextureAlphaMod(btn.texture, 255);
        }
    }
}

} // namespace OpenEXhibit
