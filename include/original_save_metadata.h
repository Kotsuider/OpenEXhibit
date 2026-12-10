#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace OpenEXhibit {

enum class OriginalSaveKind { User = 0, Auto = 1, Quick = 2 };

struct OriginalSaveEntry {
    uint32_t timeKey{0};
    std::string memoBytes; // Exact on-disk bytes, including trailing NUL
    std::string memo;      // UTF-8 presentation; raw data is never changed
    std::string timestamp;
    bool textValid{true}, timeValid{true}, snapshotPresent{false};
    bool occupied() const { return timeKey != 0; }
};

struct OriginalSaveDatabase {
    enum class State { Missing, Ready, Invalid } state{State::Missing};
    std::string path, error;
    std::vector<OriginalSaveEntry> entries;
    bool ready() const { return state == State::Ready; }
    // Transactional parse: a corrupt record invalidates the whole file.
    static OriginalSaveDatabase read(const std::string& path, size_t expectedCount);
    static bool formatTimestamp(uint32_t key, std::string& output);
    std::vector<uint8_t> serialize() const;
};

class OriginalSaveMetadata {
public:
    void reload(const std::string& userFolder, int userCount, int autoCount, int quickCount);
    const OriginalSaveDatabase& database(OriginalSaveKind kind) const;
    const OriginalSaveEntry* entry(OriginalSaveKind kind, size_t index) const;
    bool hasUsedSlot() const; // Matches original isUsed: metadata key != 0
private:
    std::array<OriginalSaveDatabase,3> m_databases;
};

} // namespace OpenEXhibit
