#define NOMINMAX
#include "debug_bridge.h"
#include "engine.h"
#include "script_vm.h"
#include <windows.h>
#include <sddl.h>
#include <json/json.h>
#include <algorithm>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace OpenEXhibit {
namespace {
using Json::Value;
void require(bool ok,const char* msg){
    if(!ok)throw std::runtime_error(msg);
}
int number(const Value& q,const char* key,int low,int high){
    require(q[key].isInt(),"missing integer field");
    const int n=q[key].asInt();
    require(n>=low && n<=high,"integer out of range");
    return n;
}
std::string encode(const Value& v){
    Json::StreamWriterBuilder writer;
    writer["indentation"]="";
    return Json::writeString(writer,v)+"\n";
}
struct Target {
    SDL_Renderer* renderer;
    SDL_Texture* previous;
    SDL_Texture* texture;
    bool& picture;
    bool old;
    ~Target(){
        picture=old;
        SDL_SetRenderTarget(renderer,previous);
        SDL_DestroyTexture(texture);
    }
};
}

DebugBridge::DebugBridge(){
    // Owner-only, local, one client. No worker thread ever touches the VM.
    PSECURITY_DESCRIPTOR sd=nullptr;
    if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(
        L"D:P(A;;GA;;;OW)",SDDL_REVISION_1,&sd,nullptr))return;
    SECURITY_ATTRIBUTES sa{sizeof(sa),sd,FALSE};
    const auto path=L"\\\\.\\pipe\\OpenEXhibit-"+std::to_wstring(GetCurrentProcessId());
    pipe=CreateNamedPipeW(path.c_str(),PIPE_ACCESS_DUPLEX|FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE|PIPE_READMODE_BYTE|PIPE_NOWAIT|PIPE_REJECT_REMOTE_CLIENTS,
        1,4*1024*1024,16384,0,&sa);
    LocalFree(sd);
    if(pipe==INVALID_HANDLE_VALUE)pipe=nullptr;
}
DebugBridge::~DebugBridge(){if(pipe)CloseHandle(pipe);}
void DebugBridge::disconnect(){
    DisconnectNamedPipe(pipe);
    request.clear();response.clear();sent=0;connected=false;
}

bool DebugBridge::poll(Engine& engine,ScriptVM& vm,float dt){
    if(!pipe){
        std::cerr<<"Cannot create local debug pipe\n";
        engine.quit();return true;
    }
    vm.m_debugClock=true;
    if(!connected){
        connected=ConnectNamedPipe(pipe,nullptr)!=FALSE;
        if(!connected){
            const auto err=GetLastError();
            if(err==ERROR_PIPE_CONNECTED)connected=true;
            else if(err==ERROR_NO_DATA)disconnect();
        }
    }
    if(connected && response.empty()){
        DWORD available=0;
        if(!PeekNamedPipe(pipe,nullptr,0,nullptr,&available,nullptr))disconnect();
        else if(available){
            char bytes[16384];DWORD n=0;
            if(!ReadFile(pipe,bytes,std::min<DWORD>(sizeof(bytes),available),&n,nullptr))disconnect();
            else {
                request.append(bytes,n);
                if(request.size()>sizeof(bytes))disconnect();
                else if(request.find('\n')!=std::string::npos){
                    try{execute(engine,vm);}
                    catch(const std::exception& e){
                        Value err;err["ok"]=false;err["error"]=e.what();response=encode(err);
                    }
                    request.clear();
                }
            }
        }
    }
    if(connected && !response.empty()){
        DWORD n=0;
        if(!WriteFile(pipe,response.data()+sent,DWORD(response.size()-sent),&n,nullptr))disconnect();
        else if((sent+=n)==response.size()){response.clear();sent=0;}
    }
    if(!paused)vm.m_debugTime+=Uint32(dt);
    return paused;
}

void DebugBridge::execute(Engine& engine,ScriptVM& vm){
    Json::CharReaderBuilder builder;
    builder["failIfExtra"]=true;builder["rejectDupKeys"]=true;builder["stackLimit"]=16;
    std::unique_ptr<Json::CharReader> parser(builder.newCharReader());
    Value q,out;std::string error,pixels;
    require(parser->parse(request.data(),request.data()+request.size(),&q,&error) &&
            q.isObject() && q["cmd"].isString(),"expected one JSON command");
    using State=ScriptVM::VmState;
    const auto cmd=q["cmd"].asString();
    const auto available=[&]{
        require(paused,"pause before controlling VM");
        if(cmd!="tick" && cmd!="screenshot")
            require(!vm.m_saveLoadMenu.isOpen() && !vm.m_quickLoadPhase && !vm.m_configModal.isOpen() &&
                    !vm.m_galleryViewer.active && !vm.m_textboxUI.isBacklogOpen() &&
                    !vm.m_textboxUI.isPopupOpen(),"close the active modal first");
    };
    if(cmd=="pause")paused=true;
    else if(cmd=="resume")paused=false;
    else if(cmd=="step"){
        available();
        require(vm.m_vmState==State::Running && !vm.m_bootWait.active,"VM is waiting, use tick or input");
        vm.stepInstruction();
        if(vm.m_vmState==State::WaitingDialogue)vm.prefetchNextPose();
    }else if(cmd=="tick" || cmd=="run_until"){
        available();
        const int ms=number(q,"ms",0,100);
        const auto stop=cmd=="run_until"?size_t(number(q,"ip",0,int(vm.m_script.size())-1)):size_t(-1);
        vm.m_debugStop=stop;vm.m_debugScript=vm.m_currentScriptPath;
        vm.m_debugHit=stop==vm.m_ip && vm.m_vmState==State::Running && !vm.m_bootWait.active;
        if(!vm.m_debugHit){
            vm.m_debugTime+=ms;
            engine.getAudioManager().update();
            try{vm.update(float(ms));}catch(...){vm.m_debugStop=size_t(-1);throw;}
        }
        vm.m_debugStop=size_t(-1);
        out["hit"]=vm.m_debugHit;
        out["changed_script"]=vm.m_debugScript!=vm.m_currentScriptPath;
    }else if(cmd=="quick_load"){
        available();
        require(!vm.m_bootWait.active && vm.m_vmState!=State::WaitingVideo,"finish boot or video first");
        vm.quickLoad(number(q,"slot",1,3));
        require(vm.m_quickLoadPhase!=0,"quick save unavailable");
    }else if(cmd=="load_script"){
        available();
        const auto file=q["file"].asString();
        require(file.size()>4 && file.size()<256 && file.substr(file.size()-4)==".rld" &&
                file.find_first_of("/\\:")==std::string::npos && file.find("..")==std::string::npos &&
                file.find('\0')==std::string::npos,"expected an RLD basename");
        require(vm.m_vmState!=State::WaitingVideo && !vm.m_bootWait.active,"finish boot or video first");
        require(vm.loadScript("rld/"+file),"script could not be loaded");
    }else if(cmd=="advance"){
        available();
        if(vm.m_bootWait.active || vm.m_vmState==State::WaitingVideo){
            SDL_Event ev{};ev.type=SDL_KEYDOWN;ev.key.keysym.sym=SDLK_RETURN;vm.handleEvent(ev);
        }else{
            require(vm.m_vmState==State::WaitingDialogue,"not at dialogue");
            vm.advanceDialogue();
        }
    }else if(cmd=="select"){
        available();
        const int id=number(q,"id",0,1000000);
        if(vm.m_vmState==State::WaitingQuestion){
            const auto& options=vm.m_textboxUI.questionOptions();
            require(id>0 && std::any_of(options.begin(),options.end(),[&](const auto& p){return p.first==id;}),"invalid answer");
            vm.finishQuestion(id);
        }else{
            require(vm.m_vmState==State::WaitingMenu,"not waiting for choice");
            auto& ui=vm.m_uiLayerMgr;
            bool found=false;
            for(const auto& [key,l]:ui.layers()){
                if(!l.visible||l.stillHidden||l.inputBlockDepth>0)continue;
                for(const auto& b:l.buttons){
                    if(!b.registered||!b.isEnabled||b.visibleDepth<0||b.buttonId!=id||
                       (ui.selectGroup()>=0&&b.groupId!=ui.selectGroup()))continue;
                    const auto r=b.getScreenRect(l.x+l.offsetX,l.y+l.offsetY);
                    const int x=r.x+r.w/2,y=r.y+r.h/2;
                    int clicked=-1;
                    ui.handleMouseDown(x,y);
                    require(ui.handleMouseUp(x,y,clicked)&&clicked==id,"button obscured");
                    vm.finishMenu(clicked);found=true;break;
                }
                if(found)break;
            }
            require(found,"no active button with this id");
        }
    }else if(cmd=="registers"){
        const auto bank=q.get("bank","R").asString();
        const int first=number(q,"start",0,1000000),count=number(q,"count",1,256);
        const auto& g=vm.m_gameState;
        require(bank=="R"||bank=="S"||bank=="T","unknown register bank");
        const auto size=bank=="S"?g.getAllRegisters().size():bank=="T"?g.textSnapshot().size():g.storySnapshot().size();
        require(size_t(first+count)<=size,"register outside bank");
        for(int i=first;i<first+count;++i){
            if(bank=="T")out["values"].append(g.getText(i));
            else out["values"].append(bank=="S"?g.getR(i):g.getScriptR(i));
        }
    }else if(cmd=="screenshot"){
        available();
        const auto mode=q.get("mode","frame").asString();
        const int w=engine.getLogicalWidth(),h=engine.getLogicalHeight();
        require(w>0&&h>0&&w<=4096&&h<=4096,"unsupported dimensions");
        auto* r=engine.getRenderer();
        Target target{r,SDL_GetRenderTarget(r),SDL_CreateTexture(r,SDL_PIXELFORMAT_RGBA8888,
            SDL_TEXTUREACCESS_TARGET,w,h),vm.m_capturingPicture,vm.m_capturingPicture};
        require(target.texture && SDL_SetRenderTarget(r,target.texture)==0,SDL_GetError());
        SDL_SetRenderDrawColor(r,0,0,0,255);SDL_RenderClear(r);
        if(mode=="frame"||mode=="scene"){
            vm.m_capturingPicture=mode=="scene";
            vm.render(r);
        }else{
            const int id=number(q,"id",0,1000000);
            const std::set<int> only{id};
            if(mode=="actor"){
                require(vm.m_charMgr.getActiveCharacters().count(id),"missing actor");
                vm.m_charMgr.render(r,w,h,0,0,&only);
            }else{
                require(mode=="layer" && vm.m_uiLayerMgr.getLayer(id),"invalid mode or layer");
                vm.m_uiLayerMgr.render(r,&only);
            }
        }
        pixels.resize(size_t(w)*h*4);
        const SDL_Rect bounds{0,0,w,h};
        require(SDL_RenderReadPixels(r,&bounds,SDL_PIXELFORMAT_RGBA32,pixels.data(),w*4)==0,SDL_GetError());
        out["width"]=w;out["height"]=h;out["bytes"]=int(pixels.size());
    }else require(cmd=="inspect"||cmd=="layers"||cmd=="characters","unknown command");

    if(cmd=="layers"||cmd=="inspect"){
        out["layers"]=Value(Json::arrayValue);
        for(const auto& [id,l]:vm.m_uiLayerMgr.layers()){
            Value a;a["id"]=id;a["x"]=l.x+l.offsetX;a["y"]=l.y+l.offsetY;
            a["w"]=l.width;a["h"]=l.height;a["alpha"]=l.alpha;a["visible"]=l.visible&&!l.stillHidden;
            a["mask"]=vm.clipSlotFor(l);a["path"]=l.texturePath;
            for(const auto& b:l.buttons){
                Value button;button["id"]=b.buttonId;button["group"]=b.groupId;
                button["enabled"]=b.isEnabled && b.registered && b.visibleDepth>=0;
                a["buttons"].append(button);
            }
            out["layers"].append(a);
        }
    }
    if(cmd=="characters"||cmd=="inspect"){
        out["characters"]=Value(Json::arrayValue);
        for(const auto& [id,c]:vm.m_charMgr.getActiveCharacters()){
            Value a;const auto pos=vm.m_charMgr.characterPosition(id);
            a["id"]=id;a["x"]=pos.first;a["y"]=pos.second;a["w"]=c.bodyW;a["h"]=c.bodyH;
            a["slot"]=c.slot;a["draw_slot"]=c.drawSlot;a["pose"]=c.poseId;a["face"]=c.faceId;
            a["visible"]=c.visible&&!c.stillHidden;a["alpha"]=c.alpha;a["filter"]=c.filterStrength;
            out["characters"].append(a);
        }
    }
    if(cmd=="inspect"){
        out["speaker"]=vm.m_dialogue.speaker;out["text"]=vm.m_dialogue.text;
        out["background"]=vm.m_currentBgId;out["delay_ms"]=vm.m_waitTimerMs;
        out["group"]=vm.m_uiLayerMgr.selectGroup();
        const auto& rect=vm.m_clipView.getCurrent();
        if(vm.m_clipView.hasCustomViewport())for(float n:{rect.x,rect.y,rect.w,rect.h})out["clip"].append(n);
        for(const auto& [id,label]:vm.m_textboxUI.questionOptions()){
            Value a;a["id"]=id;a["text"]=label;out["choices"].append(a);
        }
    }
    static const char* states[]={"Running","WaitingDelay","WaitingDialogue","WaitingMenu","WaitingQuestion",
        "WaitingConfig","WaitingUserDialog","WaitingVideo","WaitingLayerTween","WaitingAudioFade","WaitingLayerFade",
        "WaitingLayerDraw","WaitingSceneExit","WaitingDrawZoom","WaitingBackgroundDraw","WaitingDelta","WaitingDeltaFade",
        "WaitingDeltaPause","WaitingDeltaSequence","WaitingHandycam","WaitingGallery","WaitingSoundEnd","Halted"};
    static_assert(sizeof(states)/sizeof(*states)==size_t(State::Halted)+1);
    out["state"]=vm.m_bootWait.active?"Boot":states[size_t(vm.m_vmState)];
    out["loading"]=vm.m_quickLoadPhase!=0;
    out["paused"]=paused;out["clock_ms"]=vm.m_debugTime;out["ip"]=Json::UInt64(vm.m_ip);
    out["file"]=std::filesystem::u8path(vm.m_currentScriptPath).filename().u8string();
    if(vm.m_ip<vm.m_script.size()){
        out["opcode"]=int(vm.m_script[vm.m_ip].op);
        out["version"]=int(vm.m_script[vm.m_ip].parameterVersion);
    }
    out["ok"]=true;
    response=encode(out)+pixels;
}
}
