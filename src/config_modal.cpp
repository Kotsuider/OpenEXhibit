#ifdef OPENEXHIBIT_SAILFISH
#include "sailfish_presentation.h"
#endif
#include "config_modal.h"
#include "project_paths.h"
#include "engine_config.h"
#include "gyu_loader.h"
#include "rld_script.h"
#include "save_storage.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
namespace OpenEXhibit {
namespace {
std::vector<std::string> split(const std::string& s,char separator) {
    std::vector<std::string> out; std::stringstream input(s); std::string t;
    while(std::getline(input,t,separator))out.push_back(t);
    if(!s.empty()&&s.back()==separator)out.emplace_back();
    return out;
}
int number(const std::vector<std::string>& v,size_t i) {
    size_t end=0; int n=std::stoi(v.at(i),&end);
    if(end!=v.at(i).size())throw std::runtime_error("invalid Config integer");
    return n;
}
bool asset(const std::string& p){return !p.empty()&&p!="-1"&&p!="*";}
}
ConfigModal::~ConfigModal(){shutdown();}
ConfigModal::Image ConfigModal::readImage(const std::vector<std::string>& v,size_t i,int x,int y,bool key){
    Image result;
    const auto& path=v.at(i);
    if(!asset(path))return result;
    result.rect.x=x+number(v,i+1);result.rect.y=y+number(v,i+2);
    const auto cacheKey=path+(key?"#key":"");
    auto cached=m_textures.find(cacheKey);
    if(cached!=m_textures.end())result.texture=cached->second;
    else {
        GyuImage image;
        if(!GyuLoader::loadFromFile(path,image))throw std::runtime_error("Config resource missing: "+path);
        if(!image.hasAlphaStream&&!image.pixels.empty()){
            const auto r=image.pixels[0],g=image.pixels[1],b=image.pixels[2];
            for(size_t j=0;j<image.pixels.size();j+=4) {
                // Config defines its own panel background key. The generic
                // loader's white-key fallback removes real slider fill and
                // checkbox borders, so replace it rather than adding to it.
                const bool background = key && image.pixels[j]==r &&
                    image.pixels[j+1]==g && image.pixels[j+2]==b;
                image.pixels[j+3]=background?0:255;
            }
        }
        result.texture=GyuLoader::createTexture(m_renderer,image);
        if(!result.texture)throw std::runtime_error(SDL_GetError());
        m_textures[cacheKey]=result.texture;
    }
    SDL_QueryTexture(result.texture,nullptr,nullptr,&result.rect.w,&result.rect.h);
    return result;
}
void ConfigModal::readSlider(const std::vector<std::string>& v,size_t i,int page,int item,int x,int y,int reg){
    if(!asset(v.at(i+2)))return;
    Control c;c.slider=true;c.page=page;c.item=item;c.reg=reg;
    // Original createConfigPageItem attaches sliders to the page-art layer;
    // toggles use the main-frame layer. Include the page's Def offset here.
    if(page>=0&&size_t(page)<m_pages.size()){
        x+=m_pages[page].rect.x-m_background.rect.x;
        y+=m_pages[page].rect.y-m_background.rect.y;
    }
    c.image=readImage(v,i+2,x,y);c.pin=readImage(v,i+5,0,0);
    c.image.rect.w=number(v,i);c.image.rect.h=number(v,i+1);
    if(c.image.rect.w<=0||c.image.rect.h<=0)throw std::runtime_error("invalid Config slider size");
    c.minimum=number(v,i+12);c.maximum=number(v,i+13);c.step=std::max(1,number(v,i+14));
    if(c.maximum<=c.minimum)throw std::runtime_error("invalid Config slider range");
    m_controls.push_back(c);
}
void ConfigModal::readToggle(const std::vector<std::string>& v,size_t i,int page,int item,int x,int y,int reg,int group,int choice){
    if(!asset(v.at(i)))return;
    Control c;c.page=page;c.item=item;c.reg=reg;c.group=group;c.choice=choice;
    c.image=readImage(v,i,x,y,true);c.image.rect.w/=6;
    m_controls.push_back(c);
}
void ConfigModal::parse(const std::string& definition,int version){
    const auto sections=split(definition,';');
    if(sections.size()!=5)throw std::runtime_error("Config requires header and four page sections");
    auto h=split(sections[0],',');if(h.size()!=22)throw std::runtime_error("invalid Config header");
    m_tabCount=number(h,4);if(m_tabCount<1||m_tabCount>4)throw std::runtime_error("unsupported Config page count");
    m_side=readImage(h,5,0,0);m_labels=readImage(h,8,m_side.rect.x,m_side.rect.y);
    m_tab=readImage(h,11,m_side.rect.x,m_side.rect.y,true);m_tab.rect.w/=3;
    m_stepX=number(h,14);m_stepY=number(h,15);
    m_exit=readImage(h,16,m_side.rect.x,m_side.rect.y,true);m_exit.rect.w/=3;
    m_background=readImage(h,19,0,0);
    for(int i=0;i<m_tabCount;++i)m_tabs.push_back({m_tab.rect.x+i*m_stepX,m_tab.rect.y+i*m_stepY,m_tab.rect.w,m_tab.rect.h});
    // Replace panel regions with state sprites using the panel's original alpha.
    // These state strips carry RGB already matted against the side-panel colour.
    GyuImage side;
    if(!GyuLoader::loadFromFile(h[5],side))throw std::runtime_error("Config panel mask unavailable");
    auto masked=[&](const std::string& path,const SDL_Rect& rect,const std::string& key){
        GyuImage image;
        if(!GyuLoader::loadFromFile(path,image))throw std::runtime_error("Config tab strip unavailable");
        if(!image.hasAlphaStream){
            for(int y=0;y<image.height;++y)for(int x=0;x<image.width;++x){
                const int px=rect.x-m_side.rect.x+x%rect.w,py=rect.y-m_side.rect.y+y;
                image.pixels[(y*image.width+x)*4+3]=px>=0&&px<side.width&&py>=0&&py<side.height?
                    side.pixels[(py*side.width+px)*4+3]:0;
            }
        }
        auto* texture=GyuLoader::createTexture(m_renderer,image);
        if(!texture)throw std::runtime_error(SDL_GetError());
        m_textures[key]=texture;return Image{texture,rect};
    };
    for(size_t i=0;i<m_tabs.size();++i)m_tabImages.push_back(masked(h[11],m_tabs[i],"#tab:"+std::to_string(i)));
    m_exit=masked(h[16],m_exit.rect,"#exit");
    for(int page=0;page<4;++page){
        auto v=split(sections[page+1],',');
        const size_t expected[]={version?147u:144u,version==2?44u:42u,438u,36u};
        if(v.size()!=expected[page])throw std::runtime_error("invalid Config page "+std::to_string(page));
        auto content=readImage(v,0,m_background.rect.x,m_background.rect.y);m_pages.push_back(content);
        // Item coordinates are relative to the main frame, not to page artwork.
        const int x=m_background.rect.x,y=m_background.rect.y;
        if(page==0){
            for(int j=0;j<9;++j)readToggle(v,3+j*3,page,j,x,y,-1,j/3,2-j%3);
            for(int j=0;j<6;++j){
                const size_t at=30+j*4;const size_t before=m_controls.size();
                readToggle(v,at,page,9+j,x,y,-1,-1);
                if(m_controls.size()>before)m_controls.back().flag=number(v,at+3);
            }
            for(int j=0;j<6;++j)readSlider(v,54+j*15,page,17+j,x,y,17+j);
            if(version){const size_t before=m_controls.size();readToggle(v,144,page,23,x,y,-1,-1);if(m_controls.size()>before)m_controls.back().fullscreen=true;}
        }else if(page==1){
            for(int j=0;j<3;++j)readToggle(v,3+j*3,page,2+j,x,y,-1,2,2-j);
            readSlider(v,12,page,0,x,y,13);readSlider(v,27,page,1,x,y,12);
        }else if(page==2){
            for(int j=0;j<15;++j){
                const size_t at=3+j*29;if(!asset(v.at(at)))continue;
                const int voice=number(v,at+25);
                const int volumeReg=j<3?32+j*3:44+voice*2;
                const int muteReg=j<3?31+j*3:43+voice*2;
                const int pageX=m_pages[page].rect.x,pageY=m_pages[page].rect.y;
                // Group order: playback check, channel-enable check, slider, sample label.
                auto before=m_controls.size();readToggle(v,at,page,j*4,pageX,pageY,-1,-1);
                if(m_controls.size()>before){auto& c=m_controls.back();c.frames=4;int w=0;SDL_QueryTexture(c.image.texture,nullptr,nullptr,&w,nullptr);c.image.rect.w=w/4;c.preview=true;c.voice=j>=3?voice:-1;c.sample=number(v,at+24);}
                before=m_controls.size();readToggle(v,at+3,page,j*4+1,pageX,pageY,muteReg,-1);
                if(m_controls.size()>before){auto& c=m_controls.back();c.inverse=true;c.voice=j>=3?voice:-1;c.frames=4;int w=0;SDL_QueryTexture(c.image.texture,nullptr,nullptr,&w,nullptr);c.image.rect.w=w/4;}
                before=m_controls.size();readSlider(v,at+6,page,j*4+2,x,y,volumeReg);
                if(m_controls.size()>before){auto& c=m_controls.back();c.voice=j>=3?voice:-1;
                    if(v.at(at+28)!="-1")for(const auto& id:split(v[at+28],'.'))c.voices.push_back(std::stoi(id));
                }
                before=m_controls.size();readToggle(v,at+21,page,j*4+3,pageX,pageY,-1,-1);
                if(m_controls.size()>before){auto& c=m_controls.back();c.frames=3;int w=0;SDL_QueryTexture(c.image.texture,nullptr,nullptr,&w,nullptr);c.image.rect.w=w/3;c.preview=true;c.voice=voice;c.sample=number(v,at+24);}
                if(v.at(at+28)!="-1"){
                    std::vector<int> ids;for(const auto& id:split(v[at+28],'.'))ids.push_back(std::stoi(id));
                    for(auto& c:m_controls)if(c.page==2&&c.item/4==j&&c.voice>=0)c.voices=ids;
                }
            }
        }else{
            auto before=m_controls.size();readToggle(v,3,page,0,x,y,23,-1);if(m_controls.size()>before)m_controls.back().mask=1;
            before=m_controls.size();readSlider(v,6,page,1,x,y,24);if(m_controls.size()>before){m_controls.back().mask=0xf000;m_controls.back().shift=12;m_controls.back().inverse=true;}
            before=m_controls.size();readSlider(v,21,page,2,x,y,24);if(m_controls.size()>before)m_controls.back().mask=0xfff;
        }
    }
}
bool ConfigModal::init(SDL_Renderer* renderer,TTF_Font* font,AudioManager* audio,GameState* state){
    shutdown();m_renderer=renderer;m_audio=audio;m_state=state;
    m_simpleFont=nullptr;
    m_currentTab=0;
    if(EngineConfig::instance().legacyRetouch && font && state) {
        m_simpleFont=font;
        m_currentTab=2;
        m_exit.rect={550,151,72,36};
        for (int i=0;i<6;++i) {
            Control c;
            c.page=2;
            c.image.rect={332,206+i*42,270,32};
            if (i<4) {
                c.slider=true;
                c.maximum=i==3?120:256;
                c.reg=i==3?12:32+i*3;
                c.item=i==3?17:2+i*4;
            } else if (i==4) c.flag=120;
            else c.fullscreen=true;
            m_controls.push_back(c);
        }
        m_valid=true;
        sync();
        return true;
    }
    try{
        RldScript script;
        if(!script.loadFromFile(EngineConfig::instance().resolvePath("rld/def.rld")))throw std::runtime_error("def.rld unavailable");
        for(const auto& op:script.getOpcodes())if(op.op==0x28&&!op.strs.empty()){
            // v2 extends the second page after the two sliders.
            parse(op.strs[0],op.parameterVersion);
            m_valid=true;sync();return true;
        }
        throw std::runtime_error("Config 0x28 is not defined");
    }catch(const std::exception& e){std::cerr<<"[Config] "<<e.what()<<'\n';shutdown();return false;}
}
void ConfigModal::shutdown(){if(m_active){save();for(int group=0;group<15;++group)stopPreview(group);}for(auto& p:m_textures)SDL_DestroyTexture(p.second);m_textures.clear();m_controls.clear();m_pages.clear();m_tabs.clear();m_tabImages.clear();m_dirty.clear();m_active=m_valid=false;}
int ConfigModal::readValue(const Control& c)const{
    if(!m_state)return 0;
    if(c.preview)return m_activePreviews.count(c.item/4)?1:0;
    if(c.fullscreen){auto* w=SDL_RenderGetWindow(m_renderer);return w&&(SDL_GetWindowFlags(w)&SDL_WINDOW_FULLSCREEN)?1:0;}
    if(c.group>=0)return m_state->getR(m_state->getR(15)+c.group)==c.choice;
    if(c.flag>=0){
        if(c.flag==120)return (m_state->getR(10)&0xf0)!=0;
        const int bit=c.flag<32?c.flag:c.flag==126?0:c.flag==127?2:c.flag==129?3:c.flag==130?4:-1;
        return bit>=0?((unsigned(m_state->getR(m_state->getR(15)+4))>>bit)&1):0;
    }
    if(c.reg<0)return 0;
    int reg=c.voice>=0&&!m_state->getR(30)?(c.slider?41:40):c.reg;
    int value=m_state->getR(reg);if(c.mask>=0)value=(value&c.mask)>>c.shift;
    if(c.inverse)value=c.slider?c.maximum-value:!value;
    return value;
}
void ConfigModal::sync(){for(auto& c:m_controls)c.value=std::clamp(readValue(c),c.minimum,c.maximum);}
void ConfigModal::setRegister(int index,int value){if(index<0)return;m_state->setR(index,value);m_dirty.insert(index);}
void ConfigModal::writeValue(Control& c,int value){
    c.value=std::clamp(value,c.minimum,c.maximum);if(!m_state)return;
    int result=c.inverse?(c.slider?c.maximum-c.value:!c.value):c.value;
    if(c.mask>=0)result=(m_state->getR(c.reg)&~c.mask)|((result<<c.shift)&c.mask);
    if(c.voice>=0){
        const bool perCharacter=m_state->getR(30)!=0;
        setRegister(perCharacter?c.reg:(c.slider?41:40),result);
        if(perCharacter)for(int id:c.voices)setRegister((c.slider?44:43)+2*id,result);
    }else setRegister(c.reg,result);
    if(m_audio&&c.page==2&&c.slider){
        if(c.item==2)m_audio->setBgmVolume(m_state->getR(31)?0:c.value);
        else if(c.item==6)m_audio->setEnvironmentVolume(m_state->getR(34)?0:c.value);
        else if(c.item==10)m_audio->setSfxVolume(m_state->getR(37)?0:c.value);
    }
}
void ConfigModal::click(Control& c){
    if(c.fullscreen){auto* w=SDL_RenderGetWindow(m_renderer);if(w)SDL_SetWindowFullscreen(w,readValue(c)?0:SDL_WINDOW_FULLSCREEN_DESKTOP);}
    else if(c.group>=0){setRegister(m_state->getR(15)+c.group,c.choice);}
    else if(c.flag>=0){
        const bool on=!readValue(c);
        if(c.flag==120)setRegister(10,(m_state->getR(10)&~0xf0)|(on?0x10:0));
        else{
            int bit=c.flag<32?c.flag:c.flag==126?0:c.flag==127?2:c.flag==129?3:c.flag==130?4:-1;
            if(bit>=0){int reg=m_state->getR(15)+4;unsigned mask=1u<<bit;setRegister(reg,(unsigned(m_state->getR(reg))&~mask)|(on?mask:0));}
        }
    }else if(c.preview){
        const int group=c.item/4;
        const int muteReg=group<3?31+group*3:(m_state->getR(30)?43+c.voice*2:40);
        if(m_state->getR(muteReg)){stopPreview(group);sync();return;}
        if(m_activePreviews.count(group))stopPreview(group);
        else if(m_audio&&c.sample>=0){
            bool playing=false;
            if(c.voice>=0){
                for(int other=3;other<15;++other)stopPreview(other);
                const int reg=m_state->getR(30)?44+2*c.voice:41;
                m_audio->setVoiceVolume(m_state->getR(reg));
                m_audio->playVoice(c.sample);playing=m_audio->isVoicePlaying();m_previewVoice=true;
            }else if(group==0){
                m_audio->playBgm(c.sample,0,256,true);playing=Mix_PlayingMusic()!=0;m_previewMusic=true;
            }else{
                playing=m_audio->playSfx(c.sample,0,256,256,-1,group,group==1)>=0;
            }
            if(playing)m_activePreviews.insert(group);
        }
    }else{
        writeValue(c,!readValue(c));
        if(c.page==2&&c.item%4==1&&!readValue(c))stopPreview(c.item/4);
        if(m_audio&&c.page==2){if(c.item==1)m_audio->setBgmVolume(m_state->getR(31)?0:m_state->getR(32));if(c.item==5)m_audio->setEnvironmentVolume(m_state->getR(34)?0:m_state->getR(35));if(c.item==9)m_audio->setSfxVolume(m_state->getR(37)?0:m_state->getR(38));}
    }
    sync();
}
void ConfigModal::drag(Control& c,int x){
    const auto& rect=c.image.rect;
    const double ratio=std::clamp(double(x-rect.x)/std::max(1,rect.w-1),0.0,1.0);
    const int value=c.minimum+int(std::lround(ratio*(c.maximum-c.minimum)/c.step))*c.step;
    writeValue(c,value);
}
void ConfigModal::open(){if(!m_valid){SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"Config","Could not read Config definition from def.rld. See log.",SDL_RenderGetWindow(m_renderer));return;}m_active=true;m_closing=false;m_alpha=m_state->getR(m_state->getR(15)+1)==0?1.0f:0.0f;m_drag=m_hover=-1;m_previewMusic=m_previewVoice=false;m_activePreviews.clear();
    if(m_audio){m_previousSound=m_audio->nativeSound();}
    sync();}
void ConfigModal::save(){
    try {

    if(m_dirty.empty()||!m_state)return;
    const auto& cfg=EngineConfig::instance();const std::string filename=cfg.className+".system.dat";
    const bool systemExists=std::filesystem::exists(utf8Path(cfg.getUserPath(filename)));
    auto bytes=systemExists?readSaveBytes(cfg.getUserPath(filename)):std::vector<uint8_t>{};
    if(!systemExists){
        const auto& regs=m_state->getAllRegisters();const uint32_t length=6,count=uint32_t(regs.size());
        bytes.resize(14+count*4);std::memcpy(bytes.data(),&length,4);std::memcpy(bytes.data()+4,"FCReg\0",6);std::memcpy(bytes.data()+10,&count,4);std::memcpy(bytes.data()+14,regs.data(),count*4);
    }
    if(bytes.size()<14||std::memcmp(bytes.data()+4,"FCReg\0",6)!=0){std::cerr<<"[Config] Refusing to replace invalid system data\n";return;}
    uint32_t length=0,count=0;std::memcpy(&length,bytes.data(),4);std::memcpy(&count,bytes.data()+10,4);
    if(length!=6||count>(bytes.size()-14)/4){std::cerr<<"[Config] Invalid system register count\n";return;}
    for(int i:m_dirty){if(i<0||unsigned(i)>=count){std::cerr<<"[Config] Register outside system data\n";return;}int32_t value=m_state->getR(i);std::memcpy(bytes.data()+14+i*4,&value,4);}
    std::string error;if(commitSaveIndex(cfg.userFolder,filename,bytes,error))m_dirty.clear();else std::cerr<<"[Config] "<<error<<'\n';
    }catch(const std::exception& error){std::cerr<<"[Config] System settings save failed: "<<error.what()<<'\n';}
}
void ConfigModal::stopPreview(int group){
    if(!m_activePreviews.erase(group)||!m_audio)return;
    if(group==0)m_audio->stopBgm(0);
    else if(group<3)m_audio->stopConfigPreview(group);
    else m_audio->stopVoice();
}
void ConfigModal::update(float delta){
    if(!m_active)return;
    const bool immediate=m_state->getR(m_state->getR(15)+1)==0;
    const int duration=std::max(0,m_state->getR(m_closing?22:21));
    const float step=immediate||duration==0?1.0f:std::max(0.0f,delta)/duration;
    m_alpha=std::clamp(m_alpha+(m_closing?-step:step),0.0f,1.0f);
    if(m_closing&&m_alpha<=0){m_active=false;m_closing=false;return;}
    if(!m_audio)return;
    if(!m_audio->isVoicePlaying()){
        for(int group=3;group<15;++group)m_activePreviews.erase(group);
    }
}
void ConfigModal::close(){
    for(int group=0;group<15;++group)stopPreview(group);
    if(m_audio){
        if(m_previewVoice)m_audio->stopVoice();
        if(m_previewMusic){if(m_previousSound[1]>=0)m_audio->playBgm(m_previousSound[1],0,m_previousSound[2],(m_previousSound[0]&1)!=0,m_previousSound[3],(m_previousSound[0]&2)!=0);else m_audio->stopBgm();}
    }
    save();m_drag=-1;
    if(m_state->getR(m_state->getR(15)+1)!=0&&m_state->getR(22)>0)m_closing=true;
    else m_active=false;
}
void ConfigModal::handleEvent(const SDL_Event& ev){
    if(!m_active||m_closing)return;
    if(ev.type==SDL_KEYDOWN&&ev.key.keysym.sym==SDLK_ESCAPE){close();return;}
    if(ev.type==SDL_MOUSEBUTTONDOWN&&ev.button.button==SDL_BUTTON_RIGHT){close();return;}
    if(ev.type==SDL_MOUSEMOTION){
        SDL_Point p{ev.motion.x,ev.motion.y};m_hover=-1;
        for(size_t i=0;i<m_controls.size();++i)if(m_controls[i].page==m_currentTab&&SDL_PointInRect(&p,&m_controls[i].image.rect))m_hover=int(i);
        if(m_drag>=0)drag(m_controls[m_drag],p.x);
    }
    if(ev.type==SDL_MOUSEBUTTONUP&&ev.button.button==SDL_BUTTON_LEFT)m_drag=-1;
    if(ev.type!=SDL_MOUSEBUTTONDOWN||ev.button.button!=SDL_BUTTON_LEFT)return;
    SDL_Point p{ev.button.x,ev.button.y};
    if(SDL_PointInRect(&p,&m_exit.rect)){close();return;}
    for(size_t i=0;i<m_tabs.size();++i)if(SDL_PointInRect(&p,&m_tabs[i])){m_currentTab=int(i);m_drag=-1;return;}
    for(size_t i=0;i<m_controls.size();++i){auto& c=m_controls[i];if(c.page!=m_currentTab||!SDL_PointInRect(&p,&c.image.rect))continue;if(c.slider){m_drag=int(i);drag(c,p.x);}else click(c);return;}
}
void ConfigModal::renderSimple(SDL_Renderer* renderer) {
    const auto alpha=Uint8(m_alpha*255);
    SDL_BlendMode previous;
    SDL_GetRenderDrawBlendMode(renderer,&previous);
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
    auto fill=[&](SDL_Rect r,int red,int green,int blue){
        SDL_SetRenderDrawColor(renderer,red,green,blue,alpha);
        SDL_RenderFillRect(renderer,&r);
    };
    auto label=[&](int x,int y,const std::string& value){
        auto* surface=TTF_RenderUTF8_Blended(m_simpleFont,value.c_str(),{249,245,231,255});
        if(!surface)return;
        auto* texture=SDL_CreateTextureFromSurface(renderer,surface);
        if(texture){
            SDL_SetTextureAlphaMod(texture,alpha);
            SDL_Rect rect{x,y,surface->w,surface->h};
            SDL_RenderCopy(renderer,texture,nullptr,&rect);
            SDL_DestroyTexture(texture);
        }
        SDL_FreeSurface(surface);
    };
    fill({162,136,476,348},184,154,120);
    fill({164,138,472,344},30,36,54);
    label(182,156,"設定");
    fill(m_exit.rect,67,84,107);
    label(552,157,"閉じる");
    const char* names[]={"音楽","環境音","効果音","自動送り","未読スキップ","全画面"};
    for (int i=0;i<6;++i){
        auto& c=m_controls[i];
        const auto& r=c.image.rect;
        label(182,r.y+4,names[i]);
        fill(r,52,65,88);
        if (c.slider) fill({r.x,r.y,r.w*c.value/c.maximum,r.h},52,113,136);
        label(r.x+8,r.y+4,c.slider?std::to_string(c.value):(c.value?"ON":"OFF"));
        if (m_hover==i) fill({r.x,r.y+r.h-2,r.w,2},245,207,156);
    }
    SDL_SetRenderDrawBlendMode(renderer,previous);
}

void ConfigModal::render(SDL_Renderer* renderer){
    if(!m_active)return;
    if(m_simpleFont){renderSimple(renderer);return;}
    for(const auto& entry:m_textures)SDL_SetTextureAlphaMod(entry.second,Uint8(m_alpha*255));
    auto draw=[&](const Image& i){if(i.texture)SDL_RenderCopy(renderer,i.texture,nullptr,&i.rect);};
    draw(m_background);draw(m_pages[m_currentTab]);
    // Do not blend the panel twice beneath the replacement tab/exit regions.
    std::vector<SDL_Rect> regions{m_side.rect};
    auto cuts=m_tabs;cuts.push_back(m_exit.rect);
    for(const auto& cut:cuts){
        std::vector<SDL_Rect> next;
        for(const auto& rect:regions){
            SDL_Rect overlap;
            if(!SDL_IntersectRect(&rect,&cut,&overlap)){next.push_back(rect);continue;}
            if(overlap.y>rect.y)next.push_back({rect.x,rect.y,rect.w,overlap.y-rect.y});
            if(overlap.y+overlap.h<rect.y+rect.h)next.push_back({rect.x,overlap.y+overlap.h,rect.w,rect.y+rect.h-overlap.y-overlap.h});
            if(overlap.x>rect.x)next.push_back({rect.x,overlap.y,overlap.x-rect.x,overlap.h});
            if(overlap.x+overlap.w<rect.x+rect.w)next.push_back({overlap.x+overlap.w,overlap.y,rect.x+rect.w-overlap.x-overlap.w,overlap.h});
        }
        regions=std::move(next);
    }
    for(const auto& rect:regions){SDL_Rect src{rect.x-m_side.rect.x,rect.y-m_side.rect.y,rect.w,rect.h};SDL_RenderCopy(renderer,m_side.texture,&src,&rect);}
    int mx=0,my=0;SDL_GetMouseState(&mx,&my);SDL_Point mouse{mx,my};
#ifdef OPENEXHIBIT_SAILFISH
    mouse=sailfish::mapPointer(renderer,mx,my);
#endif
    for(size_t i=0;i<m_tabs.size();++i){int frame=m_currentTab==int(i)?2:SDL_PointInRect(&mouse,&m_tabs[i])?1:0;SDL_Rect src{frame*m_tab.rect.w,0,m_tab.rect.w,m_tab.rect.h};SDL_RenderCopy(renderer,m_tabImages[i].texture,&src,&m_tabs[i]);}
    if(m_exit.texture){SDL_Rect src{SDL_PointInRect(&mouse,&m_exit.rect)?m_exit.rect.w:0,0,m_exit.rect.w,m_exit.rect.h};SDL_RenderCopy(renderer,m_exit.texture,&src,&m_exit.rect);}
    draw(m_labels);
    for(size_t i=0;i<m_controls.size();++i){const auto& c=m_controls[i];if(c.page!=m_currentTab||!c.image.texture)continue;
        if(!c.slider){int state=c.frames==6?((readValue(c)?3:0)+(m_hover==int(i)?1:0)):m_hover==int(i)?1:0;if(c.frames==4)state=(readValue(c)?1:0)+(m_hover==int(i)?2:0);
            SDL_Rect src{state*c.image.rect.w,0,c.image.rect.w,c.image.rect.h};SDL_RenderCopy(renderer,c.image.texture,&src,&c.image.rect);
        }else{
            const double ratio=std::clamp(double(c.value-c.minimum)/(c.maximum-c.minimum),0.0,1.0);
            int w=0,h=0;SDL_QueryTexture(c.image.texture,nullptr,nullptr,&w,&h);const int frameH=h/4;
            SDL_Rect src{0,(m_drag==int(i)?3:1)*frameH,w,frameH};SDL_RenderCopy(renderer,c.image.texture,&src,&c.image.rect);
            const int filled=int(ratio*w);if(filled>0){src={0,(m_drag==int(i)?2:0)*frameH,filled,frameH};SDL_Rect dst=c.image.rect;dst.w=int(ratio*dst.w);SDL_RenderCopy(renderer,c.image.texture,&src,&dst);}
            if(c.pin.texture){SDL_Rect dst=c.pin.rect;dst.x=c.image.rect.x+int(ratio*std::max(0,c.image.rect.w-dst.w));dst.y+=c.image.rect.y;draw(Image{c.pin.texture,dst});}
        }
    }
}
}
