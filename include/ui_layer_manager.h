#pragma once
#include <SDL.h>
#include <string>
#include <vector>
#include <map>
#include <set>
#include <functional>
#include "audio_manager.h"
#include "gyu_loader.h"
#include <memory>

namespace OpenEXhibit {

struct UIButton {
    std::string texturePath;
    int buttonId{0};
    int offsetX{0};
    int offsetY{0};
    int width{0};
    int height{0};
    SDL_Texture* texture{nullptr};
    bool isHovered{false};
    bool isPressed{false};
    bool isEnabled{true};
    int groupId{0},enabledDepth{0},visibleDepth{0};
    bool registered{true};
    int kind{1};
    bool selected{false};
    bool replacesParentArea{false};

    SDL_Rect getScreenRect(int parentX, int parentY) const {
        return { parentX + offsetX, parentY + offsetY, width, height };
    }
};

struct UILayer {
    std::string texturePath;
    int layerId{0};
    uint64_t generation{0};
    int clipSlot{-2}; // -2 resolves on first mask change, -1 explicitly unbound
    int inputBlockDepth{0};
    int x{0};
    int y{0};
    int offsetX{0};
    int offsetY{0};
    int width{0};
    int height{0};
    SDL_Texture* texture{nullptr};
    GyuImage surface; // Owned CPU backing after a surface operation.
    std::shared_ptr<SDL_Texture> ownedTexture; // Derived texture may outlive the layer in a retiring scene.
    bool surfaceModified{false},pairedSurface{false};
    std::vector<UIButton> buttons;
    bool visible{true};
    bool stillHidden{false};
    float alpha{1.0f};

    bool hasColor{false};
    SDL_Color color{255, 255, 255, 255};

    // Fade animation state
    bool isFading{false};
    bool destroyOnFade{false};
    float startAlpha{1.0f};
    float targetAlpha{1.0f};
    uint32_t fadeDurationMs{0};
    uint32_t fadeElapsedMs{0};
};

struct LayerFade {
    int layerId{-1},from{0},target{0};
    uint32_t duration{0},delay{0};
    uint64_t elapsed{0};
    bool active{true};
};

struct LayerBlink {
    int layerId{-1},high{16},low{0};
    uint32_t highMs{0},lowMs{0},riseMs{0},fallMs{0},delayMs{0};
    uint64_t elapsed{0};
};

struct LayerTween {
    struct Command {
        enum Kind { Move, DynamicMove, Capture, BeginRepeat, Repeat, Restart, Sound, End } kind{Move};
        int fromX{0},fromY{0},toX{0},toY{0},easing{0},count{0},soundSlot{0},soundId{-1};
        uint32_t duration{0};
    };
    int slot{0},layerId{0};
    bool active{true},infinite{false},finishing{false},segmentStarted{false};
    std::vector<Command> commands;
    size_t pc{0},repeatStart{0};
    std::map<size_t,uint64_t> repeats;
    uint64_t pendingMs{0},segmentMs{0};
    int fromX{0},fromY{0},toX{0},toY{0};
};

class UILayerManager {
public:
    UILayerManager();
    ~UILayerManager();

    void createLayer(int layerId, int x, int y, int w, int h, const std::string& texPath, SDL_Renderer* renderer, uint32_t fadeInMs = 0, bool forceCustomSize = false);
    void createColorLayer(int layerId, int x, int y, int w, int h, SDL_Color color, uint32_t fadeInMs = 0);
    GyuImage* layerSurface(int id);
    void growClearedStrip(int id,int width,int height);
    bool publishSurface(int id,SDL_Renderer* renderer);
    void setPairedSurface(int id,bool paired) { auto it=m_layers.find(id);if(it!=m_layers.end())it->second.pairedSurface=paired; }
    void addButton(int layerId, int buttonId, int offX, int offY, const std::string& texPath, SDL_Renderer* renderer,int groupId=0,int kind=1);
    void selectToggle(int layerId,int buttonId,bool selected);
    void controlButton(int layerId,int buttonId,uint32_t flags);
    void exitSelectGroup(int groupId,int layer=-1,int first=0,int last=255);
    void setHoverSound(int id){m_hoverSound=id;}
    void controlLayerInput(int first,int last,bool release,bool invert);
    int selectGroup() const { return m_inputGroup; }
    void setSelectGroup(int groupId) {
        m_inputGroup=groupId;
        for(auto& entry:m_layers)for(auto& b:entry.second.buttons)
            if(b.groupId!=groupId){b.isHovered=false;b.isPressed=false;}
    }
    void destroyLayer(int layerId, uint32_t fadeMs = 0);
    void setLayerVisible(int layerId, bool visible, uint32_t fadeMs = 0);
    void setStillHidden(int layerId,bool hidden);
    void setLayerCoverage(int layerId,int coverage);
    void setButtonEnabled(int layerId, int buttonId, bool enabled);
    void startBlink(int slot,const std::vector<LayerBlink>& layers);
    std::vector<int> stopBlink(int slot,bool destroy);
    void prepareFadeGroup(int slot,const std::vector<LayerFade>& goals);
    void exitFadeGroup(int slot,bool renderLast);
    bool isFadeGroupActive(int slot) const;
    bool hasActiveFadeGroups() const;
    void finishFadeGroups();
    const auto& fadeSnapshot() const { return m_fades; }
    const auto& blinkSnapshot() const { return m_blinks; }
    const auto& motionSnapshot() const { return m_tweens; }
    void restoreScenePrograms(const std::map<int,std::vector<LayerBlink>>& b,const std::map<int,std::vector<LayerTween>>& t,const std::map<int,std::vector<LayerFade>>& f={}) { m_blinks=b;m_tweens=t;m_fades=f; }
    bool hasActiveBlinks() const { return !m_blinks.empty(); }
    std::pair<int,int> getLayerPosition(int id) const { return motionPosition(id); }
    void beginTweenGroup(int slot);
    void startTween(int slot, int layerId, const std::string& spec,bool append=false);
    void startSimpleTween(int slot, int layerId, uint32_t durationMs, int deltaX, int deltaY, int easing,bool append=false);
    void stopTween(int slot);
    void stopLayerTweens(int layerId);
    void finishTweenSlot(int slot);
    void startQuake(int slot,const std::vector<int>& targets,uint32_t duration,int cycles,int amplitudeX,int amplitudeY,int curve);
    void setExternalMotionAccessors(std::function<std::pair<int,int>(int)> read,std::function<void(int,int,int)> write) {
        m_readExternalMotion=std::move(read);m_writeExternalMotion=std::move(write);
    }
    void setMotionContext(AudioManager* audio,int width,int height) { m_motionAudio=audio;m_motionWidth=width;m_motionHeight=height; }
    void finishFiniteAnimations();
    void update(uint32_t deltaMs);
    void clear();
    void clearSceneLayers();

    bool hasLayer(int layerId) const;
    const UILayer* getLayer(int layerId) const;
    void setClipSlot(int id,int slot) {
        auto it=m_layers.find(id);
        if(it!=m_layers.end())it->second.clipSlot=slot;
    }
    bool isLayerTweenActive(int layerId) const;
    bool isTweenSlotActive(int slot) const;
    uint32_t remainingFadeMs() const;
    const std::map<int,UILayer>& layers() const { return m_layers; }
    bool hasActiveTweens() const { for(const auto& p:m_tweens)for(const auto& t:p.second)if(t.active)return true;return false; }
    void restoreStableLayers(const std::vector<UILayer>& layers,SDL_Renderer* renderer);

    void setCharacterManager(class CharacterManager* mgr) { m_charMgr = mgr; }
    void setExternalCoverageAccessors(std::function<int(int)> read,std::function<void(int,int)> write) {
        m_readExternalCoverage=std::move(read);m_writeExternalCoverage=std::move(write);
    }

    bool handleMouseMotion(int mx, int my, AudioManager& audioMgr);
    bool handleMouseDown(int mx, int my);
    bool handleMouseUp(int mx, int my, int& outClickedButtonId);

    void setExternalSurfaceRenderer(std::function<bool(SDL_Renderer*,const UILayer&,int,int)> callback){m_externalSurfaceRenderer=std::move(callback);}
    void render(SDL_Renderer* renderer,const std::set<int>* selected=nullptr,int offsetX=0,int offsetY=0);

private:
    std::string resolvePath(const std::string& relPath) const;
    SDL_Texture* getOrCreateTexture(const std::string& path, SDL_Renderer* renderer);
    SDL_Texture* getOrCreateButtonTexture(const UILayer& layer, UIButton& button, SDL_Renderer* renderer);

    std::function<bool(SDL_Renderer*,const UILayer&,int,int)> m_externalSurfaceRenderer;
    std::map<int, UILayer> m_layers;
    uint64_t m_generationCounter{0};
    int m_inputGroup{-1},m_hoverSound{993};
    std::map<int,std::vector<LayerTween>> m_tweens;
    AudioManager* m_motionAudio{nullptr};
    int m_motionWidth{800},m_motionHeight{600};
    std::pair<int,int> motionPosition(int layerId) const;
    std::pair<float,float> motionRemainder(int layerId) const;
    void applyMotionPosition(int layerId,int x,int y);
    void advanceTween(LayerTween& tween,uint32_t deltaMs);
    void updateTweens(uint32_t deltaMs);
    std::map<int,std::vector<LayerBlink>> m_blinks;
    std::map<int,std::vector<LayerFade>> m_fades;
    std::function<std::pair<int,int>(int)> m_readExternalMotion;
    std::function<void(int,int,int)> m_writeExternalMotion;
    std::function<int(int)> m_readExternalCoverage;
    std::function<void(int,int)> m_writeExternalCoverage;
    int currentCoverage(int layerId) const;
    void applyCoverage(int layerId,int coverage);
    void stopLayerFades(int layerId);
    void updateFadeGroups(uint32_t deltaMs);
    std::map<std::string, SDL_Texture*> m_textureCache;
    class CharacterManager* m_charMgr{nullptr};
};

} // namespace OpenEXhibit
