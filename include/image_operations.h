#pragma once
#include "gyu_loader.h"
#include <SDL.h>
namespace OpenEXhibit::image_ops {
GyuImage crop(const GyuImage&,SDL_Rect,int width,int height);
GyuImage cropSmooth(const GyuImage&,SDL_FRect,int width,int height);
void rotate(GyuImage&,bool clockwise);
void filter(GyuImage&,unsigned flags);
void copy(GyuImage& destination,const GyuImage& source,SDL_Rect from,int x,int y,bool alpha=false);
GyuImage blend(const GyuImage&,const GyuImage&,float amount);
}
