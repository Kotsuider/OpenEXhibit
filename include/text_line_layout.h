#pragma once
#include <SDL_ttf.h>
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
namespace OpenEXhibit::text_layout {
inline int lineStep(int height,int configuredSize,int baseline){
    const float scale=configuredSize>0?float(configuredSize)/std::max(1,baseline):1.f;
    return std::max(1,int(std::lround(height*scale)));
}
inline SDL_Surface* renderLines(TTF_Font* font,const std::vector<std::string>& lines,SDL_Color color,int width,int step){
    if(lines.empty()||width<=0)return nullptr;
    const int height=int(std::min<size_t>(16384,size_t(std::max(1,TTF_FontHeight(font)))+(lines.size()-1)*size_t(step)));
    auto* out=SDL_CreateRGBSurfaceWithFormat(0,width,height,32,SDL_PIXELFORMAT_RGBA32);if(!out)return nullptr;
    SDL_FillRect(out,nullptr,0);
    for(size_t i=0;i<lines.size()&&i*size_t(step)<size_t(height);++i){
        if(lines[i].empty())continue;
        auto* row=TTF_RenderUTF8_Blended(font,lines[i].c_str(),color);if(!row)continue;
        SDL_SetSurfaceBlendMode(row,SDL_BLENDMODE_NONE);SDL_Rect dst{0,int(i*step),row->w,row->h};
        SDL_BlitSurface(row,nullptr,out,&dst);SDL_FreeSurface(row);
    }return out;
}
}
