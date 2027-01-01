#include "script_vm.h"
#include "script_vm_internal.h"
#include "engine.h"
#include "engine_config.h"
#include "render_viewport.h"
#include <algorithm>
#include <cstdlib>
#include <iostream>

namespace OpenEXhibit {
using namespace vm_detail;

bool ScriptVM::renderClippedLayer(SDL_Renderer* renderer,const UILayer& layer,int dx,int dy){
    if(m_clipMasks.empty() || !layer.texture)return false;
    const auto binding=m_clipMasks.find(clipSlotFor(layer));
    if(binding==m_clipMasks.end())return false;
    const auto* mask=&binding->second.image;
    const auto* source=m_uiLayerMgr.layerSurface(layer.layerId);
    if(!source || source->width<=0 || source->height<=0 || layer.width<=0 || layer.height<=0)return false;
    const int left=layer.x+layer.offsetX+dx,top=layer.y+layer.offsetY+dy;
    SDL_Rect bounds{left,top,layer.width,layer.height},screen{0,0,mask->width,mask->height},visible{};
    if(!SDL_IntersectRect(&bounds,&screen,&visible))return true;
    int tw=0,th=0;
    if(m_clipScratch)SDL_QueryTexture(m_clipScratch.get(),nullptr,nullptr,&tw,&th);
    if(tw!=mask->width || th!=mask->height){
        m_clipScratch.reset(SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STREAMING,mask->width,mask->height),SDL_DestroyTexture);
        if(!m_clipScratch)return false;
        SDL_SetTextureBlendMode(m_clipScratch.get(),SDL_BLENDMODE_BLEND);
    }
    void* pixels=nullptr;int pitch=0;
    if(SDL_LockTexture(m_clipScratch.get(),&visible,&pixels,&pitch)!=0)return false;
    for(int y=0;y<visible.h;++y){
        auto* out=static_cast<Uint8*>(pixels)+size_t(y)*pitch;
        const int sy=int(int64_t(visible.y+y-top)*source->height/layer.height);
        for(int x=0;x<visible.w;++x,out+=4){
            const int sx=int(int64_t(visible.x+x-left)*source->width/layer.width);
            const auto* in=&source->pixels[4*(size_t(sy)*source->width+sx)];
            const auto coverage=mask->pixels[4*(size_t(visible.y+y)*mask->width+visible.x+x)];
            out[0]=in[0];out[1]=in[1];out[2]=in[2];out[3]=Uint8((in[3]*coverage+127)/255);
        }
    }
    SDL_UnlockTexture(m_clipScratch.get());
    SDL_SetTextureAlphaMod(m_clipScratch.get(),Uint8(std::clamp(layer.alpha,0.f,1.f)*255));
    SDL_RenderCopy(renderer,m_clipScratch.get(),&visible,&visible);
    return true;
}

void ScriptVM::render(SDL_Renderer* renderer) {
    int vWidth = m_engine ? m_engine->getLogicalWidth() : 800;
    int vHeight = m_engine ? m_engine->getLogicalHeight() : 600;

    // 0. Boot Loading Wait Screen
    if (m_bootWait.active) {
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_Rect full = {0, 0, vWidth, vHeight};
        SDL_RenderFillRect(renderer, &full);

        if (m_bootWait.texture) {
            float alpha = 1.0f;
            int elapsed = m_bootWait.totalMs - m_bootWait.timerMs;
            if (elapsed < 300) {
                alpha = static_cast<float>(elapsed) / 300.0f;
            } else if (m_bootWait.timerMs < 300) {
                alpha = static_cast<float>(m_bootWait.timerMs) / 300.0f;
            }
            SDL_SetTextureAlphaMod(m_bootWait.texture, static_cast<Uint8>(alpha * 255.0f));
            SDL_Rect dst = {m_bootWait.x, m_bootWait.y, m_bootWait.w, m_bootWait.h};
            SDL_RenderCopy(renderer, m_bootWait.texture, nullptr, &dst);
        }
        return;
    }

    if(m_galleryViewer.active){renderGalleryViewer(renderer);return;}

    const bool highQuality=(unsigned(m_gameState.getR(m_gameState.getR(15)+4))&(1u<<3))!=0;
    const auto backgroundScale = highQuality || Engine::usesLinearPresentation(renderer)
        ? SDL_ScaleModeLinear : SDL_ScaleModeNearest;
    for (auto& entry : m_bgCache) {
        if (entry.second) SDL_SetTextureScaleMode(entry.second, backgroundScale);
    }
    m_charMgr.setHighQuality(highQuality);
    int shakeX = m_camera.getShakeOffsetX()+m_sceneOffsetX;
    int shakeY = m_camera.getShakeOffsetY()+m_sceneOffsetY;

    // Composite the scene before applying the character-centred viewport.
    SDL_Texture* previousTarget=SDL_GetRenderTarget(renderer);
    bool clipping=false;
    if(m_clipView.hasCustomViewport() && !m_videoPlayer.isPlaying() && !m_videoPlayer.isFadingOut()){
        if(!m_clipTarget)m_clipTarget.reset(SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA8888,
            SDL_TEXTUREACCESS_TARGET,vWidth,vHeight),SDL_DestroyTexture);
        if(m_clipTarget && previousTarget!=m_clipTarget.get() && SDL_SetRenderTarget(renderer,m_clipTarget.get())==0){
            clipping=true;
            SDL_SetRenderDrawColor(renderer,0,0,0,255);
            SDL_RenderClear(renderer);
        }
    }

    // 1. Background Layer (Panorama or Static/Crossfade)
    SDL_Rect dstRect = {shakeX, shakeY, vWidth, vHeight};

    if(m_handycam.state.active){
        renderHandycam(renderer,dstRect);
    } else if(m_drawZoom.active&&renderDrawZoom(renderer,dstRect)){
    } else if (m_panorama.hasViewport() && !m_stillWork.active) {
        m_panorama.render(renderer, vWidth, vHeight, shakeX, shakeY);
    } else if (m_bgTransition.active) {
        renderBackgroundTransition(renderer,dstRect);
    } else {
        if (isValidBg(m_currentBgId)) {
            SDL_Texture* curTex = getBgTexture(m_currentBgId, renderer);
            if (curTex) {
                int texW = 0, texH = 0;
                SDL_QueryTexture(curTex, nullptr, nullptr, &texW, &texH);
                SDL_Rect curSrcRect = m_camera.getSrcRect(texW, texH);
                if(m_camera.hasCustomViewport())renderTextureViewport(renderer,curTex,m_camera.getCurrent(),dstRect);
                else SDL_RenderCopy(renderer, curTex, &curSrcRect, &dstRect);
            }
        } else {
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
            SDL_RenderFillRect(renderer, &dstRect);
        }
    }

    // 1.5 Video Player (Full-screen cutscenes on top of background)
    if (m_videoPlayer.isPlaying() || m_videoPlayer.isFadingOut()) {
        m_videoPlayer.render(renderer, vWidth, vHeight);
    }

    // Full-screen movie owns the picture; game UI must not cover it.
    if (m_videoPlayer.isPlaying() || m_videoPlayer.isFadingOut()) return;

    const bool composedOutgoing=m_drawZoom.active&&m_drawZoom.stage<2&&!m_drawZoom.outgoingPicture.pixels.empty();
    // ClearCS scroll planes and mask animations on back layers precede actors.
    std::set<int> behindActors;
    if(!composedOutgoing && EngineConfig::instance().clearCS()){
        for(const auto& slot:m_panorama.slots)if(slot.running)
            for(const auto& e:slot.entries)if(e.layer==0){
                const auto* l=m_uiLayerMgr.getLayer(e.layer);
                if(l && l->generation==e.generation && !l->stillHidden)behindActors.insert(e.layer);
            }
        for(const auto& [key,a]:m_animations)
            if(a.layerId>=300 && a.layerId<400 && a.anim && a.anim->isMaskTarget()){
                const auto* l=m_uiLayerMgr.getLayer(a.layerId);
                if(l && !l->stillHidden)behindActors.insert(a.layerId);
            }
        if(!behindActors.empty())m_uiLayerMgr.render(renderer,&behindActors,m_sceneOffsetX,m_sceneOffsetY);
    }
    // 2. Character Sprites
    if(!composedOutgoing)m_charMgr.render(renderer, vWidth, vHeight, shakeX, shakeY);

    // 86 transforms layers strictly below the cutoff. Render the rest
    // after restoring the previous target (which can itself be a capture).
    const auto renderOverlays=[&](bool belowCutoff){
        // 3. Overlay Animations
        for (const auto& pair : m_animations) {
            if (clipping && (pair.second.layerId<m_clipLayer)!=belowCutoff)continue;
            if (!composedOutgoing&&pair.second.anim && pair.second.started&&!m_uiLayerMgr.hasLayer(pair.second.layerId)) {
                if(const auto* hidden=m_uiLayerMgr.getLayer(pair.second.layerId);hidden&&hidden->stillHidden)continue;
                int posX = shakeX + pair.second.x;
                int posY = shakeY + pair.second.y;
                const auto* layer = m_uiLayerMgr.getLayer(pair.second.layerId);
                if (layer) {
                    posX = shakeX + layer->x + layer->offsetX;
                    posY = shakeY + layer->y + layer->offsetY;
                }
                pair.second.anim->render(renderer, posX, posY);
            }
        }

        // 4. UI Layer Manager (billboards, interactive buttons and panels from 0x5E, 0x5B)
        std::set<int> selectedPictureLayers;
        if(clipping||m_capturingPicture||composedOutgoing||!behindActors.empty()){
            for(const auto& [id,layer]:m_uiLayerMgr.layers()){
                if(behindActors.count(id))continue;
                if(clipping && (id<m_clipLayer)!=belowCutoff)continue;
                if(!m_capturingPicture && !composedOutgoing && layer.stillHidden)continue;
                if(m_capturingPicture&&id<100)continue;
                const auto captured=m_drawZoom.capturedLayers.find(id);
                if(composedOutgoing&&captured!=m_drawZoom.capturedLayers.end()&&captured->second==layer.generation)continue;
                selectedPictureLayers.insert(id);
            }
            m_uiLayerMgr.render(renderer,&selectedPictureLayers,m_sceneOffsetX,m_sceneOffsetY);
        }else m_uiLayerMgr.render(renderer,nullptr,m_sceneOffsetX,m_sceneOffsetY);
    };
    if(clipping){
        renderOverlays(true);
        SDL_SetRenderTarget(renderer,previousTarget);
        renderTextureViewport(renderer,m_clipTarget.get(),m_clipView.getCurrent(),{0,0,vWidth,vHeight});
    }
    renderOverlays(false);
    if(m_capturingPicture)return;

    // 5. Textbox and Text Layer (Authentic Plate, Navigation Buttons & Metrics)
    if (m_dialogue.currentAlpha > 0.01f &&
        !(EngineConfig::instance().legacyRetouch && !m_textboxUI.questionOptions().empty())) {
        std::string subText;
        if (m_dialogue.typewriterComplete) {
            subText = m_dialogue.text;
        } else {
            size_t visChars = static_cast<size_t>(m_dialogue.typewriterChars);
            if (visChars >= m_dialogue.typewriterOffsets.size()) {
                subText = m_dialogue.text;
            } else if (visChars > 0) {
                size_t byteCount = m_dialogue.typewriterOffsets[visChars];
                subText = m_dialogue.text.substr(0, byteCount);
            }
        }
        bool isWaiting = (m_vmState == VmState::WaitingDialogue && m_dialogue.typewriterComplete);
        int textboxX = 0, textboxY = 0;
        if (const auto* messageLayer = m_uiLayerMgr.getLayer(51)) {
            textboxX = messageLayer->x + messageLayer->offsetX;
            textboxY = messageLayer->y + messageLayer->offsetY;
        }
        m_textboxUI.render(renderer, m_dialogue.currentAlpha, m_dialogue.speaker, subText, isWaiting, textboxX+m_sceneOffsetX, textboxY+m_sceneOffsetY,
            m_dialogue.clearTextRemainingMs>0&&m_dialogue.clearTextDurationMs>0?
                float(m_dialogue.clearTextRemainingMs)/m_dialogue.clearTextDurationMs:1.0f);
    }

    // 6. Location Badge
    float locAlpha = m_locationBadge.getAlpha();
    if (EngineConfig::instance().debugOverlay && locAlpha > 0.01f && !m_locationBadge.text.empty()) {
        TTF_Font* locFont = m_jpFont ? m_jpFont : m_font;
        if (locFont) {
            SDL_Color locColor = {245, 230, 180, 255};
            SDL_Surface* locSurf = TTF_RenderUTF8_Blended(locFont, m_locationBadge.text.c_str(), locColor);
            if (locSurf) {
                Uint8 locAlphaByte = static_cast<Uint8>(locAlpha * 255.0f);
                int padX = 16, padY = 8;
                SDL_Rect bgBadge = {24, 20, locSurf->w + padX * 2, locSurf->h + padY * 2};

                SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
                SDL_SetRenderDrawColor(renderer, 10, 15, 25, static_cast<Uint8>(200.0f * locAlpha));
                SDL_RenderFillRect(renderer, &bgBadge);
                SDL_SetRenderDrawColor(renderer, 200, 180, 130, static_cast<Uint8>(160.0f * locAlpha));
                SDL_RenderDrawRect(renderer, &bgBadge);

                SDL_Texture* locTex = SDL_CreateTextureFromSurface(renderer, locSurf);
                SDL_SetTextureAlphaMod(locTex, locAlphaByte);
                SDL_Rect locDst = {bgBadge.x + padX, bgBadge.y + padY, locSurf->w, locSurf->h};
                SDL_RenderCopy(renderer, locTex, nullptr, &locDst);
                SDL_FreeSurface(locSurf);
                SDL_DestroyTexture(locTex);
            }
        }
    }

    // 7. Black Fade Overlay
    float blackAlpha = m_fader.getBlackAlpha();
    if (blackAlpha > 0.005f) {
        Uint8 alphaByte = static_cast<Uint8>(blackAlpha * 255.0f);
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, m_fader.color.r, m_fader.color.g, m_fader.color.b, alphaByte);
        SDL_Rect fullScreen = {0, 0, vWidth, vHeight};
        SDL_RenderFillRect(renderer, &fullScreen);
    }

    // 7.1 White Screen Flash Overlay
    if (m_screenFlash.active && m_screenFlash.totalMs > 0) {
        float p = static_cast<float>(m_screenFlash.timerMs) / static_cast<float>(m_screenFlash.totalMs);
        Uint8 alphaByte = static_cast<Uint8>(std::clamp(p, 0.0f, 1.0f) * 255.0f);
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, m_screenFlash.color.r, m_screenFlash.color.g, m_screenFlash.color.b, alphaByte);
        SDL_Rect fullScreen = {0, 0, vWidth, vHeight};
        SDL_RenderFillRect(renderer, &fullScreen);
    }

    if (!m_textboxUI.isBacklogOpen()) m_textboxUI.renderQuestion(renderer,m_dialogue.text);
    m_textboxUI.renderSaveNotice(renderer);
    m_textboxUI.renderQuitConfirmation(renderer);

    // 8. Native Config / Settings Modal
    if (m_configModal.isOpen()) {
        m_configModal.render(renderer);
    }
    m_saveLoadMenu.render(renderer);


    // Automated frame capture support
    static bool sshotTaken = false;
    if (!sshotTaken && m_vmState == VmState::WaitingDialogue && m_dialogue.currentAlpha > 0.95f && m_dialogue.typewriterComplete) {
        const char* envShot = std::getenv("OPENEXHIBIT_SCREENSHOT");
        if (envShot) {
            sshotTaken = true;
            SDL_Surface* sshot = SDL_CreateRGBSurfaceWithFormat(0, vWidth, vHeight, 32, SDL_PIXELFORMAT_ARGB8888);
            if (sshot) {
                SDL_RenderReadPixels(renderer, nullptr, SDL_PIXELFORMAT_ARGB8888, sshot->pixels, sshot->pitch);
                SDL_SaveBMP(sshot, "screenshot.bmp");
                SDL_FreeSurface(sshot);
                std::cout << "[*] [ScriptVM] Auto-saved screenshot.bmp during dialogue!" << std::endl;
            }
        }
    }
}


} // namespace OpenEXhibit
