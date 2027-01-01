#pragma once
#include <SDL.h>
#include <SDL_ttf.h>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "audio_manager.h"
#include "game_state.h"
namespace OpenEXhibit {
class ConfigModal {
public:
    ConfigModal() = default;
    ~ConfigModal();
    bool init(SDL_Renderer*, TTF_Font*, AudioManager*, GameState*);
    void shutdown();
    void open();
    void close();
    bool isOpen() const { return m_active; }
    void handleEvent(const SDL_Event&);
    void update(float);
    void render(SDL_Renderer*);
private:
    struct Image { SDL_Texture* texture{}; SDL_Rect rect{}; };
    struct Control {
        Image image, pin;
        int page{}, item{}, reg{-1}, mask{-1}, shift{}, minimum{}, maximum{1}, step{1}, value{}, frames{6};
        int voice{-1}, sample{-1}, group{-1}, choice{}, flag{-1};
        bool slider{}, inverse{}, fullscreen{}, preview{};
        std::vector<int> voices;
    };
    Image readImage(const std::vector<std::string>&,size_t,int,int,bool key=false);
    void parse(const std::string&,int);
    void readSlider(const std::vector<std::string>&,size_t,int,int,int,int,int);
    void readToggle(const std::vector<std::string>&,size_t,int,int,int,int,int,int,int=-1);
    int readValue(const Control&) const;
    void writeValue(Control&,int);
    void setRegister(int,int);
    void sync();
    void save();
    void click(Control&);
    void stopPreview(int group);
    void drag(Control&,int);
    TTF_Font* m_simpleFont{}; // borrowed
    void renderSimple(SDL_Renderer*);
    SDL_Renderer* m_renderer{};
    AudioManager* m_audio{};
    GameState* m_state{};
    std::map<std::string,SDL_Texture*> m_textures;
    std::vector<Control> m_controls;
    std::vector<Image> m_pages;
    Image m_side,m_labels,m_tab,m_exit,m_background;
    std::vector<SDL_Rect> m_tabs;
    std::vector<Image> m_tabImages;
    std::set<int> m_dirty;
    std::set<int> m_activePreviews;
    int m_tabCount{},m_stepX{},m_stepY{},m_currentTab{},m_drag{-1},m_hover{-1};
    bool m_closing{};
    float m_alpha{1};
    bool m_active{},m_valid{},m_previewMusic{},m_previewVoice{};
    std::array<int32_t,12> m_previousSound{};
};
}
