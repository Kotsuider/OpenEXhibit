#include "script_vm.h"
#include "engine.h"
#include <sstream>
#include <iostream>
namespace OpenEXhibit {
bool ScriptVM::openGalleryViewer(const std::string& list){
    std::vector<int> values;std::stringstream input(list);std::string field;
    try{while(std::getline(input,field,'.'))values.push_back(std::stoi(field));}
    catch(...){std::cerr<<"[ScriptVM] Invalid CG viewer list\n";return false;}
    if(values.empty()||values.size()%4){std::cerr<<"[ScriptVM] Incomplete CG viewer tuple\n";return false;}
    GalleryViewer viewer;
    for(size_t i=0;i<values.size();i+=4){if(values[i]<=0)return false;viewer.images.push_back(values[i]);}
    if(!getBgTexture(viewer.images.front(),m_engine->getRenderer()))return false;
    viewer.active=true;m_galleryViewer=std::move(viewer);m_vmState=VmState::WaitingGallery;return true;
}
void ScriptVM::handleGalleryEvent(const SDL_Event& event){
    const bool key=event.type==SDL_KEYDOWN&&!event.key.repeat;
    const bool close=(key&&event.key.keysym.sym==SDLK_ESCAPE)||(event.type==SDL_MOUSEBUTTONUP&&event.button.button==SDL_BUTTON_RIGHT);
    const bool previous=key&&event.key.keysym.sym==SDLK_LEFT;
    const bool next=(key&&(event.key.keysym.sym==SDLK_SPACE||event.key.keysym.sym==SDLK_RETURN||event.key.keysym.sym==SDLK_RIGHT))||
        (event.type==SDL_MOUSEBUTTONUP&&event.button.button==SDL_BUTTON_LEFT);
    if(close || (next&&m_galleryViewer.index+1>=m_galleryViewer.images.size())){
        m_galleryViewer={};resumeWait(VmState::WaitingGallery);return;
    }
    if(previous&&m_galleryViewer.index)--m_galleryViewer.index;
    else if(next)++m_galleryViewer.index;
}
void ScriptVM::renderGalleryViewer(SDL_Renderer* renderer){
    const int w=m_engine->getLogicalWidth(),h=m_engine->getLogicalHeight();
    SDL_SetRenderDrawColor(renderer,0,0,0,255);SDL_RenderClear(renderer);
    auto* texture=getBgTexture(m_galleryViewer.images.at(m_galleryViewer.index),renderer);if(!texture)return;
    int tw,th;SDL_QueryTexture(texture,nullptr,nullptr,&tw,&th);
    const float scale=std::min(float(w)/tw,float(h)/th);
    SDL_Rect dest{int((w-tw*scale)/2),int((h-th*scale)/2),int(tw*scale),int(th*scale)};
    SDL_RenderCopy(renderer,texture,nullptr,&dest);
}
}
