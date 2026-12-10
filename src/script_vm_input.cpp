#include "script_vm.h"
#include "engine.h"
#include <iostream>

namespace OpenEXhibit {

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
                    m_gameState.setScriptR(m_menuTargetReg,action-130);m_vmState=VmState::Running;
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
    if(m_vmState!=VmState::WaitingQuestion) {
        if(ev.type==SDL_MOUSEMOTION){ev.motion.x-=m_sceneOffsetX;ev.motion.y-=m_sceneOffsetY;}
        else if(ev.type==SDL_MOUSEBUTTONDOWN||ev.type==SDL_MOUSEBUTTONUP){ev.button.x-=m_sceneOffsetX;ev.button.y-=m_sceneOffsetY;}
    }
    if (m_quickLoadPhase != 0) return;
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
        if (answer > 0) {
            m_gameState.setScriptR(m_questionResultRegister, answer);
            m_textboxUI.closeQuestion();
            m_vmState = VmState::Running;
            std::cout << "[ScriptVM] Question R" << m_questionResultRegister << " = " << answer << std::endl;
        } else {
            const auto action=m_textboxUI.handleEvent(ev);
            if(action==TextboxAction::OpenSaveMenu)openSaveLoadMenu(SaveLoadMode::Save);
            else if(action==TextboxAction::OpenLoadMenu)openSaveLoadMenu(SaveLoadMode::Load);
        }
        return;
    }
    if (m_textboxUI.isBacklogOpen()) {
        // Backlog (history log) menu is open: it consumes navigation input
        // (wheel scroll / close) until dismissed; dialogue never advances.
        m_textboxUI.handleEvent(ev);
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
                m_gameState.setScriptR(m_menuTargetReg, clickedButtonId);
                m_vmState = VmState::Running;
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
