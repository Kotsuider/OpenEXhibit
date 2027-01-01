#include "engine_config.h"
#include "character_manager.h"
#include "character_position.h"
#include "engine.h"
#include "rld_script.h"
#include "script_vm_internal.h"
#include <sstream>
#include <iostream>
#include <filesystem>
#include <algorithm>
#include <cmath>

namespace fs = std::filesystem;

namespace OpenEXhibit {
namespace {
NativeCharacterInfo nativeInfo(const CharacterState& c) {
    return {c.charId,c.poseId,c.faceId,c.slot,c.drawSlot,c.effectKind,c.effectValue};
}
}
void CharacterManager::removeCharacter(int id,bool preserveNative) {
    const auto it=m_activeChars.find(id);
    if(preserveNative&&it!=m_activeChars.end()&&it->second.visible&&!it->second.hideOnFadeComplete)
        m_stillCharacters[id]=nativeInfo(it->second);
    else if(!preserveNative)m_stillCharacters.erase(id);
    m_activeChars.erase(id);
}
std::vector<NativeCharacterInfo> CharacterManager::nativeCharacters() const {
    auto declarations=m_stillCharacters;
    for(const auto& [id,c]:m_activeChars)if(c.visible&&!c.hideOnFadeComplete)declarations[id]=nativeInfo(c);
    std::vector<NativeCharacterInfo> result;
    for(const auto& [id,c]:declarations)result.push_back(c);
    std::sort(result.begin(),result.end(),[](const auto& a,const auto& b){return a.drawSlot<b.drawSlot;});
    return result;
}
void CharacterManager::restoreStillCharacters(const std::vector<NativeCharacterInfo>& saved) {
    m_stillCharacters.clear();for(const auto& c:saved)m_stillCharacters[c.charId]=c;
}

void CharacterManager::restoreStableCharacters(const std::vector<CharacterState>& saved) {
    clearAll();
    for(const auto& item:saved){
        setCharacter(item.charId,item.poseId,item.faceId,item.slot,0,item.drawSlot);
        auto found=m_activeChars.find(item.charId);if(found==m_activeChars.end())continue;
        auto& current=found->second;
        current.filterColor=item.filterColor;current.filterStrength=item.filterStrength;
        current.focusX=item.focusX;current.focusY=item.focusY;
        current.visible=item.visible;current.stillHidden=item.stillHidden;current.currentSlotPos=item.currentSlotPos;
        current.offsetX=item.offsetX;current.offsetY=item.offsetY;current.alpha=item.alpha;
        current.layerBuffer=item.layerBuffer;current.isCrossfading=false;
        std::fill(std::begin(current.surfaceBuffers),std::end(current.surfaceBuffers),-1);
        current.surfaceBuffers[std::clamp(current.layerGroup,0,2)]=item.layerBuffer;
        current.enterOffsetX=item.enterOffsetX;current.enterOffsetY=item.enterOffsetY;
        current.effectKind=item.effectKind;current.effectValue=item.effectValue;
        if(item.effectKind==1)applyCharacterPalette(item.charId,item.effectValue);
    }
}

bool CharacterManager::defineCharacter(const std::string& csv) {
    const auto fields=vm_detail::definitionFields(csv);
    if(fields.size()!=14)return false;
    try {
        const int id=std::stoi(fields[0]);
        if(id<0 || id>=(INT32_MAX-100)/8)return false;
        CharacterDefinition def;
        const auto previous=m_definitions.find(id);
        const int capacity=std::stoi(fields[1]);
        def.poseCapacity=capacity>0?capacity:previous==m_definitions.end()?0:previous->second.poseCapacity;
        def.voiceAllowed=std::stoi(fields[2])!=0;
        def.expression=fields[3];def.registerBase=100+8*id;
        std::copy(fields.begin()+4,fields.end(),def.names.begin());
        def.callMeName=def.names[4]+def.names[6];
        def.callYouName=def.names[7]+def.names[9];
        if(capacity>0 && previous!=m_definitions.end() && previous->second.poseCapacity!=capacity) {
            for(auto it=m_poseDefs.begin();it!=m_poseDefs.end();)
                if(it->first.first==id)it=m_poseDefs.erase(it);else ++it;
            for(auto it=m_loadedPoses.begin();it!=m_loadedPoses.end();)
                if(it->first==id)it=m_loadedPoses.erase(it);else ++it;
        }
        m_definitions[id]=std::move(def);
        return true;
    } catch(const std::exception&) {return false;}
}

bool CharacterManager::init(SDL_Renderer* renderer, const std::string& defCharaPath) {
    m_renderer = renderer;
    m_poseDefs.clear();
    m_drawCapacity=EngineConfig::instance().nativeActorCount();
    m_definitions.clear();
    // The RLD bootstrap reserves the first three ids before defChara.
    if(!EngineConfig::instance().legacyRetouch){
        for(int id=0;id<3;++id)m_definitions[id].registerBase=100+8*id;
    }

    RldScript script;
    if (!script.loadFromFile(defCharaPath)) {
        std::cerr << "[CharacterManager] Failed to load defChara: " << defCharaPath << std::endl;
        return false;
    }

    for (size_t i = 0; i < script.size(); ++i) {
        const auto& op = script[i];
        if(op.op==0x30 && !op.strs.empty()) {
            if(!defineCharacter(op.strs[0]))std::cerr<<"[CharacterManager] Invalid character definition at "<<i<<'\n';
        }
        if (op.op == 0x31 && !op.strs.empty()) {
            std::stringstream ss(op.strs[0]);
            std::string item;
            std::vector<std::string> parts;
            while (std::getline(ss, item, ',')) {
                parts.push_back(item);
            }

            if(op.parameterVersion==1)m_drawCapacity=5;
            const size_t faceAt = op.parameterVersion == 1 ? 20 : 18;
            if (parts.size() >= faceAt+3) {
                try {
                    int cId = std::stoi(parts[0]);
                    int pId = std::stoi(parts[1]);
                    int fCount = std::stoi(parts[faceAt+0]);
                    int fX = std::stoi(parts[faceAt+1]);
                    int fY = std::stoi(parts[faceAt+2]);

                    m_poseDefs[{cId, pId}] = {std::stoi(parts[2]), fCount, fX, fY, std::stoi(parts[4]), std::stoi(parts[5]), std::stoi(parts[3]),
                        op.parameterVersion==1?std::stoi(parts[6]):-12345,
                        op.parameterVersion==1?std::stoi(parts[7]):-12345};
                } catch (...) {}
            }
        }
    }

    std::cout << "[CharacterManager] Loaded " << m_poseDefs.size() << " pose definitions." << std::endl;
    return true;
}

std::string CharacterManager::findBodyPath(int charId, int poseId) {
    char name[64];
    snprintf(name, sizeof(name), "%04d%04dP000.gyu", charId, poseId);

    int folderNum = (poseId / 10) * 10;
    char folder[64];
    snprintf(folder, sizeof(folder), "%04d%04d", charId, folderNum);

    std::vector<std::string> candidates = {
        std::string("res/g/ch/") + folder + "/" + name,
    };

    for (const auto& p : candidates) {
        if (auto resolved = EngineConfig::instance().resolvePath(p); !resolved.empty()) return resolved;
    }
    return "";
}

std::string CharacterManager::findFacePath(int charId, int poseId) {
    char name[64];
    snprintf(name, sizeof(name), "%04d%04dF.gyu", charId, poseId);

    int folderNum = (poseId / 10) * 10;
    char folder[64];
    snprintf(folder, sizeof(folder), "%04d%04d", charId, folderNum);

    std::vector<std::string> candidates = {
        std::string("res/g/ch/") + folder + "/" + name,
    };

    for (const auto& p : candidates) {
        if (auto resolved = EngineConfig::instance().resolvePath(p); !resolved.empty()) return resolved;
    }
    return "";
}

CachedTexture CharacterManager::loadTextureCached(const std::string& path, GyuImage* decoded) {
    if (m_textureCache.count(path)) {
        return m_textureCache[path];
    }

    GyuImage local;
    GyuImage& img = decoded ? *decoded : local;
    if (!img.pixels.empty() || GyuLoader::loadFromFile(path, img)) {
        SDL_Texture* tex = GyuLoader::createTexture(m_renderer, img);
        if (tex) {
            SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
            CachedTexture item{tex, img.width, img.height};
            m_textureCache[path] = item;
            return item;
        }
    }
    return {nullptr, 0, 0};
}

static void prepareFacePixels(const GyuImage& bodyImg, GyuImage& faceImg, int fCount, int fX, int fY, int maxWidth) {
    if (bodyImg.width > 0 && bodyImg.height > 0) {
        int fW = faceImg.width / std::max(1, fCount);
        int fH = faceImg.height;

        for (int i = 0; i < fCount; ++i) {
            int frameOffset = i * fW;
            for (int fy = 0; fy < fH; ++fy) {
                for (int fx = 0; fx < fW; ++fx) {
                    int bx = fX + fx;
                    int by = fY + fy;
                    uint8_t ba = 0;
                    if (bx >= 0 && bx < bodyImg.width && by >= 0 && by < bodyImg.height) {
                        ba = bodyImg.pixels[(by * bodyImg.width + bx) * 4 + 3];
                    }
                    int facePixelIdx = (fy * faceImg.width + (frameOffset + fx)) * 4;
                    uint8_t curFa = faceImg.pixels[facePixelIdx + 3];
                    faceImg.pixels[facePixelIdx + 3] = static_cast<uint8_t>((curFa * ba) / 255);
                }
            }
        }
    }

    const int originalHeight = faceImg.height;
    const int frameWidth = faceImg.width / std::max(1, fCount);
    if (maxWidth > 0 && faceImg.width > maxWidth && frameWidth > 0) {
        const int maxColumns = std::max(1, maxWidth / frameWidth);
        const int rows = (fCount + maxColumns - 1) / maxColumns;
        const int columns = (fCount + rows - 1) / rows;
        GyuImage grid;
        grid.width = columns * frameWidth;
        grid.height = ((fCount + columns - 1) / columns) * originalHeight;
        grid.pixels.resize(size_t(grid.width) * grid.height * 4);
        for (int frame = 0; frame < fCount; ++frame) {
            for (int y = 0; y < originalHeight; ++y) {
                const size_t src = size_t(y) * faceImg.width + frame * frameWidth;
                const size_t dst = size_t((frame / columns) * originalHeight + y) * grid.width + (frame % columns) * frameWidth;
                std::copy_n(faceImg.pixels.data() + src * 4, frameWidth * 4, grid.pixels.data() + dst * 4);
            }
        }
        faceImg = std::move(grid);
    }
}

CachedTexture CharacterManager::loadFaceTextureMasked(const std::string& fPath, const std::string& bPath, GyuImage& bodyImg, GyuImage& faceImg, int fCount, int fX, int fY, int preparedWidth, int preparedHeight) {
    std::string cacheKey = fPath + "@masked";
    if (m_textureCache.count(cacheKey)) {
        return m_textureCache[cacheKey];
    }

    if ((faceImg.pixels.empty() && !GyuLoader::loadFromFile(fPath, faceImg)) || faceImg.width <= 0 || faceImg.height <= 0) {
        return loadTextureCached(fPath);
    }

    int originalWidth = preparedWidth;
    int originalHeight = preparedHeight;
    if (originalWidth == 0) {
        originalWidth = faceImg.width;
        originalHeight = faceImg.height;
        if (bodyImg.pixels.empty() && !bPath.empty()) GyuLoader::loadFromFile(bPath, bodyImg);
        SDL_RendererInfo info{};
        SDL_GetRendererInfo(m_renderer, &info);
        prepareFacePixels(bodyImg, faceImg, fCount, fX, fY, info.max_texture_width);
    }
    SDL_Texture* tex = GyuLoader::createTexture(m_renderer, faceImg);
    if (tex) {
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
        CachedTexture item{tex, originalWidth, originalHeight};
        m_textureCache[cacheKey] = item;
        return item;
    }

    return loadTextureCached(fPath);
}

void CharacterManager::applyCharacterPalette(int id,int color) {
    auto found=m_activeChars.find(id);
    if(found==m_activeChars.end())return;
    auto& c=found->second;
    const auto bodyPath=findBodyPath(id,c.poseId),facePath=findFacePath(id,c.poseId);
    GyuImage body;
    auto tint=[&](GyuImage& img){
        if(img.sourceDepth!=8)return; // Original modifies the indexed palette, not true-color pixels.
        const unsigned r=(unsigned(color)>>16)&255,g=(unsigned(color)>>8)&255,b=unsigned(color)&255;
        for(size_t i=0;i+3<img.pixels.size();i+=4){
            const unsigned gray=img.pixels[i]*30+img.pixels[i+1]*59+img.pixels[i+2]*11;
            img.pixels[i]=uint8_t(gray*(r+1)/25600);
            img.pixels[i+1]=uint8_t(gray*(g+1)/25600);
            img.pixels[i+2]=uint8_t(gray*(b+1)/25600);
        }
    };
    auto texture=[&](const std::string& path,bool face)->SDL_Texture* {
        if(path.empty())return nullptr;
        const auto key=path+"@character-palette:"+std::to_string(color)+(face?":face":":body");
        auto cached=m_textureCache.find(key);
        if(cached!=m_textureCache.end())return cached->second.texture;
        GyuImage img;
        if(!GyuLoader::loadFromFile(path,img))return nullptr;
        if(face){
            if(body.pixels.empty()&&!bodyPath.empty())GyuLoader::loadFromFile(bodyPath,body);
            SDL_RendererInfo info{};SDL_GetRendererInfo(m_renderer,&info);
            // Tint before repacking, which replaces the image metadata.
            tint(img);prepareFacePixels(body,img,c.faceCount,c.faceX,c.faceY,info.max_texture_width);
        }else tint(img);
        auto* result=GyuLoader::createTexture(m_renderer,img);
        if(result){SDL_SetTextureBlendMode(result,SDL_BLENDMODE_BLEND);m_textureCache.emplace(key,CachedTexture{result,img.width,img.height});}
        return result;
    };
    if(auto* t=texture(bodyPath,false))c.bodyTexture=t;
    if(auto* t=texture(facePath,true))c.faceTexture=t;
}

bool CharacterManager::prefetchPose(int charId, int poseId) {
    const auto key = std::make_pair(charId, poseId);
    if (charId <= 0 || poseId < 0 || m_loadedPoses.count(key)) return false;
    if (m_preload.valid()) {
        if (m_preloadKey == key || m_preload.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return true;
        m_preload.get(); // completed prediction from a different branch
    }
    const auto body = findBodyPath(charId, poseId);
    const auto face = findFacePath(charId, poseId);
    const auto it = m_poseDefs.find(key);
    const PoseDef def = it == m_poseDefs.end() ? PoseDef{} : it->second;
    SDL_RendererInfo info{};
    SDL_GetRendererInfo(m_renderer, &info);
    m_preloadKey = key;
    m_preload = std::async(std::launch::async, [body, face, def, maxWidth = info.max_texture_width] {
        PosePixels result;
        if (!body.empty()) GyuLoader::loadFromFile(body, result.body);
        if (!face.empty() && GyuLoader::loadFromFile(face, result.face) && (body.empty() || !result.body.pixels.empty())) {
            result.width = result.face.width;
            result.height = result.face.height;
            prepareFacePixels(result.body, result.face, std::max(1, def.faceCount), def.faceX, def.faceY, maxWidth);
        }
        return result;
    });
    return true;
}

void CharacterManager::setCharacter(int charId, int poseId, int faceId, int slot, uint32_t fadeMs, int layerHint) {
    if (charId <= 0) return;

    CharacterState& state = m_activeChars[charId];
    bool wasHidden = !state.visible || (state.isFading && state.hideOnFadeComplete);
    int oldPoseId = state.poseId;
    int oldFaceId = state.faceId;
    const int oldLayerGroup = state.layerGroup;

    if (wasHidden) {
        auto occupied = [&](int index) {
            for (const auto& item : m_activeChars) {
                if (item.first != charId && item.second.visible &&
                    !(item.second.isFading && item.second.hideOnFadeComplete) && item.second.drawSlot == index) return true;
            }
            for(const auto& [id,c]:m_stillCharacters)if(id!=charId&&c.drawSlot==index)return true;
            return false;
        };
        int drawSlot = layerHint;
        if(const auto retained=m_stillCharacters.find(charId);retained!=m_stillCharacters.end())drawSlot=retained->second.drawSlot;
        if (drawSlot == -2) {
            drawSlot = m_drawCapacity-1;
            while (drawSlot >= 0 && occupied(drawSlot)) --drawSlot;
        } else if (drawSlot == -1) {
            drawSlot = 0;
            while (drawSlot < m_drawCapacity && occupied(drawSlot)) ++drawSlot;
        }
        if (drawSlot < 0 || drawSlot >= m_drawCapacity || occupied(drawSlot)) return;
        state.drawSlot = drawSlot;
    }

    m_stillCharacters.erase(charId);
    state.charId = charId;
    state.visible = true;
    state.stillHidden = false;
    state.hideOnFadeComplete = false;
    if (wasHidden || slot != -12345) {
        state.isMovingOffset = false;
        state.isMovingSlot = false;
        state.offsetX = 0;
        state.offsetY = 0;
    }
    state.isEmoting = false;

    if (slot != -12345) {
        state.slot = slot;
        if (wasHidden || !state.isMovingSlot) {
            state.currentSlotPos = static_cast<float>(slot);
        }
    }

    if (wasHidden) {
        state.poseId = poseId;
        state.faceId = faceId;
        state.isCrossfading = false;
        state.prevBodyTexture = nullptr;
        state.prevFaceTexture = nullptr;
        if (fadeMs > 0) {
            state.isFading = true;
            state.hideOnFadeComplete = false;
            state.startAlpha = 0.0f;
            state.targetAlpha = 1.0f;
            state.alpha = 0.0f;
            state.fadeDurationMs = fadeMs;
            state.fadeElapsedMs = 0;
        } else {
            state.isFading = false;
            state.alpha = 1.0f;
        }
    } else {
        // Character was already visible
        state.isFading = false;
        state.alpha = 1.0f;

        if (poseId != oldPoseId && state.bodyTexture != nullptr) {
            // Pose change -> crossfade smoothly
            state.isCrossfading = true;
            state.crossfadeDurationMs = (fadeMs > 0) ? fadeMs : 250;
            state.crossfadeElapsedMs = 0;

            state.prevBodyTexture = state.bodyTexture;
            state.prevFaceTexture = state.faceTexture;
            state.prevBodyW = state.bodyW;
            state.prevBodyH = state.bodyH;
            state.prevFaceX = state.faceX;
            state.prevFaceY = state.faceY;
            state.prevFaceW = state.faceW;
            state.prevFaceH = state.faceH;
            state.prevFaceCount = state.faceCount;
            state.prevFaceId = (oldFaceId >= 0) ? oldFaceId : faceId;
        } else {
            // Same pose -> only emotion/face changed, instant update without fade
            state.isCrossfading = false;
            state.prevBodyTexture = nullptr;
            state.prevFaceTexture = nullptr;
        }
        state.poseId = poseId;
        state.faceId = faceId;
    }

    // Determine pose definitions (face count and positioning on body)
    auto it = m_poseDefs.find({charId, poseId});
    if (it != m_poseDefs.end()) {
        state.layerGroup = it->second.layerGroup;
        state.poseFocusX=it->second.focusX;state.poseFocusY=it->second.focusY;
        state.poseCorrectX = it->second.correctX;
        state.poseCorrectY = it->second.correctY;
        state.faceCount = std::max(1, it->second.faceCount);
        state.faceX = it->second.faceX;
        state.faceY = it->second.faceY;
    } else {
        state.faceCount = 1;
        state.faceX = 0;
        state.faceY = 0;
    }

    // FUN_10026d70 selects one of two surfaces for each pose group.
    // Face-only changes keep the current surface; body changes switch it.
    if (wasHidden || oldLayerGroup != state.layerGroup) state.layerBuffer = 0;
    else if (oldPoseId != poseId) state.layerBuffer = 1 - state.layerBuffer;

    const auto startLoad = SDL_GetTicks();
    PosePixels decoded;
    const auto key = std::make_pair(charId, poseId);
    const bool predicted = m_preload.valid() && m_preloadKey == key;
    if (predicted) decoded = m_preload.get();
    const auto afterWait = SDL_GetTicks();
    // Load body
    std::string bPath = findBodyPath(charId, poseId);
    if (!bPath.empty()) {
        CachedTexture bTex = loadTextureCached(bPath, &decoded.body);
        state.bodyTexture = bTex.texture;
        state.bodyW = bTex.width;
        state.bodyH = bTex.height;
    }

    // Load face atlas masked by body alpha silhouette to eliminate rectangular boundaries
    std::string fPath = findFacePath(charId, poseId);
    if (!fPath.empty()) {
        CachedTexture fTex = loadFaceTextureMasked(fPath, bPath, decoded.body, decoded.face, state.faceCount, state.faceX, state.faceY, decoded.width, decoded.height);
        state.faceTexture = fTex.texture;
        state.faceH = fTex.height;
        state.faceW = fTex.width / state.faceCount;
    }
    const auto finished = SDL_GetTicks();
    if (finished - startLoad >= 30)
        std::cerr << "[PoseLoad] pose=" << poseId << " predicted=" << predicted << " waitMs=" << afterWait-startLoad
                  << " mainMs=" << finished-afterWait << '\n';
    if (state.bodyTexture && (fPath.empty() || state.faceTexture)) m_loadedPoses.insert(key);
    if (wasHidden && (slot == -1 || slot == -2 || (slot >= 20 && slot < 40))) {
        moveCharacterSlot(charId, slot, 0);
    }
}

void CharacterManager::fadeCharacterSurface(int charId, bool shown, uint32_t durationMs) {
    auto it = m_activeChars.find(charId);
    if (it == m_activeChars.end() || !it->second.visible) return;
    auto& character = it->second;
    if(shown)character.stillHidden=false;
    character.startAlpha = character.alpha;
    character.targetAlpha = shown ? 1.0f : 0.0f;
    character.fadeElapsedMs = 0;
    character.fadeDurationMs = durationMs;
    character.hideOnFadeComplete = false; // Layer stays allocated, as with 0xFD.
    character.isFading = durationMs > 0;
    if (durationMs == 0) character.alpha = character.targetAlpha;
}

void CharacterManager::slideCharacterOut(int charId, int targetSlot, uint32_t durationMs,int curve,int fade) {
    auto it = m_activeChars.find(charId);
    if (it == m_activeChars.end()) return;
    int w=800,h=600;
    if(m_renderer)SDL_RenderGetLogicalSize(m_renderer,&w,&h);
    if(h<=0)h=600;
    const auto target=characterSlotPosition(charId,targetSlot);
    moveCharacterAbsolute(charId,targetSlot==-3?-12345:target.first,targetSlot==-3?h:target.second,durationMs,curve);
    if(!durationMs){hideCharacter(charId,0);return;}
    auto& character = it->second;
    character.enterOffsetX=character.enterOffsetY=0;
    character.startAlpha = character.alpha;
    character.targetAlpha = fade>=0?0.f:character.alpha;
    character.fadeDurationMs = fade>0?std::min(durationMs,uint32_t(fade)):durationMs;
    if(fade==0)character.alpha=character.startAlpha=0;
    character.fadeElapsedMs = 0;
    character.isFading = true;
    character.hideOnFadeComplete = true;
}

void CharacterManager::prepareCharacterHidden(int charId) {
    auto it = m_activeChars.find(charId);
    if (it == m_activeChars.end()) return;
    // Original C_ENTER 0xFD keeps the prepared layer allocated at alpha 0.
    auto& character = it->second;
    character.alpha = 0.0f;
    character.startAlpha = 0.0f;
    character.targetAlpha = 0.0f;
    character.isFading = false;
    character.isCrossfading = false;
    character.prevBodyTexture = nullptr;
    character.prevFaceTexture = nullptr;
}

void CharacterManager::hideCharacter(int charId, uint32_t fadeMs) {
    m_stillCharacters.erase(charId);
    auto it = m_activeChars.find(charId);
    if (it == m_activeChars.end()) return;

    it->second.enterOffsetX=it->second.enterOffsetY=0;
    if (fadeMs == 0) {
        it->second.visible = false;
        it->second.isFading = false;
        it->second.isCrossfading = false;
        it->second.prevBodyTexture = nullptr;
        it->second.prevFaceTexture = nullptr;
        it->second.offsetX = 0;
        it->second.offsetY = 0;
        it->second.isMovingSlot = false;
        it->second.isMovingOffset = false;
    } else {
        it->second.visible = true;
        it->second.isFading = true;
        it->second.hideOnFadeComplete = true;
        it->second.startAlpha = it->second.alpha;
        it->second.targetAlpha = 0.0f;
        it->second.fadeDurationMs = fadeMs;
        it->second.fadeElapsedMs = 0;
    }
}

void CharacterManager::finishAnimations() {
    m_retiringCharacters.clear();
    for (auto& pair : m_activeChars) {
        auto& st = pair.second;
        st.movementDelayMs=0;
        if (st.isMovingSlot) { st.currentSlotPos = st.targetSlotPos; st.isMovingSlot = false; }
        if (st.isMovingOffset) {
            st.offsetX = st.targetOffsetX; st.offsetY = st.targetOffsetY;
            st.isMovingOffset = false;
        }
        if (st.isFading) {
            st.alpha = st.targetAlpha; st.isFading = false;
            if (st.hideOnFadeComplete) {
                st.visible = false; st.offsetX = st.offsetY = 0;
            }
        }
        st.isCrossfading = false;
        st.prevBodyTexture = nullptr; st.prevFaceTexture = nullptr;
        if (st.isEmoting) { st.isEmoting = false; st.offsetY = 0; }
        normalizeCharacterPosition(st.charId);
    }
}

void CharacterManager::clearAll() {
    m_stillCharacters.clear();
    m_retiringCharacters.clear();
    for (auto& pair : m_activeChars) {
        pair.second.visible = false;
        pair.second.isFading = false;
        pair.second.isCrossfading = false;
        pair.second.prevBodyTexture = nullptr;
        pair.second.prevFaceTexture = nullptr;
        pair.second.isEmoting = false;
        pair.second.isMovingSlot = false;
        pair.second.isMovingOffset = false;
        pair.second.offsetX = 0;
        pair.second.offsetY = 0;
        pair.second.enterOffsetX=pair.second.enterOffsetY=0;
        pair.second.movementDelayMs=0;
    }
}

void CharacterManager::setCharacterOffset(int charId, int offX, int offY) {
    auto it = m_activeChars.find(charId);
    if (it != m_activeChars.end()) {
        it->second.offsetX = offX;
        it->second.offsetY = offY;
    }
}

namespace {
double characterCurve(uint32_t elapsed, uint32_t duration, int curve) {
    if (!duration || elapsed >= duration) return 1.0;
    const double t = double(elapsed) / duration;
    switch (curve) {
    case 0: return t;
    case 1: return t*t;
    case 2: return std::sqrt(t);
    case 3: return std::log1p(double(elapsed))/std::log1p(double(duration));
    default: return 0.0; // Unknown AsyncSeq curve leaves coordinates unchanged.
    }
}
}

std::pair<int,int> CharacterManager::characterPosition(int id) const {
    auto it = m_activeChars.find(id);
    if (it == m_activeChars.end()) return {0,0};
    int w=800,h=600;
    if(m_renderer) SDL_RenderGetLogicalSize(m_renderer,&w,&h);
    if(w<=0)w=800;
    if(h<=0)h=600;
    const auto& c=it->second;
    return {int(c.currentSlotPos*(w/8.0f)-c.bodyW/2.0f)+c.offsetX+c.poseCorrectX,h-c.bodyH+c.offsetY+c.poseCorrectY};
}

std::pair<int,int> CharacterManager::characterSlotPosition(int id, int slot) const {
    auto it=m_activeChars.find(id);
    if(it==m_activeChars.end())return {0,0};
    int w=800,h=600;
    if(m_renderer)SDL_RenderGetLogicalSize(m_renderer,&w,&h);
    if(w<=0)w=800;
    if(h<=0)h=600;
    const auto& c=it->second;
    if(slot==-12345)return characterPosition(id);
    const CharacterPositionWord pos(slot);
    if(pos.packed()){
        const int x=(pos.flags&2) ? (pos.displacement==-2?w:-c.bodyW)
            : pos.center(w)-c.bodyW/2+c.enterOffsetX+c.poseCorrectX;
        int y=h-c.bodyH+c.enterOffsetY+c.poseCorrectY;
        switch(pos.flags&0x60){
        case 0x20: y=h; break;
        case 0x40: y=-c.bodyH; break;
        case 0x60: y=0; break;
        }
        return {x,y};
    }
    if(EngineConfig::instance().legacyRetouch && slot>=0 && slot<20){
        if(id==21 || id==22){
            constexpr int centers[]={0,180,200,400,600,700,800};
            if(slot==7)return {characterPosition(id).first,id==21?390:600};
            const int n=slot>=1&&slot<=6?slot:1;
            const int y=id==21?(n==1?307:55):(n==1?517:265);
            return {centers[n]-c.bodyW/2,y};
        }
        if(slot==8)return {-c.bodyW,h-c.bodyH};
        if(slot==9)return {w,h-c.bodyH};
    }
    if(slot==-1)return {-c.bodyW+c.enterOffsetX,h-c.bodyH+c.enterOffsetY};
    if(slot==-2)return {w+c.enterOffsetX,h-c.bodyH+c.enterOffsetY};
    return {(slot>=20?slot-20:slot)*100-c.bodyW/2+c.enterOffsetX+(slot<20?c.poseCorrectX:0), (slot>=20?h:h-c.bodyH)+c.enterOffsetY+c.poseCorrectY};
}

void CharacterManager::normalizeCharacterPosition(int id) {
    auto it=m_activeChars.find(id);if(it==m_activeChars.end())return;
    auto& c=it->second;
    if(c.isMovingSlot||c.isMovingOffset||!c.visible||c.slot<0||c.slot>=20)return;
    if(EngineConfig::instance().legacyRetouch && (id==21||id==22||c.slot==8||c.slot==9))return;
    if(characterPosition(id)!=characterSlotPosition(id,c.slot))return;
    int w=800,h=600;if(m_renderer)SDL_RenderGetLogicalSize(m_renderer,&w,&h);if(w<=0)w=800;
    c.currentSlotPos=float(c.slot*100)/(w/8.0f);
    c.offsetX=c.enterOffsetX;c.offsetY=c.enterOffsetY;
}

void CharacterManager::setLogicalPosition(int id,int slot) {
    auto it=m_activeChars.find(id);
    if(it!=m_activeChars.end()&&it->second.visible){it->second.slot=slot;normalizeCharacterPosition(id);}
}

void CharacterManager::moveCharacterAbsolute(int id,int x,int y,uint32_t duration,int curve) {
    auto it=m_activeChars.find(id);
    if(it==m_activeChars.end()||!it->second.visible)return;
    auto current=characterPosition(id);
    auto& c=it->second;
    if(x==-12345)x=current.first;
    else if(x>=-22000&&x<=-18000)x=current.first+x+20000;
    if(y==-12345)y=current.second;
    else if(y>=-22000&&y<=-18000)y=current.second+y+20000;
    // Freeze the current base before replacing a running slot tween.
    c.isMovingSlot=false;
    moveCharacterOffset(id,c.offsetX+x-current.first,c.offsetY+y-current.second,duration,false,curve);
    if(!duration)normalizeCharacterPosition(id);
}

void CharacterManager::moveCharacterSlot(int charId, int targetSlot, uint32_t durationMs, int easing) {
    auto it = m_activeChars.find(charId);
    if (it == m_activeChars.end()) return;

    auto& st = it->second;
    float position = static_cast<float>(targetSlot);
    // getRealPos in resident.dll.c: -1 is fully left, -2 fully right;
    // slots 20..39 have their top edge at the bottom of the viewport.
    int viewW = 800, viewH = 600;
    if (m_renderer) SDL_RenderGetLogicalSize(m_renderer, &viewW, &viewH);
    if (viewW <= 0) viewW = 800;
    const float unit = viewW / 8.0f;
    if (targetSlot == -1) position = -st.bodyW / (2.0f * unit);
    else if (targetSlot == -2) position = 8.0f + st.bodyW / (2.0f * unit);
    else if (targetSlot >= 20 && targetSlot < 40) {
        position = static_cast<float>(targetSlot - 20);
        moveCharacterOffset(charId, st.offsetX, st.bodyH, durationMs, false, easing);
    }
    if (durationMs == 0) {
        st.currentSlotPos = position;
        st.isMovingSlot = false;
    } else {
        st.isMovingSlot = true;
        st.startSlotPos = st.currentSlotPos;
        st.targetSlotPos = position;
        st.slotMoveDurationMs = durationMs;
        st.slotMoveElapsedMs = 0;
        st.slotMoveCurve = easing;
    }
    st.slot = targetSlot;
}

void CharacterManager::moveCharacterOffset(int charId, int targetX, int targetY, uint32_t durationMs, bool isRelative, int easing) {
    auto it = m_activeChars.find(charId);
    if (it == m_activeChars.end()) return;

    auto& st = it->second;
    int endX = isRelative ? (st.offsetX + targetX) : targetX;
    int endY = isRelative ? (st.offsetY + targetY) : targetY;

    if (durationMs == 0) {
        st.offsetX = endX;
        st.offsetY = endY;
        st.isMovingOffset = false;
    } else {
        st.isMovingOffset = true;
        st.startOffsetX = st.offsetX;
        st.startOffsetY = st.offsetY;
        st.targetOffsetX = endX;
        st.targetOffsetY = endY;
        st.offsetMoveDurationMs = durationMs;
        st.offsetMoveElapsedMs = 0;
        st.offsetMoveCurve = easing;
    }
}

void CharacterManager::stopCharacterMovement(int charId) {
    auto it = m_activeChars.find(charId);
    if (it == m_activeChars.end()) return;
    it->second.isMovingSlot = false;
    it->second.isMovingOffset = false;
}

void CharacterManager::startEmote(int charId, int emoteType) {
    auto it = m_activeChars.find(charId);
    if (it != m_activeChars.end()) {
        it->second.isEmoting = true;
        it->second.emoteType = emoteType;
        it->second.emoteDurationMs = (emoteType == 521) ? 350 : 300;
        it->second.emoteElapsedMs = 0;
    }
}

void CharacterManager::update(uint32_t deltaMs) {
    for(auto& old:m_retiringCharacters){
        old.fadeElapsedMs=std::min(old.fadeDurationMs,old.fadeElapsedMs+deltaMs);
        old.alpha=old.startAlpha*(1.0f-float(old.fadeElapsedMs)/std::max(1u,old.fadeDurationMs));
    }
    m_retiringCharacters.erase(std::remove_if(m_retiringCharacters.begin(),m_retiringCharacters.end(),
        [](const CharacterState& c){return c.fadeElapsedMs>=c.fadeDurationMs;}),m_retiringCharacters.end());
    for (auto& pair : m_activeChars) {
        auto& st = pair.second;

        // 1. Crossfade update
        if (st.isCrossfading && st.crossfadeDurationMs > 0) {
            st.crossfadeElapsedMs += deltaMs;
            if (st.crossfadeElapsedMs >= st.crossfadeDurationMs) {
                st.isCrossfading = false;
                st.prevBodyTexture = nullptr;
                st.prevFaceTexture = nullptr;
            }
        }

        uint32_t movementMs=deltaMs;
        if(st.movementDelayMs){
            const auto consumed=std::min(st.movementDelayMs,movementMs);
            st.movementDelayMs-=consumed; movementMs-=consumed;
        }
        // 2. Slot movement update (from 0x27)
        if (st.isMovingSlot && st.slotMoveDurationMs > 0) {
            st.slotMoveElapsedMs += movementMs;
            float t = std::clamp(static_cast<float>(st.slotMoveElapsedMs) / static_cast<float>(st.slotMoveDurationMs), 0.0f, 1.0f);
            double eased = characterCurve(st.slotMoveElapsedMs, st.slotMoveDurationMs, st.slotMoveCurve);
            st.currentSlotPos = st.startSlotPos + (st.targetSlotPos - st.startSlotPos) * eased;
            if (t >= 1.0f) {
                st.isMovingSlot = false;
                st.currentSlotPos = st.targetSlotPos;
            }
        }

        // 3. Offset movement update (from 0x27)
        if (st.isMovingOffset && st.offsetMoveDurationMs > 0) {
            st.offsetMoveElapsedMs += movementMs;
            float t = std::clamp(static_cast<float>(st.offsetMoveElapsedMs) / static_cast<float>(st.offsetMoveDurationMs), 0.0f, 1.0f);
            double eased = characterCurve(st.offsetMoveElapsedMs, st.offsetMoveDurationMs, st.offsetMoveCurve);
            st.offsetX = st.startOffsetX + static_cast<int>((st.targetOffsetX - st.startOffsetX) * eased);
            st.offsetY = st.startOffsetY + static_cast<int>((st.targetOffsetY - st.startOffsetY) * eased);
            if (t >= 1.0f) {
                st.isMovingOffset = false;
                st.offsetX = st.targetOffsetX;
                st.offsetY = st.targetOffsetY;
            }
        }

        // 4. Emote animation (e.g. bounce / nod)
        if (st.isEmoting && st.emoteDurationMs > 0) {
            st.emoteElapsedMs += deltaMs;
            float t = static_cast<float>(st.emoteElapsedMs) / static_cast<float>(st.emoteDurationMs);
            if (t >= 1.0f) {
                st.isEmoting = false;
                st.offsetY = 0;
            } else {
                if (st.emoteType == 521) {
                    st.offsetY = static_cast<int>(-18.0f * std::sin(t * 3.14159265f));
                } else if (st.emoteType == 9) {
                    st.offsetY = static_cast<int>(12.0f * std::sin(t * 3.14159265f));
                } else {
                    st.offsetY = static_cast<int>(-12.0f * std::sin(t * 3.14159265f));
                }
            }
        }

        // 5. Alpha fade animation
        if (st.isFading && st.fadeDurationMs > 0) {
            st.fadeElapsedMs += deltaMs;
            float t = static_cast<float>(st.fadeElapsedMs) / static_cast<float>(st.fadeDurationMs);
            if (t >= 1.0f) {
                st.isFading = false;
                st.alpha = st.targetAlpha;
                if (st.hideOnFadeComplete) {
                    st.visible = false;
                    st.offsetX = 0;
                    st.offsetY = 0;
                    st.isCrossfading = false;
                    st.prevBodyTexture = nullptr;
                    st.prevFaceTexture = nullptr;
                }
            } else {
                st.alpha = st.startAlpha + (st.targetAlpha - st.startAlpha) * t;
            }
        }
        normalizeCharacterPosition(st.charId);
    }
}

void CharacterManager::setStillHidden(int id,bool hidden) {
    for(auto& old:m_retiringCharacters)if(old.charId==id)old.stillHidden=hidden;
    auto it=m_activeChars.find(id);if(it==m_activeChars.end())return;
    const bool wasHidden=it->second.stillHidden;it->second.stillHidden=hidden;if(!hidden&&wasHidden)it->second.visible=true;
}

void CharacterManager::setColorFilter(int color,int strength,bool updateExisting){
    m_filterStrength=std::clamp(strength,0,256);
    m_filterColor=m_filterStrength?color:0;
    if(updateExisting)for(auto& [id,c]:m_activeChars){
        c.filterStrength=m_filterStrength;c.filterColor=m_filterColor;
    }
}

SDL_Texture* CharacterManager::compositeCharacter(const CharacterState& c) {
    const auto key="@composite:"+std::to_string(c.charId)+":"+std::to_string(c.poseId)+":"+
        std::to_string(c.faceId)+":"+std::to_string(c.effectKind)+":"+std::to_string(c.effectValue)+":"+std::to_string(c.filterColor)+":"+std::to_string(c.filterStrength);
    if(auto it=m_textureCache.find(key);it!=m_textureCache.end())return it->second.texture;
    GyuImage body,face;
    if(!GyuLoader::loadFromFile(findBodyPath(c.charId,c.poseId),body))return nullptr;
    const auto facePath=findFacePath(c.charId,c.poseId);
    const bool hasFace=!facePath.empty()&&c.faceId>=0&&GyuLoader::loadFromFile(facePath,face);
    const auto tint=[&](GyuImage& img){
        if(c.effectKind!=1||img.sourceDepth!=8)return;
        const unsigned color=unsigned(c.effectValue);
        for(size_t i=0;i+3<img.pixels.size();i+=4){
            const unsigned l=30*img.pixels[i]+59*img.pixels[i+1]+11*img.pixels[i+2];
            img.pixels[i]=uint8_t(l*(((color>>16)&255)+1)/25600);
            img.pixels[i+1]=uint8_t(l*(((color>>8)&255)+1)/25600);
            img.pixels[i+2]=uint8_t(l*((color&255)+1)/25600);
        }
    };
    tint(body);if(hasFace)tint(face);
    const auto filter=[&](GyuImage& image){
        if(!c.filterStrength || image.sourceDepth!=8)return;
        for(size_t i=0;i+3<image.pixels.size();i+=4)for(int channel=0;channel<3;++channel){
            const int target=(uint32_t(c.filterColor)>>(16-channel*8))&255;
            auto& pixel=image.pixels[i+channel];
            pixel=uint8_t((pixel*(256-c.filterStrength)+target*c.filterStrength)/256);
        }
    };
    filter(body);if(hasFace)filter(face);
    if(hasFace){
        const int fw=face.width/std::max(1,c.faceCount),frame=std::clamp(c.faceId,0,c.faceCount-1);
        for(int y=0;y<face.height;++y)for(int x=0;x<fw;++x){
            const int bx=c.faceX+x,by=c.faceY+y;
            if(bx<0||by<0||bx>=body.width||by>=body.height)continue;
            auto* dst=body.pixels.data()+(size_t(by)*body.width+bx)*4;
            const auto* src=face.pixels.data()+(size_t(y)*face.width+frame*fw+x)*4;
            const unsigned ba=dst[3],fa=unsigned(src[3])*ba/255;
            const unsigned alphaNumerator=fa*255+ba*(255-fa);
            if(!alphaNumerator)continue;
            for(int k=0;k<3;++k)dst[k]=uint8_t((unsigned(src[k])*fa*255+unsigned(dst[k])*ba*(255-fa))/alphaNumerator);
            dst[3]=uint8_t(alphaNumerator/255);
        }
    }
    auto* texture=GyuLoader::createTexture(m_renderer,body);
    if(texture){SDL_SetTextureBlendMode(texture,SDL_BLENDMODE_BLEND);m_textureCache.emplace(key,CachedTexture{texture,body.width,body.height});}
    return texture;
}

static SDL_Rect faceFrame(SDL_Texture* texture, int frame, int width, int height) {
    int textureWidth = 0;
    SDL_QueryTexture(texture, nullptr, nullptr, &textureWidth, nullptr);
    const int columns = std::max(1, textureWidth / std::max(1, width));
    return {(frame % columns) * width, (frame / columns) * height, width, height};
}

void CharacterManager::render(SDL_Renderer* renderer, int screenW, int screenH, int extraOffsetX, int extraOffsetY,const std::set<int>* selected) {
    const auto scaleMode = m_highQuality || Engine::usesLinearPresentation(renderer)
        ? SDL_ScaleModeLinear : SDL_ScaleModeNearest;
    for(const auto& entry:m_activeChars){
        const auto& st=entry.second;
        for(auto* texture:{st.bodyTexture,st.faceTexture,st.prevBodyTexture,st.prevFaceTexture})
            if(texture)SDL_SetTextureScaleMode(texture,scaleMode);
    }

    std::vector<const CharacterState*> ordered;
    for (const auto& pair : m_activeChars) {
        if (pair.second.visible && (selected?selected->count(pair.first)!=0:!pair.second.stillHidden)) ordered.push_back(&pair.second);
    }
    for(const auto& old:m_retiringCharacters)
        if(old.visible&&(selected?selected->count(old.charId)!=0:!old.stillHidden))ordered.push_back(&old);
    std::stable_sort(ordered.begin(), ordered.end(), [](const CharacterState* a, const CharacterState* b) {
        // Original create(..., 4, 12) assigns each slot a pair of layers
        // in three groups, ten layer IDs apart (FUN_10026d00).
        if(EngineConfig::instance().legacyRetouch)return a->drawSlot<b->drawSlot;
        const int groupA = a->layerGroup >= 0 && a->layerGroup < 3 ? a->layerGroup : 0;
        const int groupB = b->layerGroup >= 0 && b->layerGroup < 3 ? b->layerGroup : 0;
        return a->drawSlot * 2 + groupA * 10 + a->layerBuffer <
               b->drawSlot * 2 + groupB * 10 + b->layerBuffer;
    });
    for (const auto* character : ordered) {
        const auto& state = *character;
        if (!state.visible || !state.bodyTexture || state.alpha <= 0.01f) continue;

        float slotPos = state.currentSlotPos;
        float slotUnit = screenW / 8.0f; // 100px per slot in 800x600

        float crossfadeP = 1.0f;
        if (state.isCrossfading && state.crossfadeDurationMs > 0) {
            crossfadeP = std::clamp(static_cast<float>(state.crossfadeElapsedMs) / static_cast<float>(state.crossfadeDurationMs), 0.0f, 1.0f);
        }

        // 1. Draw Previous pose if crossfading
        if (state.isCrossfading && state.prevBodyTexture) {
            float prevAlpha = (1.0f - crossfadeP) * state.alpha;
            if (prevAlpha > 0.01f) {
                Uint8 prevAlphaByte = static_cast<Uint8>(std::clamp(prevAlpha, 0.0f, 1.0f) * 255.0f);
                int prevPosX = static_cast<int>(slotPos * slotUnit - state.prevBodyW / 2.0f) + state.offsetX + state.poseCorrectX + extraOffsetX;
                int prevPosY = screenH - state.prevBodyH + state.offsetY + state.poseCorrectY + extraOffsetY;

                SDL_Rect prevBodyDst = {prevPosX, prevPosY, state.prevBodyW, state.prevBodyH};
                SDL_SetTextureAlphaMod(state.prevBodyTexture, prevAlphaByte);
                SDL_RenderCopy(renderer, state.prevBodyTexture, nullptr, &prevBodyDst);
                SDL_SetTextureAlphaMod(state.prevBodyTexture, 255);

                if (state.prevFaceTexture && state.prevFaceId >= 0 && state.prevFaceCount > 0) {
                    int pFace = std::min(state.prevFaceId, state.prevFaceCount - 1);
                    SDL_Rect pFaceSrc = faceFrame(state.prevFaceTexture, pFace, state.prevFaceW, state.prevFaceH);
                    SDL_Rect pFaceDst = {prevPosX + state.prevFaceX, prevPosY + state.prevFaceY, state.prevFaceW, state.prevFaceH};
                    SDL_SetTextureAlphaMod(state.prevFaceTexture, prevAlphaByte);
                    SDL_RenderCopy(renderer, state.prevFaceTexture, &pFaceSrc, &pFaceDst);
                    SDL_SetTextureAlphaMod(state.prevFaceTexture, 255);
                }
            }
        }

        // 2. Draw Current pose
        float curAlpha = (state.isCrossfading ? crossfadeP : 1.0f) * state.alpha;
        if (curAlpha > 0.01f) {
            Uint8 curAlphaByte = static_cast<Uint8>(std::clamp(curAlpha, 0.0f, 1.0f) * 255.0f);
            int posX = static_cast<int>(slotPos * slotUnit - state.bodyW / 2.0f) + state.offsetX + state.poseCorrectX + extraOffsetX;
            int posY = screenH - state.bodyH + state.offsetY + state.poseCorrectY + extraOffsetY;

            SDL_Rect bodyDst = {posX, posY, state.bodyW, state.bodyH};
            // Coverage applies to the assembled surface, not twice on overlapping body/face.
            SDL_Texture* assembled=(curAlpha<0.999f||state.filterStrength)?compositeCharacter(state):nullptr;
            SDL_Texture* bodyTexture=assembled?assembled:state.bodyTexture;
            SDL_SetTextureScaleMode(bodyTexture,scaleMode);
            SDL_SetTextureAlphaMod(bodyTexture, curAlphaByte);
            SDL_RenderCopy(renderer, bodyTexture, nullptr, &bodyDst);
            SDL_SetTextureAlphaMod(bodyTexture, 255);

            if (!assembled && state.faceTexture && state.faceId >= 0 && state.faceCount > 0) {
                int currentFace = std::min(state.faceId, state.faceCount - 1);
                SDL_Rect faceSrc = faceFrame(state.faceTexture, currentFace, state.faceW, state.faceH);
                SDL_Rect faceDst = {
                    posX + state.faceX,
                    posY + state.faceY,
                    state.faceW, state.faceH
                };
                SDL_SetTextureAlphaMod(state.faceTexture, curAlphaByte);
                SDL_RenderCopy(renderer, state.faceTexture, &faceSrc, &faceDst);
                SDL_SetTextureAlphaMod(state.faceTexture, 255);
            }
        }
    }
}

void CharacterManager::clearCache() {
    m_stillCharacters.clear();
    m_retiringCharacters.clear();
    m_loadedPoses.clear();
    for (auto& pair : m_textureCache) {
        if (pair.second.texture) SDL_DestroyTexture(pair.second.texture);
    }
    m_textureCache.clear();
    m_activeChars.clear();
}

} // namespace OpenEXhibit
