#include "script_vm.h"
#include "engine.h"
#include <algorithm>
#include <stdexcept>
namespace OpenEXhibit {
void ScriptVM::ensureDeltaSurface(int id,int x,int y,int minW,int minH,const DeltaAnimation& anim){
    if(id<0||m_uiLayerMgr.hasLayer(id))return;
    const int w=std::max(anim.getWidth(),minW),h=std::max(anim.getHeight(),minH);
    if(w<=0||h<=0||w>8192||h>8192)throw std::runtime_error("Invalid DLT surface dimensions");
    m_uiLayerMgr.createColorLayer(id,x,y,w,h,{0,0,0,0});
}
bool ScriptVM::renderDeltaSurface(SDL_Renderer* renderer,const UILayer& layer,int ox,int oy){
    for(const auto& [slot,a]:m_animations)if(a.layerId==layer.layerId&&a.anim){
        if(!a.started)return true;
        SDL_Rect previous;SDL_RenderGetClipRect(renderer,&previous);const bool clipped=SDL_RenderIsClipEnabled(renderer)==SDL_TRUE;
        SDL_Rect rect{layer.x+layer.offsetX+ox,layer.y+layer.offsetY+oy,layer.width,layer.height};
        if(clipped){SDL_Rect intersection;SDL_IntersectRect(&previous,&rect,&intersection);rect=intersection;}
        SDL_RenderSetClipRect(renderer,&rect);a.anim->render(renderer,layer.x+layer.offsetX+ox,layer.y+layer.offsetY+oy);
        SDL_RenderSetClipRect(renderer,clipped?&previous:nullptr);return true;
    }return false;
}
}
