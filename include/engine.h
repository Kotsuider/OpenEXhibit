#pragma once
#include <SDL.h>
#include <SDL_ttf.h>
#include <memory>
#include <string>
#include "audio_manager.h"
#include "scene.h"

namespace OpenEXhibit {

class Engine {
public:
    Engine();
    ~Engine();

    bool init(int width = 800, int height = 600, const std::string& title = "OpenEXhibit - Clear");
    void run(bool bridge=false);
    void shutdown();

    void quit() { m_running = false; }
    void changeScene(std::unique_ptr<IScene> newScene);

    SDL_Window* getWindow() const { return m_window; }
    SDL_Renderer* getRenderer() const { return m_renderer; }
    AudioManager& getAudioManager() { return m_audioManager; }

    int getLogicalWidth() const { return m_logicalWidth; }
    int getLogicalHeight() const { return m_logicalHeight; }
    static bool usesLinearPresentation(SDL_Renderer* renderer);

private:
    void processEvents(bool paused);
    void update(float deltaMs);
    void render();

    bool m_running{false};
    int m_logicalWidth{800};
    int m_logicalHeight{600};

    SDL_Window* m_window{nullptr};
    SDL_Renderer* m_renderer{nullptr};
    AudioManager m_audioManager;

    std::unique_ptr<IScene> m_currentScene;
    std::unique_ptr<IScene> m_nextScene;
};

} // namespace OpenEXhibit
