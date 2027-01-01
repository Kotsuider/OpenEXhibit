#include "enhanced_save.h"
#include "engine_config.h"
#include <cstring>
#include <cmath>
#include <stdexcept>
namespace OpenEXhibit {
namespace {
struct Writer {
    std::vector<uint8_t> data;
    void n(uint32_t v){for(int i=0;i<4;++i)data.push_back(uint8_t(v>>(8*i)));}
    void wide(uint64_t v){n(uint32_t(v));n(uint32_t(v>>32));}
    void f(float v){uint32_t bits;std::memcpy(&bits,&v,4);n(bits);}
    void b(bool v){n(v?1:0);}
    void bytes(const std::vector<uint8_t>& v){n(uint32_t(v.size()));data.insert(data.end(),v.begin(),v.end());}
    void s(const std::string& v){n(uint32_t(v.size()));data.insert(data.end(),v.begin(),v.end());}
};
struct Reader {
    const std::vector<uint8_t>& data;size_t at{0};
    uint32_t n(){if(data.size()-at<4)throw std::runtime_error("Truncated enhanced save");uint32_t v=0;for(int i=0;i<4;++i)v|=uint32_t(data[at++])<<(8*i);return v;}
    uint64_t wide(){const auto low=n();return uint64_t(low)|(uint64_t(n())<<32);}
    int i(){const auto bits=n();int32_t value;std::memcpy(&value,&bits,4);return value;}
    float f(){const auto bits=n();float v;std::memcpy(&v,&bits,4);if(!std::isfinite(v))throw std::runtime_error("Invalid saved number");return v;}
    bool b(){const auto v=n();if(v>1)throw std::runtime_error("Invalid saved flag");return v!=0;}
    size_t count(){const auto v=n();if(v>1000000||v>(data.size()-at)/4)throw std::runtime_error("Invalid saved count");return v;}
    std::vector<uint8_t> bytes(){const auto v=n();if(v>data.size()-at)throw std::runtime_error("Invalid saved length");std::vector<uint8_t> out(data.begin()+at,data.begin()+at+v);at+=v;return out;}
    std::string s(){const auto v=bytes();return std::string(v.begin(),v.end());}
};
}
uint64_t EnhancedSaveState::fingerprint(const std::vector<uint8_t>& bytes){uint64_t h=14695981039346656037ull;for(auto c:bytes){h^=c;h*=1099511628211ull;}return h;}
std::vector<uint8_t> EnhancedSaveState::serialize() const {
    Writer w;w.s(script);w.wide(scriptHash);w.wide(ip);
    w.n(uint32_t(callstack.size()));for(auto n:callstack)w.wide(n);
    w.n(uint32_t(registers.size()));for(auto n:registers)w.n(uint32_t(n));
    w.n(uint32_t(strings.size()));for(const auto& s:strings)w.s(s);
    w.b(checkpointValid);if(checkpointValid)w.bytes(checkpoint.serialize());
    w.n(blockId);w.n(background);w.n(bgm);w.n(bgmVolume);w.b(bgmLoop);
    w.s(speaker);w.s(text);w.n(voice);w.b(question);w.b(textboxVisible);w.b(hidden);w.n(questionRegister);
    w.b(customCamera);for(float n:{camera.x,camera.y,camera.w,camera.h})w.f(n);
    w.n(uint32_t(characters.size()));
    for(const auto& c:characters){for(int n:{c.charId,c.poseId,c.faceId,c.drawSlot,c.slot,c.offsetX,c.offsetY,c.layerBuffer})w.n(n);w.f(c.currentSlotPos);w.f(c.alpha);w.b(c.visible);}
    w.n(uint32_t(layers.size()));
    for(const auto& l:layers){w.s(l.texturePath);for(int n:{l.layerId,l.x,l.y,l.offsetX,l.offsetY,l.width,l.height})w.n(n);
        w.b(l.visible);w.b(l.hasColor);w.f(l.alpha);w.n(uint32_t(l.color.r)|(uint32_t(l.color.g)<<8)|(uint32_t(l.color.b)<<16)|(uint32_t(l.color.a)<<24));
        w.n(uint32_t(l.buttons.size()));for(const auto& b:l.buttons){w.s(b.texturePath);for(int n:{b.buttonId,b.offsetX,b.offsetY,b.width,b.height})w.n(n);w.b(b.isEnabled);}}
    w.n(uint32_t(options.size()));for(const auto& item:options){w.n(item.first);w.s(item.second);}
    if(controlsDepth<0)throw std::runtime_error("Invalid controls depth");
    w.n(0x31565443);w.n(uint32_t(controlsDepth)); // Optional CTV1 extension
    if(callBlockCounters.size()!=callstack.size())throw std::runtime_error("Invalid block counter stack");
    w.n(0x31564b42);w.n(scriptBlockCounter); // Optional BKV1 extension
    w.n(uint32_t(callBlockCounters.size()));for(auto n:callBlockCounters)w.n(n);
    w.n(0x314e4543);w.n(uint32_t(characters.size())); // CEN1: original C_ENTER persistent state
    for(const auto& c:characters){w.n(c.enterOffsetX);w.n(c.enterOffsetY);w.n(c.effectKind);w.n(c.effectValue);}
    w.n(0x314f4d43); // Optional CMO1: prepared character group3 programs
    w.n(uint32_t(preparedCharacters.size()));
    for(const auto& m:preparedCharacters){
        for(int n:{m.character,m.slot,m.curve,m.startX,m.startY,m.targetX,m.targetY,m.drawSlot,m.layerGroup,m.layerBuffer})w.n(n);
        w.n(m.duration);
    }
    w.n(0x3143534e); // NSC1: native logical scene behind composed viewport pixels
    w.n(uint32_t(nativeBackgrounds.size()));
    for(const auto& [id,bg]:nativeBackgrounds){w.n(id);w.n(bg.resource);w.b(bg.customCamera);for(float n:{bg.camera.x,bg.camera.y,bg.camera.w,bg.camera.h})w.f(n);}
    w.n(uint32_t(stillCharacters.size()));
    for(const auto& c:stillCharacters)for(int n:{c.charId,c.poseId,c.faceId,c.slot,c.drawSlot,c.effectKind,c.effectValue})w.n(n);
    w.n(0x3156534e);w.b(nativeSoundKnown); // NSV1: logical sound descriptor
    if(nativeSoundKnown)for(auto n:nativeSound)w.n(n);
    // SUR1: mutable layer pixels, also embedded by QuickSceneState.
    w.n(0x31525553);w.n(uint32_t(layers.size()));
    for(const auto& layer:layers) {
        w.b(layer.pairedSurface);w.b(layer.surfaceModified);
        w.b(!layer.surface.pixels.empty());
        if(!layer.surface.pixels.empty()) {
            const auto& image=layer.surface;
            w.n(image.width);w.n(image.height);w.n(image.sourceDepth);w.b(image.hasAlphaStream);
            w.bytes(image.pixels);w.bytes(image.indices);w.bytes(image.palette);
        }
    }
    if(dialogDefinitions.size()>4096)throw std::runtime_error("Too many dialog definitions");
    w.n(0x31474c44);w.n(uint32_t(dialogDefinitions.size())); // DLG1: runtime dialog registry
    for(const auto& definition:dialogDefinitions){if(definition.size()>1048576)throw std::runtime_error("Dialog definition too long");w.s(definition);}
    if(!effectSnapshot.empty() || filters.known){w.n(0x31535846);w.bytes(effectSnapshot);}
    if(filters.known){
        w.n(0x31465343); // CSF1, embedded in both quick and enhanced scenes
        w.s(filters.masks);w.n(filters.color);w.n(filters.strength);w.n(filters.layer);w.n(filters.menuRemaining);
        const auto& v=filters.view;
        w.b(v.custom);w.b(v.moving);w.n(v.elapsed);w.n(v.duration);w.n(v.curve);
        for(const auto& rect:{v.current,v.start,v.target})
            for(float value:{rect.x,rect.y,rect.w,rect.h})w.f(value);
        w.n(uint32_t(layers.size()));
        for(const auto& layer:layers)w.n(layer.clipSlot);
        w.n(uint32_t(characters.size()));
        for(const auto& c:characters){w.n(c.filterColor);w.n(c.filterStrength);w.n(c.focusX);w.n(c.focusY);}
    }
    Writer out;out.n(0x5653454f);out.n(1);out.wide(fingerprint(w.data));out.bytes(w.data);return out.data;
}
EnhancedSaveState EnhancedSaveState::parse(const std::vector<uint8_t>& bytes) {
    Reader outer{bytes};if(outer.n()!=0x5653454f||outer.n()!=1)throw std::runtime_error("Unknown enhanced save format");
    const auto checksum=outer.wide();const auto payload=outer.bytes();
    if(outer.at!=bytes.size()||fingerprint(payload)!=checksum)throw std::runtime_error("Enhanced save checksum mismatch");
    Reader r{payload};EnhancedSaveState s;s.script=r.s();s.scriptHash=r.wide();s.ip=r.wide();
    for(size_t n=r.count();n--;)s.callstack.push_back(r.wide());
    for(size_t n=r.count();n--;)s.registers.push_back(r.i());
    for(size_t n=r.count();n--;)s.strings.push_back(r.s());
    s.checkpointValid=r.b();if(s.checkpointValid){std::string error;if(!OriginalSaveSnapshot::parse(r.bytes(),s.checkpoint,error))throw std::runtime_error(error);}
    s.blockId=r.i();s.background=r.i();s.bgm=r.i();s.bgmVolume=r.i();s.bgmLoop=r.b();
    s.speaker=r.s();s.text=r.s();s.voice=r.i();s.question=r.b();s.textboxVisible=r.b();s.hidden=r.b();s.questionRegister=r.i();
    s.customCamera=r.b();s.camera={r.f(),r.f(),r.f(),r.f()};
    for(size_t n=r.count();n--;){CharacterState c;c.charId=r.i();c.poseId=r.i();c.faceId=r.i();c.drawSlot=r.i();c.slot=r.i();c.offsetX=r.i();c.offsetY=r.i();c.layerBuffer=r.i();c.currentSlotPos=r.f();c.alpha=r.f();c.visible=r.b();s.characters.push_back(c);}
    for(size_t n=r.count();n--;){UILayer l;l.texturePath=r.s();l.layerId=r.i();l.x=r.i();l.y=r.i();l.offsetX=r.i();l.offsetY=r.i();l.width=r.i();l.height=r.i();l.visible=r.b();l.hasColor=r.b();l.alpha=r.f();const auto color=r.n();l.color={Uint8(color),Uint8(color>>8),Uint8(color>>16),Uint8(color>>24)};
        for(size_t count=r.count();count--;){UIButton b;b.texturePath=r.s();b.buttonId=r.i();b.offsetX=r.i();b.offsetY=r.i();b.width=r.i();b.height=r.i();b.isEnabled=r.b();l.buttons.push_back(std::move(b));}s.layers.push_back(std::move(l));}
    for(size_t n=r.count();n--;){const int id=r.i();s.options.emplace_back(id,r.s());}
    if(r.at!=payload.size()) {
        if(r.n()!=0x31565443)throw std::runtime_error("Unsupported enhanced save extension");
        s.controlsDepth=r.i();
        if(s.controlsDepth<0)throw std::runtime_error("Invalid saved controls depth");
    }
    s.scriptBlockCounter=s.blockId;s.callBlockCounters.assign(s.callstack.size(),s.blockId);
    if(r.at!=payload.size()){
        if(r.n()!=0x31564b42)throw std::runtime_error("Unsupported block counter extension");
        s.scriptBlockCounter=r.i();s.callBlockCounters.clear();
        for(size_t n=r.count();n--;)s.callBlockCounters.push_back(r.i());
        if(s.callBlockCounters.size()!=s.callstack.size())throw std::runtime_error("Invalid block counter stack");
    }
    if(r.at!=payload.size()){
        if(r.n()!=0x314e4543||r.count()!=s.characters.size())throw std::runtime_error("Invalid C_ENTER extension");
        for(auto& c:s.characters){c.enterOffsetX=r.i();c.enterOffsetY=r.i();c.effectKind=r.i();c.effectValue=r.i();}
    }
    if(r.at!=payload.size()){
        if(r.n()!=0x314f4d43)throw std::runtime_error("Unsupported character motion extension");
        const auto count=r.count();if(count>4096)throw std::runtime_error("Too many prepared character movements");
        for(size_t n=count;n--;){
        PreparedCharacterMove m;m.character=r.i();m.slot=r.i();m.curve=r.i();
        m.startX=r.i();m.startY=r.i();m.targetX=r.i();m.targetY=r.i();
        m.drawSlot=r.i();m.layerGroup=r.i();m.layerBuffer=r.i();m.duration=r.n();
        if(m.character<0||m.character>=1000000||m.curve<0||m.curve>3||m.drawSlot<0||m.drawSlot>=EngineConfig::instance().nativeActorCount()||
           m.layerGroup<0||m.layerGroup>2||m.layerBuffer<0||m.layerBuffer>1||m.duration>2147483647u)
            throw std::runtime_error("Invalid prepared character movement");
        s.preparedCharacters.push_back(m);
    }
    }
    if(r.at!=payload.size()){
        if(r.n()!=0x3143534e)throw std::runtime_error("Unsupported native scene extension");
        auto count=r.count();if(count>4096)throw std::runtime_error("Too many native background descriptors");
        while(count--){const int id=r.i();NativeBackgroundInfo bg;bg.resource=r.i();bg.customCamera=r.b();bg.camera={r.f(),r.f(),r.f(),r.f()};
            if(id<0x70000000||id>=0x7fffffff||(bg.resource>=0x70000000&&bg.resource<0x7fffffff)||
               (bg.customCamera&&(bg.camera.w<=0||bg.camera.h<=0))||!s.nativeBackgrounds.emplace(id,bg).second)
                throw std::runtime_error("Invalid native background descriptor");
        }
        count=r.count();if(count>size_t(EngineConfig::instance().nativeActorCount()))throw std::runtime_error("Too many retained native characters");
        std::set<int> ids,slots;
        while(count--){NativeCharacterInfo c;c.charId=r.i();c.poseId=r.i();c.faceId=r.i();c.slot=r.i();c.drawSlot=r.i();c.effectKind=r.i();c.effectValue=r.i();
            if(c.charId<=0||c.poseId<0||c.drawSlot<0||c.drawSlot>=EngineConfig::instance().nativeActorCount()||!ids.insert(c.charId).second||!slots.insert(c.drawSlot).second)
                throw std::runtime_error("Invalid retained native character");
            s.stillCharacters.push_back(c);
        }
    }
    if(r.at!=payload.size()){
        if(r.n()!=0x3156534e)throw std::runtime_error("Unsupported native sound extension");
        s.nativeSoundKnown=r.b();if(s.nativeSoundKnown)for(auto& n:s.nativeSound)n=r.i();
    }
    if(r.at!=payload.size()) {
        if(r.n()!=0x31525553 || r.count()!=s.layers.size())throw std::runtime_error("Invalid layer surface extension");
        for(auto& layer:s.layers) {
            layer.pairedSurface=r.b();layer.surfaceModified=r.b();
            if(r.b()) {
                auto& image=layer.surface;image.width=r.i();image.height=r.i();image.sourceDepth=r.i();image.bpp=32;image.hasAlphaStream=r.b();
                image.pixels=r.bytes();image.indices=r.bytes();image.palette=r.bytes();
                if(image.width<=0||image.height<=0||image.width>8192||image.height>8192||uint64_t(image.width)*image.height>16777216||
                   image.pixels.size()!=uint64_t(image.width)*image.height*4||
                   (!image.indices.empty()&&(image.indices.size()!=uint64_t(image.width)*image.height||image.palette.size()!=1024))||
                   (image.indices.empty()&&!image.palette.empty()))throw std::runtime_error("Invalid saved layer pixels");
            } else if(layer.surfaceModified)throw std::runtime_error("Missing saved layer pixels");
        }
    }
    if(r.at!=payload.size()) {
        if(r.n()!=0x31474c44)throw std::runtime_error("Unsupported dialog registry extension");
        const auto count=r.count();if(count>4096)throw std::runtime_error("Too many dialog definitions");
        for(size_t i=0;i<count;++i){auto definition=r.s();if(definition.size()>1048576)throw std::runtime_error("Dialog definition too long");s.dialogDefinitions.push_back(std::move(definition));}
    }
    if(r.at!=payload.size()){if(r.n()!=0x31535846)throw std::runtime_error("Unsupported effect snapshot extension");s.effectSnapshot=r.bytes();}
    if(r.at!=payload.size()){
        if(r.n()!=0x31465343)throw std::runtime_error("Unsupported scene filters");
        auto& f=s.filters;f.known=true;
        f.masks=r.s();f.color=r.i();f.strength=r.i();f.layer=r.i();f.menuRemaining=r.i();
        auto& v=f.view;
        v.custom=r.b();v.moving=r.b();v.elapsed=r.n();v.duration=r.n();v.curve=r.i();
        for(auto* rect:{&v.current,&v.start,&v.target}){
            *rect={r.f(),r.f(),r.f(),r.f()};
            if(std::abs(rect->x)>1000000||std::abs(rect->y)>1000000||rect->w>65535||rect->h>65535||
               ((rect==&v.current?v.custom:v.moving)&&(rect->w<=0||rect->h<=0)))
                throw std::runtime_error("Invalid saved view");
        }
        if((v.moving&&(!v.custom||!v.duration||v.elapsed>v.duration))||f.strength<0||f.strength>256||
           f.masks.size()>65536||f.menuRemaining< -1||r.count()!=s.layers.size())
            throw std::runtime_error("Invalid saved scene filters");
        for(auto& layer:s.layers){
            layer.clipSlot=r.i();
            if(layer.clipSlot< -2||layer.clipSlot>=8)throw std::runtime_error("Invalid clipper binding");
        }
        if(r.count()!=s.characters.size())throw std::runtime_error("Invalid saved filter count");
        for(auto& c:s.characters){
            c.filterColor=r.i();c.filterStrength=r.i();c.focusX=r.i();c.focusY=r.i();
            if(c.filterStrength<0||c.filterStrength>256)throw std::runtime_error("Invalid actor filter");
        }
    }
    if(r.at!=payload.size())throw std::runtime_error("Unsupported enhanced save extension");return s;
}
}
