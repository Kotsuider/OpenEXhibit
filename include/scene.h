#pragma once
#include <SDL.h>

namespace OpenEXhibit {

class Engine;

class IScene {
public:
    virtual ~IScene() = default;

    virtual bool init(Engine* engine) = 0;
    virtual void handleEvent(const SDL_Event& ev) = 0;
    virtual void update(float deltaMs) = 0;
    virtual void render(SDL_Renderer* renderer) = 0;
    virtual void shutdown() = 0;
};

} // namespace OpenEXhibit
