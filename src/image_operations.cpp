#include "image_operations.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace OpenEXhibit::image_ops {
GyuImage crop(const GyuImage& src,SDL_Rect r,int w,int h){return cropSmooth(src,{float(r.x),float(r.y),float(r.w),float(r.h)},w,h);}
GyuImage cropSmooth(const GyuImage& src,SDL_FRect r,int w,int h){
    if(w<=0||h<=0||w>8192||h>8192||uint64_t(w)*h>16777216)throw std::runtime_error("Invalid image canvas size");
    GyuImage out;out.width=w;out.height=h;out.bpp=32;out.sourceDepth=32;out.hasAlphaStream=src.hasAlphaStream;
    out.pixels.assign(size_t(w)*h*4,0);
    if(src.width<=0||src.height<=0||src.pixels.size()!=size_t(src.width)*src.height*4)return out;
    if(r.w<=0||r.h<=0)r={0,0,float(src.width),float(src.height)};
    // Bilinear sampling keeps zoom/movement smooth; masks never pass through this RGBA path.
    struct Sample { int lo,hi;float weight; };
    std::vector<Sample> columns(w),rows(h);
    for(int x=0;x<w;++x){const float f=std::clamp(r.x+(x+.5f)*r.w/w-.5f,0.f,float(src.width-1));const int lo=int(f);columns[x]={lo,std::min(lo+1,src.width-1),f-lo};}
    for(int y=0;y<h;++y){const float f=std::clamp(r.y+(y+.5f)*r.h/h-.5f,0.f,float(src.height-1));const int lo=int(f);rows[y]={lo,std::min(lo+1,src.height-1),f-lo};}
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){
        const auto sx=columns[x],sy=rows[y];
        const auto* p00=&src.pixels[(size_t(sy.lo)*src.width+sx.lo)*4];
        const auto* p10=&src.pixels[(size_t(sy.lo)*src.width+sx.hi)*4];
        const auto* p01=&src.pixels[(size_t(sy.hi)*src.width+sx.lo)*4];
        const auto* p11=&src.pixels[(size_t(sy.hi)*src.width+sx.hi)*4];
        auto* dest=&out.pixels[(size_t(y)*w+x)*4];
        for(int c=0;c<4;++c){const float top=p00[c]+(p10[c]-p00[c])*sx.weight,bottom=p01[c]+(p11[c]-p01[c])*sx.weight;dest[c]=uint8_t(std::clamp(top+(bottom-top)*sy.weight+.5f,0.f,255.f));}
    }return out;
}
void copy(GyuImage& dst,const GyuImage& src,SDL_Rect r,int dx,int dy,bool alpha){
    const int left=std::max({0,-dx,-r.x}),top=std::max({0,-dy,-r.y});
    const int right=std::min({r.w,dst.width-dx,src.width-r.x}),bottom=std::min({r.h,dst.height-dy,src.height-r.y});
    // Snapshot source also defines overlap safely for callers with borrowed backing.
    const auto pixels=src.pixels;
    for(int y=top;y<bottom;++y)for(int x=left;x<right;++x){
        const size_t a=(size_t(r.y+y)*src.width+r.x+x)*4,b=(size_t(dy+y)*dst.width+dx+x)*4;
        const int level=alpha?pixels[a+3]:255;
        for(int c=0;c<3;++c)dst.pixels[b+c]=uint8_t((pixels[a+c]*level+dst.pixels[b+c]*(255-level)+127)/255);
        dst.pixels[b+3]=255;
    }
    dst.indices.clear();dst.palette.clear();dst.sourceDepth=32;
}
GyuImage blend(const GyuImage& from,const GyuImage& to,float amount){
    if(from.width!=to.width||from.height!=to.height||from.pixels.size()!=to.pixels.size())return to;
    GyuImage out=to;out.indices.clear();out.palette.clear();out.sourceDepth=32;
    const int a=int(std::clamp(amount,0.f,1.f)*256);
    for(size_t i=0;i<out.pixels.size();++i)out.pixels[i]=uint8_t((int(from.pixels[i])*(256-a)+int(to.pixels[i])*a+128)/256);
    return out;
}
void rotate(GyuImage& im,bool clockwise){
    const int w=im.width,h=im.height;if(w<=0||h<=0)return;
    const auto pixels=im.pixels,indices=im.indices;
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){const size_t from=size_t(y)*w+x,to=clockwise?size_t(x)*h+(h-1-y):size_t(w-1-x)*h+y;
        for(int c=0;c<4;++c)im.pixels[to*4+c]=pixels[from*4+c];
        if(!indices.empty())im.indices[to]=indices[from];
    }im.width=h;im.height=w;
}
void filter(GyuImage& image,unsigned flags){
    if(image.pixels.empty())return;const int w=image.width,h=image.height;
    auto flip=[&](bool vertical){
        for(int y=0;y<(vertical?h/2:h);++y)for(int x=0;x<(vertical?w:w/2);++x){
            const size_t a=size_t(y)*w+x,b=vertical?size_t(h-1-y)*w+x:size_t(y)*w+w-1-x;
            for(int c=0;c<4;++c)std::swap(image.pixels[a*4+c],image.pixels[b*4+c]);
            if(!image.indices.empty())std::swap(image.indices[a],image.indices[b]);
        }
    };
    if(flags&1)flip(true);if(flags&2)flip(false);if(flags&0x400)flip(true);if(flags&0x800)flip(false);
    if(flags&12){
        for(size_t i=0;i<image.pixels.size();i+=4){const int gray=(30*image.pixels[i]+59*image.pixels[i+1]+11*image.pixels[i+2])/100;
            const bool sepia=!(flags&4);image.pixels[i]=gray*(sepia?250:255)/255;
            image.pixels[i+1]=gray*(sepia?227:255)/255;image.pixels[i+2]=gray*(sepia?217:255)/255;
        }image.indices.clear();image.palette.clear();image.sourceDepth=32;
    }
    const bool small=(flags&0x40)||((flags&0x300)==0x100),large=!small&&((flags&0x80)||((flags&0x300)==0x200));
    if(small||large){const int radius=small?1:2;const auto src=image.pixels;
        for(int y=0;y<h;++y)for(int x=0;x<w;++x)for(int c=0;c<3;++c){int sum=0,count=0;
            for(int sy=y-radius;sy<=y+radius;++sy)for(int sx=x-radius;sx<=x+radius;++sx){sum+=src[(size_t(std::clamp(sy,0,h-1))*w+std::clamp(sx,0,w-1))*4+c];++count;}
            image.pixels[(size_t(y)*w+x)*4+c]=uint8_t(sum/count);
        }image.indices.clear();image.palette.clear();image.sourceDepth=32;
    }
}
}
