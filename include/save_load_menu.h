#pragma once

#include "rld_script.h"
#include <SDL.h>
#include <SDL_ttf.h>
#include <array>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace OpenEXhibit {

enum class SaveLoadMode { Save, Load };

struct SaveLoadImage {
    std::string path;
    int x{0}, y{0}, dx{0}, dy{0};
};

struct SaveLoadDefinition {
    int pages{0}, rows{0};
    std::array<int, 5> layers{};
    SaveLoadImage background, pageLabels, memoLabels, marker;
    SDL_Rect textArea{};
    int memoLength{0};
    SDL_Rect memoArea{};
    int memoDx{0}, memoDy{0};
    SaveLoadImage itemButton, pageButton, memoButton, exitButton;
    std::string fontName;
    int lineHeight{20}, fontHeight{16}, fontWeight{400};
    unsigned fontFlags{256};
    SDL_Color textColor{255,255,255,255}, shadowColor{0,0,0,255};
    std::map<int, SDL_Point> pagePositions;

    // Reject malformed/unknown layouts instead of substituting Clear's GUI.
    static bool parse(const RldOpcode& op, SaveLoadDefinition& output, std::string& error);
};

class SaveLoadMenu {
public:
    struct Slot {
        // Unknown metadata must not be presented as an empty original slot.
        bool known{false}, occupied{false};
        std::string title;
        std::string memo;
    };
    using SlotReader = std::function<Slot(SaveLoadMode, int page, int row)>;
    using SlotAction = std::function<void(SaveLoadMode, int page, int row, bool editMemo)>;
    using MemoAction = std::function<bool(SaveLoadMode,int page,int row,const std::string&,std::string&)>;

    ~SaveLoadMenu();
    bool init(SDL_Renderer* renderer, TTF_Font* fallbackFont, const std::string& defPath);
    bool open(SaveLoadMode mode, int lastSlot = -1, int x = -12345, int y = -12345);
    void close();
    void configureEffects(int mode,int show,int hide) { m_effectMode=mode; m_showMs=show; m_hideMs=hide; }
    bool isOpen() const { return m_active; }
    int page() const { return m_page; }
    int pageCount() const { return m_definition ? m_definition->pages : 0; }
    int rowCount() const { return m_definition ? m_definition->rows : 0; }
    int memoLimit() const { return m_definition ? m_definition->memoLength : 0; }
    void setSlotReader(SlotReader reader) { m_reader = std::move(reader); }
    void setSlotAction(SlotAction action) { m_action = std::move(action); }
    void setMemoAction(MemoAction action) { m_memoAction=std::move(action); }
    void handleEvent(const SDL_Event& event);
    void update(float deltaMs);
    void savedSlot(int slot);
    void render(SDL_Renderer* renderer);
    void shutdown();

private:
    struct Image { SDL_Texture* texture{nullptr}; int width{0}, height{0}; };
    struct Button { int id; SDL_Rect rect; bool enabled; };
    Image* image(const std::string& path);
    void draw(const SaveLoadImage& spec, int frame = 0, int frames = 1, int row = 0);
    void rebuildButtons();
    void changePage(int page);
    int hit(int x, int y) const;
    void activate(int id);
    void clearText();
    void finishClose();
    void rebuildText();
    Slot slot(int row) const;

    SDL_Renderer* m_renderer{nullptr};
    TTF_Font* m_fallbackFont{nullptr};
    TTF_Font* m_font{nullptr}; // Owned, unlike fallbackFont
    std::map<std::string, Image> m_images;
    std::map<SaveLoadMode, SaveLoadDefinition> m_definitions;
    SaveLoadDefinition* m_definition{nullptr};
    SaveLoadMode m_mode{SaveLoadMode::Save};
    bool m_active{false},m_closing{false};
    int m_effectMode{0},m_showMs{0},m_hideMs{0};
    float m_alpha{1};
    int m_x{0}, m_y{0}, m_page{0}, m_lastSlot{-1};
    int m_hover{-1}, m_pressed{-1}, m_focus{-1};
    std::vector<Button> m_buttons;
    std::vector<Image> m_text;
    SlotReader m_reader;
    SlotAction m_action;
    MemoAction m_memoAction;
    int m_editRow{-1};
    std::string m_editText;
    float m_markerX{0},m_markerY{0},m_markerStartX{0},m_markerStartY{0},m_markerTargetX{0},m_markerTargetY{0},m_markerElapsed{150};
};

} // namespace OpenEXhibit
