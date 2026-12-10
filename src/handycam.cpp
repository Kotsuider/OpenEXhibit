#include "handycam.h"
#include <stdexcept>
namespace OpenEXhibit {
namespace {
void validate(const std::array<int32_t,17>& p){
    if(p[2]<=0||p[3]<=0||p[6]<p[2]||p[7]<p[3]||p[8]<0||p[9]<p[8]||p[10]<0||p[11]<p[10]||
       p[12]<=0||p[13]<p[12]||p[14]<0||p[14]>3)throw std::runtime_error("Invalid Handycam dimensions/ranges/mode");
}
float curve(float t,int mode,uint32_t elapsed,uint32_t duration){
    if(mode==1)return t*t;if(mode==2)return std::sqrt(t);
    if(mode==3)return float(std::log(double(elapsed)+1)/std::log(double(duration)+1));return t;
}
}
uint32_t Handycam::random(){auto& n=state.randomState;n^=n<<13;n^=n>>17;n^=n<<5;return n;}
int Handycam::range(int low,int high){return low==high?low:int(int64_t(low)+random()%(uint64_t(int64_t(high)-low)+1));}
void Handycam::chooseSegment(){
    auto& s=state;const auto& p=s.config;s.from=s.current;s.elapsed=0;s.duration=uint32_t(range(p[12],p[13]));s.mode=p[14];
    int main=range(p[8],p[9]),sub=range(p[10],p[11]);if(random()&1)sub=-sub;
    if(p[16]&4){if(s.alternating)main=-main;s.alternating=!s.alternating;}else if(random()&1)main=-main;
    const int dx=(p[16]&1)?sub:main,dy=(p[16]&1)?main:sub;
    s.to=s.current;s.to.x=std::clamp(s.current.x+dx*s.scaleX,s.bounds.x,s.bounds.x+s.bounds.w-s.current.w);
    s.to.y=std::clamp(s.current.y+dy*s.scaleY,s.bounds.y,s.bounds.y+s.bounds.h-s.current.h);
}
void Handycam::enter(const std::array<int32_t,17>& values,int sourceId,int logicalW,int logicalH,int sourceW,int sourceH){
    validate(values);state={};auto& s=state;s.config=values;
    if(values[16]&8){s.config[1]=sourceH-values[1]-values[3];s.config[5]=sourceH-values[5]-values[7];}
    if(values[16]&16){s.config[0]=sourceW-values[0]-values[2];s.config[4]=sourceW-values[4]-values[6];}
    const auto& p=s.config;s.initial={float(p[0]),float(p[1]),float(p[2]),float(p[3])};
    s.bounds={float(p[4]),float(p[5]),float(p[6]),float(p[7])};s.current=s.initial;
    s.current.x=std::clamp(s.current.x,s.bounds.x,s.bounds.x+s.bounds.w-s.current.w);
    s.current.y=std::clamp(s.current.y,s.bounds.y,s.bounds.y+s.bounds.h-s.current.h);
    s.scaleX=float(p[2])/std::max(1,logicalW);s.scaleY=float(p[3])/std::max(1,logicalH);
    s.sourceId=sourceId;s.active=true;chooseSegment();
}
void Handycam::control(const std::array<int32_t,19>& values){
    if(!state.active)return;std::array<int32_t,17> p;std::copy_n(values.begin(),17,p.begin());validate(p);
    if(values[17]<0||values[18]<0||values[18]>3)throw std::runtime_error("Invalid Handycam control transition");
    auto& s=state;s.scaleX*=float(p[2])/s.config[2];s.scaleY*=float(p[3])/s.config[3];
    s.config=p;s.initial={float(p[0]),float(p[1]),float(p[2]),float(p[3])};
    s.bounds={float(p[4]),float(p[5]),float(p[6]),float(p[7])};s.from=s.current;s.to=s.initial;
    s.elapsed=0;s.pending=0;s.duration=std::max(1,values[17]);s.mode=values[18];s.retargeting=true;
    if(values[17]==0){s.current=s.initial;s.retargeting=false;chooseSegment();}
}
void Handycam::leave(){
    auto& s=state;if(!s.active)return;
    if(!(s.config[16]&2)){s.active=false;return;}
    s.from=s.current;s.to=s.initial;s.elapsed=0;s.pending=0;s.duration=std::max(1,s.config[12]);
    s.mode=s.config[14];s.exiting=true;s.retargeting=false;
}
void Handycam::update(uint32_t delta){
    auto& s=state;if(!s.active)return;
    if(s.blendFromId!=-1){s.blendElapsed=uint32_t(std::min<uint64_t>(uint64_t(s.blendElapsed)+delta,s.blendDuration));if(s.blendElapsed>=s.blendDuration)s.blendFromId=-1;}
    s.pending+=delta;
    for(int budget=0;budget<256&&s.active;++budget){
        const auto take=std::min<uint64_t>(s.pending,s.duration-s.elapsed);s.elapsed+=take;s.pending-=take;
        const float t=curve(float(s.elapsed)/s.duration,s.mode,uint32_t(s.elapsed),s.duration);
        s.current={s.from.x+(s.to.x-s.from.x)*t,s.from.y+(s.to.y-s.from.y)*t,s.from.w+(s.to.w-s.from.w)*t,s.from.h+(s.to.h-s.from.h)*t};
        if(s.elapsed<s.duration)break;
        s.current=s.to;if(s.exiting){s.active=false;break;}
        s.retargeting=false;chooseSegment();if(!s.pending)break;
    }
}
}
