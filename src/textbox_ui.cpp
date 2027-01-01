#include "ui_compositing.h"
#include "textbox_ui.h"
#include "text_line_layout.h"
#include "engine_config.h"
#include "gyu_loader.h"
#include "rld_script.h"
#include "font_resolver.h"
#include <iostream>
#include <filesystem>
#include <sstream>
#include <algorithm>
#include <cstring>
#include <cmath>
#include <limits>

namespace fs = std::filesystem;

namespace OpenEXhibit {

namespace {
struct MessageClip {
    SDL_Renderer* renderer;
    SDL_Rect previous{};
    bool enabled;
    MessageClip(SDL_Renderer* r,SDL_Rect area):renderer(r),enabled(SDL_RenderIsClipEnabled(r)==SDL_TRUE) {
        SDL_RenderGetClipRect(r,&previous);
        if(enabled){SDL_Rect combined{};SDL_IntersectRect(&previous,&area,&combined);area=combined;}
        SDL_RenderSetClipRect(r,&area);
    }
    ~MessageClip(){SDL_RenderSetClipRect(renderer,enabled?&previous:nullptr);}
};

int wheelSteps(const SDL_MouseWheelEvent& wheel) {
    const int steps = std::clamp(wheel.y, -200, 200);
    return wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -steps : steps;
}
}

TextboxUI::TextboxUI() {
    setupDefaultLayout();
}

TextboxUI::~TextboxUI() {
    shutdown();
}

std::string TextboxUI::resolvePath(const std::string& relPath) const {
    return EngineConfig::instance().resolvePath(relPath);
}

TTF_Font* TextboxUI::getFontForString(const std::string& str) const {
    // If string has CJK multibyte sequences (3 bytes starting with >= 0xE0), prefer Japanese font if available
    for (size_t i = 0; i < str.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(str[i]);
        if (c >= 0xE0) {
            if (m_jpFont) return m_jpFont;
            break;
        }
    }
    return m_font ? m_font : m_jpFont;
}

int TextboxUI::resolveStyleId(int requested) const {
    if(requested<0 && EngineConfig::instance().legacyRetouch)requested=m_legacyPreferredStyle;
    if(requested<0)requested=m_gameState?(uint32_t(m_gameState->getR(14))&255):m_currentStyle.id;
    return hasStyle(requested)?requested:0;
}

int TextboxUI::selectStyle(int requested) {
    const int id=resolveStyleId(requested);
    auto found=m_styles.find(id);
    if(found==m_styles.end())return -1;
    auto style=found->second;
    SDL_Texture* plate=nullptr;
    if(style.frameMode==1&&!style.platePath.empty()&&style.platePath!="*") {
        GyuImage image;
        const auto path=resolvePath(style.platePath);
        if(path.empty()||!GyuLoader::loadFromFile(path,image))return -1;
        plate=GyuLoader::createTexture(m_renderer,image);
        if(!plate)return -1;
        SDL_SetTextureBlendMode(plate,SDL_BLENDMODE_BLEND);
        style.plateRect.w=image.width;style.plateRect.h=image.height;
    }
    if(m_plateTexture)SDL_DestroyTexture(m_plateTexture);
    m_plateTexture=plate;m_currentStyle=std::move(style);
    if(m_gameState && !EngineConfig::instance().legacyRetouch)m_gameState->setR(14,int32_t((uint32_t(m_gameState->getR(14))&0xffffff00u)|uint32_t(id)));
    std::cout<<"[TextboxUI] Message style "<<id<<'\n';
    return id;
}

TTF_Font* TextboxUI::getStyleFont(const std::string& text,bool speaker) {
    const auto& style=m_currentStyle;
    const auto& cfg=EngineConfig::instance();
    const int baseline=hasStyle(0)?std::max(1,m_styles.at(0).fontSize):24;
    const float scale=cfg.fontSize>0?float(cfg.fontSize)/baseline:1.0f;
    const int size=std::clamp(int(std::lround((speaker?style.speakerFontSize:style.fontSize)*scale)),4,256);
    const int weight=speaker?style.speakerFontWeight:style.fontWeight;
    const int line=std::max(1,int(std::lround((speaker?style.speakerLineHeight:style.lineHeight)*scale)));
    const std::string key=std::to_string(style.id)+(speaker?":name":":text");
    auto found=m_styleFonts.find(key);
    if(found==m_styleFonts.end()) {
        auto resolve=[this](const std::string& p){return resolvePath(p);};
        const auto& overrideName=cfg.dialogueFontPath.empty()?cfg.fontPath:cfg.dialogueFontPath;
        TTF_Font* font=nullptr;
        if(!overrideName.empty())font=FontResolver::openFontByName(overrideName,size,resolve);
        if(!font)font=FontResolver::openFontByName(speaker?style.speakerFontName:style.fontName,size,resolve);
        if(!font)font=FontResolver::openSystemJapaneseFont(size);
        if(font) {
            // One physical face is enough; weight is synthesized on our private
            // instance, never on fonts shared with Config/backlog/other styles.
            if(weight>=700)TTF_SetFontStyle(font,TTF_GetFontStyle(font)|TTF_STYLE_BOLD);
            // Line spacing is applied by our layout, not a platform-specific TTF setter.
        }
        found=m_styleFonts.emplace(key,font).first;
    }
    TTF_Font* font=found->second;
    if(!font)return getFontForString(text);
    // Only genuine CJK missing from the override selects the Japanese fallback.
    // A three-byte dash in Russian text must not switch the entire font.
    bool missingCjk=false;
    for(size_t i=0;i<text.size();) {
        const auto first=static_cast<unsigned char>(text[i++]);uint32_t cp=first;
        int more=first<128?0:(first&0xe0)==0xc0?1:(first&0xf0)==0xe0?2:(first&0xf8)==0xf0?3:0;
        if(more)cp=first&((1u<<(6-more))-1);
        while(more--&&i<text.size())cp=(cp<<6)|(static_cast<unsigned char>(text[i++])&63);
        if(((cp>=0x3000&&cp<=0x9fff)||(cp>=0xf900&&cp<=0xfaff))&&!TTF_GlyphIsProvided32(font,cp)){missingCjk=true;break;}
    }
    if(!missingCjk)return font;
    const auto fallbackKey=key+":cjk";
    auto fallback=m_styleFonts.find(fallbackKey);
    if(fallback==m_styleFonts.end()) {
        TTF_Font* jp=FontResolver::openSystemJapaneseFont(size);
        if(jp){if(weight>=700)TTF_SetFontStyle(jp,TTF_STYLE_BOLD);}
        fallback=m_styleFonts.emplace(fallbackKey,jp).first;
    }
    return fallback->second?fallback->second:font;
}

void TextboxUI::setupDefaultLayout() {
    // 1. Authentic Clear Textbox Style 0 (from def.rld Op 0x49)
    m_currentStyle.id = 0;
    m_currentStyle.platePath = "res/g/sy/01/01_500.gyu";
    m_currentStyle.plateRect = {8, 432, 792, 168};
    m_currentStyle.speakerRect = {32, 448, 504, 24};
    m_currentStyle.textRect = {32, 472, 664, 120};
    m_currentStyle.speakerColor = {238, 255, 192, 255}; // 0x00C0FFEE (soft gold/cream)
    m_currentStyle.textColor = {255, 255, 255, 255};
    m_currentStyle.fontSize = 24;
    m_currentStyle.lineHeight = 36;
    m_styles[0] = m_currentStyle;

    // 2. Authentic Clear Textbox Buttons 2..7 (from def.rld Op 0x40)
    m_buttons.clear();

    // Button 2: QuickSave (01_503.gyu, hover 01_512.gyu)
    TextboxButton b2;
    b2.id = 2;
    b2.actionCode = 3;
    b2.action = mapActionCode(b2.actionCode);
    b2.normalPath = "res/g/sy/01/01_503.gyu";
    b2.hoverPath = "res/g/sy/01/01_512.gyu";
    b2.rect = {713, 485, 80, 30};
    b2.frameCount = 3;
    m_buttons.push_back(b2);

    // Button 3: QuickLoad (01_502.gyu, hover 01_511.gyu)
    TextboxButton b3;
    b3.id = 3;
    b3.actionCode = 7;
    b3.action = mapActionCode(b3.actionCode);
    b3.normalPath = "res/g/sy/01/01_502.gyu";
    b3.hoverPath = "res/g/sy/01/01_511.gyu";
    b3.rect = {713, 516, 80, 30};
    b3.frameCount = 3;
    m_buttons.push_back(b3);

    // Button 4: System (01_501.gyu, hover 01_510.gyu)
    TextboxButton b4;
    b4.id = 4;
    b4.actionCode = 12;
    b4.action = mapActionCode(b4.actionCode);
    b4.normalPath = "res/g/sy/01/01_501.gyu";
    b4.hoverPath = "res/g/sy/01/01_510.gyu";
    b4.rect = {713, 547, 80, 40};
    b4.frameCount = 3;
    m_buttons.push_back(b4);

    // Button 5: Auto Mode (01_505.gyu, hover 01_514.gyu)
    TextboxButton b5;
    b5.id = 5;
    b5.actionCode = 14;
    b5.action = mapActionCode(b5.actionCode);
    b5.normalPath = "res/g/sy/01/01_505.gyu";
    b5.hoverPath = "res/g/sy/01/01_514.gyu";
    b5.rect = {681, 431, 60, 28};
    b5.frameCount = 6;
    m_buttons.push_back(b5);

    // Button 6: Skip Mode (01_504.gyu, hover 01_513.gyu)
    TextboxButton b6;
    b6.id = 6;
    b6.actionCode = 15;
    b6.action = mapActionCode(b6.actionCode);
    b6.normalPath = "res/g/sy/01/01_504.gyu";
    b6.hoverPath = "res/g/sy/01/01_513.gyu";
    b6.rect = {731, 454, 60, 28};
    b6.frameCount = 6;
    m_buttons.push_back(b6);

    // Button 7: Voice Replay (01_506.gyu, hover 01_515.gyu) — action code 32.
    // NOTE: this is NOT a log/backlog button; the original has no log button,
    // history is reviewed with the mouse wheel (see handleEvent).
    TextboxButton b7;
    b7.id = 7;
    b7.actionCode = 32;
    b7.action = mapActionCode(b7.actionCode);
    b7.normalPath = "res/g/sy/01/01_506.gyu";
    b7.hoverPath = "res/g/sy/01/01_515.gyu";
    b7.rect = {620, 441, 60, 28};
    b7.frameCount = 6;
    m_buttons.push_back(b7);
}

void TextboxUI::loadFromDefRld(const std::string& defRldPath) {
    if (defRldPath.empty() || !fs::exists(defRldPath)) return;

    RldScript script;
    if (!script.loadFromFile(defRldPath)) return;

    std::cout << "[*] [TextboxUI] Parsing layout specifications from: " << defRldPath << std::endl;

    for (const auto& op : script.getOpcodes()) {
        if (op.op == 0x49 && !op.strs.empty()) {
            // Style definition (DEFMESSAGEAREA)
            std::stringstream ss(op.strs[0]);
            std::string tok;
            std::vector<std::string> tokens;
            while (std::getline(ss, tok, ',')) tokens.push_back(tok);

            if (tokens.size() >= 27) {
                try {
                    const size_t fontAt=op.parameterVersion==5?37:op.parameterVersion>=2?22:op.parameterVersion==1?21:19;
                    if(tokens.size()<fontAt+9)continue;
                    int styleId = std::stoi(tokens[0]);
                    TextboxStyle st;
                    st.id = styleId;
                    const int frameFlags=std::stoi(tokens[1]);
                    st.frameMode=frameFlags&255;
                    st.suppressSpeaker=(frameFlags&0x100)!=0;
                    const uint32_t frameColor=uint32_t(std::stoll(tokens[2]));
                    st.frameColor={Uint8(frameColor),Uint8(frameColor>>8),Uint8(frameColor>>16),255};
                    st.platePath = tokens[4];
                    for (char& c : st.platePath) if (c == '\\') c = '/';

                    int bx = std::stoi(tokens[7]);
                    int by = std::stoi(tokens[8]);
                    int bw = std::stoi(tokens[9]);
                    int bh = std::stoi(tokens[10]);
                    st.plateRect = {bx, by, bw, bh};

                    int txRel = std::stoi(tokens[11]);
                    int tyRel = std::stoi(tokens[12]);
                    int tw = std::stoi(tokens[13]);
                    int th = std::stoi(tokens[14]);
                    st.textRect = {bx + txRel, by + tyRel, tw, th};
                    if (op.parameterVersion >= 1) {
                        // Retouch places the message cursor below the ruby row.
                        const int rubySize = std::stoi(tokens[19]);
                        const int rubySpacing = std::stoi(tokens[20]);
                        if (rubySize > 0) st.rubyOffset = rubySize + rubySpacing;
                    }
                    // setFrame(nullptr,...) creates the zero-color surface
                    // using the message dimensions, not an image fallback.
                    if(st.frameMode==2){st.frameColor={0,0,0,255};st.plateRect.w=tw;st.plateRect.h=th;}

                    int spkRelX = std::stoi(tokens[15]);
                    int spkRelY = std::stoi(tokens[16]);
                    int spkW = std::stoi(tokens[17]);
                    int spkH = std::stoi(tokens[18]);
                    st.speakerRect = {bx + spkRelX, by + spkRelY, spkW, spkH};

                    auto color=[](const std::string& value){
                        const auto c=uint32_t(std::stoll(value));return SDL_Color{Uint8(c),Uint8(c>>8),Uint8(c>>16),255};
                    };
                    st.fontName=tokens[fontAt];st.fontFlags=uint32_t(std::stoll(tokens[fontAt+1]));
                    st.fontWeight=std::stoi(tokens[fontAt+2]);
                    st.lineHeight=std::stoi(tokens[fontAt+3]);st.fontSize=std::stoi(tokens[fontAt+4]);
                    st.textColor=color(tokens[fontAt+7]);
                    const size_t nameAt=fontAt+9;
                    if(tokens.size()>=nameAt+9) {
                        st.speakerFontName=tokens[nameAt];st.speakerFontFlags=uint32_t(std::stoll(tokens[nameAt+1]));
                        st.speakerFontWeight=std::stoi(tokens[nameAt+2]);st.speakerLineHeight=std::stoi(tokens[nameAt+3]);
                        st.speakerFontSize=std::stoi(tokens[nameAt+4]);st.speakerColor=color(tokens[nameAt+7]);
                    }

                    m_styles[styleId] = st;
                    if (styleId == 0) {
                        m_currentStyle = st;
                    }
                } catch (...) {}
            }
        }
        else if (op.op == 0x2C && !op.strs.empty()) {
            std::stringstream values(op.strs[0]);
            std::string mode, sound;
            if (std::getline(values, mode, ',') && mode == "2" && std::getline(values, sound, ',')) {
                try { m_confirmationSound = std::stoi(sound); } catch (...) {}
            }
            if (mode == "3" && std::getline(values, sound, ',')) {
                m_noticeBasePath = sound;
                std::string x, y;
                if (std::getline(values, x, ',') && std::getline(values, y, ',')) {
                    try { m_noticeX = std::stoi(x); m_noticeY = std::stoi(y); } catch (...) {}
                }
            }
        }
        else if (op.op == 0x40 && !op.strs.empty()) {
            // Button definition (DEFCTRL2)
            std::stringstream ss(op.strs[0]);
            std::string tok;
            std::vector<std::string> tokens;
            while (std::getline(ss, tok, ',')) tokens.push_back(tok);

            if (tokens.size() >= 13) {
                try {
                    int btnId = std::stoi(tokens[0]);
                    auto it = std::find_if(m_buttons.begin(), m_buttons.end(), [btnId](const TextboxButton& b) {
                        return b.id == btnId;
                    });

                    if (it == m_buttons.end()) {
                        TextboxButton newBtn;
                        newBtn.id = btnId;
                        m_buttons.push_back(newBtn);
                        it = m_buttons.end() - 1;
                    }

                    it->normalPath = tokens[3];
                    for (char& c : it->normalPath) if (c == '\\') c = '/';
                    it->rect.x = std::stoi(tokens[4]);
                    it->rect.y = std::stoi(tokens[5]);
                    it->hoverPath = tokens[6];
                    for (char& c : it->hoverPath) if (c == '\\') c = '/';
                    it->actionCode = std::stoi(tokens[12]);
                    it->action = mapActionCode(it->actionCode);

                        // Parse popup context menu if present (tokens 15..23, and items from token 24 with stride 7)
                        if (tokens.size() >= 21) {
                            std::string popupPlate = tokens[15];
                            if (!popupPlate.empty() && popupPlate != "-1" && popupPlate != "*") {
                                PopupMenu popup;
                                popup.ownerBtnId = btnId;
                                popup.platePath = popupPlate;
                                for (char& c : popup.platePath) if (c == '\\') c = '/';
                                popup.plateRect.x = std::stoi(tokens[16]);
                                popup.plateRect.y = std::stoi(tokens[17]);

                                popup.textOverlayPath = tokens[18];
                                for (char& c : popup.textOverlayPath) if (c == '\\') c = '/';
                                popup.textOverlayRel.x = std::stoi(tokens[19]);
                                popup.textOverlayRel.y = std::stoi(tokens[20]);

                                for (size_t i = 24; i + 4 < tokens.size(); i += 7) {
                                    std::string itemIdStr = tokens[i];
                                    if (itemIdStr == "-1" || itemIdStr.empty() || itemIdStr == "*") break;

                                    PopupMenuItem itm;
                                    itm.id = std::stoi(itemIdStr);
                                    itm.texPath = tokens[i + 1];
                                    for (char& c : itm.texPath) if (c == '\\') c = '/';
                                    itm.relX = std::stoi(tokens[i + 2]);
                                    itm.relY = std::stoi(tokens[i + 3]);
                                    itm.actionCode = std::stoi(tokens[i + 4]);
                                    popup.items.push_back(itm);
                                }

                                it->popup = popup;
                                it->hasPopup = true;
                            }
                        }
                } catch (...) {}
            }
        }
        else if (op.op == 0x42 && !op.strs.empty()) {
            if(!defineDialog(op.strs[0]))std::cerr<<"[TextboxUI] Invalid dialog definition\n";
        }
        else if (op.op == 0x2E && !op.strs.empty()) {
            std::stringstream input(op.strs[0]); std::string part;
            std::vector<std::string> values;
            while (std::getline(input, part, ',')) values.push_back(part);
            if (values.size() >= 8) {
                try {
                    m_questionPlatePath = values[0];
                    m_questionX = std::stoi(values[1]); m_questionY = std::stoi(values[2]);
                    m_questionItemPath = values[3];
                    m_questionItemX = std::stoi(values[4]); m_questionItemY = std::stoi(values[5]);
                    m_questionItemWidth = std::stoi(values[6]);
                } catch (...) {}
            }
        }
        else if (op.op == 0x2B && !op.strs.empty()) {
            // Backlog (history log) view definition (DEFBACKLOG).
            // Layout: plate,X,Y,lidA,lidB,itemX,itemY,itemW,itemH,
            //         selItem,selDx,selDy,nameCol,textCol,col3,col4,
            //         nameFont,...,msgFont,...
            std::stringstream ss(op.strs[0]);
            std::string tok;
            std::vector<std::string> tokens;
            while (std::getline(ss, tok, ',')) tokens.push_back(tok);

            if (tokens.size() >= 16) {
                try {
                    BacklogStyle bs;
                    bs.platePath = tokens[0];
                    for (char& c : bs.platePath) if (c == '\\') c = '/';
                    bs.plateX = std::stoi(tokens[1]);
                    bs.plateY = std::stoi(tokens[2]);
                    // tokens[3], tokens[4] are the internal layer ids (lidA/lidB)
                    bs.itemX = std::stoi(tokens[5]);
                    bs.itemY = std::stoi(tokens[6]);
                    bs.itemW = std::stoi(tokens[7]);
                    bs.itemH = std::stoi(tokens[8]);
                    bs.selItemPath = tokens[9];
                    for (char& c : bs.selItemPath) if (c == '\\') c = '/';
                    bs.selDx = std::stoi(tokens[10]);
                    bs.selDy = std::stoi(tokens[11]);

                    uint32_t nameCol = static_cast<uint32_t>(std::stoul(tokens[12]));
                    bs.nameColor = {
                        static_cast<Uint8>((nameCol >> 16) & 0xFF),
                        static_cast<Uint8>((nameCol >> 8) & 0xFF),
                        static_cast<Uint8>(nameCol & 0xFF),
                        255
                    };
                    uint32_t textCol = static_cast<uint32_t>(std::stoul(tokens[13]));
                    bs.textColor = {
                        static_cast<Uint8>((textCol >> 16) & 0xFF),
                        static_cast<Uint8>((textCol >> 8) & 0xFF),
                        static_cast<Uint8>(textCol & 0xFF),
                        255
                    };

                    // Line height is fixed at 20 by the engine (create(...,20));
                    // the select-item step doubles as the row height.
                    bs.lineHeight = (bs.selDy > 0) ? bs.selDy : 20;
                    bs.entryHeight = bs.lineHeight * 4;          // name/message surfaces are 4 lines tall
                    bs.entryStride = bs.entryHeight + bs.lineHeight; // + one blank separator line
                    m_backlogStyle = bs;
                    std::cout << "[*] [TextboxUI] Backlog layout: " << bs.platePath
                              << " at (" << bs.plateX << "," << bs.plateY << "), item area "
                              << bs.itemW << "x" << bs.itemH << " (+" << bs.itemX << ",+" << bs.itemY << ")"
                              << std::endl;
                } catch (...) {}
            }
        }
    }
}

bool TextboxUI::init(SDL_Renderer* renderer, TTF_Font* font, TTF_Font* jpFont, AudioManager* audioMgr, GameState* gameState, const std::string& defRldPath, TTF_Font* historyFont) {
    m_renderer = renderer;
    m_font = font;
    m_historyFont = historyFont;
    m_jpFont = jpFont;
    m_audioMgr = audioMgr;
    m_gameState = gameState;

    // 1. Try parsing def.rld to override defaults dynamically
    std::string path = defRldPath;
    if (path.empty()) {
        path = resolvePath("rld/def.rld");
    }
    if (!path.empty()) {
        loadFromDefRld(path);
    }

    // 2. Select the current definition; fonts remain overridable for every style.
    selectStyle(-1);

    if (EngineConfig::instance().legacyRetouch) {
        m_buttons.clear();
        GyuImage plate;
        if (GyuLoader::loadFromFile(resolvePath("res/g/sy/mes/nf_base.gyu"),plate))
            m_pcControlPlate=GyuLoader::createTexture(renderer,plate);
        const int offsets[]={0,35,70,105,143};
        const TextboxAction actions[]={TextboxAction::OpenSaveMenu,TextboxAction::OpenLoadMenu,
            TextboxAction::OpenMenu,TextboxAction::ToggleSkip,TextboxAction::HideTextbox};
        for (int i=0;i<5;++i) {
            GyuImage img;
            if (!GyuLoader::loadFromFile(resolvePath("res/g/sy/mes/cl"+std::to_string(i+1)+".gyu"),img)) continue;
            TextboxButton btn{};
            btn.id=181+i;
            btn.action=actions[i];
            btn.frameCount=i==3?6:3;
            btn.rect={626+offsets[i],561+(i==4),int(img.width/btn.frameCount),int(img.height)};
            // The five state strips replace colour on the same masked layer.
            if(m_pcControlPlate && plate.hasAlphaStream)
                prepareButtonCoverage(img,&plate,{offsets[i],int(i==4),btn.rect.w,btn.rect.h});
            btn.hoverTex=GyuLoader::createTexture(renderer,img);
            if (btn.hoverTex) m_buttons.push_back(btn);
        }
    }
    // 3. Load Button Textures (Normal & Animated Hover)
    for (auto& btn : m_buttons) {
        if (btn.hoverTex) continue;
        std::string nPath = resolvePath(btn.normalPath);
        GyuImage normalImage;
        if (!nPath.empty()) {
            auto& nImg = normalImage;
            if (GyuLoader::loadFromFile(nPath, nImg)) {
                btn.normalTex = GyuLoader::createTexture(renderer, nImg);
                if (btn.normalTex) {
                    SDL_SetTextureBlendMode(btn.normalTex, SDL_BLENDMODE_BLEND);
                    btn.rect.w = nImg.width;
                    btn.rect.h = nImg.height;
                }
            }
        }

        std::string hPath = resolvePath(btn.hoverPath);
        if (!hPath.empty()) {
            GyuImage hImg;
            if (GyuLoader::loadFromFile(hPath, hImg)) {
                // State strips share the normal button's explicit coverage mask.
                // Their white colorkey is only a decoding fallback and must not
                // cut holes in the actual white outline.
                if (!hImg.hasAlphaStream && normalImage.hasAlphaStream &&
                    normalImage.width > 0 && hImg.width % normalImage.width == 0 &&
                    hImg.height == normalImage.height) {
                    prepareButtonCoverage(hImg,&normalImage,{0,0,normalImage.width,normalImage.height});
                }
                btn.hoverTex = GyuLoader::createTexture(renderer, hImg);
                if (btn.hoverTex) {
                    SDL_SetTextureBlendMode(btn.hoverTex, SDL_BLENDMODE_BLEND);
                    if (btn.rect.w > 0) {
                        btn.frameCount = std::max(1, hImg.width / btn.rect.w);
                    }
                }
            }
        }

        // Load Popup Context Menu Textures if button has a popup
        if (btn.hasPopup) {
            std::string pPath = resolvePath(btn.popup.platePath);
            if (!pPath.empty()) {
                GyuImage pImg;
                if (GyuLoader::loadFromFile(pPath, pImg)) {
                    btn.popup.plateTex = GyuLoader::createTexture(renderer, pImg);
                    if (btn.popup.plateTex) {
                        SDL_SetTextureBlendMode(btn.popup.plateTex, SDL_BLENDMODE_BLEND);
                        btn.popup.plateRect.w = pImg.width;
                        btn.popup.plateRect.h = pImg.height;
                    }
                }
            }

            std::string oPath = resolvePath(btn.popup.textOverlayPath);
            if (!oPath.empty()) {
                GyuImage oImg;
                if (GyuLoader::loadFromFile(oPath, oImg)) {
                    btn.popup.textOverlayTex = GyuLoader::createTexture(renderer, oImg);
                    if (btn.popup.textOverlayTex) {
                        SDL_SetTextureBlendMode(btn.popup.textOverlayTex, SDL_BLENDMODE_BLEND);
                        btn.popup.textOverlayRect.w = oImg.width;
                        btn.popup.textOverlayRect.h = oImg.height;
                    }
                }
            }

            for (auto& item : btn.popup.items) {
                std::string iPath = resolvePath(item.texPath);
                if (!iPath.empty()) {
                    GyuImage iImg;
                    if (GyuLoader::loadFromFile(iPath, iImg)) {
                        item.tex = GyuLoader::createTexture(renderer, iImg);
                        if (item.tex) {
                            SDL_SetTextureBlendMode(item.tex, SDL_BLENDMODE_BLEND);
                            item.frameCount = 3;
                            item.rect.w = iImg.width / 3;
                            item.rect.h = iImg.height;
                        }
                    }
                }
            }
        }
    }

    // 4. Load Backlog (history log) Assets — layout from Op 0x2B
    {
        std::string bpPath = resolvePath(m_backlogStyle.platePath);
        if (!bpPath.empty()) {
            GyuImage bpImg;
            if (GyuLoader::loadFromFile(bpPath, bpImg)) {
                m_backlogPlateTex = GyuLoader::createTexture(renderer, bpImg);
                if (m_backlogPlateTex) {
                    SDL_SetTextureBlendMode(m_backlogPlateTex, SDL_BLENDMODE_BLEND);
                    std::cout << "[*] [TextboxUI] Loaded backlog plate: " << bpPath
                              << " (" << bpImg.width << "x" << bpImg.height << ")" << std::endl;
                }
            }
        }

        std::string bsPath = resolvePath(m_backlogStyle.selItemPath);
        if (!bsPath.empty()) {
            GyuImage bsImg;
            if (GyuLoader::loadFromFile(bsPath, bsImg)) {
                m_backlogSelTex = GyuLoader::createTexture(renderer, bsImg);
                if (m_backlogSelTex) {
                    SDL_SetTextureBlendMode(m_backlogSelTex, SDL_BLENDMODE_BLEND);
                }
            }
        }
    }

    // EUDC is a per-game font, never a process-wide or system installation.
    const auto& cfg=EngineConfig::instance();
    const auto& configured=cfg.eudcPath;
    const std::string candidates[]={configured,"res/retouch.tte","retouch.tte"};
    std::string previous;
    for(size_t i=0;i<3;++i){
        const auto& candidate=candidates[i];
        if(candidate.empty())continue;
        const auto file=resolvePath(candidate);
        if(file.empty()){
            if(i==0)
                std::cerr<<"[TextboxUI] EUDC file missing: "<<candidate<<'\n';
            continue;
        }
        if(file==previous)continue;
        previous=file;
        m_symbols=TTF_OpenFont(file.c_str(),std::clamp(cfg.fontSize,4,256));
        if(!m_symbols){
            std::cerr<<"[TextboxUI] Cannot open EUDC "<<file<<": "<<TTF_GetError()<<'\n';
            continue;
        }
        if(cfg.historyFontSize!=cfg.fontSize)
            m_historySymbols=TTF_OpenFont(file.c_str(),std::clamp(cfg.historyFontSize,4,256));
        std::cout<<"[TextboxUI] EUDC: "<<file<<'\n';
        break;
    }
    if(cfg.legacyRetouch)m_questionLineHeight=24;
    createPromptCursorTexture(renderer);

    return true;
}

void TextboxUI::shutdown() {
    if (m_pcControlPlate) { SDL_DestroyTexture(m_pcControlPlate); m_pcControlPlate=nullptr; }
    if (m_symbols) { TTF_CloseFont(m_symbols); m_symbols=nullptr; }
    if (m_historySymbols) { TTF_CloseFont(m_historySymbols); m_historySymbols=nullptr; }
    m_quitConfirmationOpen=false;
    if(m_quitPlate.texture)SDL_DestroyTexture(m_quitPlate.texture);
    m_quitPlate.texture=nullptr;
    SDL_DestroyTexture(m_dialogSelect.texture);m_dialogSelect.texture=nullptr;
    m_dialogDefinitions.clear();
    for(auto& b:m_quitButtons)if(b.texture)SDL_DestroyTexture(b.texture);
    m_quitButtons.clear();
    for(auto& font:m_styleFonts)if(font.second)TTF_CloseFont(font.second);
    m_styleFonts.clear();
    closeQuestion();
    for(auto& row:m_questionRows){if(row)SDL_DestroyTexture(row);row=nullptr;}
    m_quickMasked=false;
    for(auto& part:m_questionParts){if(part)SDL_DestroyTexture(part);part=nullptr;}
    for(auto& font:m_questionFonts){if(font)TTF_CloseFont(font);font=nullptr;}
    if(m_questionQuick)SDL_DestroyTexture(m_questionQuick);
    m_questionQuick=nullptr;
    if (m_questionPlate) SDL_DestroyTexture(m_questionPlate);
    if (m_questionItem) SDL_DestroyTexture(m_questionItem);
    m_questionPlate = nullptr; m_questionItem = nullptr;
    if (m_saveNoticeTexture) SDL_DestroyTexture(m_saveNoticeTexture);
    m_saveNoticeTexture = nullptr;
    m_saveNoticeMs = 0;
    if (m_plateTexture) {
        SDL_DestroyTexture(m_plateTexture);
        m_plateTexture = nullptr;
    }
    for (auto& btn : m_buttons) {
        if (btn.normalTex) {
            SDL_DestroyTexture(btn.normalTex);
            btn.normalTex = nullptr;
        }
        if (btn.hoverTex) {
            SDL_DestroyTexture(btn.hoverTex);
            btn.hoverTex = nullptr;
        }
        if (btn.hasPopup) {
            if (btn.popup.plateTex) {
                SDL_DestroyTexture(btn.popup.plateTex);
                btn.popup.plateTex = nullptr;
            }
            if (btn.popup.textOverlayTex) {
                SDL_DestroyTexture(btn.popup.textOverlayTex);
                btn.popup.textOverlayTex = nullptr;
            }
            for (auto& itm : btn.popup.items) {
                if (itm.tex) {
                    SDL_DestroyTexture(itm.tex);
                    itm.tex = nullptr;
                }
            }
        }
    }
    if (m_promptCursorTex) {
        SDL_DestroyTexture(m_promptCursorTex);
        m_promptCursorTex = nullptr;
    }
    if (m_backlogPlateTex) {
        SDL_DestroyTexture(m_backlogPlateTex);
        m_backlogPlateTex = nullptr;
    }
    if (m_backlogSelTex) {
        SDL_DestroyTexture(m_backlogSelTex);
        m_backlogSelTex = nullptr;
    }
    m_activePopup = nullptr;
    m_buttons.clear();
    m_historyOffset = 0;
    m_backlog.clear();
    closeBacklog();
    m_backlogOpacity=0;m_popupOpacity=0;m_popupVisual=nullptr;
    m_backlogScroll = 0;
    restoreControlsDepth(1);
}

void TextboxUI::addBacklogEntry(const std::string& speaker, const std::string& text, int voiceId) {
    if (text.empty() && speaker.empty()) return;

    // Avoid duplicate adjacent lines
    if (!m_backlog.empty() && m_backlog.back().text == text && m_backlog.back().speaker == speaker) {
        return;
    }

    m_historyOffset = 0;
    // Script message IDs also identify unvoiced narration. An ID alone
    // does not establish that a corresponding voice resource exists.
    if (!m_audioMgr || !m_audioMgr->hasVoiceFile(voiceId)) voiceId = -1;
    m_backlog.push_back({speaker, text, voiceId});
    // Keep reasonable history size (e.g. up to 200 lines)
    if (m_backlog.size() > 200) {
        m_backlog.erase(m_backlog.begin());
    }
}

int TextboxUI::questionRowHeight(size_t index) const {
    if (index >= m_questionOptions.size()) return 0;
    if(EngineConfig::instance().legacyRetouch)return 24;
    TTF_Font* font = getFontForString(m_questionOptions[index].second);
    if (!font) return m_questionLineHeight + 8;
    const auto lines = getRenderedLines(font, m_questionOptions[index].second, m_questionItemWidth);
    return std::max(m_questionLineHeight, static_cast<int>(std::max(size_t(1), lines.size())) * TTF_FontLineSkip(font)) + 8;
}

void TextboxUI::openQuestion(const std::vector<std::pair<int, std::string>>& options) {
    m_questionOptions = options; m_questionHover = 0; m_questionPressed = -1;
    m_autoMode = false; m_skipMode = false; closeBacklog(); closePopup();
    auto load = [&](SDL_Texture*& texture, const std::string& path) {
        if (texture) return;
        GyuImage image;
        if (GyuLoader::loadFromFile(resolvePath(path), image)) {
            texture = GyuLoader::createTexture(m_renderer, image);
            if (texture) SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        }
    };
    if (!m_questionPlatePath.empty() && m_questionPlatePath!="*") load(m_questionPlate, m_questionPlatePath);
    load(m_questionItem, m_questionItemPath);
    if(EngineConfig::instance().legacyRetouch){
        m_questionQuickDown=m_questionQuickHover=false;
        // The first, repeated and last answer each have a different mask.
        GyuImage strip;
        if(!m_questionRows[0] || !m_questionRows[1] || !m_questionRows[2])
            GyuLoader::loadFromFile(resolvePath(m_questionItemPath),strip);
        for(int i=0;i<2;++i)if(!m_questionFonts[i])
            m_questionFonts[i]=FontResolver::openSystemJapaneseFont(i?20:16);
        for(int i=0;i<3;++i){
            if(m_questionParts[i])continue;
            const auto path=std::string("res/g/sy/sel/")+"tmb"[i];
            GyuImage rgb,mask;
            if(!GyuLoader::loadFromFile(resolvePath(path+".gyu"),rgb))continue;
            if(GyuLoader::loadFromFile(resolvePath(path+"_.gyu"),mask) &&
               mask.width==rgb.width && mask.height==rgb.height &&
               mask.indices.size()==rgb.pixels.size()/4){
                rgb.hasAlphaStream=true;
                for(size_t n=0;n<mask.indices.size();++n)
                    rgb.pixels[n*4+3]=Uint8(std::min(255,int(mask.indices[n])*16));
            }
            m_questionParts[i]=GyuLoader::createTexture(m_renderer,rgb);
            if(!m_questionParts[i])continue;
            SDL_SetTextureBlendMode(m_questionParts[i],SDL_BLENDMODE_BLEND);
            if(!rgb.hasAlphaStream)continue;
            if(strip.width==3*m_questionItemWidth && strip.height==24){
                const SDL_Rect area{m_questionItemX,i==0?m_questionItemY:0,m_questionItemWidth,24};
                prepareButtonCoverage(strip,&rgb,area);
                m_questionRows[i]=GyuLoader::createTexture(m_renderer,strip);
            }
            if(i==0 && !m_questionQuick){
                GyuImage quick;
                if(GyuLoader::loadFromFile(resolvePath("res/g/sy/sel/btnQs.gyu"),quick) &&
                   quick.width==57 && quick.height==19 && prepareButtonCoverage(quick,&rgb,{578,3,19,19})){
                    m_questionQuick=GyuLoader::createTexture(m_renderer,quick);
                    m_quickMasked=m_questionQuick!=nullptr;
                }
            }
        }
        load(m_questionQuick,"res/g/sy/sel/btnQs.gyu");
    }
}

bool TextboxUI::defineDialog(const std::string& csv) {
    std::stringstream input(csv);std::string value;std::vector<std::string> fields;
    while(std::getline(input,value,','))fields.push_back(value);
    if(!csv.empty()&&csv.back()==',')fields.emplace_back();
    if(fields.size()!=26)return false;
    try {
        auto number=[&](int at){return std::stoi(fields[at]);};
        const int count=number(1);if(count<1||count>3)return false;
        DialogDefinition definition;definition.id=number(0);definition.csv=csv;
        definition.openSound=number(2);definition.closeSound=number(3);
        definition.backgroundLayer=number(4);definition.background={number(5),number(6),0,0};definition.backgroundPath=fields[7];
        definition.selectLayer=number(8);definition.selection={number(9),number(10),number(11),number(12)};
        definition.selectionPath=fields[13];
        for(int i=0;i<count;++i){const int at=14+4*i;ConfirmImage item;
            item.result=number(at);item.rect={number(at+1),number(at+2),0,0};item.path=fields[at+3];definition.items.push_back(item);}
        m_dialogDefinitions[definition.id]=std::move(definition);return true;
    } catch(const std::exception&){return false;}
}

std::vector<std::string> TextboxUI::dialogDefinitions() const {
    std::vector<std::string> definitions;
    for(const auto& [id,definition]:m_dialogDefinitions)definitions.push_back(definition.csv);
    return definitions;
}
bool TextboxUI::restoreDialogDefinitions(const std::vector<std::string>& definitions) {
    auto previous=std::move(m_dialogDefinitions);m_dialogDefinitions.clear();
    for(const auto& definition:definitions)if(!defineDialog(definition)){m_dialogDefinitions=std::move(previous);return false;}
    return true;
}
bool TextboxUI::openDialog(int id,int x,int y) {
    const auto found=m_dialogDefinitions.find(id);if(found==m_dialogDefinitions.end()||m_quitConfirmationOpen)return false;
    const auto& definition=found->second;
    GyuImage background,selection;
    if(!GyuLoader::loadFromFile(resolvePath(definition.backgroundPath),background))return false;
    ConfirmImage plate;plate.path=definition.backgroundPath;plate.rect=definition.background;
    if(x!=-12345)plate.rect.x=x;if(y!=-12345)plate.rect.y=y;
    plate.rect.w=background.width;plate.rect.h=background.height;
    const bool separate=definition.backgroundLayer!=definition.selectLayer;
    ConfirmImage select;
    select.rect=definition.selection;
    select.rect.x+=plate.rect.x-definition.background.x;select.rect.y+=plate.rect.y-definition.background.y;
    if(separate&&definition.selectionPath!="-1"&&!definition.selectionPath.empty()) {
        if(!GyuLoader::loadFromFile(resolvePath(definition.selectionPath),selection))return false;
        select.rect.w=selection.width;select.rect.h=selection.height;
    } else if(separate) {
        if(select.rect.w<=0||select.rect.h<=0||select.rect.w>8192||select.rect.h>8192||uint64_t(select.rect.w)*select.rect.h>16777216)return false;
        selection.width=select.rect.w;selection.height=select.rect.h;selection.bpp=32;
        selection.pixels.assign(size_t(selection.width)*selection.height*4,0);
    }
    std::vector<ConfirmImage> buttons=definition.items;
    // Stage CPU assets before replacing the current modal resources.
    std::vector<GyuImage> images;
    for(auto& button:buttons) {
        GyuImage image;if(!GyuLoader::loadFromFile(resolvePath(button.path),image)||image.width%3)return false;
        button.rect.w=image.width/3;button.rect.h=image.height;
        const auto origin=separate?select.rect:plate.rect;
        button.rect.x+=origin.x;button.rect.y+=origin.y;
        const GyuImage* mask=separate?(selection.pixels.empty()?nullptr:&selection):&background;
        button.inheritsParentMask=prepareButtonCoverage(image,mask,
            {button.rect.x-origin.x,button.rect.y-origin.y,button.rect.w,button.rect.h});
        images.push_back(std::move(image));
    }
    plate.texture=GyuLoader::createTexture(m_renderer,background);if(!plate.texture)return false;
    if(!selection.pixels.empty())select.texture=GyuLoader::createTexture(m_renderer,selection);
    bool ok=selection.pixels.empty()||select.texture;
    for(size_t i=0;i<buttons.size();++i){buttons[i].texture=GyuLoader::createTexture(m_renderer,images[i]);ok=ok&&buttons[i].texture;}
    if(!ok){SDL_DestroyTexture(plate.texture);SDL_DestroyTexture(select.texture);for(auto& button:buttons)SDL_DestroyTexture(button.texture);return false;}
    SDL_DestroyTexture(m_quitPlate.texture);SDL_DestroyTexture(m_dialogSelect.texture);
    for(auto& button:m_quitButtons)SDL_DestroyTexture(button.texture);
    m_quitPlate=plate;m_dialogSelect=select;m_quitButtons=std::move(buttons);
    m_dialogSelect.inheritsParentMask=separate;
    m_autoMode=m_skipMode=false;m_dialogueClickPressed=false;closePopup();
    m_dialogYesValue=definition.items.front().result;m_dialogCloseSound=definition.closeSound;
    m_dialogResult.reset();m_dialogPendingResult.reset();m_dialogOpacity=0;m_dialogStage=1;
    m_dialogFadeMs=m_gameState?std::max(0,m_gameState->getR(21)):0;
    m_dialogWaitSound=definition.openSound>=0;
    if(definition.openSound>=0&&m_audioMgr)m_audioMgr->playScriptEffect(1,definition.openSound,256,256);
    m_quitHover=m_quitPressed=-1;m_quitConfirmationOpen=true;return true;
}
void TextboxUI::closeDialogWithResult(int result) {
    if(m_dialogStage!=2)return;
    m_dialogPendingResult=result;m_dialogStage=3;
    m_dialogFadeMs=m_gameState?std::max(0,m_gameState->getR(22)):0;
    m_dialogWaitSound=m_dialogCloseSound>=0;
    if(m_dialogCloseSound>=0&&m_audioMgr)m_audioMgr->playScriptEffect(1,m_dialogCloseSound,256,256);
}
void TextboxUI::updateDialog(float deltaMs) {
    if(!m_quitConfirmationOpen)return;
    if(m_dialogStage==1) {
        m_dialogOpacity=m_dialogFadeMs>0?std::min(1.0f,m_dialogOpacity+deltaMs/m_dialogFadeMs):1;
        if(m_dialogOpacity>=1&&(!m_dialogWaitSound||!m_audioMgr||!m_audioMgr->isScriptEffectPlaying(1)))m_dialogStage=2;
    } else if(m_dialogStage==3) {
        m_dialogOpacity=m_dialogFadeMs>0?std::max(0.0f,m_dialogOpacity-deltaMs/m_dialogFadeMs):0;
        if(m_dialogOpacity<=0&&(!m_dialogWaitSound||!m_audioMgr||!m_audioMgr->isScriptEffectPlaying(1))) {
            m_dialogResult=m_dialogPendingResult;m_quitConfirmationOpen=false;m_dialogStage=0;
        }
    }
}
std::optional<int> TextboxUI::takeDialogResult() {auto result=m_dialogResult;m_dialogResult.reset();return result;}

int TextboxUI::handleQuitConfirmation(const SDL_Event& ev) {
    if(m_dialogStage!=2)return 0;
    std::optional<int> answer;
    auto at=[&](int x,int y) { SDL_Point p{x,y};
        for(size_t i=0;i<m_quitButtons.size();++i)
            if(SDL_PointInRect(&p,&m_quitButtons[i].rect))return int(i);
        return -1;
    };
    if(ev.type==SDL_MOUSEMOTION)m_quitHover=at(ev.motion.x,ev.motion.y);
    if(ev.type==SDL_MOUSEBUTTONDOWN) {
        if(ev.button.button==SDL_BUTTON_RIGHT)answer=-1;
        if(ev.button.button==SDL_BUTTON_LEFT){m_quitPressed=at(ev.button.x,ev.button.y);m_quitHover=m_quitPressed;}
    }
    if(ev.type==SDL_MOUSEBUTTONUP && ev.button.button==SDL_BUTTON_LEFT) {
        const int hit=at(ev.button.x,ev.button.y);
        if(hit>=0 && hit==m_quitPressed)answer=m_quitButtons[hit].result;
        m_quitPressed=-1;
    }
    if(ev.type==SDL_KEYDOWN && !ev.key.repeat) {
        if(ev.key.keysym.sym==SDLK_ESCAPE)answer=-1;
        if(ev.key.keysym.sym==SDLK_LEFT)m_quitHover=0;
        if(ev.key.keysym.sym==SDLK_RIGHT)m_quitHover=int(m_quitButtons.size())-1;
        if(ev.key.keysym.sym==SDLK_RETURN)answer=m_dialogYesValue;
    }
    if(answer)closeDialogWithResult(*answer);
    return 0;
}

void TextboxUI::renderQuitConfirmation(SDL_Renderer* renderer) {
    if(!m_quitConfirmationOpen)return;
    const auto alpha=Uint8(std::clamp(m_dialogOpacity,0.0f,1.0f)*255);
    auto parent=[&](const ConfirmImage& image,bool ownsButtons) {
        if(!image.texture)return;
        std::vector<SDL_Rect> cuts;
        if(ownsButtons)for(const auto& button:m_quitButtons)if(button.inheritsParentMask)
            cuts.push_back({button.rect.x-image.rect.x,button.rect.y-image.rect.y,button.rect.w,button.rect.h});
        SDL_SetTextureAlphaMod(image.texture,alpha);
        renderUiParent(renderer,image.texture,image.rect,image.rect.w,image.rect.h,cuts);
    };
    parent(m_quitPlate,!m_dialogSelect.inheritsParentMask);parent(m_dialogSelect,true);
    for(size_t i=0;i<m_quitButtons.size();++i) {
        const auto& button=m_quitButtons[i];const int frame=m_quitHover==int(i)?1:0;
        SDL_Rect source{frame*button.rect.w,0,button.rect.w,button.rect.h};
        SDL_SetTextureAlphaMod(button.texture,alpha);SDL_RenderCopy(renderer,button.texture,&source,&button.rect);
    }
}

void TextboxUI::closeQuestion() { m_questionOptions.clear(); m_questionPressed = -1; }

int TextboxUI::handleQuestionEvent(const SDL_Event& event) {
    if (m_questionOptions.empty()) return -1;
    if(EngineConfig::instance().legacyRetouch){
        if(event.type==SDL_KEYDOWN && !event.key.repeat){
            const auto key=event.key.keysym.sym;
            const int n=key>=SDLK_1 && key<=SDLK_9 ? key-SDLK_1 :
                        key>=SDLK_KP_1 && key<=SDLK_KP_9 ? key-SDLK_KP_1 : -1;
            if(n>=0 && size_t(n)<m_questionOptions.size())return m_questionOptions[n].first;
        }
        if(m_questionQuick){
            auto quick=[&](int x,int y){return x>=m_questionX+578 && x<m_questionX+597 &&
                                              y>=m_questionY+3 && y<m_questionY+22;};
            if(event.type==SDL_MOUSEMOTION)m_questionQuickHover=quick(event.motion.x,event.motion.y);
            if(event.type==SDL_MOUSEBUTTONDOWN && event.button.button==SDL_BUTTON_LEFT)
                m_questionQuickDown=quick(event.button.x,event.button.y);
            if(event.type==SDL_MOUSEBUTTONUP && event.button.button==SDL_BUTTON_LEFT && m_questionQuickDown){
                m_questionQuickDown=false;
                m_questionPressed=-1;
                return quick(event.button.x,event.button.y)?-2:-1;
            }
        }
    }
    auto at = [&](int x, int y) {
        if (x < m_questionX + m_questionItemX || x >= m_questionX + m_questionItemX + m_questionItemWidth) return -1;
        int top = m_questionY + m_questionItemY;
        for (size_t i = 0; i < m_questionOptions.size(); ++i) {
            const int height = questionRowHeight(i);
            if (y >= top && y < top + height) return static_cast<int>(i);
            top += height;
        }
        return -1;
    };
    if (event.type == SDL_MOUSEMOTION) m_questionHover = at(event.motion.x, event.motion.y);
    if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT)
        m_questionPressed = at(event.button.x, event.button.y);
    if (event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_LEFT) {
        const int row = at(event.button.x, event.button.y);
        const int pressed = m_questionPressed; m_questionPressed = -1;
        if (row >= 0 && row == pressed) return m_questionOptions[row].first;
    }
    if (event.type == SDL_KEYDOWN && !event.key.repeat) {
        const int count = static_cast<int>(m_questionOptions.size());
        if (event.key.keysym.sym == SDLK_UP) m_questionHover = (std::max(0, m_questionHover) + count - 1) % count;
        if (event.key.keysym.sym == SDLK_DOWN) m_questionHover = (m_questionHover + 1) % count;
        if (event.key.keysym.sym == SDLK_RETURN && m_questionHover >= 0) return m_questionOptions[m_questionHover].first;
    }
    return -1;
}

void TextboxUI::renderQuestion(SDL_Renderer* renderer,const std::string& title) {
    if (m_questionOptions.empty()) return;
    if(EngineConfig::instance().legacyRetouch){
        const int x=m_questionX,y=m_questionY;
        auto copy=[&](SDL_Texture* tex,int dx,int dy,int w,int h,int frame=0){
            if(!tex)return;
            SDL_Rect source{frame*w,0,w,h},dest{x+dx,y+dy,w,h};
            SDL_RenderCopy(renderer,tex,&source,&dest);
        };
        auto label=[&](const std::string& str,int dx,int dy,bool answer){
            if(str.empty())return;
            auto* font=m_questionFonts[answer?1:0];
            if(!font)font=getFontForString(str);
            if(!font)return;
            auto* surface=TTF_RenderUTF8_Blended(font,str.c_str(),{255,255,255,255});
            if(!surface)return;
            if(auto* tex=SDL_CreateTextureFromSurface(renderer,surface)){
                const int h=std::min(surface->h,answer?22:20);
                SDL_Rect dst{x+dx+1,y+dy+1,std::min(surface->w,570),h};
                SDL_SetTextureColorMod(tex,30,20,35);
                SDL_RenderCopy(renderer,tex,nullptr,&dst);
                --dst.x;--dst.y;
                SDL_SetTextureColorMod(tex,255,255,255);
                SDL_RenderCopy(renderer,tex,nullptr,&dst);
                SDL_DestroyTexture(tex);
            }
            SDL_FreeSurface(surface);
        };
        const int count=int(m_questionOptions.size());
        // Draw each covered pixel once. Drawing the full parent underneath
        // a masked button would make translucent portions too bright.
        auto panel=[&](int part,int top,int height){
            if(!m_questionParts[part])return;
            std::vector<SDL_Rect> cuts;
            if(m_questionRows[part] && (part!=2 || count>=2))
                cuts.push_back({m_questionItemX,part==0?m_questionItemY:0,m_questionItemWidth,24});
            if(part==0 && m_quickMasked)cuts.push_back({578,3,19,19});
            renderUiParent(renderer,m_questionParts[part],{x,y+top,609,height},609,height,cuts);
        };
        panel(0,0,60);
        int bottom=60;
        for(int i=2;i<count;++i,bottom+=24)panel(1,bottom,24);
        panel(2,bottom,44);
        label(title,16,4,false);
        copy(m_questionQuick,578,3,19,19,m_questionQuickDown?2:m_questionQuickHover?1:0);
        for(int i=0;i<count;++i){
            const int top=m_questionItemY+i*24;
            auto* row=m_questionRows[i==0?0:i==count-1?2:1];
            copy(row?row:m_questionItem,m_questionItemX,top,574,24,i==m_questionPressed?2:i==m_questionHover?1:0);
            label(m_questionOptions[i].second,m_questionItemX+2,top+2,true);
        }
        return;
    }
    if (m_questionPlate) {
        SDL_Rect destination{m_questionX, m_questionY, 0, 0};
        SDL_QueryTexture(m_questionPlate, nullptr, nullptr, &destination.w, &destination.h);
        int requiredHeight = m_questionItemY + 12;
        for (size_t i = 0; i < m_questionOptions.size(); ++i) requiredHeight += questionRowHeight(i);
        destination.h = std::max(destination.h, requiredHeight);
        SDL_RenderCopy(renderer, m_questionPlate, nullptr, &destination);
    }
    int nextY = m_questionY + m_questionItemY;
    for (size_t i = 0; i < m_questionOptions.size(); ++i) {
        const int lineStep = questionRowHeight(i);
        const int x = m_questionX + m_questionItemX;
        const int y = nextY;
        nextY += lineStep;
        if (m_questionItem) {
            SDL_Rect source{(static_cast<int>(i) == m_questionHover ? 1 : 0) * m_questionItemWidth, 0, m_questionItemWidth, m_questionLineHeight};
            SDL_Rect destination{x, y, m_questionItemWidth, lineStep};
            SDL_RenderCopy(renderer, m_questionItem, &source, &destination);
        }
        const auto& label = m_questionOptions[i].second;
        TTF_Font* font = getFontForString(label);
        if (!font) continue;
        SDL_Surface* surface = TTF_RenderUTF8_Blended_Wrapped(font, label.c_str(), SDL_Color{255,255,255,255}, m_questionItemWidth);
        if (!surface) continue;
        SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer, surface);
        if (texture) {
            SDL_Rect destination{x, y, surface->w, surface->h};
            SDL_RenderCopy(renderer, texture, nullptr, &destination); SDL_DestroyTexture(texture);
        }
        SDL_FreeSurface(surface);
    }
}

void TextboxUI::showQuickSaveNotice(int slot) {
    if (slot < 1 || slot > 3 || m_noticeBasePath.empty()) return;
    std::string path = m_noticeBasePath;
    const size_t extension = path.find_last_of('.');
    if (extension == std::string::npos || extension < 3) return;
    try {
        int id = std::stoi(path.substr(extension - 3, 3));
        path.replace(extension - 3, 3, std::to_string(id + slot));
    } catch (...) { return; }
    GyuImage img;
    if (!GyuLoader::loadFromFile(resolvePath(path), img)) return;
    SDL_Texture* texture = GyuLoader::createTexture(m_renderer, img);
    if (!texture) return;
    if (m_saveNoticeTexture) SDL_DestroyTexture(m_saveNoticeTexture);
    m_saveNoticeTexture = texture;
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    m_saveNoticeMs = 2000;
}

void TextboxUI::renderSaveNotice(SDL_Renderer* renderer) {
    if (!m_saveNoticeTexture || m_saveNoticeMs <= 0) return;
    SDL_Rect destination{m_noticeX, m_noticeY, 0, 0};
    SDL_QueryTexture(m_saveNoticeTexture, nullptr, nullptr, &destination.w, &destination.h);
    SDL_RenderCopy(renderer, m_saveNoticeTexture, nullptr, &destination);
}

void TextboxUI::restoreControlsDepth(int depth) {
    m_controlsDepth = std::max(0, depth);
    finishControlsFade();
    m_controlsFadeMs = 0;
    m_activePopup = m_popupVisual = nullptr;
    m_popupOpacity = 0;
    for (auto& button : m_buttons) {
        button.isHovered = button.isPressed = false;
        for (auto& item : button.popup.items) item.isHovered = item.isPressed = false;
    }
}

void TextboxUI::setControlsView(bool show) {
    const bool before = areControlsVisible();
    if (show) {
        if (m_controlsDepth > 0) --m_controlsDepth;
    } else if (m_controlsDepth < std::numeric_limits<int>::max()) {
        ++m_controlsDepth;
    }
    if (before == areControlsVisible()) return;
    m_controlsFadeMs = m_gameState ? std::max(0, m_gameState->getR(show ? 19 : 20)) : 0;
    if (!areControlsVisible()) {
        // A fading-out control is already disabled in the original subsystem.
        m_activePopup = m_popupVisual = nullptr;
        m_popupOpacity = 0;
        for (auto& button : m_buttons) {
            button.isHovered = button.isPressed = false;
            for (auto& item : button.popup.items) item.isHovered = item.isPressed = false;
        }
    }
    if (m_controlsFadeMs == 0) finishControlsFade();
}

void TextboxUI::update(float deltaMs) {
    const float targetControls = areControlsVisible() ? 1.0f : 0.0f;
    if (m_controlsFadeMs <= 0) m_controlsOpacity = targetControls;
    else {
        const float step = std::max(0.0f, deltaMs) / m_controlsFadeMs;
        m_controlsOpacity = std::clamp(m_controlsOpacity + (areControlsVisible() ? step : -step), 0.0f, 1.0f);
    }
    auto effectAlpha=[&](float value,bool visible,int group,int show,int hide){
        const int mode=m_gameState?m_gameState->getR(m_gameState->getR(15)+group):0;
        const int duration=m_gameState?std::max(0,m_gameState->getR(visible?show:hide)):0;
        if(mode==0||duration==0)return visible?1.0f:0.0f;
        const float step=std::max(0.0f,deltaMs)/duration;
        return std::clamp(value+(visible?step:-step),0.0f,1.0f);
    };
    if(m_activePopup&&m_activePopup!=m_popupVisual){m_popupVisual=m_activePopup;m_popupOpacity=0;}
    m_popupOpacity=effectAlpha(m_popupOpacity,m_activePopup!=nullptr,0,19,20);
    if(m_popupOpacity<=0&&!m_activePopup)m_popupVisual=nullptr;
    m_backlogOpacity=effectAlpha(m_backlogOpacity,m_backlogOpen,1,21,22);
    m_saveNoticeMs = std::max(0.0f, m_saveNoticeMs - deltaMs);
    m_promptCursorTimerMs += deltaMs;
    if (m_hidden) return;

    // Buttons are pure static texture swaps (no animation):
    //   inactive        -> normalTex
    //   hovered         -> hoverTex frame 1
    //   pressed         -> hoverTex frame 2
    //   active (toggle) -> hoverTex frame 3 (single static sprite, never blinks)
    //   active+hovered  -> hoverTex frame 4
    //   active+pressed  -> hoverTex frame 5
    // The 6-frame strips (Auto/Skip/Back) carry the active states as frames 3..5.
}

void TextboxUI::openBacklog() {
    if (m_backlog.empty()) return;
    m_backlogOpen = true;
    m_backlogScroll = 0;
    m_backlogHover = -1;
    m_backlogTouch.reset();
    m_autoMode = m_skipMode = false;
    m_dialogueClickPressed = false;
}

void TextboxUI::closeBacklog() {
    m_backlogOpen = false;
    m_backlogHover = -1;
    m_backlogTouch.reset();
}

void TextboxUI::handleBacklogEvent(const SDL_Event& ev) {
    const int oldest = std::max(0, static_cast<int>(m_backlog.size()) - 1);
    auto scrollTo = [&](int offset) {
        m_backlogScroll = std::clamp(offset, 0, oldest);
        m_backlogHover = -1;
    };
    auto dragTo = [&](int y) {
        if (!m_backlogTouch) return;
        const int distance = y - m_backlogTouch->startY;
        constexpr int dragThreshold = 12;
        constexpr int pixelsPerEntry = 48;
        const int magnitude = std::abs(distance);
        if (magnitude < dragThreshold && !m_backlogTouch->dragged) return;
        m_backlogTouch->dragged = true;
        const int steps = magnitude < dragThreshold ? 0 : 1 + (magnitude - dragThreshold) / pixelsPerEntry;
        scrollTo(m_backlogTouch->startScroll + (distance < 0 ? -steps : steps));
    };
    auto selectAt = [&](int x, int y) {
        const int index = backlogEntryAt(x, y);
        if (index < 0) {
            closeBacklog();
        } else if (m_backlog[index].voiceId > 0 && m_audioMgr) {
            m_audioMgr->playVoice(m_backlog[index].voiceId);
        }
    };

    switch (ev.type) {
        case SDL_MOUSEWHEEL:
            if (const int steps = wheelSteps(ev.wheel)) scrollTo(m_backlogScroll + steps);
            break;
        case SDL_KEYDOWN:
            if (ev.key.keysym.sym == SDLK_UP) scrollTo(m_backlogScroll + 1);
            else if (ev.key.keysym.sym == SDLK_DOWN) scrollTo(m_backlogScroll - 1);
            else if (ev.key.keysym.sym == SDLK_ESCAPE) closeBacklog();
            break;
        case SDL_MOUSEMOTION:
            if (ev.motion.which == SDL_TOUCH_MOUSEID) dragTo(ev.motion.y);
            else m_backlogHover = backlogEntryAt(ev.motion.x, ev.motion.y);
            break;
        case SDL_MOUSEBUTTONDOWN:
            if (ev.button.button == SDL_BUTTON_RIGHT) closeBacklog();
            else if (ev.button.button == SDL_BUTTON_LEFT) {
                if (ev.button.which == SDL_TOUCH_MOUSEID) {
                    m_backlogTouch = BacklogTouch{ev.button.y, m_backlogScroll};
                } else {
                    selectAt(ev.button.x, ev.button.y);
                }
            }
            break;
        case SDL_MOUSEBUTTONUP:
            if (ev.button.which == SDL_TOUCH_MOUSEID && ev.button.button == SDL_BUTTON_LEFT && m_backlogTouch) {
                dragTo(ev.button.y);
                const bool tapped = !m_backlogTouch->dragged;
                m_backlogTouch.reset();
                if (tapped) selectAt(ev.button.x, ev.button.y);
            }
            break;
        case SDL_WINDOWEVENT:
            if (ev.window.event == SDL_WINDOWEVENT_FOCUS_LOST) m_backlogTouch.reset();
            break;
    }
}

TextboxAction TextboxUI::handleEvent(const SDL_Event& ev) {
    if (isBacklogOpen()) {
        if (m_backlogOpen) handleBacklogEvent(ev);
        return TextboxAction::None;
    }

    const int wheel = ev.type == SDL_MOUSEWHEEL ? wheelSteps(ev.wheel) : 0;
    if (wheel != 0 && !m_hidden && !m_activePopup) {
        const int previous = m_historyOffset;
        if (wheel < 0 && previous == 0 && m_questionOptions.empty()) {
            m_autoMode = false;
            m_dialogueClickPressed = false;
            return TextboxAction::AdvanceDialogue;
        }
        m_historyOffset = std::clamp(previous + wheel, 0,
                                     std::max(0, static_cast<int>(m_backlog.size()) - 1));
        if (m_historyOffset != previous) {
            m_autoMode = m_skipMode = false;
            m_dialogueClickPressed = false;
        }
        return TextboxAction::None;
    }
    if (m_historyOffset > 0 && !m_activePopup) {
        if ((ev.type == SDL_MOUSEBUTTONDOWN || ev.type == SDL_MOUSEBUTTONUP) &&
            ev.button.button == SDL_BUTTON_LEFT) {
            bool onButton = false;
            for (const auto& button : m_buttons) {
                if (!areControlsVisible()) break;
                SDL_Point point{ev.button.x, ev.button.y};
                if (SDL_PointInRect(&point, &button.rect)) { onButton = true; break; }
            }
            if (!onButton) {
                if (ev.type == SDL_MOUSEBUTTONUP) {
                    SDL_Point point{ev.button.x, ev.button.y};
                    if (SDL_PointInRect(&point, &m_currentStyle.textRect)) {
                        const int index = static_cast<int>(m_backlog.size()) - 1 - m_historyOffset;
                        if (index >= 0 && index < static_cast<int>(m_backlog.size()) &&
                            m_backlog[index].voiceId > 0 && m_audioMgr) {
                            m_audioMgr->playVoice(m_backlog[index].voiceId);
                        }
                    }
                }
                return TextboxAction::None;
            }
        }
        if (ev.type == SDL_KEYDOWN &&
            (ev.key.keysym.sym == SDLK_RETURN || ev.key.keysym.sym == SDLK_SPACE)) {
            m_historyOffset = 0;
            return TextboxAction::None;
        }
    }

    // 2. Unhide textbox if hidden
    if (m_hidden) {
        if (ev.type == SDL_MOUSEBUTTONDOWN || ev.type == SDL_KEYDOWN || wheel < 0) {
            m_hidden = false;
            return TextboxAction::ShowTextbox;
        }
        return TextboxAction::None;
    }

    // 3. Popup Context Menu Handling (if open)
    if (m_activePopup) {
        if (ev.type == SDL_KEYDOWN && ev.key.keysym.sym == SDLK_ESCAPE) {
            m_activePopup = nullptr;
            return TextboxAction::None;
        }

        if (ev.type == SDL_MOUSEMOTION) {
            int mx = ev.motion.x;
            int my = ev.motion.y;
            for (auto& item : m_activePopup->items) {
                SDL_Rect itemDst = {
                    m_activePopup->plateRect.x + item.relX,
                    m_activePopup->plateRect.y + item.relY,
                    item.rect.w,
                    item.rect.h
                };
                item.isHovered = (mx >= itemDst.x && mx < itemDst.x + itemDst.w &&
                                  my >= itemDst.y && my < itemDst.y + itemDst.h);
            }
            return TextboxAction::None;
        }

        if (ev.type == SDL_MOUSEBUTTONDOWN) {
            if (ev.button.button == SDL_BUTTON_RIGHT) {
                m_activePopup = nullptr;
                return TextboxAction::None;
            }
            if (ev.button.button == SDL_BUTTON_LEFT) {
                int mx = ev.button.x;
                int my = ev.button.y;
                for (auto& item : m_activePopup->items) {
                    SDL_Rect itemDst = {
                        m_activePopup->plateRect.x + item.relX,
                        m_activePopup->plateRect.y + item.relY,
                        item.rect.w,
                        item.rect.h
                    };
                    if (mx >= itemDst.x && mx < itemDst.x + itemDst.w &&
                        my >= itemDst.y && my < itemDst.y + itemDst.h) {
                        if (!item.isDisabled) {
                            item.isPressed = true;
                        }
                    }
                }
            }
            return TextboxAction::None;
        }

        if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_LEFT) {
            int mx = ev.button.x;
            int my = ev.button.y;
            bool clickedInsideItem = false;
            int triggeredAction = -1;

            for (auto& item : m_activePopup->items) {
                if (item.isPressed) {
                    item.isPressed = false;
                    SDL_Rect itemDst = {
                        m_activePopup->plateRect.x + item.relX,
                        m_activePopup->plateRect.y + item.relY,
                        item.rect.w,
                        item.rect.h
                    };
                    if (mx >= itemDst.x && mx < itemDst.x + itemDst.w &&
                        my >= itemDst.y && my < itemDst.y + itemDst.h && !item.isDisabled) {
                        clickedInsideItem = true;
                        triggeredAction = item.actionCode;
                    }
                }
            }

            // Close popup
            m_activePopup = nullptr;

            if (clickedInsideItem) {
                switch (triggeredAction) {
                    case 4: return TextboxAction::QuickSaveSlot1;
                    case 5: return TextboxAction::QuickSaveSlot2;
                    case 6: return TextboxAction::QuickSaveSlot3;
                    case 3: return TextboxAction::OpenSaveMenu;
                    case 8: return TextboxAction::QuickLoadSlot1;
                    case 9: return TextboxAction::QuickLoadSlot2;
                    case 10: return TextboxAction::QuickLoadSlot3;
                    case 11: return TextboxAction::QuickLoadLatest;
                    case 7: return TextboxAction::OpenLoadMenu;
                    case 12: return TextboxAction::OpenMenu;
                    case 1: return TextboxAction::ReturnTitle;
                    case 2: return TextboxAction::QuitGame;
                    case 99: default: return TextboxAction::None;
                }
            }

            // Clicked outside popup -> check if clicked on one of the main buttons to toggle another menu
            for (auto& btn : m_buttons) {
                if (!areControlsVisible()) break;
                if (mx >= btn.rect.x && mx < btn.rect.x + btn.rect.w &&
                    my >= btn.rect.y && my < btn.rect.y + btn.rect.h) {
                    if (btn.hasPopup && !btn.popup.items.empty()) {
                        m_activePopup = &btn.popup;
                        for (auto& itm : m_activePopup->items) {
                            itm.isDisabled = !isSlotAvailable(itm.actionCode);
                        }
                    }
                    return TextboxAction::None;
                }
            }

            // Clicked outside completely -> popup closed, do not advance dialogue
            return TextboxAction::None;
        }
        return TextboxAction::None;
    }

    // 4. Mouse Motion (Update button hover state)
    if (ev.type == SDL_MOUSEMOTION) {
        int mx = ev.motion.x;
        int my = ev.motion.y;
        for (auto& btn : m_buttons) {
            if (!areControlsVisible()) break;
            btn.isHovered = (mx >= btn.rect.x && mx < btn.rect.x + btn.rect.w &&
                             my >= btn.rect.y && my < btn.rect.y + btn.rect.h);
        }
        return TextboxAction::None;
    }

    // 6. Mouse Button Down
    if (ev.type == SDL_MOUSEBUTTONDOWN) {
        // Right Click -> Hide Textbox
        if (ev.button.button == SDL_BUTTON_RIGHT) {
            m_hidden = true;
            return TextboxAction::HideTextbox;
        }
        if (ev.button.button == SDL_BUTTON_LEFT) {
            int mx = ev.button.x;
            int my = ev.button.y;
            m_dialogueClickPressed = true;
            for (auto& btn : m_buttons) {
                if (!areControlsVisible()) break;
                if (mx >= btn.rect.x && mx < btn.rect.x + btn.rect.w &&
                    my >= btn.rect.y && my < btn.rect.y + btn.rect.h) {
                    btn.isPressed = true;
                    m_dialogueClickPressed = false;
                }
            }
        }
        return TextboxAction::None;
    }

    // 7. Mouse Button Up (Left Click)
    if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_LEFT) {
        int mx = ev.button.x;
        int my = ev.button.y;
        for (auto& btn : m_buttons) {
            if (!areControlsVisible()) break;
            if (btn.isPressed) {
                btn.isPressed = false;
                if (mx >= btn.rect.x && mx < btn.rect.x + btn.rect.w &&
                    my >= btn.rect.y && my < btn.rect.y + btn.rect.h) {
                    // If button has a popup menu, open it
                    if (btn.hasPopup && !btn.popup.items.empty()) {
                        m_activePopup = &btn.popup;
                        for (auto& itm : m_activePopup->items) {
                            itm.isDisabled = !isSlotAvailable(itm.actionCode);
                        }
                        return TextboxAction::None;
                    }
                    switch (btn.action) {
                        case TextboxAction::HideTextbox: m_hidden=true; break;
                        case TextboxAction::OpenBacklog:
                            openBacklog();
                            return TextboxAction::None;
                        case TextboxAction::ToggleAuto:
                            m_autoMode = !m_autoMode;
                            if (m_autoMode) m_skipMode = false;
                            break;
                        case TextboxAction::ToggleSkip:
                            m_skipMode = !m_skipMode;
                            if (m_skipMode) m_autoMode = false;
                            break;
                        default:
                            break;
                    }
                    return btn.action;
                }
            }
        }

        // Ignore mouse-up whose mouse-down was consumed by a modal.
        if (!m_dialogueClickPressed) return TextboxAction::None;
        m_dialogueClickPressed = false;
        // Clicked anywhere on screen outside buttons -> Advance Dialogue!
        if (m_autoMode) m_autoMode = false;
        return TextboxAction::AdvanceDialogue;
    }

    // 8. Keyboard Shortcuts
    if (ev.type == SDL_KEYDOWN) {
        if (ev.key.keysym.sym == SDLK_SPACE || ev.key.keysym.sym == SDLK_RETURN) {
            if (m_autoMode) m_autoMode = false;
            return TextboxAction::AdvanceDialogue;
        }
        if (ev.key.keysym.sym == SDLK_a) {
            m_autoMode = !m_autoMode;
            if (m_autoMode) m_skipMode = false;
            return TextboxAction::ToggleAuto;
        }
        if (ev.key.keysym.sym == SDLK_s) {
            m_skipMode = !m_skipMode;
            if (m_skipMode) m_autoMode = false;
            return TextboxAction::ToggleSkip;
        }
        if (ev.key.keysym.sym == SDLK_h) {
            m_hidden = true;
            return TextboxAction::HideTextbox;
        }
        if (ev.key.keysym.sym == SDLK_v) {
            return TextboxAction::ReplayVoice;
        }
        if (ev.key.keysym.sym == SDLK_F5) {
            return TextboxAction::QuickSave;
        }
        if (ev.key.keysym.sym == SDLK_F7 || ev.key.keysym.sym == SDLK_F9) {
            return TextboxAction::QuickLoad;
        }
    }

    return TextboxAction::None;
}

void TextboxUI::createPromptCursorTexture(SDL_Renderer* renderer) {
    if (m_promptCursorTex) {
        SDL_DestroyTexture(m_promptCursorTex);
        m_promptCursorTex = nullptr;
    }

    m_cursorSheet=false;
    if (EngineConfig::instance().legacyRetouch) {
        const auto path=resolvePath("res/g/sy/hit.gyu");
        GyuImage sheet;
        if (!path.empty() && GyuLoader::loadFromFile(path,sheet) && sheet.width==140 && sheet.height==36) {
            m_promptCursorTex=GyuLoader::createTexture(renderer,sheet);
            if (m_promptCursorTex) {
                m_cursorSheet=true;
                SDL_SetTextureBlendMode(m_promptCursorTex,SDL_BLENDMODE_BLEND);
                return;
            }
        }
    }
    const int w = 16;
    const int h = 16;
    SDL_Surface* surf = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_RGBA32);
    if (!surf) return;

    SDL_LockSurface(surf);
    uint32_t* pixels = static_cast<uint32_t*>(surf->pixels);
    std::memset(pixels, 0, w * h * 4);

    // Balanced 14px triangle rather than the previous narrow 9px shape.
    const int rowWidths[14] = { 14, 14, 12, 12, 10, 10, 8, 8, 6, 6, 4, 4, 2, 2 };

    // 1. Draw subtle drop shadow (+1, +1)
    for (int y = 0; y < 14; ++y) {
        int rw = rowWidths[y];
        int startX = (w - rw) / 2 + 1;
        int dstY = y + 1;
        if (dstY < h) {
            for (int x = 0; x < rw; ++x) {
                int dstX = startX + x;
                if (dstX < w) {
                    pixels[dstY * w + dstX] = 0xB4140F0A; // RGBA: (10, 15, 20, 180)
                }
            }
        }
    }

    // 2. Draw soft lavender triangle (color 0xC6CAEE from Screenshot 1: R=198, G=202, B=238, A=255)
    for (int y = 0; y < 14; ++y) {
        int rw = rowWidths[y];
        int startX = (w - rw) / 2;
        for (int x = 0; x < rw; ++x) {
            int dstX = startX + x;
            if (dstX < w) {
                pixels[y * w + dstX] = 0xFFEECAc6;
            }
        }
    }

    SDL_UnlockSurface(surf);
    m_promptCursorTex = SDL_CreateTextureFromSurface(renderer, surf);
    SDL_FreeSurface(surf);

    if (m_promptCursorTex) {
        SDL_SetTextureBlendMode(m_promptCursorTex, SDL_BLENDMODE_BLEND);
    }
}

void TextboxUI::renderPromptCursor(SDL_Renderer* renderer, int x, int y, Uint8 alphaByte) {
    if (!m_promptCursorTex) return;

    if (m_cursorSheet) {
        // Nine active frames from the ten-cell PC hitwait sheet.
        const int frame=int(m_promptCursorTimerMs/350.f)%9;
        SDL_Rect src{14*frame,0,14,36},dst{x,y-10,14,36};
        SDL_SetTextureAlphaMod(m_promptCursorTex,alphaByte);
        SDL_RenderCopy(renderer,m_promptCursorTex,&src,&dst);
        return;
    }
    // The original wait marker stays visible and bobs vertically.
    const float phase=m_promptCursorTimerMs*(6.283185307f/760.0f);
    const int bobY=static_cast<int>(std::lround(2.0f*std::sin(phase)));

    SDL_SetTextureAlphaMod(m_promptCursorTex, alphaByte);
    SDL_Rect dst = { x, y + bobY, 16, 16 };
    SDL_RenderCopy(renderer, m_promptCursorTex, nullptr, &dst);
}

bool TextboxUI::isSlotAvailable(int actionCode) const {
    const auto& cfg = EngineConfig::instance();
    if (actionCode == 8) { // Load slot 1
        return fs::exists(cfg.getUserPath("quicksave1.dat")) || fs::exists(cfg.getUserPath("quicksave.dat"));
    }
    if (actionCode == 9) { // Load slot 2
        return fs::exists(cfg.getUserPath("quicksave2.dat"));
    }
    if (actionCode == 10) { // Load slot 3
        return fs::exists(cfg.getUserPath("quicksave3.dat"));
    }
    if (actionCode == 11) { // Load latest
        return fs::exists(cfg.getUserPath("quicksave1.dat")) ||
               fs::exists(cfg.getUserPath("quicksave2.dat")) ||
               fs::exists(cfg.getUserPath("quicksave3.dat")) ||
               fs::exists(cfg.getUserPath("quicksave.dat"));
    }
    return true;
}

std::vector<std::string> TextboxUI::getRenderedLines(TTF_Font* font, const std::string& text, int maxWidth) const {
    std::vector<std::string> result;
    if(text.empty()||!font)return result;
    size_t start=0;
    while(start<text.size()){
        if(text[start]=='\n'){result.emplace_back();++start;continue;}
        size_t end=start,lastSpace=std::string::npos;
        while(end<text.size()&&text[end]!='\n'){
            const unsigned char c=text[end];
            const size_t length=c<128?1:(c&0xe0)==0xc0?2:(c&0xf0)==0xe0?3:(c&0xf8)==0xf0?4:1;
            const size_t next=std::min(text.size(),end+length);
            int w=0,h=0;text_layout::measureLine(font,m_symbols,text.substr(start,next-start),w,h);
            if(maxWidth>0&&w>maxWidth&&end>start)break;
            if(text[end]==' '||text[end]=='\t')lastSpace=end;
            end=next;
        }
        const bool explicitBreak=end<text.size()&&text[end]=='\n';
        if(!explicitBreak&&end<text.size()&&lastSpace!=std::string::npos&&lastSpace>start)end=lastSpace;
        result.push_back(text.substr(start,end-start));
        start=end;
        if(start<text.size()&&text[start]=='\n')++start;
        else while(start<text.size()&&(text[start]==' '||text[start]=='\t'))++start;
    }
    if(!text.empty()&&text.back()=='\n')result.emplace_back();
    return result;
}

void TextboxUI::render(SDL_Renderer* renderer, float alpha, const std::string& liveSpeaker, const std::string& liveText, bool isWaitingInput, int offsetX, int offsetY, float contentAlpha) {
    auto style = m_currentStyle;
    for (SDL_Rect* rect : {&style.plateRect, &style.textRect, &style.speakerRect}) {
        rect->x += offsetX; rect->y += offsetY;
    }
    const bool reviewing = m_historyOffset > 0 && m_historyOffset < static_cast<int>(m_backlog.size());
    const int historyIndex = reviewing ? static_cast<int>(m_backlog.size()) - 1 - m_historyOffset : 0;
    const std::string& speaker = reviewing ? m_backlog[historyIndex].speaker : liveSpeaker;
    const std::string& visibleText = reviewing ? m_backlog[historyIndex].text : liveText;
    const SDL_Color historyColor = {160, 255, 160, 255};
    if (reviewing) isWaitingInput = false;
    if (m_hidden || alpha <= 0.01f) return;

    Uint8 alphaByte = static_cast<Uint8>(std::clamp(alpha * 255.0f, 0.0f, 255.0f));

    // 1. Render Authentic Glassmorphic Textbox Plate
    if (m_plateTexture) {
        SDL_SetTextureAlphaMod(m_plateTexture, alphaByte);
        SDL_RenderCopy(renderer, m_plateTexture, nullptr, &style.plateRect);
    } else {
        // High quality dark fallback if texture could not be loaded
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        const auto color=style.frameMode!=1?style.frameColor:SDL_Color{5,10,20,210};
        SDL_SetRenderDrawColor(renderer, color.r,color.g,color.b,static_cast<Uint8>(color.a*alpha));
        SDL_RenderFillRect(renderer, &style.plateRect);
        if(style.frameMode==1){
            SDL_SetRenderDrawColor(renderer, 100, 140, 200, static_cast<Uint8>(120.0f * alpha));
            SDL_RenderDrawRect(renderer, &style.plateRect);
        }
    }

    // 2. Render Textbox Navigation Buttons
    // Authentic sprite swapping (three visual states, static — never blinking):
    //   inactive        -> normalTex (01_50x.gyu)
    //   hovered         -> hoverTex frame 1 (bright)
    //   pressed         -> hoverTex frame 2
    // Toggle buttons (Auto/Skip) additionally own frames 3..5 of their 6-frame
    // strips: active = frame 3 (single static sprite), active-hover = 4,
    // active-pressed = 5. The original shows exactly one sprite per state.
    if (m_pcControlPlate && style.id<2) {
        SDL_Rect area{626+offsetX,561+offsetY,161,32};
        SDL_SetTextureAlphaMod(m_pcControlPlate,Uint8(alphaByte*m_controlsOpacity));
        std::vector<SDL_Rect> cuts;
        for(const auto& btn:m_buttons)if(btn.hoverTex)
            cuts.push_back({btn.rect.x-626,btn.rect.y-561,btn.rect.w,btn.rect.h});
        renderUiParent(renderer,m_pcControlPlate,area,161,32,cuts);
    }
    for (auto btn : m_buttons) {
        if (m_pcControlPlate && style.id>=2) break;
        if (m_controlsOpacity <= 0.01f) break;
        btn.rect.x += offsetX; btn.rect.y += offsetY;
        const bool isAutoBtn = (btn.id == 5 || btn.normalPath.find("01_505") != std::string::npos);
        const bool isSkipBtn = (btn.id == 6 || btn.id == 184 || btn.normalPath.find("01_504") != std::string::npos);
        const bool isActiveMode = (isAutoBtn && m_autoMode) || (isSkipBtn && m_skipMode);

        int frame = btn.id>=181 && btn.id<=185 && btn.hoverTex ? 0 : -1;
        if (btn.hoverTex && btn.frameCount >= 3 && btn.rect.w > 0) {
            if (isActiveMode) {
                frame = btn.isPressed ? 5 : (btn.isHovered ? 4 : 3);
            } else if (btn.isPressed) {
                frame = 2;
            } else if (btn.isHovered) {
                frame = 1;
            }
        }

        if (frame >= 0 && frame < btn.frameCount) {
            SDL_Rect srcRect = { frame * btn.rect.w, 0, btn.rect.w, btn.rect.h };
            SDL_SetTextureAlphaMod(btn.hoverTex, Uint8(alphaByte * m_controlsOpacity));
            SDL_RenderCopy(renderer, btn.hoverTex, &srcRect, &btn.rect);
        } else if (btn.normalTex) {
            SDL_SetTextureAlphaMod(btn.normalTex, Uint8(alphaByte * m_controlsOpacity));
            SDL_RenderCopy(renderer, btn.normalTex, nullptr, &btn.rect);
        }
    }

    // 2.5 Backlog (history log) menu: while it is open it replaces the live
    //     dialogue (Back button / action 32, layout from def.rld Op 0x2B).
    if (m_backlogOpen || m_backlogOpacity > 0) {
        renderBacklog(renderer, alpha * m_backlogOpacity);
        return;
    }

    alphaByte=Uint8(alphaByte*std::clamp(contentAlpha,0.0f,1.0f));
    // 3. Render Speaker Name
    // In ClearCS noPrintName controls the inline prefix, not the name layer.
    if ((EngineConfig::instance().clearCS() || !style.suppressSpeaker) &&
        !speaker.empty() && style.speakerRect.w>0 && style.speakerRect.h>0) {
        TTF_Font* sFont = getStyleFont(speaker,true);
        if (sFont) {
            MessageClip clip(renderer,style.speakerRect);
            SDL_Color shadowColor = {10, 15, 20, 220};
            if(EngineConfig::instance().legacyRetouch){
                shadowColor=style.id==8 ? SDL_Color{64,64,64,255} : SDL_Color{0,0,0,255};
            }

            // Subtle Drop Shadow
            SDL_Surface* shSurf = text_layout::renderLine(sFont,m_symbols,speaker,shadowColor);
            if (shSurf) {
                SDL_Texture* shTex = SDL_CreateTextureFromSurface(renderer, shSurf);
                SDL_SetTextureAlphaMod(shTex, alphaByte);
                SDL_Rect shDst = {style.speakerRect.x + 1, style.speakerRect.y + 1, shSurf->w, shSurf->h};
                SDL_RenderCopy(renderer, shTex, nullptr, &shDst);
                SDL_FreeSurface(shSurf);
                SDL_DestroyTexture(shTex);
            }

            // Main Speaker Text in Style Color (0xC0FFEE -> soft cream gold)
            SDL_Surface* spkSurf = text_layout::renderLine(sFont,m_symbols,speaker,reviewing ? historyColor : style.speakerColor);
            if (spkSurf) {
                SDL_Texture* spkTex = SDL_CreateTextureFromSurface(renderer, spkSurf);
                SDL_SetTextureAlphaMod(spkTex, alphaByte);
                SDL_Rect spkDst = {style.speakerRect.x, style.speakerRect.y, spkSurf->w, spkSurf->h};
                SDL_RenderCopy(renderer, spkTex, nullptr, &spkDst);
                SDL_FreeSurface(spkSurf);
                SDL_DestroyTexture(spkTex);
            }
        }
    }

    // 4. Render Dialogue Main Text (Wrapped with authentic shadow)
    if (!visibleText.empty()) {
        TTF_Font* tFont = getStyleFont(visibleText,false);
        if (tFont) {
            MessageClip clip(renderer,style.textRect);
            const int textY = style.textRect.y + style.rubyOffset;
            const int lineStep=text_layout::lineStep(style.lineHeight,EngineConfig::instance().fontSize,hasStyle(0)?m_styles.at(0).fontSize:24);
            const auto dialogueLines=getRenderedLines(tFont,visibleText,style.textRect.w);
            SDL_Color shadowColor = {10, 15, 20, 220};
            if(EngineConfig::instance().legacyRetouch){
                shadowColor=style.id==8 ? SDL_Color{64,64,64,255} : SDL_Color{0,0,0,255};
            }

            // Text Drop Shadow
            if(EngineConfig::instance().legacyRetouch){
                if(style.id==3||style.id==7||style.id==9)shadowColor={255,255,255,255};
                if(style.id==4||style.id==5)shadowColor={210,248,248,255};
            }
            SDL_Surface* shSurf = text_layout::renderLines(tFont,dialogueLines,shadowColor,style.textRect.w,lineStep,m_symbols);
            if (shSurf) {
                SDL_Texture* shTex = SDL_CreateTextureFromSurface(renderer, shSurf);
                SDL_SetTextureAlphaMod(shTex, alphaByte);
                SDL_Rect shDst = {style.textRect.x + 1, textY + 1, shSurf->w, shSurf->h};
                SDL_RenderCopy(renderer, shTex, nullptr, &shDst);
                SDL_FreeSurface(shSurf);
                SDL_DestroyTexture(shTex);
            }

            // Main Text in Pure White
            SDL_Surface* txtSurf = text_layout::renderLines(tFont,dialogueLines,reviewing ? historyColor : style.textColor,style.textRect.w,lineStep,m_symbols);
            if (txtSurf) {
                SDL_Texture* txtTex = SDL_CreateTextureFromSurface(renderer, txtSurf);
                SDL_SetTextureAlphaMod(txtTex, alphaByte);
                SDL_Rect txtDst = {style.textRect.x, textY, txtSurf->w, txtSurf->h};
                SDL_RenderCopy(renderer, txtTex, nullptr, &txtDst);
                SDL_FreeSurface(txtSurf);
                SDL_DestroyTexture(txtTex);
            }

            // 5. Render Prompt Cursor (Downward triangle '▼' at end of text line)
            if (isWaitingInput) {
                const auto& lines = dialogueLines;
                if (!lines.empty()) {
                    const std::string& lastLine = lines.back();
                    int lastW = 0, lastH = 0;
                    text_layout::measureLine(tFont,m_symbols,lastLine,lastW,lastH);

                    int lineIdx = static_cast<int>(lines.size()) - 1;
                    int arrowX = style.textRect.x + lastW + 6;
                    // SDL_ttf wrapped surfaces use the font line skip, not the
                    // script's independent line-height setting.
                    // The marker uses the same explicit line spacing as the text.
                    int arrowY = textY + lineIdx * lineStep + std::max(0, (lastH - 14) / 2);

                    arrowX=std::min(arrowX,style.textRect.x+style.textRect.w-16);
                    arrowY=std::min(arrowY,style.textRect.y+style.textRect.h-18);

                    renderPromptCursor(renderer, arrowX, arrowY, alphaByte);
                }
            }
        }
    }

    alphaByte=Uint8(std::clamp(alpha*255.0f,0.0f,255.0f));
    // 6. Render Active Popup Context Menu (QuickSave, QuickLoad, System)
    if (m_popupVisual && m_popupVisual->plateTex && m_popupOpacity > 0) {
        alphaByte=Uint8(alphaByte*m_popupOpacity);
        // Draw Plate
        SDL_SetTextureAlphaMod(m_popupVisual->plateTex, alphaByte);
        SDL_RenderCopy(renderer, m_popupVisual->plateTex, nullptr, &m_popupVisual->plateRect);

        // Draw Items (Highlights or Disabled red 'X')
        for (auto& item : m_popupVisual->items) {
            if (!item.tex) continue;

            SDL_Rect itemDst = {
                m_popupVisual->plateRect.x + item.relX,
                m_popupVisual->plateRect.y + item.relY,
                item.rect.w,
                item.rect.h
            };

            bool available = isSlotAvailable(item.actionCode);
            item.isDisabled = !available;

            if (item.isDisabled) {
                // Frame 2: Disabled (contains authentic red 'X' on left)
                SDL_Rect srcRect = { item.rect.w * 2, 0, item.rect.w, item.rect.h };
                SDL_SetTextureAlphaMod(item.tex, alphaByte);
                SDL_RenderCopy(renderer, item.tex, &srcRect, &itemDst);
            } else if (item.isPressed) {
                // Frame 2: pressed flash
                SDL_Rect srcRect = { item.rect.w * 2, 0, item.rect.w, item.rect.h };
                SDL_SetTextureAlphaMod(item.tex, alphaByte);
                SDL_RenderCopy(renderer, item.tex, &srcRect, &itemDst);
            } else if (item.isHovered) {
                // Frame 1: Hover highlight
                SDL_Rect srcRect = { item.rect.w, 0, item.rect.w, item.rect.h };
                SDL_SetTextureAlphaMod(item.tex, alphaByte);
                SDL_RenderCopy(renderer, item.tex, &srcRect, &itemDst);
            } else {
                // Frame 0: available, idle
                SDL_Rect srcRect = { 0, 0, item.rect.w, item.rect.h };
                SDL_SetTextureAlphaMod(item.tex, alphaByte);
                SDL_RenderCopy(renderer, item.tex, &srcRect, &itemDst);
            }
        }

        // Draw Text Overlay
        if (m_popupVisual->textOverlayTex) {
            SDL_Rect ovDst = {
                m_popupVisual->plateRect.x + m_popupVisual->textOverlayRel.x,
                m_popupVisual->plateRect.y + m_popupVisual->textOverlayRel.y,
                m_popupVisual->textOverlayRect.w,
                m_popupVisual->textOverlayRect.h
            };
            SDL_SetTextureAlphaMod(m_popupVisual->textOverlayTex, alphaByte);
            SDL_RenderCopy(renderer, m_popupVisual->textOverlayTex, nullptr, &ovDst);
        }
    }
}

TTF_Font* TextboxUI::backlogFont() const {
    if (m_historyFont) return m_historyFont;
    if (m_jpFont) return m_jpFont;
    return m_font;
}

int TextboxUI::backlogEntryAt(int x, int y) const {
    const BacklogStyle& bs = m_backlogStyle;
    const int areaX = bs.plateX + bs.itemX;
    const int areaY = bs.plateY + bs.itemY;
    if (x < areaX || x >= areaX + bs.itemW || y < areaY || y >= areaY + bs.itemH) {
        return -1;
    }

    const int n = static_cast<int>(m_backlog.size());
    if (n <= 0) return -1;
    const int bottomIdx = n - 1 - m_backlogScroll;
    const int bottom = areaY + bs.itemH;

    for (int i = bottomIdx; i >= 0; --i) {
        const int slot = bottomIdx - i; // 0 = newest visible entry
        const int top = bottom - (slot + 1) * bs.entryStride;
        if (top + bs.entryHeight <= areaY) break; // scrolled past the top
        if (y >= top && y < top + bs.entryHeight) return i;
    }
    return -1;
}

// Character-based line breaking (Japanese has no spaces): wrap on UTF-8
// codepoint boundaries, at most maxLines lines of at most maxWidth pixels.
std::vector<std::string> TextboxUI::wrapByChar(TTF_Font* font, const std::string& text,
                                               int maxWidth, int maxLines) const {
    std::vector<std::string> lines;
    if (!font || text.empty() || maxWidth <= 0 || maxLines <= 0) return lines;

    std::string cur;
    size_t i = 0;
    while (i < text.size()) {
        size_t len = 1;
        unsigned char c = static_cast<unsigned char>(text[i]);
        if (c >= 0xF0) len = 4;
        else if (c >= 0xE0) len = 3;
        else if (c >= 0xC0) len = 2;
        if (i + len > text.size()) len = 1;
        std::string ch = text.substr(i, len);
        i += len;

        if (ch == "\r") continue;
        if (ch == "\n") {
            lines.push_back(cur);
            cur.clear();
            if (static_cast<int>(lines.size()) >= maxLines) return lines;
            continue;
        }

        std::string test = cur + ch;
        int w = 0, h = 0;
        text_layout::measureLine(font,m_historySymbols?m_historySymbols:m_symbols,test,w,h);
        if (w > maxWidth && !cur.empty()) {
            lines.push_back(cur);
            cur = ch;
            if (static_cast<int>(lines.size()) >= maxLines) return lines;
        } else {
            cur = test;
        }
    }
    if (!cur.empty() && static_cast<int>(lines.size()) < maxLines) lines.push_back(cur);
    return lines;
}

void TextboxUI::renderBacklog(SDL_Renderer* renderer, float alpha) {
    if (alpha <= 0.01f) return;
    Uint8 alphaByte = static_cast<Uint8>(std::clamp(alpha * 255.0f, 0.0f, 255.0f));

    const BacklogStyle& bs = m_backlogStyle;

    // 1. Plate (01_070.gyu, 768x573)
    if (m_backlogPlateTex) {
        SDL_Rect plateDst = { bs.plateX, bs.plateY, 0, 0 };
        SDL_QueryTexture(m_backlogPlateTex, nullptr, nullptr, &plateDst.w, &plateDst.h);
        SDL_SetTextureAlphaMod(m_backlogPlateTex, alphaByte);
        SDL_RenderCopy(renderer, m_backlogPlateTex, nullptr, &plateDst);
    } else {
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, 12, 12, 70, static_cast<Uint8>(235.0f * alpha));
        SDL_Rect plateRect = { bs.plateX, bs.plateY, 768, 573 };
        SDL_RenderFillRect(renderer, &plateRect);
    }

    TTF_Font* font = backlogFont();
    if (!font || m_backlog.empty()) return;

    const int areaX = bs.plateX + bs.itemX;
    const int areaY = bs.plateY + bs.itemY;
    const int msgX = areaX + bs.nameColWidth;
    const int msgW = bs.itemW - bs.nameColWidth;
    if (bs.itemW <= 0 || bs.itemH <= 0 || msgW <= 0) return;
    // DEFBACKLOG defines a scrollable item viewport inside the plate.
    // A partially visible entry must be clipped, not drawn over its border
    // or the Back Log heading. Restore any caller clip when we leave.
    MessageClip backlogClip(renderer, {areaX, areaY, bs.itemW, bs.itemH});
    const int bottom = areaY + bs.itemH;
    const int maxLines = std::max(1, bs.entryHeight / bs.lineHeight);
    const int n = static_cast<int>(m_backlog.size());
    const int bottomIdx = n - 1 - m_backlogScroll;

    // 2. Entries flow bottom-up: the newest entry sits at the bottom of the
    //    item area, older entries stack above it (100px stride each).
    for (int i = bottomIdx; i >= 0; --i) {
        const int slot = bottomIdx - i; // 0 = newest visible entry
        const int top = bottom - (slot + 1) * bs.entryStride;
        if (top + bs.entryHeight <= areaY) break; // fully scrolled past the top
        const BacklogEntry& entry = m_backlog[i];

        // The selection strip contains a speaker icon near the name column.
        // Draw it once, only for a voiced entry under the pointer.
        if (i == m_backlogHover && entry.voiceId > 0 && m_backlogSelTex) {
            SDL_Rect srcRect = {bs.itemW, 0, bs.itemW, bs.lineHeight};
            SDL_Rect dstRect = {areaX, top, bs.itemW, bs.lineHeight};
            SDL_SetTextureAlphaMod(m_backlogSelTex, alphaByte);
            SDL_RenderCopy(renderer, m_backlogSelTex, &srcRect, &dstRect);
        }

        // Speaker name — green (0xA0FFA0) in the 100px name column
        if (!entry.speaker.empty()) {
            SDL_Surface* surf = text_layout::renderLine(font,m_historySymbols?m_historySymbols:m_symbols,entry.speaker,bs.nameColor);
            if (surf) {
                SDL_Texture* tex = SDL_CreateTextureFromSurface(renderer, surf);
                if (tex) {
                    SDL_Rect dst = { areaX, top, surf->w, surf->h };
                    SDL_SetTextureAlphaMod(tex, alphaByte);
                    SDL_RenderCopy(renderer, tex, nullptr, &dst);
                    SDL_DestroyTexture(tex);
                }
                SDL_FreeSurface(surf);
            }
        }

        // Message text — white, wrapped into the message column (max 4 lines)
        std::vector<std::string> lines = wrapByChar(font, entry.text, msgW, maxLines);
        for (int li = 0; li < static_cast<int>(lines.size()); ++li) {
            SDL_Surface* surf = text_layout::renderLine(font,m_historySymbols?m_historySymbols:m_symbols,lines[li],bs.textColor);
            if (surf) {
                SDL_Texture* tex = SDL_CreateTextureFromSurface(renderer, surf);
                if (tex) {
                    SDL_Rect dst = { msgX, top + li * bs.lineHeight, surf->w, surf->h };
                    SDL_SetTextureAlphaMod(tex, alphaByte);
                    SDL_RenderCopy(renderer, tex, nullptr, &dst);
                    SDL_DestroyTexture(tex);
                }
                SDL_FreeSurface(surf);
            }
        }
    }
}
} // namespace OpenEXhibit
