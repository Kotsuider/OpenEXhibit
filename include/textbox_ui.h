#pragma once

#include <SDL.h>
#include <SDL_ttf.h>
#include <string>
#include <vector>
#include <map>
#include <memory>
#include <cstdint>
#include <optional>
#include "audio_manager.h"
#include "game_state.h"

namespace OpenEXhibit {

struct TextboxStyle {
    int id{0};
    std::string platePath;
    SDL_Rect plateRect{8, 432, 792, 168};
    SDL_Rect textRect{32, 472, 664, 120};
    SDL_Rect speakerRect{32, 448, 504, 24};
    SDL_Color speakerColor{238, 255, 192, 255}; // 0x00C0FFEE (soft cream gold)
    SDL_Color textColor{255, 255, 255, 255};
    int fontSize{24};
    int lineHeight{36};
    int rubyOffset{0};
    bool suppressSpeaker{};
    int frameMode{1}; // 0=color, 1=image, 2=blank black frame
    SDL_Color frameColor{0,0,0,255};
    std::string fontName, speakerFontName;
    int speakerFontSize{24}, fontWeight{400}, speakerFontWeight{400};
    int speakerLineHeight{24};
    uint32_t fontFlags{0}, speakerFontFlags{0};
};

// History log (backlog) view layout — Op 0x2B DEFBACKLOG in def.rld.
// Authentic Clear values:
//   01_070.gyu,16,7,72,73,6,27,756,540,01_071.gyu,0,20,
//   10551200,16777215,15263976,15790320,MS PGothic,...,MS PGothic,...
//   plate 01_070.gyu (768x573) at (16,7); item area plate-relative (6,27),
//   756x540; select-item strip 01_071.gyu stepping (0,20); lineHeight 20.
struct BacklogStyle {
    std::string platePath{"res/g/sy/01/01_070.gyu"};
    int plateX{16};
    int plateY{7};
    int itemX{6};   // item area, plate-relative
    int itemY{27};
    int itemW{756};
    int itemH{540};
    std::string selItemPath{"res/g/sy/01/01_071.gyu"};
    int selDx{0};
    int selDy{20};
    int lineHeight{20};
    int nameColWidth{100};            // name surface width (charWidth*6+4)
    int entryHeight{80};              // 4 lines * lineHeight
    int entryStride{100};             // entryHeight + lineHeight (blank separator line)
    SDL_Color nameColor{160, 255, 160, 255};  // 0xA0FFA0 (green)
    SDL_Color textColor{255, 255, 255, 255};  // 0xFFFFFF (white)
    SDL_Color hiColor{70, 175, 253, 255};     // 01_071.gyu frame 1 (bright blue)
};

// Derived per-entry layout, computed from the font actually in use so that a
// fallback font larger than the spec's 20px line height can never overlap.
struct BacklogMetrics {
    int lineStep{20};  // vertical distance between text lines
    int entryH{80};    // entry content height (4 lines)
    int stride{100};   // entry slot height (content + separator line)
    int maxLines{4};   // message lines per entry
};

struct PopupMenuItem {
    int id{0};
    std::string texPath;
    int relX{0};
    int relY{0};
    int actionCode{0};
    SDL_Rect rect{0, 0, 80, 16};
    SDL_Texture* tex{nullptr};
    int frameCount{3};
    bool isHovered{false};
    bool isPressed{false};
    bool isDisabled{false};
};

struct PopupMenu {
    int ownerBtnId{0};
    std::string platePath;
    SDL_Rect plateRect{0, 0, 96, 96};
    SDL_Texture* plateTex{nullptr};

    std::string textOverlayPath;
    SDL_Point textOverlayRel{8, 8};
    SDL_Rect textOverlayRect{0, 0, 80, 80};
    SDL_Texture* textOverlayTex{nullptr};

    std::vector<PopupMenuItem> items;
};

enum class TextboxAction {
    None,
    AdvanceDialogue,
    ToggleAuto,
    ToggleSkip,
    HideTextbox,
    ShowTextbox,
    ReplayVoice,
    OpenBacklog, // Back button (action 32): open the history log menu
    OpenMenu,
    OpenSaveMenu,
    OpenLoadMenu,
    QuickSave,
    QuickLoad,
    QuickSaveSlot1,
    QuickSaveSlot2,
    QuickSaveSlot3,
    QuickLoadSlot1,
    QuickLoadSlot2,
    QuickLoadSlot3,
    QuickLoadLatest,
    ReturnTitle,
    QuitGame
};

inline TextboxAction mapActionCode(int code) {
    switch (code) {
        case 14: return TextboxAction::ToggleAuto;
        case 15: return TextboxAction::ToggleSkip;
        case 32: return TextboxAction::OpenBacklog; // button 7 (01_506/01_515): Back -> history log menu
        case 3:  return TextboxAction::OpenSaveMenu;
        case 7:  return TextboxAction::OpenLoadMenu;
        case 12: return TextboxAction::OpenMenu;
        case 4:  return TextboxAction::QuickSaveSlot1;
        case 5:  return TextboxAction::QuickSaveSlot2;
        case 6:  return TextboxAction::QuickSaveSlot3;
        case 8:  return TextboxAction::QuickLoadSlot1;
        case 9:  return TextboxAction::QuickLoadSlot2;
        case 10: return TextboxAction::QuickLoadSlot3;
        case 11: return TextboxAction::QuickLoadLatest;
        case 1:  return TextboxAction::ReturnTitle;
        case 2:  return TextboxAction::QuitGame;
        default: return TextboxAction::None;
    }
}

struct TextboxButton {
    int id{0};
    int actionCode{0};
    TextboxAction action{TextboxAction::None};
    std::string normalPath;
    std::string hoverPath;
    SDL_Rect rect{0, 0, 0, 0};
    SDL_Texture* normalTex{nullptr};
    SDL_Texture* hoverTex{nullptr};
    int frameCount{1};
    int currentFrame{0};
    float animTimerMs{0.0f};
    bool isHovered{false};
    bool isPressed{false};

    bool hasPopup{false};
    PopupMenu popup;
};

struct BacklogEntry {
    std::string speaker;
    std::string text;
    int voiceId{-1};
};

class TextboxUI {
public:
    TextboxUI();
    ~TextboxUI();

    bool init(SDL_Renderer* renderer, TTF_Font* font, TTF_Font* jpFont, AudioManager* audioMgr, GameState* gameState, const std::string& defRldPath = "", TTF_Font* historyFont = nullptr);
    void shutdown();
    void setHistoryFont(TTF_Font* hFont) { m_historyFont = hFont; }

    void update(float deltaMs);
    void render(SDL_Renderer* renderer, float alpha, const std::string& speaker, const std::string& visibleText, bool isWaitingInput = false, int offsetX = 0, int offsetY = 0, float contentAlpha = 1.0f);

    std::vector<std::string> paginateDialogue(const std::string& text);
    TextboxAction handleEvent(const SDL_Event& ev);

    bool isHidden() const { return m_hidden; }
    void setHidden(bool hidden) { m_hidden = hidden; }
    bool hasStyle(int id) const { return m_styles.find(id) != m_styles.end(); }
    int resolveStyleId(int requested) const;
    int selectStyle(int requested);
    int currentStyleId() const { return m_currentStyle.id; }
    bool inlineSpeaker() const {
        return !m_currentStyle.suppressSpeaker &&
               (m_currentStyle.speakerRect.w<=0 || m_currentStyle.speakerRect.h<=0);
    }
    // UxLocalCtrl enter/leave is reference-counted, separate from the frame.
    void setControlsView(bool show);
    void restoreControlsDepth(int depth);
    int controlsDepth() const { return m_controlsDepth; }
    bool areControlsVisible() const { return m_controlsDepth == 0 && (!m_pcControlPlate || m_currentStyle.id<2); }
    void finishControlsFade() { m_controlsOpacity = areControlsVisible() ? 1.0f : 0.0f; }

    // Backlog (history log) menu — opened with the Back button (action 32).
    // Layout comes from def.rld Op 0x2B; the newest entry sits at the bottom
    // and the mouse wheel scrolls back through older entries.
    bool isBacklogOpen() const { return m_backlogOpen || m_backlogOpacity > 0; }
    void openBacklog();
    void hideTextbox() { m_hidden=true; }
    void closeBacklog();
    bool isReviewingHistory() const { return m_historyOffset > 0; }

    bool isAutoMode() const { return m_autoMode; }
    void setAutoMode(bool autoOn) { m_autoMode = autoOn; }

    bool isSkipMode() const { return m_skipMode; }
    void setSkipMode(bool skipOn) { m_skipMode = skipOn; }

    bool isPopupOpen() const { return m_activePopup != nullptr; }
    void closePopup() { m_activePopup = nullptr; }
    void resetTransientViews() {
        m_activePopup=m_popupVisual=nullptr;
        m_popupOpacity=m_backlogOpacity=0;
        closeBacklog();
        m_historyOffset=0;
        m_autoMode=m_skipMode=false;
        m_quitConfirmationOpen=false; m_dialogueClickPressed=false;
        m_dialogStage=0;m_dialogResult.reset();m_dialogPendingResult.reset();
        closeQuestion();
    }

    void addBacklogEntry(const std::string& speaker, const std::string& text, int voiceId);
    void openQuestion(const std::vector<std::pair<int, std::string>>& options);
    int handleQuestionEvent(const SDL_Event& event);
    void renderQuestion(SDL_Renderer* renderer, const std::string& title);
    void setPreferredStyle(int id) { if(hasStyle(id))m_legacyPreferredStyle=id; }
    void closeQuestion();
    const std::vector<std::pair<int,std::string>>& questionOptions() const { return m_questionOptions; }
    void showQuickSaveNotice(int slot);
    void renderSaveNotice(SDL_Renderer* renderer);
    bool defineDialog(const std::string& csv);
    std::vector<std::string> dialogDefinitions() const;
    bool restoreDialogDefinitions(const std::vector<std::string>& definitions);
    bool openDialog(int id,int x=-12345,int y=-12345);
    bool openQuitConfirmation() { return openDialog(0); }
    void updateDialog(float deltaMs);
    std::optional<int> takeDialogResult();
    int dialogYesValue() const { return m_dialogYesValue; }
    bool isQuitConfirmationOpen() const { return m_quitConfirmationOpen; }
    int handleQuitConfirmation(const SDL_Event& event);
    void renderQuitConfirmation(SDL_Renderer* renderer);
    int confirmationSound() const { return m_confirmationSound; }
    void setVoiceId(int voiceId) { m_currentVoiceId = voiceId; }

private:
    int questionRowHeight(size_t index) const;
    std::string resolvePath(const std::string& relPath) const;
    void loadFromDefRld(const std::string& defRldPath);
    void setupDefaultLayout();
    TTF_Font* getFontForString(const std::string& str) const;
    TTF_Font* getStyleFont(const std::string& str, bool speaker);
    void createPromptCursorTexture(SDL_Renderer* renderer);
    void renderPromptCursor(SDL_Renderer* renderer, int x, int y, Uint8 alphaByte);
    bool isSlotAvailable(int actionCode) const;
    std::vector<std::string> getRenderedLines(TTF_Font* font, const std::string& text, int maxWidth) const;
    void renderBacklog(SDL_Renderer* renderer, float alpha);
    void handleBacklogEvent(const SDL_Event& event);
    TTF_Font* backlogFont() const;
    int backlogEntryAt(int x, int y) const;
    std::vector<std::string> wrapByChar(TTF_Font* font, const std::string& text,
                                        int maxWidth, int maxLines) const;

    SDL_Renderer* m_renderer{nullptr};
    TTF_Font* m_font{nullptr};
    TTF_Font* m_historyFont{nullptr};
    TTF_Font* m_jpFont{nullptr};
    AudioManager* m_audioMgr{nullptr};
    GameState* m_gameState{nullptr};

    TextboxStyle m_currentStyle;
    std::map<int, TextboxStyle> m_styles;
    SDL_Texture* m_pcControlPlate{};
    SDL_Texture* m_plateTexture{nullptr};
    std::map<std::string,TTF_Font*> m_styleFonts; // Owned, never mutate borrowed fonts.

    std::vector<TextboxButton> m_buttons;

    // Interactive states
    bool m_hidden{false};
    int m_controlsDepth{1}; // Original UxLocalCtrl starts hidden, awaiting enter.
    float m_controlsOpacity{0};
    int m_controlsFadeMs{0};
    bool m_autoMode{false};
    bool m_skipMode{false};
    int m_currentVoiceId{-1};
    std::vector<std::pair<int, std::string>> m_questionOptions;
    int m_legacyPreferredStyle{1};
    int m_questionHover{0};
    SDL_Texture* m_questionParts[3]{};
    SDL_Texture* m_questionRows[3]{};
    bool m_quickMasked{};
    SDL_Texture* m_questionQuick{};
    bool m_questionQuickDown{};
    bool m_questionQuickHover{};
    TTF_Font* m_questionFonts[2]{};
    int m_questionPressed{-1};
    std::string m_questionPlatePath, m_questionItemPath;
    SDL_Texture* m_questionPlate{nullptr};
    SDL_Texture* m_questionItem{nullptr};
    int m_questionX{370}, m_questionY{328}, m_questionItemX{7}, m_questionItemY{20};
    int m_questionItemWidth{408}, m_questionLineHeight{20};
    struct ConfirmImage { std::string path; SDL_Texture* texture{}; SDL_Rect rect{}; bool inheritsParentMask{false}; int result{}; };
    struct DialogDefinition {
        int id{},openSound{-1},closeSound{-1},backgroundLayer{},selectLayer{};
        SDL_Rect background{},selection{};
        std::string backgroundPath,selectionPath,csv;
        std::vector<ConfirmImage> items;
    };
    std::map<int,DialogDefinition> m_dialogDefinitions;
    ConfirmImage m_dialogSelect;
    bool m_dialogWaitSound{false};
    int m_dialogStage{},m_dialogYesValue{},m_dialogCloseSound{-1};
    float m_dialogOpacity{},m_dialogFadeMs{};
    std::optional<int> m_dialogResult,m_dialogPendingResult;
    void closeDialogWithResult(int result);
    ConfirmImage m_quitPlate;
    std::vector<ConfirmImage> m_quitButtons;
    int m_quitHover{-1}, m_quitPressed{-1};
    bool m_quitConfirmationOpen{false}, m_dialogueClickPressed{false};
    int m_confirmationSound{-1};
    std::string m_noticeBasePath;
    int m_noticeX{0}, m_noticeY{0};
    SDL_Texture* m_saveNoticeTexture{nullptr};
    float m_saveNoticeMs{0};

    // Prompt cursor
    TTF_Font* m_symbols{};
    TTF_Font* m_historySymbols{};
    bool m_cursorSheet{};
    SDL_Texture* m_promptCursorTex{nullptr};
    float m_promptCursorTimerMs{0.0f};

    // Active popup context menu
    PopupMenu* m_activePopup{nullptr};
    PopupMenu* m_popupVisual{nullptr};
    float m_popupOpacity{0},m_backlogOpacity{0};

    // Backlog subsystem (history data + Op 0x2B log view)
    std::vector<BacklogEntry> m_backlog;
    BacklogStyle m_backlogStyle;
    SDL_Texture* m_backlogPlateTex{nullptr};
    SDL_Texture* m_backlogSelTex{nullptr}; // 6-frame strip; frame 1 = highlight bar
    bool m_backlogOpen{false};
    int m_historyOffset{0};
    int m_backlogScroll{0};  // entries scrolled back from the newest (0 = present)
    int m_backlogHover{-1};  // hovered entry index (-1 = none)
    struct BacklogTouch {
        int startY;
        int startScroll;
        bool dragged{false};
    };
    std::optional<BacklogTouch> m_backlogTouch;
};

} // namespace OpenEXhibit
