#include "script_vm.h"
#include "script_vm_internal.h"
#include "engine_config.h"
#include "gyu_loader.h"
#include "image_operations.h"
#include "engine.h"
#include <stdexcept>
#include <cstdio>
#include <filesystem>
#include <iostream>

namespace fs = std::filesystem;
namespace OpenEXhibit {
using namespace vm_detail;

namespace vm_detail {
std::string findBgPath(int id) {
    char idStr[16];
    snprintf(idStr, sizeof(idStr), "%04d", id);
    std::string folder = std::string(idStr).substr(0, 2);

    std::vector<std::string> candidates = {
        "res/g/ev/" + folder + "/" + idStr + ".gyu",
        "res/g/gn/" + folder + "/" + idStr + ".gyu",
    };

    for (const auto& path : candidates) {
        if (auto resolved = EngineConfig::instance().resolvePath(path); !resolved.empty()) return resolved;
    }
    return "";
}

std::string findDltPath(int id) {
    char idStr[16];
    snprintf(idStr, sizeof(idStr), "%04d", id);
    std::string folder = std::string(idStr).substr(0, 2);

    std::vector<std::string> candidates = {
        "res/g/ev/" + folder + "/" + idStr + ".dlt",
    };

    for (const auto& path : candidates) {
        if (auto resolved = EngineConfig::instance().resolvePath(path); !resolved.empty()) return resolved;
    }
    return "";
}

std::string findMoviePath(int id) {
    char idStr[16];
    snprintf(idStr, sizeof(idStr), "%04d", id);
    std::string folder = std::string(idStr).substr(0, 2);

    std::vector<std::string> candidates = {
        "res/g/ev/" + folder + "/" + idStr + ".mpg",
    };

    for (const auto& path : candidates) {
        if (auto resolved = EngineConfig::instance().resolvePath(path); !resolved.empty()) return resolved;
    }
    return "";
}

}

std::string ScriptVM::resolvePath(const std::string& relPath) const {
    return EngineConfig::instance().resolvePath(relPath);
}

std::string ScriptVM::getNextScriptPath(const std::string& currentPath) const {
    fs::path p(currentPath);
    std::string stem = p.stem().string(); // e.g. "0610a_01"
    size_t underscore = stem.rfind('_');
    if (underscore != std::string::npos && underscore + 1 < stem.size()) {
        std::string numPart = stem.substr(underscore + 1);
        try {
            int num = std::stoi(numPart);
            char nextNumStr[16];
            snprintf(nextNumStr, sizeof(nextNumStr), "%02d", num + 1);
            std::string nextStem = stem.substr(0, underscore + 1) + nextNumStr;
            fs::path nextPath = p.parent_path() / (nextStem + p.extension().string());
            if (fs::exists(nextPath)) {
                return nextPath.string();
            }
            std::string alt = EngineConfig::instance().resolvePath("rld/" + nextStem + ".rld");
            if (fs::exists(alt)) return alt;
        } catch (...) {}
    }
    return "";
}

GyuImage ScriptVM::getBgImage(int id) {
    if (!isValidBg(id)) return GyuImage{};
    auto it = m_bgImageCache.find(id);
    if (it != m_bgImageCache.end()) return it->second;

    if (isColorBg(id)) {
        SDL_Color col = getBgColor(id);
        GyuImage colorImg;
        colorImg.width = 800;
        colorImg.height = 600;
        colorImg.bpp = 32;
        colorImg.pixels.resize(800 * 600 * 4);
        for (int i = 0; i < 800 * 600; ++i) {
            colorImg.pixels[i * 4 + 0] = col.r;
            colorImg.pixels[i * 4 + 1] = col.g;
            colorImg.pixels[i * 4 + 2] = col.b;
            colorImg.pixels[i * 4 + 3] = 255;
        }
        m_bgImageCache[id] = colorImg;
        return colorImg;
    }

    std::string path = findBgPath(id);
    if (!path.empty()) {
        GyuImage gyu;
        if (GyuLoader::loadFromFile(path, gyu)) {
            m_bgImageCache[id] = gyu;
            return gyu;
        }
    }
    return GyuImage{};
}

SDL_Texture* ScriptVM::getBgTexture(int id, SDL_Renderer* renderer) {
    if (!isValidBg(id)) return nullptr;
    auto it = m_bgCache.find(id);
    if (it != m_bgCache.end()) return it->second;

    if (isColorBg(id)) {
        SDL_Color col = getBgColor(id);
        SDL_Surface* surf = SDL_CreateRGBSurfaceWithFormat(0, 800, 600, 32, SDL_PIXELFORMAT_RGBA32);
        if (surf) {
            SDL_FillRect(surf, nullptr, SDL_MapRGBA(surf->format, col.r, col.g, col.b, 255));
            SDL_Texture* tex = SDL_CreateTextureFromSurface(renderer, surf);
            SDL_FreeSurface(surf);
            if (tex) {
                SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
            }
            m_bgCache[id] = tex;
            getBgImage(id);
            std::cout << "[*] [ScriptVM] Created solid color background texture: R=" 
                      << static_cast<int>(col.r) << " G=" << static_cast<int>(col.g) << " B=" << static_cast<int>(col.b) << std::endl;
            return tex;
        }
        return nullptr;
    }

    std::string path = findBgPath(id);
    if (path.empty()) {
        m_bgCache[id] = nullptr;
        return nullptr;
    }

    GyuImage gyu;
    if (GyuLoader::loadFromFile(path, gyu)) {
        SDL_Texture* tex = GyuLoader::createTexture(renderer, gyu);
        if (tex) {
            SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
        }
        m_bgCache[id] = tex;
        m_bgImageCache[id] = gyu;
        return tex;
    }

    m_bgCache[id] = nullptr;
    return nullptr;
}


int ScriptVM::storeGeneratedImage(GyuImage image){
    if(!m_engine||image.width<=0||image.height<=0)throw std::runtime_error("Cannot publish empty background");
    auto* texture=GyuLoader::createTexture(m_engine->getRenderer(),image);
    if(!texture)throw std::runtime_error(SDL_GetError());
    const int id=m_nextStillTextureId++;
    m_bgCache[id]=texture;m_bgImageCache[id]=std::move(image);m_stillTextureIds.insert(id);return id;
}
GyuImage ScriptVM::displayedBackground(){
    auto image=getBgImage(m_currentBgId);const auto rect=m_camera.getSrcRect(image.width,image.height);
    return image_ops::crop(image,rect,m_engine->getLogicalWidth(),m_engine->getLogicalHeight());
}
void ScriptVM::freezeBackground(){m_currentBgId=storeGeneratedImage(displayedBackground());m_camera.reset();}

} // namespace OpenEXhibit
