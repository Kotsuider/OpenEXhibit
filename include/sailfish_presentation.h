#pragma once
#include <SDL.h>
namespace OpenEXhibit::sailfish {
bool initPresentation(SDL_Window*,SDL_Renderer*,int,int);
void destroyPresentation(SDL_Renderer*);
void beginFrame(SDL_Renderer*);
void presentFrame(SDL_Renderer*);
SDL_Point mapPointer(SDL_Renderer*,int,int);
}
