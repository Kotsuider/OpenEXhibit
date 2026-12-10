#include "sailfish_presentation.h"
#include <algorithm>
#include <cmath>
#include <unordered_map>
namespace OpenEXhibit::sailfish {
namespace {
struct Presentation { SDL_Window* window{};SDL_Texture* frame{};int width{},height{},outputW{},outputH{};float scale{1};bool rotated{}; };
std::unordered_map<SDL_Renderer*,Presentation> states;
void geometry(SDL_Renderer* renderer,Presentation& p){
    SDL_GetRendererOutputSize(renderer,&p.outputW,&p.outputH);
    p.outputW=std::max(1,p.outputW);p.outputH=std::max(1,p.outputH);
    const bool rotated=p.outputH>p.outputW;
    if(rotated!=p.rotated)SDL_SetHint(SDL_HINT_QTWAYLAND_CONTENT_ORIENTATION,rotated?"landscape":"primary");
    p.rotated=rotated;
    p.scale=std::min(float(p.outputW)/(rotated?p.height:p.width),float(p.outputH)/(rotated?p.width:p.height));
}
}
bool initPresentation(SDL_Window* window,SDL_Renderer* renderer,int width,int height){
    auto* texture=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,width,height);
    if(!texture)return false;
    SDL_SetTextureBlendMode(texture,SDL_BLENDMODE_NONE);
    auto& p=states[renderer];p.window=window;p.frame=texture;p.width=width;p.height=height;
    geometry(renderer,p);SDL_SetHint(SDL_HINT_QTWAYLAND_CONTENT_ORIENTATION,p.rotated?"landscape":"primary");return true;
}
void destroyPresentation(SDL_Renderer* renderer){
    auto it=states.find(renderer);if(it==states.end())return;
    SDL_DestroyTexture(it->second.frame);states.erase(it);
}
void beginFrame(SDL_Renderer* renderer){
    auto& p=states.at(renderer);SDL_SetRenderTarget(renderer,p.frame);
    SDL_RenderSetScale(renderer,1,1);SDL_RenderSetViewport(renderer,nullptr);SDL_RenderSetClipRect(renderer,nullptr);
}
void presentFrame(SDL_Renderer* renderer){
    auto& p=states.at(renderer);SDL_SetRenderTarget(renderer,nullptr);
    SDL_RenderSetScale(renderer,1,1);SDL_RenderSetViewport(renderer,nullptr);SDL_RenderSetClipRect(renderer,nullptr);
    geometry(renderer,p);SDL_SetRenderDrawColor(renderer,0,0,0,255);SDL_RenderClear(renderer);
    const SDL_FRect dst{(p.outputW-p.width*p.scale)*.5f,(p.outputH-p.height*p.scale)*.5f,p.width*p.scale,p.height*p.scale};
    SDL_RenderCopyExF(renderer,p.frame,nullptr,&dst,p.rotated?90:0,nullptr,SDL_FLIP_NONE);
}
SDL_Point mapPointer(SDL_Renderer* renderer,int x,int y){
    const auto it=states.find(renderer);if(it==states.end())return {x,y};
    auto& p=it->second;
    // Query backbuffer geometry, not the current offscreen render target.
    int ww=1,wh=1;SDL_GetWindowSize(p.window,&ww,&wh);
    const float px=float(x)*p.outputW/std::max(1,ww)-p.outputW*.5f;
    const float py=float(y)*p.outputH/std::max(1,wh)-p.outputH*.5f;
    const float lx=(p.rotated?py:px)/p.scale+p.width*.5f;
    const float ly=(p.rotated?-px:py)/p.scale+p.height*.5f;
    return {int(std::floor(lx)),int(std::floor(ly))};
}
}
