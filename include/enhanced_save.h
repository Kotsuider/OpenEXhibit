#pragma once
#include "original_save_snapshot.h"
#include "character_manager.h"
#include "ui_layer_manager.h"
#include "camera.h"
#include <array>
namespace OpenEXhibit {
struct NativeBackgroundInfo {
    int resource{-1};
    bool customCamera{false};
    CameraRect camera;
};
struct SceneFilters {
    bool known{};
    std::string masks;
    int color{},strength{},layer{256},menuRemaining{-1};
    CameraSnapshot view;
};
struct EnhancedSaveState {
    SceneFilters filters;
    std::string script,speaker,text;
    uint64_t scriptHash{0},ip{0};
    std::vector<uint64_t> callstack;
    std::vector<int32_t> registers;
    std::vector<std::string> strings;
    bool checkpointValid{false},question{false},textboxVisible{false},hidden{false},customCamera{false};
    int scriptBlockCounter{0};
    std::vector<int32_t> callBlockCounters;
    int controlsDepth{0}; // Older snapshots predate script-controlled controls.
    OriginalSaveSnapshot checkpoint;
    int blockId{0},background{-1},bgm{-1},bgmVolume{144},voice{-1},questionRegister{-1};
    bool bgmLoop{true};
    CameraRect camera;
    std::vector<CharacterState> characters;
    std::vector<PreparedCharacterMove> preparedCharacters;
    std::map<int,NativeBackgroundInfo> nativeBackgrounds;
    std::vector<NativeCharacterInfo> stillCharacters;
    bool nativeSoundKnown{false};
    std::array<int32_t,12> nativeSound{};
    std::vector<UILayer> layers;
    std::vector<std::string> dialogDefinitions;
    std::vector<std::pair<int,std::string>> options;
    std::vector<uint8_t> effectSnapshot; // Optional FXS1: QFX state, native files unchanged.
    std::vector<uint8_t> serialize() const;
    static EnhancedSaveState parse(const std::vector<uint8_t>& bytes);
    static uint64_t fingerprint(const std::vector<uint8_t>& bytes);
};
}
