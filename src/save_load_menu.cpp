#include "save_load_menu.h"
#include "engine_config.h"
#include "font_resolver.h"
#include "gyu_loader.h"
#include <algorithm>
#include <climits>
#include <iomanip>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>

namespace OpenEXhibit {
namespace {
std::vector<std::string> split(const std::string& input) {
    std::vector<std::string> result;
    size_t begin = 0;
    for (;;) {
        const auto end = input.find(',', begin);
        result.push_back(input.substr(begin, end == std::string::npos ? end : end - begin));
        if (end == std::string::npos) return result;
        begin = end + 1;
    }
}
int number(const std::string& input) {
    size_t end;
    const int result = std::stoi(input, &end);
    if (input.find_first_not_of(" \t\r\n", end) != std::string::npos)
        throw std::runtime_error("invalid integer: " + input);
    return result;
}
SDL_Color color(const std::string& input) {
    const auto value = std::stoul(input);
    return {Uint8(value & 255), Uint8((value >> 8) & 255), Uint8((value >> 16) & 255), 255};
}
bool missing(const std::string& path) { return path.empty() || path == "-1" || path == "*"; }
}

bool SaveLoadDefinition::parse(const RldOpcode& op, SaveLoadDefinition& output, std::string& error) {
    try {
        if ((op.op != 0x29 && op.op != 0x2A) || op.strs.size() != 1)
            throw std::runtime_error("expected a Save/Load definition with one string");
        if (op.parameterVersion > 1) throw std::runtime_error("unsupported definition version");
        const auto fields = split(op.strs[0]);
        if (fields.size() < (op.parameterVersion == 1 ? 57u : 48u))
            throw std::runtime_error("truncated definition");
        SaveLoadDefinition d;
        auto n = [&](size_t i) { return number(fields.at(i)); };
        auto image = [&](size_t i, bool button = false) {
            SaveLoadImage result{fields.at(i), n(i+1), n(i+2)};
            if (button) { result.dx = n(i+3); result.dy = n(i+4); }
            return result;
        };
        d.pages = n(0); d.rows = n(1);
        if (d.pages <= 0 || d.rows <= 0 || d.pages > 4096 || d.rows > 4096)
            throw std::runtime_error("invalid page/row count");
        for (int i = 0; i < 5; ++i) d.layers[i] = n(2+i);
        if (std::set<int>(d.layers.begin(), d.layers.end()).size() != 5)
            throw std::runtime_error("GUI layers must be distinct");
        d.background = image(7); d.pageLabels = image(10);
        d.memoLabels = image(13); d.marker = image(16);
        d.textArea = {n(19), n(20), n(21), n(22)};
        d.memoLength = n(23); d.memoArea = {n(24), n(25), n(26), n(27)};
        d.memoDx = n(28); d.memoDy = n(29);
        d.itemButton = image(30, true); d.pageButton = image(35, true);
        d.memoButton = image(40, true); d.exitButton = image(45);
        if (d.textArea.w <= 0 || d.textArea.h <= 0 || missing(d.background.path) ||
            missing(d.pageButton.path) || missing(d.exitButton.path))
            throw std::runtime_error("missing required GUI resource or text area");
        if (op.parameterVersion == 1) {
            d.fontName = fields[48]; d.fontFlags = std::stoul(fields[49]);
            // FontProperty +0x14 is line pitch; +0x18 is glyph height.
            // RetouchSystem::save passes +0x18 to the font constructor and
            // +0x14 to the print area's line spacing (not font width).
            d.fontWeight = n(50); d.lineHeight = n(51); d.fontHeight = n(52);
            if (d.fontHeight <= 0 || d.fontHeight > 512 || d.lineHeight <= 0)
                throw std::runtime_error("invalid font dimensions");
            d.textColor = color(fields[55]); d.shadowColor = color(fields[56]);
        }
        output = std::move(d);
        error.clear();
        return true;
    } catch (const std::exception& e) { error = e.what(); return false; }
}

SaveLoadMenu::~SaveLoadMenu() { shutdown(); }

bool SaveLoadMenu::init(SDL_Renderer* renderer, TTF_Font* fallbackFont, const std::string& defPath) {
    shutdown();
    m_renderer = renderer; m_fallbackFont = fallbackFont;
    RldScript script;
    if (!renderer || !script.loadFromFile(defPath)) return false;
    for (const auto& op : script.getOpcodes()) {
        if (op.op != 0x29 && op.op != 0x2A) continue;
        SaveLoadDefinition d;
        std::string error;
        if (!SaveLoadDefinition::parse(op, d, error)) {
            std::cerr << "[SaveLoadMenu] Invalid opcode " << op.op << ": " << error << '\n';
            continue;
        }
        m_definitions[op.op == 0x29 ? SaveLoadMode::Save : SaveLoadMode::Load] = std::move(d);
    }
    // cmdExHIBIT 36 (0x24): indexed page-position override for Load.
    for (const auto& op : script.getOpcodes()) {
        if (op.op != 0x0B || op.strs.empty()) continue;
        const auto f = split(op.strs[0]);
        try {
            if (number(f.at(0)) == 36 && f.size() >= 6) {
                auto found = m_definitions.find(SaveLoadMode::Load);
                if (found != m_definitions.end() && number(f[3]) >= 0 && number(f[3]) < found->second.pages)
                    found->second.pagePositions[number(f[3])] = {number(f[4]), number(f[5])};
            }
        } catch (const std::exception&) {
            std::cerr << "[SaveLoadMenu] Invalid page-position override\n";
        }
    }
    return !m_definitions.empty();
}

SaveLoadMenu::Image* SaveLoadMenu::image(const std::string& path) {
    if (missing(path)) return nullptr;
    const auto found = m_images.find(path);
    if (found != m_images.end()) return &found->second;
    GyuImage decoded;
    Image result;
    const auto resolved = EngineConfig::instance().resolvePath(path);
    if (!resolved.empty() && GyuLoader::loadFromFile(resolved, decoded)) {
        result = {GyuLoader::createTexture(m_renderer, decoded), decoded.width, decoded.height};
        if (result.texture) SDL_SetTextureBlendMode(result.texture, SDL_BLENDMODE_BLEND);
    }
    if (!result.texture) std::cerr << "[SaveLoadMenu] Missing texture: " << path << '\n';
    return &m_images.emplace(path, result).first->second;
}

bool SaveLoadMenu::open(SaveLoadMode mode, int lastSlot, int x, int y) {
    finishClose();
    const auto found = m_definitions.find(mode);
    if (found == m_definitions.end()) {
        std::cerr << "[SaveLoadMenu] No supported definition for requested menu\n";
        return false;
    }
    m_definition = &found->second; m_mode = mode;
    m_x = x == -12345 ? m_definition->background.x : x;
    m_y = y == -12345 ? m_definition->background.y : y;
    auto* bg = image(m_definition->background.path);
    auto* page = image(m_definition->pageButton.path);
    auto* exit = image(m_definition->exitButton.path);
    if (!bg || !bg->texture || !page || !page->texture || page->width % 3 ||
        !exit || !exit->texture || exit->width % 3) return false;
    if (m_font) TTF_CloseFont(m_font);
    m_font = nullptr;
    const auto& cfg = EngineConfig::instance();
    auto resolve = [&cfg](const std::string& p) { return cfg.resolvePath(p); };
    if (!cfg.fontPath.empty())
        m_font = FontResolver::openFontByName(cfg.fontPath, m_definition->fontHeight, resolve);
    if (!m_font && !m_definition->fontName.empty())
        m_font = FontResolver::openFontByName(m_definition->fontName, m_definition->fontHeight, resolve);
    if (m_font && m_definition->fontWeight >= 700) TTF_SetFontStyle(m_font, TTF_STYLE_BOLD);
    m_lastSlot = lastSlot;
    m_markerX=m_markerTargetX=m_definition->marker.x+(lastSlot>=0?lastSlot%m_definition->rows:0)*m_definition->itemButton.dx;
    m_markerY=m_markerTargetY=m_definition->marker.y+(lastSlot>=0?lastSlot%m_definition->rows:0)*m_definition->itemButton.dy;
    m_markerElapsed=150;
    m_page = lastSlot >= 0 && lastSlot / m_definition->rows < m_definition->pages
        ? lastSlot / m_definition->rows : 0;
    m_hover = m_pressed = m_focus = -1;
    m_active = true;m_closing=false;m_alpha=m_effectMode!=0&&m_showMs>0?0.0f:1.0f;
    rebuildButtons(); rebuildText();
    std::cout << "[SaveLoadMenu] Opened " << (mode == SaveLoadMode::Save ? "Save" : "Load")
              << ": " << m_definition->pages << " pages, " << m_definition->rows << " rows\n";
    return true;
}

SaveLoadMenu::Slot SaveLoadMenu::slot(int row) const {
    return m_reader ? m_reader(m_mode, m_page, row) : Slot{};
}

void SaveLoadMenu::rebuildButtons() {
    m_buttons.clear();
    const auto& d = *m_definition;
    auto add = [&](int id, const SaveLoadImage& spec, int row, int originX, int originY, bool enabled) {
        const auto* img = image(spec.path);
        if (!img || !img->texture || img->width % 3) return;
        m_buttons.push_back({id, {originX + spec.x + spec.dx*row, originY + spec.y + spec.dy*row,
                                img->width/((EngineConfig::instance().legacyRetouch && id>=d.rows && id<d.rows+d.pages)?6:3), img->height}, enabled});
    };
    for (int i = 0; i < d.rows; ++i) {
        const auto info = slot(i);
        add(i, d.itemButton, i, m_x, m_y,
            bool(m_action) && info.known && (m_mode == SaveLoadMode::Save || info.occupied));
        add(d.rows + d.pages + i, d.memoButton, i, m_x + d.memoLabels.x, m_y + d.memoLabels.y,
            bool(m_memoAction) && info.known && info.occupied);
    }
    for (int i = 0; i < d.pages; ++i) {
        SaveLoadImage spec = d.pageButton;
        if (const auto pos = d.pagePositions.find(i); pos != d.pagePositions.end()) {
            spec.x = pos->second.x; spec.y = pos->second.y; spec.dx = spec.dy = 0;
        }
        add(d.rows+i, spec, i, m_x, m_y, true);
    }
    add(2*d.rows+d.pages, d.exitButton, 0, m_x, m_y, true);
}

void SaveLoadMenu::clearText() {
    for (auto& text : m_text) if (text.texture) SDL_DestroyTexture(text.texture);
    m_text.clear();
}

void SaveLoadMenu::rebuildText() {
    clearText();
    TTF_Font* font = m_font ? m_font : m_fallbackFont;
    if (!font) return;
    for (int i = 0; i < m_definition->rows; ++i) {
        const auto info = slot(i);
        std::ostringstream line;
        // Original Load reserves its final page for autosaves, whose IDs restart
        // from zero. This is an engine rule, independent of Clear's page count.
        const int index = m_mode == SaveLoadMode::Load && m_page == m_definition->pages-1
            ? i : m_page*m_definition->rows+i;
        line << std::setfill('0') << std::setw(3) << index << " ";
        if (!info.known) line << "..."; // No backend: do not fabricate empty slots.
        else if (info.occupied) line << info.title;
        else line << "--/--/-- --:--:--";
        Image image;
        if (SDL_Surface* surface = TTF_RenderUTF8_Blended(font, line.str().c_str(), m_definition->textColor)) {
            image = {SDL_CreateTextureFromSurface(m_renderer, surface), surface->w, surface->h};
            SDL_FreeSurface(surface);
        }
        m_text.push_back(image);
    }
}

void SaveLoadMenu::changePage(int page) {
    const int next = std::clamp(page, 0, m_definition->pages-1);
    if (next == m_page) return;
    m_page = next; m_hover = m_pressed = -1;
    rebuildButtons(); rebuildText();
}

int SaveLoadMenu::hit(int x, int y) const {
    const SDL_Point point{x,y};
    for (auto it = m_buttons.rbegin(); it != m_buttons.rend(); ++it)
        if (it->enabled && SDL_PointInRect(&point, &it->rect)) return it->id;
    return -1;
}

void SaveLoadMenu::activate(int id) {
    const auto& d = *m_definition;
    if (id == 2*d.rows+d.pages) { close(); return; }
    if (id >= d.rows && id < d.rows+d.pages) { changePage(id-d.rows); return; }
    const bool memo = id >= d.rows+d.pages;
    const int row = memo ? id-d.rows-d.pages : id;
    if (row < 0 || row >= d.rows) return;
    const auto info = slot(row);
    if (!info.known || (memo && !info.occupied) ||
        (!memo && m_mode == SaveLoadMode::Load && !info.occupied)) return;
    if(memo&&m_memoAction){m_editRow=row;m_editText=info.memo;SDL_StartTextInput();return;}
    if(!m_action)return;
    m_action(m_mode, m_page, row, memo);
    if (m_active) { rebuildButtons(); rebuildText(); }
}

void SaveLoadMenu::handleEvent(const SDL_Event& event) {
    if(m_closing)return;
    if (!m_active) return;
    if(m_editRow>=0){
        if(event.type==SDL_TEXTINPUT){
            std::string candidate=m_editText+event.text.text;size_t count=0;
            for(unsigned char c:candidate)if((c&0xc0)!=0x80)++count;
            if(count<=size_t(m_definition->memoLength))m_editText=std::move(candidate);
        }else if(event.type==SDL_KEYDOWN){
            if(event.key.keysym.sym==SDLK_BACKSPACE&&!m_editText.empty()){
                size_t begin=m_editText.size()-1;while(begin>0&&(static_cast<unsigned char>(m_editText[begin])&0xc0)==0x80)--begin;m_editText.erase(begin);
            }else if(event.key.keysym.sym==SDLK_ESCAPE){m_editRow=-1;SDL_StopTextInput();}
            else if(event.key.keysym.sym==SDLK_RETURN||event.key.keysym.sym==SDLK_KP_ENTER){
                std::string error;
                if(m_memoAction(m_mode,m_page,m_editRow,m_editText,error)){m_editRow=-1;SDL_StopTextInput();rebuildButtons();rebuildText();}
                else SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"Комментарий",error.c_str(),nullptr);
            }
        }else if(event.type==SDL_MOUSEBUTTONDOWN){m_editRow=-1;SDL_StopTextInput();}
        return;
    }
    if(event.type==SDL_MOUSEBUTTONDOWN&&event.button.button==SDL_BUTTON_RIGHT){
        m_pressed=-1;
        close();
        return;
    }
    if (event.type == SDL_MOUSEMOTION) m_hover = hit(event.motion.x, event.motion.y);
    else if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT)
        m_pressed = hit(event.button.x, event.button.y);
    else if (event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_LEFT) {
        const int id = hit(event.button.x, event.button.y);
        const int pressed = m_pressed;
        m_pressed = -1;
        if (id >= 0 && id == pressed) activate(id);
    } else if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_FOCUS_LOST)
        m_pressed = -1;
    else if (event.type == SDL_KEYDOWN) {
        switch (event.key.keysym.sym) {
        case SDLK_ESCAPE: close(); break;
        case SDLK_LEFT: case SDLK_PAGEUP: changePage(m_page-1); break;
        case SDLK_RIGHT: case SDLK_PAGEDOWN: changePage(m_page+1); break;
        case SDLK_HOME: changePage(0); break;
        case SDLK_END: changePage(m_definition->pages-1); break;
        case SDLK_TAB: case SDLK_DOWN: case SDLK_UP: {
            std::vector<int> enabled;
            for (const auto& button : m_buttons) if (button.enabled) enabled.push_back(button.id);
            if (enabled.empty()) break;
            const auto found = std::find(enabled.begin(), enabled.end(), m_focus);
            const int delta = event.key.keysym.sym == SDLK_UP ||
                (event.key.keysym.sym == SDLK_TAB && (event.key.keysym.mod & KMOD_SHIFT)) ? -1 : 1;
            const int at = found == enabled.end() ? (delta > 0 ? -1 : 0) : int(found-enabled.begin());
            m_focus = enabled[(at+delta+int(enabled.size()))%enabled.size()];
            break;
        }
        case SDLK_RETURN: case SDLK_KP_ENTER: if (m_focus >= 0) activate(m_focus); break;
        default: break;
        }
    }
}

void SaveLoadMenu::draw(const SaveLoadImage& spec, int frame, int frames, int row) {
    auto* img = image(spec.path);
    if (!img || !img->texture || img->width % frames) return;
    SDL_Rect src{frame*(img->width/frames), 0, img->width/frames, img->height};
    SDL_Rect dst{m_x+spec.x+row*spec.dx, m_y+spec.y+row*spec.dy, src.w, src.h};
    SDL_SetTextureAlphaMod(img->texture,Uint8(m_alpha*255));
    SDL_RenderCopy(m_renderer, img->texture, &src, &dst);
}

void SaveLoadMenu::render(SDL_Renderer* renderer) {
    if (!m_active || renderer != m_renderer) return;
    const auto& d = *m_definition;
    std::array<int,5> order{0,1,2,3,4};
    std::stable_sort(order.begin(),order.end(),[&](int a,int b){return d.layers[a]<d.layers[b];});
    auto drawButton = [&](const Button& button) {
        const bool page = button.id >= d.rows && button.id < d.rows+d.pages;
        const bool memo = button.id >= d.rows+d.pages && button.id < 2*d.rows+d.pages;
        const auto& spec = page ? d.pageButton : memo ? d.memoButton :
            button.id == 2*d.rows+d.pages ? d.exitButton : d.itemButton;
        auto* img = image(spec.path);
        if (page && EngineConfig::instance().legacyRetouch) {
            const int n=button.id-d.rows+1;
            if (n>=1 && n<=8) img=image("res/g/sy/sl/page0"+std::to_string(n)+".gyu");
        }
        if (!img || !img->texture) return;
        int frame = button.enabled && (button.id == m_hover || button.id == m_focus) ? 1 : 0;
        if ((page && button.id-d.rows == m_page) ||
            (button.enabled && button.id == m_pressed)) frame = 2;
        if (memo) {
            const auto info = slot(button.id-d.rows-d.pages);
            if (!info.known || !info.occupied) frame = 2;
        }
        const bool pcPage=page && EngineConfig::instance().legacyRetouch;
        const int cell=img->width/(pcPage?6:3);
        if (pcPage && button.id-d.rows==m_page) frame=button.id==m_hover?4:3;
        SDL_Rect src{frame*cell,0,cell,img->height};
        SDL_SetTextureAlphaMod(img->texture,Uint8(m_alpha*255));
        SDL_RenderCopy(renderer, img->texture, &src, &button.rect);
    };
    for (int layer : order) {
        if (layer == 0) {
            auto bg = d.background; bg.x = bg.y = 0;
            draw(bg);
        } else if (layer == 1) draw(d.memoLabels);
        else if (layer == 3) draw(d.pageLabels);
        for (const auto& button : m_buttons) {
            const bool memo = button.id >= d.rows+d.pages && button.id < 2*d.rows+d.pages;
            if ((memo && layer == 1) || (!memo && layer == 0)) drawButton(button);
        }
        if (layer == 2) {
            SDL_Rect oldClip;
            const bool clipped = SDL_RenderIsClipEnabled(renderer);
            SDL_RenderGetClipRect(renderer, &oldClip);
            SDL_Rect clip{m_x+d.textArea.x,m_y+d.textArea.y,d.textArea.w,d.textArea.h};
            if (clipped) SDL_IntersectRect(&oldClip, &clip, &clip);
            SDL_RenderSetClipRect(renderer, &clip);
            for (size_t i = 0; i < m_text.size(); ++i) {
                const auto& text = m_text[i];
                SDL_Rect dst{m_x+d.textArea.x+int(i)*d.itemButton.dx,
                             m_y+d.textArea.y+int(i)*d.itemButton.dy,text.width,text.height};
                if (text.texture) {SDL_SetTextureAlphaMod(text.texture,Uint8(m_alpha*255));SDL_RenderCopy(renderer,text.texture,nullptr,&dst);}
            }
            SDL_RenderSetClipRect(renderer,clipped ? &oldClip : nullptr);
        }
        if (layer == 4 && m_lastSlot >= 0 && m_lastSlot/d.rows == m_page) {
            auto marker = d.marker;
            // updateSaveTargetMark uses absolute viewport coordinates after creation.
            marker.x=int(m_markerX)-m_x;marker.y=int(m_markerY)-m_y;
            draw(marker);
        }
    }
    if(m_editRow>=0){
        SDL_Rect rect{m_x+d.textArea.x+d.memoArea.x+m_editRow*d.memoDx,m_y+d.textArea.y+d.memoArea.y+m_editRow*d.memoDy,d.memoArea.w,d.memoArea.h};
        SDL_SetRenderDrawColor(renderer,12,18,70,255);SDL_RenderFillRect(renderer,&rect);
        SDL_SetRenderDrawColor(renderer,120,220,255,255);SDL_RenderDrawRect(renderer,&rect);
        auto* font=m_font?m_font:m_fallbackFont;
        if(font&&!m_editText.empty())if(auto* surface=TTF_RenderUTF8_Blended(font,m_editText.c_str(),d.textColor)){
            auto* texture=SDL_CreateTextureFromSurface(renderer,surface);SDL_Rect dst{rect.x,rect.y,std::min(rect.w,surface->w),std::min(rect.h,surface->h)};
            SDL_Rect src{0,0,dst.w,dst.h};SDL_RenderCopy(renderer,texture,&src,&dst);SDL_DestroyTexture(texture);SDL_FreeSurface(surface);
        }
    }
}

void SaveLoadMenu::close() {
    if(m_active&&m_effectMode!=0&&m_hideMs>0){
        if(m_editRow>=0){SDL_StopTextInput();m_editRow=-1;}
        m_closing=true;return;
    }
    finishClose();
}
void SaveLoadMenu::finishClose() {
    m_closing=false;
    if(m_editRow>=0){SDL_StopTextInput();m_editRow=-1;}
    m_active = false; m_hover = m_pressed = m_focus = -1;
    clearText(); m_buttons.clear();
}
void SaveLoadMenu::savedSlot(int slot) {
    if(!m_active)return;
    m_markerStartX=m_markerX;m_markerStartY=m_markerY;
    m_markerTargetX=float(m_definition->marker.x+(slot%m_definition->rows)*m_definition->itemButton.dx);
    m_markerTargetY=float(m_definition->marker.y+(slot%m_definition->rows)*m_definition->itemButton.dy);
    if(m_lastSlot<0||m_lastSlot/m_definition->rows!=m_page){m_markerStartX=m_markerTargetX;m_markerStartY=m_markerTargetY;}
    m_lastSlot=slot;m_markerElapsed=0;rebuildButtons();rebuildText();
}
void SaveLoadMenu::update(float deltaMs) {
    if(!m_active)return;
    const int duration=m_closing?m_hideMs:m_showMs;
    const float step=m_effectMode==0||duration<=0?1.0f:std::max(0.0f,deltaMs)/duration;
    m_alpha=std::clamp(m_alpha+(m_closing?-step:step),0.0f,1.0f);
    if(m_closing&&m_alpha<=0){finishClose();return;}
    if(m_markerElapsed>=150)return;
    m_markerElapsed=std::min(150.0f,m_markerElapsed+std::max(0.0f,deltaMs));
    const float t=m_markerElapsed/150.0f,p=t*t*(3-2*t);
    m_markerX=m_markerStartX+(m_markerTargetX-m_markerStartX)*p;
    m_markerY=m_markerStartY+(m_markerTargetY-m_markerStartY)*p;
}

void SaveLoadMenu::shutdown() {
    finishClose();
    if (m_font) TTF_CloseFont(m_font);
    m_font = nullptr;
    for (auto& item : m_images) if (item.second.texture) SDL_DestroyTexture(item.second.texture);
    m_images.clear(); m_definitions.clear(); m_definition = nullptr;
    m_renderer = nullptr; m_fallbackFont = nullptr;
}

} // namespace OpenEXhibit
