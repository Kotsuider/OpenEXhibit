#include "script_vm.h"
#include "engine.h"

namespace OpenEXhibit {
void ScriptVM::openScriptDialog(int id,int resultRegister,int x,int y) {
    if(!m_textboxUI.openDialog(id,x,y)) {
        if(resultRegister>=0)m_gameState.setScriptR(resultRegister,-2);return;
    }
    m_dialogPurpose=DialogPurpose::Script;m_dialogResultRegister=resultRegister;
    m_vmState=VmState::WaitingUserDialog;
}
void ScriptVM::resumeWait(VmState expected) {
    if(m_vmState==expected)m_vmState=VmState::Running;
}
void ScriptVM::openConfigMenu(bool fromScript) {
    m_textboxUI.setAutoMode(false);
    m_textboxUI.setSkipMode(false);
    m_configModal.open();
    // Failed initialization must not strand the script in WaitingConfig.
    if(fromScript && m_configModal.isOpen())m_vmState=VmState::WaitingConfig;
}
void ScriptVM::finishClosedModals() {
    if(!m_configModal.isOpen())resumeWait(VmState::WaitingConfig);
    if(!m_galleryViewer.active)resumeWait(VmState::WaitingGallery);
    if(!m_saveLoadMenu.isOpen() && m_saveLoadResultRegister>=0) {
        // Successful loads clear this register before replacing the scene;
        // only cancellation should supply the caller's zero result.
        m_deferredLoad=false;m_pendingSlot=-1;
        m_gameState.setScriptR(m_saveLoadResultRegister,0);
        m_saveLoadResultRegister=-1;
    }
}
bool ScriptVM::updateModal(float deltaMs) {
    if(m_textboxUI.isQuitConfirmationOpen()) {
        m_textboxUI.updateDialog(deltaMs);
        if(const auto result=m_textboxUI.takeDialogResult()) {
            const auto purpose=m_dialogPurpose;m_dialogPurpose=DialogPurpose::Quit;
            if(purpose==DialogPurpose::Script) {
                if(m_dialogResultRegister>=0)m_gameState.setScriptR(m_dialogResultRegister,*result);
                m_dialogResultRegister=-1;resumeWait(VmState::WaitingUserDialog);
            } else if(*result==m_textboxUI.dialogYesValue()) {
                const bool quitting=purpose==DialogPurpose::Quit;
                const auto target=m_systemTargets[quitting?0:1];
                if(target.empty() || !loadScript(target)){
                    if(quitting){if(m_engine)m_engine->quit();}
                    else loadScript("rld/title.rld");
                }
            }
        }
        return true;
    }
    if(m_saveLoadMenu.isOpen()) {
        m_saveLoadMenu.update(deltaMs);
    } else if(m_quickLoadPhase!=0) {
        return false;
    } else if(m_galleryViewer.active) {
        return true;
    } else if(m_configModal.isOpen()) {
        m_configModal.update(deltaMs);
    } else return false;
    finishClosedModals();
    return true;
}
bool ScriptVM::handleModalEvent(const SDL_Event& event) {
    if(m_textboxUI.isQuitConfirmationOpen()) {
        m_textboxUI.handleQuitConfirmation(event);
        return true;
    }
    if(m_saveLoadMenu.isOpen()) {
        m_saveLoadMenu.handleEvent(event);
    } else if(m_quickLoadPhase!=0) {
        return false;
    } else if(m_galleryViewer.active) {
        handleGalleryEvent(event);
    } else if(m_configModal.isOpen()) {
        m_configModal.handleEvent(event);
    } else return false;
    // Both immediate and animated closes use this same completion path.
    finishClosedModals();
    return true;
}
}
