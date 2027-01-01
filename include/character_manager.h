#pragma once
#include <set>
#include <array>
#include <algorithm>

#include <string>
#include <vector>
#include <map>
#include <memory>
#include <SDL.h>
#include "gyu_loader.h"
#include <future>

namespace OpenEXhibit {

struct CachedTexture {
    SDL_Texture* texture{nullptr};
    int width{0};
    int height{0};
};

struct PreparedCharacterMove {
    int character{},slot{},curve{};
    uint32_t duration{};
    int startX{},startY{},targetX{},targetY{};
    int drawSlot{-1},layerGroup{},layerBuffer{};
};

// Logical declarations survive viewport removal by Still; no renderer ownership.
struct NativeCharacterInfo {
    int charId{-1},poseId{-1},faceId{-1},slot{4},drawSlot{-1};
    int effectKind{-1},effectValue{-12345};
};

struct CharacterState {
    int filterColor{},filterStrength{};
    int charId{-1};
    int poseId{-1};
    int faceId{-1};
    int layerGroup{2};
    int layerBuffer{0};
    int drawSlot{-1}; // Original character layer slot: smaller is in front
    int slot{4};         // Screen position slot (e.g. 2=left, 4=center, 6=right)
    bool visible{false};
    bool stillHidden{false};
    SDL_Texture* bodyTexture{nullptr};
    SDL_Texture* faceTexture{nullptr};
    int bodyW{0};
    int bodyH{0};
    int faceX{0};
    int faceY{0};
    int faceW{0};
    int faceH{0};
    int faceCount{1};

    // Offsets for motion/tween (from 0x64 or 0x27)
    int offsetX{0};
    int offsetY{0};
    int enterOffsetX{0}, enterOffsetY{0};
    int poseFocusX{-12345},poseFocusY{-12345},focusX{-12345},focusY{-12345};
    int poseCorrectX{0}, poseCorrectY{0};
    int effectKind{-1}, effectValue{-12345};
    int surfaceBuffers[3]{-1,-1,-1};
    uint32_t movementDelayMs{0};

    // Slot position and slot movement (from 0x27 CMD_C_MOVE)
    float currentSlotPos{4.0f};
    float startSlotPos{4.0f};
    float targetSlotPos{4.0f};
    uint32_t slotMoveDurationMs{0};
    uint32_t slotMoveElapsedMs{0};
    bool isMovingSlot{false};
    int slotMoveCurve{0};

    // Coordinate/offset movement animation (from 0x27 CMD_C_MOVE)
    int startOffsetX{0};
    int startOffsetY{0};
    int targetOffsetX{0};
    int targetOffsetY{0};
    uint32_t offsetMoveDurationMs{0};
    uint32_t offsetMoveElapsedMs{0};
    bool isMovingOffset{false};
    int offsetMoveCurve{0};

    // Crossfade state (for 0x25 pose changes)
    bool isCrossfading{false};
    uint32_t crossfadeDurationMs{0};
    uint32_t crossfadeElapsedMs{0};
    SDL_Texture* prevBodyTexture{nullptr};
    SDL_Texture* prevFaceTexture{nullptr};
    int prevBodyW{0};
    int prevBodyH{0};
    int prevFaceX{0};
    int prevFaceY{0};
    int prevFaceW{0};
    int prevFaceH{0};
    int prevFaceCount{1};
    int prevFaceId{-1};

    // Emote animation state (from 0x26)
    int emoteType{0};
    uint32_t emoteDurationMs{0};
    uint32_t emoteElapsedMs{0};
    bool isEmoting{false};

    // Alpha fade state (for 0x21 and 0x25)
    float alpha{1.0f};
    float startAlpha{1.0f};
    float targetAlpha{1.0f};
    uint32_t fadeDurationMs{0};
    uint32_t fadeElapsedMs{0};
    bool isFading{false};
    bool hideOnFadeComplete{false};
};

struct CharacterDefinition {
    int poseCapacity{}, registerBase{}, registerCount{8};
    bool voiceAllowed{true};
    std::string expression;
    std::array<std::string,10> names;
    std::string callMeName,callYouName;
};

class CharacterManager {
public:
    CharacterManager() = default;
    ~CharacterManager() { clearCache(); }

    // Initialize by parsing defChara.rld table
    bool init(SDL_Renderer* renderer, const std::string& defCharaPath);

    bool defineCharacter(const std::string& csv);
    bool isVoiceAllowed(int id) const {
        const auto it=m_definitions.find(id);
        return it==m_definitions.end() || it->second.voiceAllowed;
    }

    // Update character state from Opcode 0x25 / 0x21
    void setCharacter(int charId, int poseId, int faceId, int slot, uint32_t fadeMs = 0, int layerHint = -1);
    void hideCharacter(int charId, uint32_t fadeMs = 0);
    uint32_t enterCharacter(const std::vector<int32_t>& args, uint32_t fadeMs, uint32_t moveMs);
    void enableFiveActorBatch(){m_drawCapacity=5;}
    int filterColor() const {return m_filterColor;}
    int filterStrength() const {return m_filterStrength;}
    void setFocus(int id,int x,int y){
        auto it=m_activeChars.find(id);
        if(it!=m_activeChars.end()){it->second.focusX=x;it->second.focusY=y;}
    }
    void setColorFilter(int color,int strength,bool updateExisting);
    void applyCharacterPalette(int charId, int color);
    void setStillHidden(int charId,bool hidden);
    void cancelSurfaceFade(int id) { auto it=m_activeChars.find(id);if(it!=m_activeChars.end()){it->second.isFading=false;it->second.hideOnFadeComplete=false;} }
    void setBlinkCoverage(int charId,int coverage) {
        auto it=m_activeChars.find(charId);if(it!=m_activeChars.end())it->second.alpha=std::clamp(coverage,0,16)/16.0f;
    }
    void removeCharacter(int charId, bool preserveNative = false);
    std::vector<NativeCharacterInfo> nativeCharacters() const;
    const std::map<int,NativeCharacterInfo>& stillCharacters() const { return m_stillCharacters; }
    void restoreStillCharacters(const std::vector<NativeCharacterInfo>& saved);
    bool prefetchPose(int charId, int poseId);
    void prepareCharacterHidden(int charId);
    void slideCharacterOut(int charId, int targetSlot, uint32_t durationMs,int curve=0,int fade=-1);
    void fadeCharacterSurface(int charId, bool shown, uint32_t durationMs);
    void fadeCharacterCoverage(int charId, int coverage, uint32_t durationMs);
    void clearAll();

    // Motion and emote animation (Opcode 0x26 / 0x27 / 0x64)
    void setCharacterOffset(int charId, int offX, int offY);
    void moveCharacterSlot(int charId, int targetSlot, uint32_t durationMs = 0, int easing = 0);
    void moveCharacterOffset(int charId, int targetX, int targetY, uint32_t durationMs = 0, bool isRelative = true, int easing = 0);
    void stopCharacterMovement(int charId);
    std::pair<int,int> characterPosition(int charId) const;
    std::pair<int,int> characterSlotPosition(int charId, int slot) const;
    void setLogicalPosition(int charId, int slot);
    void moveCharacterAbsolute(int charId, int x, int y, uint32_t duration, int curve = 0);
    void startEmote(int charId, int emoteType);
    void update(uint32_t deltaMs);
    void finishAnimations();
    void setHighQuality(bool enabled) { m_highQuality=enabled; }

    // Render active characters
    void render(SDL_Renderer* renderer, int screenW, int screenH, int extraOffsetX = 0, int extraOffsetY = 0,const std::set<int>* selected=nullptr);

    void clearCache();
    const std::map<int, CharacterState>& getActiveCharacters() const { return m_activeChars; }
    void restoreStableCharacters(const std::vector<CharacterState>& saved);

private:
    std::map<int,CharacterDefinition> m_definitions;
    struct PosePixels { GyuImage body, face; int width{}, height{}; };
    std::future<PosePixels> m_preload;
    std::pair<int,int> m_preloadKey{};
    std::set<std::pair<int,int>> m_loadedPoses;
    bool m_highQuality{false};
    int m_filterColor{},m_filterStrength{};
    int m_drawCapacity{4};
    struct PoseDef {
        int layerGroup{2};
        int faceCount{1};
        int faceX{0};
        int faceY{0};
        int correctX{0}, correctY{0}, groupId{-1};
        int focusX{-12345},focusY{-12345};
    };

    SDL_Renderer* m_renderer{nullptr};
    std::map<std::pair<int, int>, PoseDef> m_poseDefs; // <charId, poseId> -> PoseDef
    std::vector<CharacterState> m_retiringCharacters;
    std::map<int,NativeCharacterInfo> m_stillCharacters;
    std::map<int, CharacterState> m_activeChars;       // charId -> state
    std::map<std::string, CachedTexture> m_textureCache;

    void normalizeCharacterPosition(int charId);
    SDL_Texture* compositeCharacter(const CharacterState& state);
    CachedTexture loadTextureCached(const std::string& path, GyuImage* decoded = nullptr);
    CachedTexture loadFaceTextureMasked(const std::string& fPath, const std::string& bPath, GyuImage& bodyImg, GyuImage& faceImg, int fCount, int fX, int fY, int preparedWidth, int preparedHeight);
    std::string findBodyPath(int charId, int poseId);
    std::string findFacePath(int charId, int poseId);
};

} // namespace OpenEXhibit
