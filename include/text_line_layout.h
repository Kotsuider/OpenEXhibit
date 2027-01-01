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
// CP932 user-defined characters occupy U+E000..U+E757. Use the same
// runs for wrapping, cursor placement and drawing, including missing glyphs.
template<class Emit>
inline void fontRuns(TTF_Font* font,TTF_Font* symbols,const std::string& text,Emit emit){
    size_t start=0;
    if(symbols){
        for(size_t j=text.find('\xee');j!=std::string::npos;j=text.find('\xee',j+1)){
            if(j+2>=text.size())break;
            const auto b=Uint8(text[j+1]),c=Uint8(text[j+2]);
            if((b&192)!=128 || (c&192)!=128)continue;
            const Uint16 cp=Uint16(0xe000|((b&63)<<6)|(c&63));
            if(cp>0xe757 || !TTF_GlyphIsProvided(symbols,cp))continue;
            if(j>start)emit(font,text.substr(start,j-start));
            emit(symbols,text.substr(j,3));
            start=j+3;
        }
    }
    if(start==0)emit(font,text);
    else if(start<text.size())emit(font,text.substr(start));
}

inline void measureLine(TTF_Font* font,TTF_Font* symbols,const std::string& text,int& width,int& height){
    width=0;
    height=TTF_FontHeight(font);
    fontRuns(font,symbols,text,[&](TTF_Font* face,const std::string& run){
        int w=0,h=0;
        if(TTF_SizeUTF8(face,run.c_str(),&w,&h)==0){
            width+=w;
            height=std::max(height,h);
        }
    });
}

inline SDL_Surface* renderLines(TTF_Font* font,const std::vector<std::string>& lines,SDL_Color color,int width,int step,TTF_Font* symbols=nullptr){
    if(!font||lines.empty()||width<=0)return nullptr;
    const int height=int(std::min<size_t>(16384,size_t(std::max(1,TTF_FontHeight(font)))+(lines.size()-1)*size_t(step)));
    auto* out=SDL_CreateRGBSurfaceWithFormat(0,width,height,32,SDL_PIXELFORMAT_RGBA32);
    if(!out)return nullptr;
    SDL_FillRect(out,nullptr,0);
    for(size_t i=0;i<lines.size()&&i*size_t(step)<size_t(height);++i){
        if(lines[i].empty())continue;
        int x=0;
        fontRuns(font,symbols,lines[i],[&](TTF_Font* face,const std::string& run){
            auto* part=TTF_RenderUTF8_Blended(face,run.c_str(),color);
            if(!part)return;
            SDL_SetSurfaceBlendMode(part,SDL_BLENDMODE_NONE);
            SDL_Rect dst{x,int(i*step),part->w,part->h};
            SDL_BlitSurface(part,nullptr,out,&dst);
            x+=part->w;
            SDL_FreeSurface(part);
        });
    }
    return out;
}

inline SDL_Surface* renderLine(TTF_Font* font,TTF_Font* symbols,const std::string& text,SDL_Color color){
    if(!symbols || text.find('\xee')==std::string::npos)
        return TTF_RenderUTF8_Blended(font,text.c_str(),color);
    int w,h;
    measureLine(font,symbols,text,w,h);
    return renderLines(font,{text},color,w,h,symbols);
}
}
