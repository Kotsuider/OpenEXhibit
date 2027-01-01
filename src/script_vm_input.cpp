#include "script_vm.h"
#include "engine.h"
#include "engine_config.h"
#include <algorithm>
#include <cstdint>
#include <iostream>
#include <vector>

namespace OpenEXhibit {
namespace {
// 5C returns the low byte of the Windows virtual key, not an SDL scancode.
int menuVirtualKey(SDL_Keycode k) {
    if(k>=SDLK_a && k<=SDLK_z)return 'A'+k-SDLK_a;
    if(k>=SDLK_0 && k<=SDLK_9)return k;
    if(k>=SDLK_F1 && k<=SDLK_F12)return 0x70+k-SDLK_F1;
    if(k>=SDLK_KP_1 && k<=SDLK_KP_9)return 0x61+k-SDLK_KP_1;
    switch(k){
        case SDLK_BACKSPACE:return 8;
        case SDLK_TAB:return 9;
        case SDLK_RETURN:case SDLK_KP_ENTER:return 13;
        case SDLK_ESCAPE:return 27;
        case SDLK_SPACE:return 32;
        case SDLK_PAGEUP:return 33;
        case SDLK_PAGEDOWN:return 34;
        case SDLK_END:return 35;
        case SDLK_HOME:return 36;
        case SDLK_LEFT:return 37;
        case SDLK_UP:return 38;
        case SDLK_RIGHT:return 39;
        case SDLK_DOWN:return 40;
        case SDLK_INSERT:return 45;
        case SDLK_DELETE:return 46;
        case SDLK_KP_0:return 0x60;
        default:return -1;
    }
}

// Prefer a live control over reporting an unhandled key to 5C. Keep
// navigation inside the SDL scene, including on devices without a cursor.
bool navigateMenu(UILayerManager& ui,AudioManager& audio,int key,bool shift,int& result) {
    const bool confirm=key==13 || key==32;
    const bool horizontal=key==37 || key==39 || key==100 || key==102;
    const bool backwards=key==37 || key==38 || key==100 || key==104 || (key==9 && shift);
    if(!confirm && !horizontal && key!=9 && key!=38 && key!=40 && key!=98 && key!=104)
        return false;
    std::vector<SDL_Point> buttons;
    int current=-1;
    for(const auto& [id,layer]:ui.layers()){
        if(!layer.visible || layer.stillHidden || layer.inputBlockDepth>0)continue;
        for(const auto& b:layer.buttons){
            if(!b.registered || !b.isEnabled || b.visibleDepth<0 || b.groupId!=ui.selectGroup())continue;
            const auto r=b.getScreenRect(layer.x+layer.offsetX,layer.y+layer.offsetY);
            if(r.w<=0 || r.h<=0)continue;
            if(b.isHovered)current=int(buttons.size());
            buttons.push_back({r.x+r.w/2,r.y+r.h/2});
        }
    }
    if(buttons.empty())return false;
    if(confirm){
        if(current<0)return false;
        const auto p=buttons[current];
        ui.handleMouseDown(p.x,p.y);
        return ui.handleMouseUp(p.x,p.y,result);
    }
    const int count=int(buttons.size());
    int next=backwards?count-1:0;
    if(current>=0){
        next=(current+(backwards?-1:1)+count)%count;
        if(key!=9){
            // Prefer candidates in the requested direction and the same row
            // or column. Fall back to cycling through active controls.
            int64_t best=INT64_MAX;
            for(int i=0;i<count;++i){
                const int64_t dx=int64_t(buttons[i].x)-buttons[current].x;
                const int64_t dy=int64_t(buttons[i].y)-buttons[current].y;
                const auto forward=(horizontal?dx:dy)*(backwards?-1:1);
                if(forward<=0)continue;
                const auto score=forward+2*std::abs(horizontal?dy:dx);
                if(score<best){next=i;best=score;}
            }
        }
    }
    ui.handleMouseMotion(buttons[next].x,buttons[next].y,audio);
    return true;
}
}

void ScriptVM::finishQuestion(int answer){
    if(EngineConfig::instance().legacyRetouch){
        for(const auto& choice:m_textboxUI.questionOptions()){
            if(choice.first==answer){
                m_textboxUI.addBacklogEntry("",choice.second,-1);
                break;
            }
        }
        clearDialogueText();
        m_dialogue.speaker.clear();
    }
    m_gameState.setScriptR(m_questionResultRegister, answer);
    m_textboxUI.closeQuestion();
    m_vmState = VmState::Running;
    std::cout << "[ScriptVM] Question R" << m_questionResultRegister << " = " << answer << std::endl;
}

void ScriptVM::finishMenu(int result){
    if(m_menuTargetReg>=0)m_gameState.setScriptR(m_menuTargetReg,result);
    m_menuTimeout=-1;
    m_vmState=VmState::Running;
}


bool ScriptVM::handleDefinedKey(const SDL_Event& ev) {
    if(ev.type!=SDL_KEYDOWN || (ev.key.keysym.mod&(KMOD_CTRL|KMOD_ALT|KMOD_GUI)))return false;
    if(m_vmState!=VmState::WaitingDialogue && m_vmState!=VmState::WaitingQuestion && m_vmState!=VmState::WaitingMenu)return false;
    if(m_textboxUI.isBacklogOpen() || m_textboxUI.isPopupOpen() || m_textboxUI.isHidden())return false;
    for(const auto& binding:m_keyBindings) {
        if(binding.key!=ev.key.keysym.sym)continue;
        if(ev.key.repeat)return true;
        const int action=binding.action;
        if(action!=162 && action!=163 && action!=165) {
            m_textboxUI.setAutoMode(false);m_textboxUI.setSkipMode(false);
        }
        switch(action) {
            case 101:
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION,"Clear - Help",
                    "F4 / S: Save\nF5 / L: Load\nF6: Settings\nBackspace: History\nF7: Auto\nF8: Skip\nQ: Hide text\nSpace / Enter: Continue",nullptr);
                break;
            case 102:openSaveLoadMenu(SaveLoadMode::Save);break;
            case 103:openSaveLoadMenu(SaveLoadMode::Load);break;
            case 104:openConfigMenu(false);break;
            case 105:case 106:m_textboxUI.openBacklog();break;
            case 162:m_textboxUI.hideTextbox();break;
            case 163:m_textboxUI.setSkipMode(false);m_textboxUI.setAutoMode(true);break;
            case 164:m_textboxUI.setAutoMode(false);break;
            case 165:m_textboxUI.setAutoMode(false);m_textboxUI.setSkipMode(true);break;
            case 166:m_textboxUI.setSkipMode(false);break;
            case 132:case 133:
                // Native actionEngine returns the selection result 2/3.
                if(m_vmState==VmState::WaitingMenu) {
                    finishMenu(action-130);
                }
                break;
            default:std::cerr<<"[ScriptVM] Unsupported defined key action "<<action<<'\n';break;
        }
        return true; // First matching definition wins, including unsupported actions.
    }
    return false;
}

void ScriptVM::handleEvent(const SDL_Event& incoming) {
    if(handleModalEvent(incoming))return;
    SDL_Event ev=incoming;
    if(m_scriptTimer.waiting && m_scriptTimer.interruptible &&
       ((ev.type==SDL_MOUSEBUTTONDOWN && (ev.button.button==SDL_BUTTON_LEFT ||
         ev.button.button==SDL_BUTTON_RIGHT)) || (ev.type==SDL_KEYDOWN && !ev.key.repeat &&
        (ev.key.keysym.sym==SDLK_SPACE || ev.key.keysym.sym==SDLK_RETURN || ev.key.keysym.sym==SDLK_ESCAPE)))){
        const auto target=m_scriptTimer.target;
        finishDelay();
        if(!target.empty() && target!="*")loadScript(target);
        return;
    }
    if(m_vmState!=VmState::WaitingQuestion) {
        if(ev.type==SDL_MOUSEMOTION){ev.motion.x-=m_sceneOffsetX;ev.motion.y-=m_sceneOffsetY;}
        else if(ev.type==SDL_MOUSEBUTTONDOWN||ev.type==SDL_MOUSEBUTTONUP){ev.button.x-=m_sceneOffsetX;ev.button.y-=m_sceneOffsetY;}
    }
    if (m_quickLoadPhase != 0) return;
    if (m_textboxUI.isBacklogOpen()) {
        m_textboxUI.handleEvent(ev);
        return;
    }
    if(EngineConfig::instance().legacyRetouch && ev.type==SDL_KEYDOWN &&
       !ev.key.repeat && ev.key.keysym.sym==SDLK_F2 &&
       (m_vmState==VmState::WaitingDialogue || m_vmState==VmState::WaitingQuestion)){
        openConfigMenu(false);
        return;
    }
    if(handleDefinedKey(ev))return;
    if((m_vmState==VmState::WaitingDialogue||m_vmState==VmState::WaitingQuestion)&&ev.type==SDL_KEYDOWN&&(ev.key.keysym.mod&KMOD_CTRL)) {
        if(ev.key.keysym.sym==SDLK_s){openSaveLoadMenu(SaveLoadMode::Save);return;}
        if(ev.key.keysym.sym==SDLK_l){openSaveLoadMenu(SaveLoadMode::Load);return;}
    }
    if (m_vmState == VmState::WaitingQuestion) {
        if (ev.type == SDL_KEYDOWN && (ev.key.keysym.sym == SDLK_F5 || ev.key.keysym.sym == SDLK_F9)) {
            if (!ev.key.repeat) {
                if (ev.key.keysym.sym == SDLK_F5) quickSave(1);
                else quickLoad(1);
            }
            return;
        }
        const int answer = m_textboxUI.handleQuestionEvent(ev);
        if (answer==-2) { quickSave(1); return; }
        if (answer > 0) {
            finishQuestion(answer);
        } else if(!EngineConfig::instance().legacyRetouch) {
            const auto action=m_textboxUI.handleEvent(ev);
            if(action==TextboxAction::OpenSaveMenu)openSaveLoadMenu(SaveLoadMode::Save);
            else if(action==TextboxAction::OpenLoadMenu)openSaveLoadMenu(SaveLoadMode::Load);
            else if(action==TextboxAction::OpenMenu)openConfigMenu(false);
        }
        return;
    }
    // GUI selection consumes mouse input itself, but keeps the existing quick hotkeys.
    if(m_vmState==VmState::WaitingMenu && ev.type==SDL_KEYDOWN){
        const auto key=ev.key.keysym.sym;
        if(key==SDLK_F5||key==SDLK_F7||key==SDLK_F9){
            if(!ev.key.repeat){if(key==SDLK_F5)quickSave(1);else quickLoad(1);}
            return;
        }
    }

    if (ev.type == SDL_KEYDOWN && (ev.key.keysym.sym == SDLK_F12 || ev.key.keysym.sym == SDLK_PRINTSCREEN)) {
        int w = m_engine ? m_engine->getLogicalWidth() : 800;
        int h = m_engine ? m_engine->getLogicalHeight() : 600;
        SDL_Renderer* rnd = m_engine ? m_engine->getRenderer() : nullptr;
        if (rnd) {
            SDL_Surface* sshot = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
            if (sshot) {
                SDL_RenderReadPixels(rnd, nullptr, SDL_PIXELFORMAT_ARGB8888, sshot->pixels, sshot->pitch);
                SDL_SaveBMP(sshot, "screenshot.bmp");
                SDL_FreeSurface(sshot);
                std::cout << "[*] [ScriptVM] Saved screenshot.bmp" << std::endl;
            }
        }
        return;
    }

    // Boot loading wait screen dismiss
    if (m_bootWait.active) {
        if (ev.type == SDL_MOUSEBUTTONDOWN || (ev.type == SDL_KEYDOWN && (ev.key.keysym.sym == SDLK_SPACE || ev.key.keysym.sym == SDLK_RETURN || ev.key.keysym.sym == SDLK_ESCAPE))) {
            std::cout << "[*] [ScriptVM] Boot loading screen dismissed by user" << std::endl;
            m_bootWait.active = false;
            if (m_bootWait.texture) {
                SDL_DestroyTexture(m_bootWait.texture);
                m_bootWait.texture = nullptr;
            }
            return;
        }
    }

    // Escape in intro script skips straight to title
    if (m_currentScriptPath.find("start") != std::string::npos && ev.type == SDL_KEYDOWN && ev.key.keysym.sym == SDLK_ESCAPE) {
        std::cout << "[*] [ScriptVM] Intro skipped (ESC) -> Jumping to Title" << std::endl;
        m_videoPlayer.stop();
        m_waitTimerMs = 0;
        loadScript("rld/title.rld");
        return;
    }

    // Skip current video on click or Space/Enter
    if (m_vmState == VmState::WaitingVideo) {
        if (ev.type == SDL_MOUSEBUTTONDOWN || (ev.type == SDL_KEYDOWN && (ev.key.keysym.sym == SDLK_SPACE || ev.key.keysym.sym == SDLK_RETURN))) {
            std::cout << "[*] [ScriptVM] Video playback skipped by user" << std::endl;
            m_videoPlayer.stop();
            m_vmState = VmState::Running;
            m_ip++;
            return;
        }
    }

    // Skip delay in intro script on click or Space/Enter
    if (m_currentScriptPath.find("start") != std::string::npos && m_vmState == VmState::WaitingDelay) {
        if (ev.type == SDL_MOUSEBUTTONDOWN || (ev.type == SDL_KEYDOWN && (ev.key.keysym.sym == SDLK_SPACE || ev.key.keysym.sym == SDLK_RETURN))) {
            m_waitTimerMs = 0;
            m_vmState = VmState::Running;
            return;
        }
    }

    // WaitingMenu already points past 5C. Quick loads restore the same IP,
    // so recover immutable operands here without changing the save format.
    if(m_vmState==VmState::WaitingMenu && EngineConfig::instance().clearCS() &&
       m_ip>0 && m_ip<=m_script.size()){
        const auto& op=m_script[m_ip-1];
        const auto& a=op.args;
        if(op.op==0x5c && op.parameterVersion==2 && a.size()>=10){
            const int flags=a[9];
            auto output=[&](int index,int value){
                if(a[index]>=0)m_gameState.setScriptR(a[index],value);
            };
            if(ev.type==SDL_MOUSEBUTTONUP && ev.button.button==SDL_BUTTON_RIGHT &&
               (flags&2) && (!(flags&0x100) || (flags&0x200))){
                output(5,ev.button.x);
                output(6,ev.button.y);
                finishMenu(-1);
                return;
            }
            if(ev.type==SDL_MOUSEWHEEL && ev.wheel.y && (flags&16) &&
               (!(flags&0x100) || (flags&0x400))){
                const bool up=(ev.wheel.y>0)!=(ev.wheel.direction==SDL_MOUSEWHEEL_FLIPPED);
                // The sign convention for the physical wheel is provisional.
                output(4,up?-1:1);
                finishMenu(1002);
                return;
            }
            if(ev.type==SDL_KEYDOWN && (flags&4) && (!(flags&0x100) || (flags&0x800))){
                if(ev.key.repeat)return;
                const int key=menuVirtualKey(ev.key.keysym.sym);
                int result=-1;
                if(m_engine && navigateMenu(m_uiLayerMgr,m_engine->getAudioManager(),key,
                                            (ev.key.keysym.mod&KMOD_SHIFT)!=0,result)){
                    if(result>=0)finishMenu(result);
                    return;
                }
                if(key>=0){
                    output(4,key);
                    finishMenu(1000);
                    return;
                }
            }
        }
    }
    if (ev.type == SDL_KEYDOWN && ev.key.keysym.sym == SDLK_ESCAPE) {
        if (m_currentScriptPath.find("title") == std::string::npos) {
            loadScript("rld/title.rld");
            return;
        } else {
            if (m_engine) m_engine->quit();
            return;
        }
    }

    if (m_vmState == VmState::WaitingMenu) {
        if (ev.type == SDL_MOUSEMOTION) {
            m_uiLayerMgr.handleMouseMotion(ev.motion.x, ev.motion.y, m_engine->getAudioManager());
        }
        else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
            m_uiLayerMgr.handleMouseDown(ev.button.x, ev.button.y);
        }
        else if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_LEFT) {
            int clickedButtonId = -1;
            if (m_uiLayerMgr.handleMouseUp(ev.button.x, ev.button.y, clickedButtonId)) {
                std::cout << "[*] [ScriptVM] Menu clicked: button " << clickedButtonId << " -> R[" << m_menuTargetReg << "]" << std::endl;
                finishMenu(clickedButtonId);
            }
        }
    }
    else if (m_vmState == VmState::WaitingDialogue) {
        TextboxAction act = m_textboxUI.handleEvent(ev);
        switch (act) {
            case TextboxAction::OpenSaveMenu:
                openSaveLoadMenu(SaveLoadMode::Save);
                break;
            case TextboxAction::OpenLoadMenu:
                openSaveLoadMenu(SaveLoadMode::Load);
                break;
            case TextboxAction::OpenMenu:
                openConfigMenu(false);
                break;

            case TextboxAction::QuickSave:
            case TextboxAction::QuickSaveSlot1:
                quickSave(1);
                break;

            case TextboxAction::QuickSaveSlot2:
                quickSave(2);
                break;

            case TextboxAction::QuickSaveSlot3:
                quickSave(3);
                break;

            case TextboxAction::QuickLoad:
            case TextboxAction::QuickLoadSlot1:
                quickLoad(1);
                break;

            case TextboxAction::QuickLoadSlot2:
                quickLoad(2);
                break;

            case TextboxAction::QuickLoadSlot3:
                quickLoad(3);
                break;

            case TextboxAction::QuickLoadLatest:
                quickLoad(0);
                break;

            case TextboxAction::ReturnTitle:
                if(m_textboxUI.openDialog(1))m_dialogPurpose=DialogPurpose::Title;
                break;

            case TextboxAction::QuitGame:
                m_textboxUI.openQuitConfirmation();
                break;

            case TextboxAction::ReplayVoice:
                if (m_dialogue.voiceId > 0 && m_engine) {
                    m_engine->getAudioManager().playVoice(m_dialogue.voiceId);
                }
                break;

            case TextboxAction::OpenBacklog:
                // Consumed by TextboxUI itself (modal history log menu).
                break;

            case TextboxAction::AdvanceDialogue:
                advanceDialogue();break;

            case TextboxAction::ToggleAuto:
            case TextboxAction::ToggleSkip:
            case TextboxAction::HideTextbox:
            case TextboxAction::None:
                break;
        }
    }
}


} // namespace OpenEXhibit
