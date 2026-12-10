#pragma once
#include "enhanced_save.h"
#include "gyu_loader.h"
#include "delta_animation.h"
#include "handycam.h"
namespace OpenEXhibit {
struct QuickQueuedDelta {
    int animId{-1};
    DeltaAnimationSnapshot animation;
};
struct QuickDeltaState {
    int key{0}, animId{-1}, layerId{-1}, x{0}, y{0};
    bool started{true};
    int streamTag{0},tailTag{-1};
    std::vector<QuickQueuedDelta> queue;
    DeltaAnimationSnapshot animation;
};
struct QuickWeatherEntry {int layer{-1},dx{},dy{},coverage{16},interval{1},x{},y{};uint64_t elapsed{};GyuImage source;};
struct QuickWeatherSlot {bool running{},exiting{};uint32_t remaining{};std::vector<QuickWeatherEntry> entries;};
struct QuickSceneState {
    EnhancedSaveState visual;
    bool stillActive{false},stillCustomCamera{false};
    int stillBackground{-1};CameraRect stillCamera;
    std::vector<int> stillLayers;
    std::map<int,GyuImage> images;
    std::map<int,std::vector<LayerBlink>> blinks;
    std::map<int,std::vector<LayerTween>> motions;
    std::map<int,std::vector<LayerFade>> fades;
    std::vector<QuickDeltaState> animations;
    HandycamState handycam;
    GyuImage handycamHistory;SDL_Rect handycamLastRect{-1,-1,-1,-1};uint32_t handycamHistoryElapsed{};
    std::array<QuickWeatherSlot,2> weather;
    bool hasCameraPhase{false};CameraSnapshot cameraPhase;int sceneOffsetX{},sceneOffsetY{};
    std::string fullDialogue;uint32_t dialoguePage{};
    bool waitingMenu{false};
    int menuGroup{0},menuResultRegister{1300};
    std::vector<uint8_t> serialize() const;
    static QuickSceneState parse(const std::vector<uint8_t>& data);
};
}
