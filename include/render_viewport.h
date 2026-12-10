#pragma once
#include "camera.h"
#include <SDL.h>
namespace OpenEXhibit {
inline void renderTextureViewport(SDL_Renderer* renderer,SDL_Texture* texture,CameraRect rect,const SDL_Rect& dst,Uint8 alpha=255){
    int w=0,h=0;if(!texture||SDL_QueryTexture(texture,nullptr,nullptr,&w,&h)!=0||w<=0||h<=0)return;
    const float rw=std::clamp(rect.w,1.f,float(w)),rh=std::clamp(rect.h,1.f,float(h));
    const float x=std::clamp(rect.x,0.f,float(w)-rw),y=std::clamp(rect.y,0.f,float(h)-rh);
    const float u=x/w,v=y/h,ur=(x+rw)/w,vb=(y+rh)/h;
    const SDL_Color white{255,255,255,alpha};
    const SDL_Vertex vertices[]={{{float(dst.x),float(dst.y)},white,{u,v}},{{float(dst.x+dst.w),float(dst.y)},white,{ur,v}},
        {{float(dst.x+dst.w),float(dst.y+dst.h)},white,{ur,vb}},{{float(dst.x),float(dst.y+dst.h)},white,{u,vb}}};
    const int indices[]={0,1,2,0,2,3};
    if(SDL_RenderGeometry(renderer,texture,vertices,4,indices,6)!=0){
        const SDL_Rect source{int(x),int(y),int(rw),int(rh)};Uint8 old;SDL_GetTextureAlphaMod(texture,&old);
        SDL_SetTextureAlphaMod(texture,alpha);SDL_RenderCopy(renderer,texture,&source,&dst);SDL_SetTextureAlphaMod(texture,old);
    }
}
}
