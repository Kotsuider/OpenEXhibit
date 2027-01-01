#pragma once
#include "scene.h"
#include "rld_script.h"
#include "game_state.h"
#include "ui_layer_manager.h"
#include "character_manager.h"
#include "delta_animation.h"
#include "camera.h"
#include "handycam.h"
#include "audio_manager.h"
#include "config_modal.h"
#include "save_load_menu.h"
#include "original_save_metadata.h"
#include "original_save_snapshot.h"
#include "quick_scene_state.h"
#include "textbox_ui.h"
#include "video_player.h"
#include <SDL.h>
#include <SDL_ttf.h>
#include <string>
#include <vector>
#include <map>
#include <memory>

namespace OpenEXhibit {

class Engine;

class ScriptVM : public IScene {
public:
    explicit ScriptVM(const std::string& initialScript = "rld/title.rld");
    ~ScriptVM() override;

    bool init(Engine* engine) override;
    void handleEvent(const SDL_Event& ev) override;
    void update(float deltaMs) override;
    void render(SDL_Renderer* renderer) override;
    void shutdown() override;

    bool loadScript(const std::string& scriptName);
    void quickSave(int slot = 1);
    void quickLoad(int slot = 1);

private:
    friend struct ScriptVMGuiChecks;
    void finishQuestion(int answer);
#ifdef OPENEXHIBIT_DEBUG_BRIDGE
    friend class DebugBridge;
    bool m_debugClock{},m_debugHit{};
    Uint32 m_debugTime{};
    size_t m_debugStop{size_t(-1)};
    std::string m_debugScript;
    Uint32 scriptTicks() const {return m_debugClock?m_debugTime:SDL_GetTicks();}
#else
    Uint32 scriptTicks() const {return SDL_GetTicks();}
#endif
    struct KeyBinding { SDL_Keycode key; int action,value; };
    std::vector<KeyBinding> m_keyBindings;
    std::array<int32_t,22> m_debugDefinition{};
    bool handleDefinedKey(const SDL_Event& ev);
    enum class DialogPurpose { Quit,Title,Script };
    struct SceneExit {
        bool active{},committed{};
        uint32_t duration{},total{},elapsed{},flags{},effects{};
        bool extended{};
        int color{},layer{-1},closeUp{-1};
    } m_sceneExit;
    void beginSceneExit(const RldOpcode& op);
    bool updateSceneExit(uint32_t deltaMs,bool finish);
    int m_sceneOffsetX{},m_sceneOffsetY{};
    GyuImage m_sceneBackupPixels;
    bool captureSceneBackup(bool pictureOnly=false);
    bool m_capturingPicture{false};
    int storeGeneratedImage(GyuImage image);
    GyuImage displayedBackground();
    void freezeBackground();
    void finishHandycam();
    uint32_t m_handycamHistoryElapsed{0};
    GyuImage m_handycamHistory;
    std::shared_ptr<SDL_Texture> m_handycamTexture;
    SDL_Rect m_handycamLastRect{-1,-1,-1,-1};
    DialogPurpose m_dialogPurpose{DialogPurpose::Quit};
    int m_dialogResultRegister{-1};
    void openScriptDialog(int id,int resultRegister,int x=-12345,int y=-12345);
    struct LayerDraw {
        int destination{-1},sourceLayer{-1},mode{1},value{255},flags{};
        uint64_t destinationGeneration{},sourceGeneration{};
        uint32_t duration{},elapsed{};
        SDL_Rect destinationRect{},sourceRect{};
        GyuImage source,mask,screenInitial,screenTarget;
        int screenImage{-1},maskX{},maskY{};
        bool active{false},initialized{false},tileMask{false};
        uint8_t previousThreshold{};
    } m_layerDraw;
    bool startLayerDraw(const RldOpcode& op);
    bool startScreenLayerDraw(const RldOpcode& op);
    bool updateLayerDraw(uint32_t deltaMs,bool finish);

    enum class VmState {
        Running,
        WaitingDelay,
        WaitingDialogue,
        WaitingMenu,
        WaitingQuestion,
        WaitingConfig,
        WaitingUserDialog,
        WaitingVideo,
        WaitingLayerTween,
        WaitingAudioFade,
        WaitingLayerFade,
        WaitingLayerDraw,
        WaitingSceneExit,
        WaitingDrawZoom,
        WaitingBackgroundDraw,
        WaitingDelta,
        WaitingDeltaFade,
        WaitingDeltaPause,
        WaitingDeltaSequence,
        WaitingHandycam,
        WaitingGallery,
        WaitingSoundEnd,
        Halted
    };

    struct DialogueState {
        std::string speaker;
        std::string text;
        int voiceId{-1};
        bool textboxVisible{false};
        int textboxFadeMs{0};
        int clearTextRemainingMs{0},clearTextDurationMs{0};
        float currentAlpha{0.0f};
        std::string fullText;std::vector<std::string> pages;size_t page{0};
        std::vector<size_t> typewriterOffsets;
        size_t typewriterTotal{0};
        size_t autoCharacters{0};
        float typewriterChars{0.0f};
        bool typewriterComplete{false};
    };

    struct LocationBadge {
        std::string text;
        uint32_t totalDurationMs{3500};
        uint32_t elapsedMs{3500};
        bool active{false};

        void show(const std::string& str, uint32_t dur = 3500);
        void update(uint32_t deltaMs);
        float getAlpha() const;
    };

    struct BgTransition {
        bool active{false};
        int prevBgId{0};
        SDL_Rect prevSrcRect{0, 0, 0, 0};
        int targetBgId{0};
        SDL_Rect targetSrcRect{0, 0, 0, 0};
        uint32_t durationMs{0};
        uint32_t elapsedMs{0};

        int mode{0}; // 0 = default crossfade/rule, 31 = horizontal slide (presentation style)
        int value{0},canvasW{800},canvasH{600};
        SDL_Rect region{};
        int maskId{0};
        bool hasMask{false};
        std::vector<uint8_t> maskPixels;
        std::vector<uint32_t> prevPixels;
        std::vector<uint32_t> targetPixels;
        SDL_Texture* streamingTex{nullptr};

        void start(int fromBg, const SDL_Rect& fromRect, int toBg, const SDL_Rect& toRect, uint32_t dur, int mId = 0, int transMode = 0);
        void update(uint32_t deltaMs);
        float getProgress() const;
        void cleanup();
    };

    struct Fader {
        enum class State { None, FadeIn, FadeOut } state{State::None};
        uint32_t durationMs{0};
        uint32_t elapsedMs{0};
        SDL_Color color{0,0,0,255};

        void startFadeIn(uint32_t dur = 800);
        void startFadeOut(uint32_t dur = 1500);
        void update(uint32_t deltaMs);
        bool isComplete() const;
        float getBlackAlpha() const;
    };

    std::string resolvePath(const std::string& relPath) const;
    SDL_Texture* getBgTexture(int id, SDL_Renderer* renderer);
    void scanLabels();
    void prefetchNextPose();
    void stepInstruction();
    void executeControlOpcode(const RldOpcode& op);
    void setDialoguePages(const std::string& text,size_t page=0,bool showAll=false);
    void advanceDialogue();
    void clearDialogueText(){m_dialogue.text.clear();m_dialogue.fullText.clear();m_dialogue.pages.clear();m_dialogue.page=0;}
    void executeTextOpcode(const RldOpcode& op);
    void executeSystemOpcode(const RldOpcode& op);
    void executeCharactersOpcode(const RldOpcode& op);
    void executeAudioOpcode(const RldOpcode& op);
    void executeGraphicsOpcode(const RldOpcode& op);
    void executeGuiOpcode(const RldOpcode& op);
    void executeVideoOpcode(const RldOpcode& op);
    void executeAnimationOpcode(const RldOpcode& op);
    void finishDelay();
    void openConfigMenu(bool fromScript);
    bool updateModal(float deltaMs);
    bool handleModalEvent(const SDL_Event& event);
    void finishClosedModals();
    void resumeWait(VmState expected);
    bool openSaveLoadMenu(SaveLoadMode mode, int resultRegister = -1,
                          int x = -12345, int y = -12345);
    void refreshSaveMetadata();
    SaveLoadMenu::Slot originalSaveSlot(SaveLoadMode mode, int page, int row) const;
    void captureOriginalCheckpoint();
    bool buildOriginalSnapshot(int restoreBlock, OriginalSaveSnapshot& saved, std::string& error);
    bool saveOriginalAutoSlot(const std::string* memo, std::string& error);
    int messageReadRegister(int message) const;
    void flushMessageReads();
    bool m_messageWasRead{false};
    bool m_movieExclusive{false};
    int m_currentVoiceCharacter{-1};
    std::map<int,uint32_t> m_newReadBits;
    bool loadOriginalSlot(OriginalSaveKind kind,int slot,std::string& error);
    bool saveOrdinarySlot(int slot,std::string& error);
    bool saveOriginalSlot(int slot,std::string& error);
    bool saveEnhancedSlot(int slot,std::string& error);
    bool loadEnhancedSlot(int slot,std::string& error);
    void handleOrdinarySlot(SaveLoadMode mode,int page,int row,bool editMemo);
    bool editSaveMemo(SaveLoadMode mode,int page,int row,const std::string& text,std::string& error);
    std::string enhancedSaveFolder() const;
    void persistSaveSelection(int slot,bool enhanced);
    std::string getNextScriptPath(const std::string& currentPath) const;

    Engine* m_engine{nullptr};
    GameState m_gameState;
    UILayerManager m_uiLayerMgr;
    CharacterManager m_charMgr;
    Camera m_camera;
    Camera m_clipView;
    int m_clipLayer{256};
    std::shared_ptr<SDL_Texture> m_clipTarget,m_clipScratch;
    struct ClipMask { int first{},last{}; GyuImage image; std::string path; int flags{}; };
    std::map<int,ClipMask> m_clipMasks;
    bool renderClippedLayer(SDL_Renderer*,const UILayer&,int,int);
    void setClipView(const RldOpcode& op,bool restoring);
    void applySceneFilter(const RldOpcode& op,bool restoring);
    void restoreSceneFilters();
    int clipSlotFor(const UILayer& layer) const;
    void removeClipMask(int slot);
    SceneFilters captureFilters() const;
    using ClipMasks=std::map<int,ClipMask>;
    ClipMasks stageMasks(const SceneFilters& filters) const;
    void applyFilters(const SceneFilters& filters,bool native,ClipMasks masks);

    RldScript m_script;
    std::string m_currentScriptPath;
    size_t m_ip{0};
    std::vector<size_t> m_callstack;
    std::vector<int32_t> m_callBlockCounters;
    int32_t m_scriptBlockCounter{0};
    std::map<int, size_t> m_labels;

    VmState m_vmState{VmState::Running};
    int m_waitTimerMs{0};
    struct ScriptTimer {
        bool active{}, interruptible{}, waiting{};
        Uint32 started{},deadline{};
        std::string target;
    } m_scriptTimer;
    std::array<std::string,5> m_systemTargets{};
    bool m_deferredLoad{},m_pendingAuto{};
    int m_pendingSlot{-1};
    void drawSystemStrip(const std::vector<std::string>& fields);
    bool m_blockingScriptWait{false};
    int m_waitingLayerId{-1};
    int m_waitingAudioGroup{-1};
    int m_waitingFadeSlot{-1};
    int m_waitingDeltaSlot{-1};
    uint32_t m_waitingDeltaFade{0};
    int m_syncDeltaPhase{0},m_syncDeltaSlot{-1},m_syncDeltaFade{-1};
    void ensureDeltaSurface(int layer,int x,int y,int minimumW,int minimumH,const DeltaAnimation& animation);
    bool renderDeltaSurface(SDL_Renderer*,const UILayer&,int,int);
    void exitDeltaAnimation(int slot, uint32_t fade);
    int m_deltaSequenceSlot{-1},m_deltaSequenceFrom{-1},m_deltaSequenceTo{-1};
    bool m_deltaSequenceRequested{false};
    void beginDeltaSequenceTransition(int slot,int from,int to);
    void updateDeltaSequenceTransition(bool skip);
    void prepareDeltaSequence(int slot,const std::vector<int>& args,size_t first,bool append,bool deduplicate);
    bool advanceDeltaSequence(int slot);
    bool m_waitingFadeRenderLast{false};
    int m_waitingSoundSlot{0};
    bool m_waitingSoundVoice{false},m_waitingVoiceFade{false};
    int m_menuTargetReg{1300};
    int m_menuTimeout{-1};
    Uint32 m_menuStarted{};
    void finishMenu(int result);

    // Visual assets
    int m_currentBgId{-1};
    std::map<int, SDL_Texture*> m_bgCache;
    std::map<int, GyuImage> m_bgImageCache;
    GyuImage getBgImage(int id);
    TTF_Font* m_font{nullptr};
    TTF_Font* m_dialogueFont{nullptr};
    TTF_Font* m_historyFont{nullptr};
    TTF_Font* m_jpFont{nullptr};
    TextboxUI m_textboxUI;
    uint32_t m_autoTimerMs{0};
    uint32_t m_skipTimerMs{0};

    // Subsystems
    DialogueState m_dialogue;
    LocationBadge m_locationBadge;
    std::string m_lastShownLocation;
    BgTransition m_bgTransition;
    Fader m_fader;
    Handycam m_handycam;
    struct GalleryViewer { bool active{false};std::vector<int> images;size_t index{0}; } m_galleryViewer;
    bool openGalleryViewer(const std::string& list);
    void handleGalleryEvent(const SDL_Event& event);
    void renderGalleryViewer(SDL_Renderer* renderer);
    void executeHandycam(int opcode,int version,const std::string& csv);
    void renderHandycam(SDL_Renderer* renderer,const SDL_Rect& destination);

    struct QueuedDelta {
        int animId{-1};
        std::unique_ptr<DeltaAnimation> anim;
    };
    struct AnimSlot {
        int animId{0};
        int layerId{0};
        int x{0}, y{0};
        bool started{true};
        int streamTag{0},tailTag{-1};
        std::vector<QueuedDelta> queue;
        std::unique_ptr<DeltaAnimation> anim;
    };
    std::map<int, AnimSlot> m_animations;
    std::map<int, AnimSlot> stageQuickAnimations(const QuickSceneState& state);

    std::vector<PreparedCharacterMove> m_preparedCharacterMoves;
    struct CharacterEnterBatch {
        bool active{false};size_t next{0};
        std::vector<int> fields,ids,coverage;
    } m_characterEnterBatch;
    void bakeCharactersToBackground(const std::vector<int>& ids);

    struct DrawZoomSequence {
        bool active{false},planeStarted{false},soundLeaving{false};
        int stage{0},background{-1},plane{-1},color{0},outCurve{0},inCurve{0},releaseFlags{0};
        int outSound{-1},outLeft{256},outRight{256},outLeave{0};
        int inSound{-1},inLeft{256},inRight{256},inLeave{0};
        int outBlur{0},inBlur{0};
        uint32_t elapsed{0},outgoingMs{0},incomingMs{0},blurElapsed{0};
        uint64_t planeGeneration{0};
        CameraRect incomingStart,incomingEnd;
        GyuImage outgoingPicture;
        std::map<int,uint64_t> capturedLayers;
        SDL_Rect lastRect{-1,-1,-1,-1};
        std::vector<uint32_t> previousFrame;
        std::shared_ptr<SDL_Texture> texture;
    } m_drawZoom;
    void beginDrawZoom(const RldOpcode&);
    bool updateDrawZoom(uint32_t,bool finish=false);
    bool renderDrawZoom(SDL_Renderer*,const SDL_Rect&);


    struct StillWork {
        bool active{false};
        int background{-1};
        Camera camera;
        std::vector<int> layers;
    } m_stillWork;
    std::set<int> m_stillTextureIds;
    std::map<int,NativeBackgroundInfo> m_nativeBackgrounds;
    int m_nextStillTextureId{0x70000000};
    bool composeStill(const std::vector<int32_t>& layers,bool reversible);
    void leaveStill(bool restore,uint32_t duration,int mode);
    void pruneStillTextures();
    QuickSceneState captureQuickScene() const;
    void restoreQuickScene(const QuickSceneState& saved);
    bool hasStillState() const {
        if(m_stillWork.active||m_stillTextureIds.count(m_currentBgId))return true;
        for(const auto& p:m_uiLayerMgr.layers())if(p.second.stillHidden)return true;
        for(const auto& p:m_charMgr.getActiveCharacters())if(p.second.stillHidden)return true;
        return false;
    }
    SDL_Texture* m_sceneSnapshot{nullptr};
    bool m_sceneSnapshotPending{false};
    bool m_sceneLayersPendingClear{false};
    std::map<int,uint64_t> m_retiredSceneLayers;
    void finishSceneLayerRetirement();
    void resetTransientSceneForLoad();

    bool m_waitingTweenBySlot{false};
    int m_quickLoadPhase{0};
    int m_pendingQuickLoadSlot{1};
    bool m_applyingQuickLoad{false};
    int m_questionResultRegister{-1};
    ConfigModal m_configModal;
    SaveLoadMenu m_saveLoadMenu;
    OriginalSaveMetadata m_originalSaves;
    OriginalSaveDatabase m_enhancedDb;
    int m_enhancedLastSlot{-1};
    OriginalSaveSnapshot m_originalCheckpoint;
    bool m_originalCheckpointValid{false};
    int m_originalBlockId{0};
    int m_pendingMessageStyle{-1};
    int m_messageStyleCloseMs{0};
    int m_saveLoadResultRegister{-1};
    VideoPlayer m_videoPlayer;

    struct BootWaitScreen {
        bool active{false};
        SDL_Texture* texture{nullptr};
        int x{0};
        int y{346};
        int w{800};
        int h{58};
        int timerMs{2000};
        int totalMs{2000};
    } m_bootWait;

    int m_introHeroineId{13};

    struct ScreenFlash {
        bool active{false};
        int timerMs{0};
        int totalMs{0};
        SDL_Color color{255, 255, 255, 255};
    } m_screenFlash;

    struct Panorama {
        struct Entry {
            int layer{-1},dx{0},dy{0},coverage{16},interval{1},x{0},y{0};
            uint64_t elapsed{0},generation{0};
            GyuImage source;
            std::shared_ptr<SDL_Texture> texture;
        };
        struct Slot { bool running{false},exiting{false};uint32_t remaining{0};std::vector<Entry> entries; };
        std::array<Slot,2> slots;
        bool active{false};
        bool present() const { for(const auto& s:slots)if(!s.entries.empty())return true;return false; }
        bool hasViewport() const { for(const auto& s:slots)if(s.running)for(const auto& e:s.entries)if(e.layer<0&&e.texture)return true;return false; }
        void render(SDL_Renderer*,int,int,int=0,int=0);
    } m_panorama;
    struct BackgroundWait {
        bool active{},flash{},swapped{},waitSound{},clearMessage{};
        uint32_t elapsed{},duration{},incoming{},flags{};
        RldOpcode replacement;
        SDL_Color color{255,255,255,255};
    } m_backgroundWait;
    bool updateBackgroundDraw(uint32_t,bool finish=false);
    void beginBackgroundDraw(const RldOpcode& op);
    void renderBackgroundTransition(SDL_Renderer*,const SDL_Rect&);
    void executeWeather(const RldOpcode& op);
    void updateWeather(uint32_t deltaMs,bool finish=false);
    void clearWeather(int slot,bool freeze=true);
    void clearWeather();

};

} // namespace OpenEXhibit
