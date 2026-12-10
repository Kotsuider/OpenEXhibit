#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace OpenEXhibit {

// A lossless original snapshot container. Parsing is separate from applying it
// to the VM: scene/register interpretation must be verified before import.
struct OriginalSaveSnapshot {
    std::vector<int32_t> registers;
    std::vector<std::string> strings; // Exact serialized bytes, including NUL
    std::string module, engine;      // Exact serialized strings, including NUL
    uint32_t mediaActive{0}, mediaFlags{0};
    std::string mediaName;

    static bool parse(const std::vector<uint8_t>& bytes, OriginalSaveSnapshot& output, std::string& error);
    static bool read(const std::string& path, OriginalSaveSnapshot& output, std::string& error);
    std::vector<uint8_t> serialize() const; // In memory only; no filesystem writes
};

} // namespace OpenEXhibit
