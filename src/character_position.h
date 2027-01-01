#pragma once
#include "engine_config.h"
#include <algorithm>
#include <cstdint>

namespace OpenEXhibit {
// ClearCS retains the entire position word between pose changes.
struct CharacterPositionWord {
    uint32_t flags;
    int displacement;

    explicit CharacterPositionWord(int slot)
        : flags(uint32_t(slot) >> 16),
          displacement(int(uint32_t(slot) & 0xffff) - ((slot & 0x8000) ? 65536 : 0)) {}

    bool packed() const {
        return flags != 0 && flags != 0xffff && EngineConfig::instance().clearCS();
    }
    bool visible() const {
        if (!packed()) return flags == 0 && displacement >= 0 && displacement < 20;
        return !(flags & 2) && (flags & 0x60) != 0x20 && (flags & 0x60) != 0x40;
    }
    int center(int width) const {
        switch (flags & 12) {
        case 4: return width + displacement;
        case 8: return displacement;
        case 12: {
            const int divisor = 4 << std::min(4u, (flags >> 8) & 15u);
            return width / 2 + int(int64_t(displacement) * (width / 2) / divisor);
        }
        default: return width / 2 + displacement;
        }
    }
};
}
