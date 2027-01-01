#include "engine.h"
#ifdef OPENEXHIBIT_DEBUG_BRIDGE
#include "debug_bridge.h"
#include "script_vm.h"
#endif
#ifdef OPENEXHIBIT_SAILFISH
#include "sailfish_presentation.h"
#endif
#include <iostream>
#include <filesystem>
#include <algorithm>

namespace fs = std::filesystem;

namespace OpenEXhibit {

Engine::Engine() = default;

Engine::~Engine() {
    shutdown();
}

bool Engine::init(int width, int height, const std::string& title) {
    m_logicalWidth = width;
    m_logicalHeight = height;

#if defined(OPENEXHIBIT_SAILFISH) || defined(__ANDROID__)
    SDL_SetHint(SDL_HINT_ORIENTATIONS,"LandscapeLeft LandscapeRight");
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS,"1");
    SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS,"0");
#endif
#ifdef __ANDROID__
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
#endif
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_TIMER) < 0) {
        std::cerr << "[-] SDL_Init failed: " << SDL_GetError() << std::endl;
        return false;
    }

    if (TTF_Init() < 0) {
        std::cerr << "[-] TTF_Init failed: " << TTF_GetError() << std::endl;
        SDL_Quit();
        return false;
    }

    m_window = SDL_CreateWindow(
        title.c_str(),
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        m_logicalWidth, m_logicalHeight,
        SDL_WINDOW_SHOWN |
#if defined(OPENEXHIBIT_SAILFISH) || defined(__ANDROID__)
        SDL_WINDOW_FULLSCREEN_DESKTOP
#else
        SDL_WINDOW_RESIZABLE
#endif
    );

    if (!m_window) {
        std::cerr << "[-] SDL_CreateWindow failed: " << SDL_GetError() << std::endl;
        TTF_Quit();
        SDL_Quit();
        return false;
    }

    m_renderer = SDL_CreateRenderer(
        m_window, -1,
        SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC
    );

    if (!m_renderer) {
        // Fallback to software renderer
        m_renderer = SDL_CreateRenderer(m_window, -1, SDL_RENDERER_SOFTWARE);
    }

    if (!m_renderer) {
        std::cerr << "[-] SDL_CreateRenderer failed: " << SDL_GetError() << std::endl;
        SDL_DestroyWindow(m_window);
        m_window = nullptr;
        TTF_Quit();
        SDL_Quit();
        return false;
    }

    SDL_RendererInfo rendererInfo{};
    if(SDL_GetRendererInfo(m_renderer,&rendererInfo)==0)
        std::cout << "[Renderer] backend=" << (rendererInfo.name?rendererInfo.name:"unknown")
                  << " flags=" << rendererInfo.flags << '\n';

#ifdef OPENEXHIBIT_SAILFISH
    if(!sailfish::initPresentation(m_window,m_renderer,m_logicalWidth,m_logicalHeight)){
        std::cerr<<"[-] Mobile framebuffer failed: "<<SDL_GetError()<<std::endl;return false;
    }
#else
    SDL_RenderSetLogicalSize(m_renderer, m_logicalWidth, m_logicalHeight);
#endif
    SDL_SetRenderDrawColor(m_renderer, 0, 0, 0, 255);
    SDL_RenderClear(m_renderer);
    SDL_RenderPresent(m_renderer);

    if (!m_audioManager.init()) {
        std::cerr << "[-] Warning: Failed to initialize Audio Manager" << std::endl;
    }

    m_running = true;
    return true;
}

bool Engine::usesLinearPresentation(SDL_Renderer* renderer) {
#ifdef __ANDROID__
    float scaleX, scaleY;
    SDL_RenderGetScale(renderer, &scaleX, &scaleY);
    return scaleX > 1.0f || scaleY > 1.0f;
#else
    (void)renderer;
    return false;
#endif
}

void Engine::changeScene(std::unique_ptr<IScene> newScene) {
    m_nextScene = std::move(newScene);
}

void Engine::run(bool bridge) {
#ifdef OPENEXHIBIT_DEBUG_BRIDGE
    std::unique_ptr<DebugBridge> debug;
    if(bridge)debug=std::make_unique<DebugBridge>();
#else
    (void)bridge;
#endif
    Uint32 lastTicks = SDL_GetTicks();

    while (m_running) {
        if (m_nextScene) {
            if (m_currentScene) {
                m_currentScene->shutdown();
            }
            m_currentScene = std::move(m_nextScene);
            if (m_currentScene && !m_currentScene->init(this)) {
                std::cerr << "[-] Failed to initialize scene, exiting" << std::endl;
                m_running = false;
                break;
            }
        }

        if (!m_currentScene) {
            break;
        }

        Uint32 currentTicks = SDL_GetTicks();
        float deltaMs = static_cast<float>(currentTicks - lastTicks);
        lastTicks = currentTicks;
        if (deltaMs > 100.0f) deltaMs = 100.0f;

        bool paused=false;
#ifdef OPENEXHIBIT_DEBUG_BRIDGE
        if(debug){
            if(auto* vm=dynamic_cast<ScriptVM*>(m_currentScene.get()))
                paused=debug->poll(*this,*vm,deltaMs);
        }
#endif
        processEvents(paused);
        if (!m_running) break;
        if(!paused)update(deltaMs);
        render();

        SDL_Delay(1);
    }
}

void Engine::processEvents(bool paused) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) {
            m_running = false;
            return;
        }
#ifdef OPENEXHIBIT_SAILFISH
        if(e.type==SDL_MOUSEMOTION){
            const auto before=sailfish::mapPointer(m_renderer,e.motion.x-e.motion.xrel,e.motion.y-e.motion.yrel);
            const auto p=sailfish::mapPointer(m_renderer,e.motion.x,e.motion.y);
            e.motion.x=p.x;e.motion.y=p.y;e.motion.xrel=p.x-before.x;e.motion.yrel=p.y-before.y;
        }else if(e.type==SDL_MOUSEBUTTONDOWN||e.type==SDL_MOUSEBUTTONUP){
            const auto p=sailfish::mapPointer(m_renderer,e.button.x,e.button.y);e.button.x=p.x;e.button.y=p.y;
            if(e.type==SDL_MOUSEBUTTONDOWN&&(p.x<0||p.y<0||p.x>=m_logicalWidth||p.y>=m_logicalHeight))continue;
        }
#endif
        if (m_currentScene && !paused) {
            m_currentScene->handleEvent(e);
        }
    }
}

void Engine::update(float deltaMs) {
    m_audioManager.update();
    if (m_currentScene) {
        m_currentScene->update(deltaMs);
    }
}

void Engine::render() {
#ifdef OPENEXHIBIT_SAILFISH
    sailfish::beginFrame(m_renderer);
#endif
    SDL_SetRenderDrawColor(m_renderer, 0, 0, 0, 255);
    SDL_RenderClear(m_renderer);

    if (m_currentScene) {
        m_currentScene->render(m_renderer);
    }

    #ifdef OPENEXHIBIT_SAILFISH
    sailfish::presentFrame(m_renderer);
    #endif
    SDL_RenderPresent(m_renderer);
}

void Engine::shutdown() {
    if (m_currentScene) {
        m_currentScene->shutdown();
        m_currentScene.reset();
    }
    if (m_nextScene) {
        m_nextScene.reset();
    }

    m_audioManager.shutdown();

    if (m_renderer) {
#ifdef OPENEXHIBIT_SAILFISH
        sailfish::destroyPresentation(m_renderer);
#endif
        SDL_DestroyRenderer(m_renderer);
        m_renderer = nullptr;
    }
    if (m_window) {
        SDL_DestroyWindow(m_window);
        m_window = nullptr;
    }

    TTF_Quit();
    SDL_Quit();
}

} // namespace OpenEXhibit
