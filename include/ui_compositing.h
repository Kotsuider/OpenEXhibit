#pragma once
#include "gyu_loader.h"
#include <vector>
namespace OpenEXhibit {
// A strip without alpha replaces its parent's colour pixels, retaining coverage.
// White palette entries are artwork (including letters), not a button colorkey.
inline bool prepareButtonCoverage(GyuImage& image,const GyuImage* parent,SDL_Rect area) {
    if(image.hasAlphaStream)return false;
    const bool inherited=parent&&parent->hasAlphaStream&&area.w>0;
    for(int y=0;y<image.height;++y)for(int x=0;x<image.width;++x) {
        uint8_t alpha=255;
        if(inherited) {
            const int px=area.x+x%area.w,py=area.y+y;
            alpha=px>=0&&py>=0&&px<parent->width&&py<parent->height?
                parent->pixels[(size_t(py)*parent->width+px)*4+3]:0;
        }
        image.pixels[(size_t(y)*image.width+x)*4+3]=alpha;
    }
    return inherited;
}
inline void renderUiParent(SDL_Renderer* renderer,SDL_Texture* texture,SDL_Rect destination,
                           int width,int height,const std::vector<SDL_Rect>& cuts) {
    if(cuts.empty()){SDL_RenderCopy(renderer,texture,nullptr,&destination);return;}
    std::vector<SDL_Rect> regions{{0,0,width,height}};
    for(const auto& cut:cuts) {
        std::vector<SDL_Rect> next;
        for(const auto& r:regions) {
            SDL_Rect overlap;
            if(!SDL_IntersectRect(&r,&cut,&overlap)){next.push_back(r);continue;}
            if(overlap.y>r.y)next.push_back({r.x,r.y,r.w,overlap.y-r.y});
            if(overlap.y+overlap.h<r.y+r.h)next.push_back({r.x,overlap.y+overlap.h,r.w,r.y+r.h-overlap.y-overlap.h});
            if(overlap.x>r.x)next.push_back({r.x,overlap.y,overlap.x-r.x,overlap.h});
            if(overlap.x+overlap.w<r.x+r.w)next.push_back({overlap.x+overlap.w,overlap.y,r.x+r.w-overlap.x-overlap.w,overlap.h});
        }
        regions=std::move(next);
    }
    for(const auto& source:regions) {
        SDL_Rect target{destination.x+source.x,destination.y+source.y,source.w,source.h};
        SDL_RenderCopy(renderer,texture,&source,&target);
    }
}
}
