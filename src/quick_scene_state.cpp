#include "quick_scene_state.h"
#include <cstring>
#include <cmath>
#include <stdexcept>
#include <set>
#include <algorithm>
namespace OpenEXhibit {
namespace {
struct Writer {
    std::vector<uint8_t> data;
    void n(uint32_t n){for(int i=0;i<4;++i)data.push_back(uint8_t(n>>(8*i)));}
    void wide(uint64_t n){this->n(uint32_t(n));this->n(uint32_t(n>>32));}
    void f(float f){uint32_t n;std::memcpy(&n,&f,4);this->n(n);}
    void bytes(const std::vector<uint8_t>& b){n(uint32_t(b.size()));data.insert(data.end(),b.begin(),b.end());}
};
struct Reader {
    const std::vector<uint8_t>& data;size_t at{0};
    uint32_t n(){if(data.size()-at<4)throw std::runtime_error("Truncated quick scene");uint32_t n=0;for(int i=0;i<4;++i)n|=uint32_t(data[at++])<<(i*8);return n;}
    int i(){const auto n=this->n();int32_t v;std::memcpy(&v,&n,4);return v;}
    bool flag(){const auto n=this->n();if(n>1)throw std::runtime_error("Invalid quick scene flag");return n!=0;}
    uint64_t wide(){const auto low=n();return uint64_t(low)|(uint64_t(n())<<32);}
    float f(){const auto n=this->n();float f;std::memcpy(&f,&n,4);if(!std::isfinite(f))throw std::runtime_error("Invalid quick scene float");return f;}
    size_t count(size_t limit=1000000){const auto n=this->n();if(n>limit||n>(data.size()-at)/4)throw std::runtime_error("Invalid quick scene count");return n;}
    std::vector<uint8_t> bytes(){const auto n=this->n();if(n>data.size()-at)throw std::runtime_error("Invalid quick scene length");std::vector<uint8_t> b(data.begin()+at,data.begin()+at+n);at+=n;return b;}
};
void camera(Writer& w,const CameraRect& c){for(float f:{c.x,c.y,c.w,c.h})w.f(f);}
CameraRect camera(Reader& r){return {r.f(),r.f(),r.f(),r.f()};}
bool generated(int id){return id>=0x70000000&&id<0x7ffffffe;}
void deltaState(Writer& w,const DeltaAnimationSnapshot& d){
    w.bytes(std::vector<uint8_t>(d.path.begin(),d.path.end()));w.wide(d.fingerprint);
    w.n(d.width);w.n(d.height);w.wide(d.chunkIndex);w.n(d.currentFrame);
    w.n(d.frameDelay);w.n(d.accumulatedTime);w.n(d.looping);w.n(d.stopped);w.n(d.fadingOut);
    w.f(d.alpha);w.f(d.fadeStart);w.f(d.fadeTarget);w.n(d.fadeElapsed);w.n(d.fadeDuration);
    w.bytes(d.colors);w.bytes(d.alphas);
}
DeltaAnimationSnapshot deltaState(Reader& r){
    DeltaAnimationSnapshot d;const auto path=r.bytes();
    if(path.empty()||path.size()>1048576||std::find(path.begin(),path.end(),0)!=path.end())throw std::runtime_error("Invalid saved DLT path");
    d.path.assign(path.begin(),path.end());d.fingerprint=r.wide();d.width=r.i();d.height=r.i();
    d.chunkIndex=r.wide();d.currentFrame=r.i();d.frameDelay=r.n();d.accumulatedTime=r.n();
    d.looping=r.flag();d.stopped=r.flag();d.fadingOut=r.flag();
    d.alpha=r.f();d.fadeStart=r.f();d.fadeTarget=r.f();d.fadeElapsed=r.n();d.fadeDuration=r.n();
    d.colors=r.bytes();d.alphas=r.bytes();
    if(d.width<=0||d.height<=0||d.width>8192||d.height>8192||uint64_t(d.width)*d.height>16777216||
       d.colors.size()!=uint64_t(d.width)*d.height||d.alphas.size()!=d.colors.size()||d.currentFrame<0||d.chunkIndex>1000000||
       d.alpha<0||d.alpha>255||d.fadeStart<0||d.fadeStart>255||d.fadeTarget<0||d.fadeTarget>255||
       (d.fadeDuration&&d.fadeElapsed>=d.fadeDuration))throw std::runtime_error("Invalid saved DLT state");
    return d;
}
void deltaExtra(Writer& w,const DeltaAnimationSnapshot& d){w.n(d.loopExitRequested);w.bytes(d.presentation);}
void deltaExtra(Reader& r,DeltaAnimationSnapshot& d){
    d.loopExitRequested=r.flag();d.presentation=r.bytes();
    if(!d.presentation.empty()&&d.presentation.size()!=uint64_t(d.width)*d.height*4)throw std::runtime_error("Invalid saved DLT presentation");
}

void imageState(Writer& w,const GyuImage& image){w.n(image.width);w.n(image.height);w.bytes(image.pixels);}
GyuImage imageState(Reader& r){GyuImage image;image.width=r.i();image.height=r.i();image.pixels=r.bytes();image.bpp=32;image.sourceDepth=32;image.hasAlphaStream=true;
    if(image.width<0||image.height<0||image.width>8192||image.height>8192||uint64_t(image.width)*image.height>16777216||image.pixels.size()!=uint64_t(image.width)*image.height*4)throw std::runtime_error("Invalid effect image");return image;
}
void rateState(Writer& w,const DeltaAnimationSnapshot& d){w.n(d.defaultDelay);w.n(d.speedFrom);w.n(d.speedTarget);w.n(d.speedElapsed);w.n(d.speedDuration);w.bytes(d.proxy);}
void rateState(Reader& r,DeltaAnimationSnapshot& d){d.defaultDelay=r.n();d.speedFrom=r.n();d.speedTarget=r.n();d.speedElapsed=r.n();d.speedDuration=r.n();d.proxy=r.bytes();
    if((!d.proxy.empty()&&d.proxy.size()!=uint64_t(d.width)*d.height*4)||(d.speedDuration&&(!d.speedTarget||d.speedElapsed>=d.speedDuration)))throw std::runtime_error("Invalid DLT speed/proxy state");}

}
std::vector<uint8_t> QuickSceneState::serialize() const {
    Writer w;w.bytes(visual.serialize());
    for(const auto& c:visual.characters)w.n(c.stillHidden);
    for(const auto& l:visual.layers){w.n(l.stillHidden);w.n(l.isFading);w.n(l.destroyOnFade);w.f(l.startAlpha);w.f(l.targetAlpha);w.n(l.fadeDurationMs);w.n(l.fadeElapsedMs);}
    w.n(stillActive);w.n(stillBackground);w.n(stillCustomCamera);camera(w,stillCamera);
    w.n(uint32_t(stillLayers.size()));for(int n:stillLayers)w.n(n);
    w.n(uint32_t(images.size()));for(const auto& [id,img]:images){w.n(id);w.n(img.width);w.n(img.height);w.bytes(img.pixels);}
    w.n(uint32_t(blinks.size()));for(const auto& [slot,layers]:blinks){w.n(slot);w.n(uint32_t(layers.size()));for(const auto& b:layers){
        for(int n:{b.layerId,b.high,b.low})w.n(n);
        for(auto n:{b.highMs,b.lowMs,b.riseMs,b.fallMs,b.delayMs})w.n(n);w.wide(b.elapsed);}}
    w.n(uint32_t(motions.size()));for(const auto& [slot,targets]:motions){w.n(slot);w.n(uint32_t(targets.size()));for(const auto& t:targets){
        w.n(t.layerId);for(bool n:{t.active,t.infinite,t.finishing,t.segmentStarted})w.n(n);
        w.wide(t.pc);w.wide(t.repeatStart);w.wide(t.pendingMs);w.wide(t.segmentMs);
        for(int n:{t.fromX,t.fromY,t.toX,t.toY})w.n(n);
        w.n(uint32_t(t.commands.size()));for(const auto& c:t.commands){w.n(c.kind);for(int n:{c.fromX,c.fromY,c.toX,c.toY,c.easing,c.count,c.soundSlot,c.soundId})w.n(n);w.n(c.duration);}
        w.n(uint32_t(t.repeats.size()));for(const auto& [pc,count]:t.repeats){w.wide(pc);w.wide(count);}
    }}
    w.n(uint32_t(fades.size()));for(const auto& [slot,goals]:fades){w.n(slot);w.n(uint32_t(goals.size()));for(const auto& f:goals){
        w.n(f.layerId);w.n(f.from);w.n(f.target);w.n(f.duration);w.n(f.delay);w.wide(f.elapsed);w.n(f.active);
    }}
    w.n(uint32_t(animations.size()));for(const auto& a:animations){
        for(int n:{a.key,a.animId,a.layerId,a.x,a.y})w.n(n);
        deltaState(w,a.animation);w.n(a.started);
        w.n(a.streamTag);w.n(a.tailTag);deltaExtra(w,a.animation);
        w.n(uint32_t(a.queue.size()));for(const auto& q:a.queue){w.n(q.animId);deltaState(w,q.animation);deltaExtra(w,q.animation);}
    }
    w.n(handycam.active);
    if(handycam.active){const auto& h=handycam;
        w.n(h.exiting);w.n(h.alternating);w.n(h.retargeting);
        for(int n:h.config)w.n(n);
        for(const auto& rect:{h.initial,h.bounds,h.current,h.from,h.to})camera(w,rect);
        w.f(h.scaleX);w.f(h.scaleY);w.n(h.randomState);w.n(h.duration);w.wide(h.elapsed);w.wide(h.pending);
        w.n(h.mode);w.n(h.sourceId);w.n(h.blendFromId);w.n(h.blendElapsed);w.n(h.blendDuration);
    }
    for(const auto& layer:visual.layers)for(const auto& b:layer.buttons){
        w.n(b.groupId);w.n(b.enabledDepth);w.n(b.visibleDepth);w.n(b.registered);
    }
    w.n(waitingMenu);if(waitingMenu){w.n(menuGroup);w.n(menuResultRegister);}
    for(const auto& layer:visual.layers)for(const auto& b:layer.buttons){w.n(b.kind);w.n(b.selected);}
    for(const auto& layer:visual.layers)w.n(layer.inputBlockDepth);
    for(const auto& a:animations){
        w.n(a.animation.paused);w.n(a.animation.pauseFrame);
        for(const auto& q:a.queue){w.n(q.animation.paused);w.n(q.animation.pauseFrame);}
    }
    for(const auto& a:animations){rateState(w,a.animation);for(const auto& q:a.queue)rateState(w,q.animation);}
    w.n(hasCameraPhase);
    if(hasCameraPhase){const auto& c=cameraPhase;camera(w,c.current);camera(w,c.start);camera(w,c.target);
        for(auto n:{c.elapsed,c.duration,c.shakeDuration,c.shakeElapsed})w.n(n);
        for(int n:{c.curve,c.amplitude,c.frequency})w.n(n);w.n(c.moving);w.n(c.custom);w.n(c.shaking);}
    w.n(sceneOffsetX);w.n(sceneOffsetY);imageState(w,handycamHistory);
    for(int n:{handycamLastRect.x,handycamLastRect.y,handycamLastRect.w,handycamLastRect.h})w.n(n);w.n(handycamHistoryElapsed);
    for(const auto& slot:weather){w.n(slot.running);w.n(slot.exiting);w.n(slot.remaining);w.n(uint32_t(slot.entries.size()));
        for(const auto& e:slot.entries){for(int n:{e.layer,e.dx,e.dy,e.coverage,e.interval,e.x,e.y})w.n(n);w.wide(e.elapsed);imageState(w,e.source);}}
    w.bytes(std::vector<uint8_t>(fullDialogue.begin(),fullDialogue.end()));w.n(dialoguePage);
    for(const auto& a:animations)w.n(a.animation.maskTarget);
    if(w.data.size()>256u*1024*1024-16)throw std::runtime_error("Quick scene is too large");
    Writer out;out.n(11);out.wide(EnhancedSaveState::fingerprint(w.data));out.bytes(w.data);return out.data;
}
QuickSceneState QuickSceneState::parse(const std::vector<uint8_t>& bytes){
    Reader outer{bytes};const auto version=outer.n();if(version<1||version>11)throw std::runtime_error("Unknown quick scene version");
    const auto hash=outer.wide();const auto payload=outer.bytes();
    if(outer.at!=bytes.size()||EnhancedSaveState::fingerprint(payload)!=hash)throw std::runtime_error("Quick scene checksum mismatch");
    Reader r{payload};QuickSceneState s;s.visual=EnhancedSaveState::parse(r.bytes());
    if(s.visual.characters.size()>4096||s.visual.layers.size()>4096)throw std::runtime_error("Too many quick scene layers");
    for(auto& c:s.visual.characters){c.stillHidden=r.flag();if(c.alpha<0||c.alpha>1)throw std::runtime_error("Invalid saved character alpha");}
    for(auto& l:s.visual.layers){l.stillHidden=r.flag();l.isFading=r.flag();l.destroyOnFade=r.flag();l.startAlpha=r.f();l.targetAlpha=r.f();l.fadeDurationMs=r.n();l.fadeElapsedMs=r.n();
        if(l.alpha<0||l.alpha>1||l.startAlpha<0||l.startAlpha>1||l.targetAlpha<0||l.targetAlpha>1)throw std::runtime_error("Invalid saved layer alpha");}
    s.stillActive=r.flag();s.stillBackground=r.i();s.stillCustomCamera=r.flag();s.stillCamera=camera(r);
    for(size_t n=r.count(6);n--;)s.stillLayers.push_back(r.i());
    for(size_t n=r.count(version>=6?4:2);n--;){const int id=r.i();GyuImage img;img.width=r.i();img.height=r.i();img.bpp=32;img.pixels=r.bytes();
        if(!generated(id)||s.images.count(id)||img.width<=0||img.height<=0||img.width>8192||img.height>8192||uint64_t(img.width)*img.height>16777216||uint64_t(img.width)*img.height*4!=img.pixels.size())throw std::runtime_error("Invalid saved Still image");
        s.images.emplace(id,std::move(img));}
    if(generated(s.visual.background)&&!s.images.count(s.visual.background))throw std::runtime_error("Missing quick composed background");
    if(s.stillActive&&generated(s.stillBackground)&&!s.images.count(s.stillBackground))throw std::runtime_error("Missing quick Still backing image");
    for(size_t n=r.count(2);n--;){const int slot=r.i();if(slot<0||slot>1||s.blinks.count(slot))throw std::runtime_error("Invalid saved Blink slot");auto& list=s.blinks[slot];
        for(size_t k=r.count(3);k--;){LayerBlink b;b.layerId=r.i();b.high=r.i();b.low=r.i();b.highMs=r.n();b.lowMs=r.n();b.riseMs=r.n();b.fallMs=r.n();b.delayMs=r.n();b.elapsed=r.wide();
            if(b.layerId<0||uint64_t(b.highMs)+b.lowMs==0)throw std::runtime_error("Invalid saved Blink cycle");list.push_back(b);}}
    for(size_t n=r.count(7);n--;){const int slot=r.i();if(slot<0||slot>6||s.motions.count(slot))throw std::runtime_error("Invalid saved motion slot");auto& list=s.motions[slot];
        for(size_t k=r.count(4096);k--;){LayerTween t;t.slot=slot;t.layerId=r.i();t.active=r.flag();t.infinite=r.flag();t.finishing=r.flag();t.segmentStarted=r.flag();
            t.pc=r.wide();t.repeatStart=r.wide();t.pendingMs=r.wide();t.segmentMs=r.wide();t.fromX=r.i();t.fromY=r.i();t.toX=r.i();t.toY=r.i();
            for(size_t j=r.count();j--;){LayerTween::Command c;const auto kind=r.n();if(kind>LayerTween::Command::End)throw std::runtime_error("Invalid saved motion command");c.kind=LayerTween::Command::Kind(kind);
                c.fromX=r.i();c.fromY=r.i();c.toX=r.i();c.toY=r.i();c.easing=r.i();c.count=r.i();c.soundSlot=r.i();c.soundId=r.i();c.duration=r.n();
                if(c.easing<0||c.easing>3)throw std::runtime_error("Invalid saved motion curve");t.commands.push_back(c);}
            if((t.layerId<0&&(version<10||t.layerId!=-1))||t.pc>t.commands.size()||t.repeatStart>t.commands.size()||(t.segmentStarted&&(t.pc==t.commands.size()||t.segmentMs>t.commands[t.pc].duration)))throw std::runtime_error("Invalid saved motion cursor");
            for(size_t j=r.count();j--;){const auto pc=r.wide(),count=r.wide();if(pc>=t.commands.size())throw std::runtime_error("Invalid saved repeat cursor");t.repeats.emplace(size_t(pc),count);}
            list.push_back(std::move(t));}}
    if(version>=2)for(size_t n=r.count(10);n--;){const int slot=r.i();if(slot<0||slot>9||s.fades.count(slot))throw std::runtime_error("Invalid saved fade slot");auto& goals=s.fades[slot];
        for(size_t k=r.count(4096);k--;){LayerFade f;f.layerId=r.i();f.from=r.i();f.target=r.i();f.duration=r.n();f.delay=r.n();f.elapsed=r.wide();f.active=r.flag();
            if(f.layerId<0||f.from<0||f.from>16||f.target<0||f.target>16)throw std::runtime_error("Invalid saved fade goal");goals.push_back(f);}}
    if(version==1)for(auto& l:s.visual.layers)if(l.isFading&&!l.destroyOnFade){
        // Old VM had a single implicit fade group; preserve its slot-0 wait.
        LayerFade f;f.layerId=l.layerId;f.from=std::clamp(int(std::lround(l.startAlpha*16)),0,16);
        f.target=std::clamp(int(std::lround(l.targetAlpha*16)),0,16);f.duration=l.fadeDurationMs;f.elapsed=l.fadeElapsedMs;
        f.active=l.alpha!=l.targetAlpha;s.fades[0].push_back(f);l.isFading=false;
    }
    if(version>=3){std::set<int> keys;
        for(size_t n=r.count(4096);n--;){QuickDeltaState a;
            a.key=r.i();a.animId=r.i();a.layerId=r.i();a.x=r.i();a.y=r.i();
            a.animation=deltaState(r);
            if(version>=4)a.started=r.flag();
            a.streamTag=a.animId;a.tailTag=a.animId;
            if(version>=5){
                a.streamTag=r.i();a.tailTag=r.i();deltaExtra(r,a.animation);
                for(size_t k=r.count(256);k--;){QuickQueuedDelta q;q.animId=r.i();q.animation=deltaState(r);deltaExtra(r,q.animation);
                    if(q.animId<0)throw std::runtime_error("Invalid saved queued DLT identifier");a.queue.push_back(std::move(q));}
            }
            if(a.key<0||!keys.insert(a.key).second)throw std::runtime_error("Invalid saved DLT key");
            s.animations.push_back(std::move(a));
        }
    }
    if(version>=6){auto& h=s.handycam;h.active=r.flag();
        if(h.active){
            h.exiting=r.flag();h.alternating=r.flag();h.retargeting=r.flag();
            for(auto& n:h.config)n=r.i();h.initial=camera(r);h.bounds=camera(r);h.current=camera(r);h.from=camera(r);h.to=camera(r);
            h.scaleX=r.f();h.scaleY=r.f();h.randomState=r.n();h.duration=r.n();h.elapsed=r.wide();h.pending=r.wide();
            h.mode=r.i();h.sourceId=r.i();h.blendFromId=r.i();h.blendElapsed=r.n();h.blendDuration=r.n();
            const auto& p=h.config;
            if(p[2]<=0||p[3]<=0||p[6]<p[2]||p[7]<p[3]||p[8]<0||p[9]<p[8]||p[10]<0||p[11]<p[10]||p[12]<=0||p[13]<p[12]||p[14]<0||p[14]>3||
               !h.duration||h.elapsed>h.duration||!h.randomState||h.mode<0||h.mode>3||h.scaleX<=0||h.scaleY<=0||h.sourceId==-1||h.sourceId==0||h.blendElapsed>h.blendDuration||
               (h.blendFromId!=-1&&!h.blendDuration))throw std::runtime_error("Invalid saved Handycam state");
            for(const auto& rect:{h.initial,h.bounds,h.current,h.from,h.to})
                if(rect.w<=0||rect.h<=0||std::abs(rect.x)>10000000||std::abs(rect.y)>10000000||rect.w>10000000||rect.h>10000000)throw std::runtime_error("Invalid saved Handycam viewport");
            for(int id:{h.sourceId,h.blendFromId})if(generated(id)&&!s.images.count(id))throw std::runtime_error("Missing saved Handycam surface");
        }
        for(auto& layer:s.visual.layers)for(auto& b:layer.buttons){
            b.groupId=r.i();b.enabledDepth=r.i();b.visibleDepth=r.i();b.registered=r.flag();
            if(b.groupId<0||b.groupId>=8||b.isEnabled!=(b.enabledDepth>=0))throw std::runtime_error("Invalid saved select item state");
        }
    }else for(auto& layer:s.visual.layers)for(auto& b:layer.buttons)b.enabledDepth=b.isEnabled?0:-1;
    if(version>=7){s.waitingMenu=r.flag();if(s.waitingMenu){
        s.menuGroup=r.i();s.menuResultRegister=r.i();
        if(s.menuGroup<0||s.menuGroup>=8||s.menuResultRegister < -1||s.menuResultRegister>=1000000)
            throw std::runtime_error("Invalid saved quick menu wait");
    }}
    if(version>=8)for(auto& layer:s.visual.layers)for(auto& b:layer.buttons){
        b.kind=r.i();b.selected=r.flag();if(b.kind<0||b.kind>65535)throw std::runtime_error("Invalid saved button kind");
    }
    if(version>=9){
        for(auto& layer:s.visual.layers){layer.inputBlockDepth=r.i();if(layer.inputBlockDepth<0||layer.inputBlockDepth>1000000)throw std::runtime_error("Invalid layer input depth");}
        auto pause=[&](DeltaAnimationSnapshot& d){d.paused=r.flag();d.pauseFrame=r.i();if(d.pauseFrame < -1 || d.pauseFrame>1000000)throw std::runtime_error("Invalid DLT pause frame");};
        for(auto& a:s.animations){pause(a.animation);for(auto& q:a.queue)pause(q.animation);}
    }
    if(version>=10){
        for(auto& a:s.animations){rateState(r,a.animation);for(auto& q:a.queue)rateState(r,q.animation);}
        s.hasCameraPhase=r.flag();if(s.hasCameraPhase){auto& c=s.cameraPhase;c.current=camera(r);c.start=camera(r);c.target=camera(r);
            c.elapsed=r.n();c.duration=r.n();c.shakeDuration=r.n();c.shakeElapsed=r.n();c.curve=r.i();c.amplitude=r.i();c.frequency=r.i();c.moving=r.flag();c.custom=r.flag();c.shaking=r.flag();Camera validation;validation.restore(c);}
        s.sceneOffsetX=r.i();s.sceneOffsetY=r.i();if(std::abs(int64_t(s.sceneOffsetX))>10000000||std::abs(int64_t(s.sceneOffsetY))>10000000)throw std::runtime_error("Invalid scene offset");
        s.handycamHistory=imageState(r);s.handycamLastRect={r.i(),r.i(),r.i(),r.i()};s.handycamHistoryElapsed=r.n();
        for(auto& slot:s.weather){slot.running=r.flag();slot.exiting=r.flag();slot.remaining=r.n();
            for(size_t n=r.count(256);n--;){QuickWeatherEntry e;e.layer=r.i();e.dx=r.i();e.dy=r.i();e.coverage=r.i();e.interval=r.i();e.x=r.i();e.y=r.i();e.elapsed=r.wide();e.source=imageState(r);
                if(e.interval<1||e.source.width<=0||e.source.height<=0||e.x<0||e.y<0||e.x>=e.source.width||e.y>=e.source.height||e.coverage<0||e.coverage>65535)throw std::runtime_error("Invalid Weather entry");slot.entries.push_back(std::move(e));}
            if((slot.exiting&&!slot.running)||(slot.running&&slot.entries.empty()))throw std::runtime_error("Invalid Weather slot phase");}
        const auto text=r.bytes();if(text.size()>16u*1024*1024||std::find(text.begin(),text.end(),0)!=text.end())throw std::runtime_error("Invalid saved dialogue");s.fullDialogue.assign(text.begin(),text.end());s.dialoguePage=r.n();if(s.dialoguePage>1000000)throw std::runtime_error("Invalid saved dialogue page");
    }
    if(version>=11)for(auto& a:s.animations)a.animation.maskTarget=r.flag();
    if(r.at!=payload.size())throw std::runtime_error("Trailing quick scene bytes");return s;
}
}
