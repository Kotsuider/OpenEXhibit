#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>
#include <utility>

namespace OpenEXhibit {
// Original register domains. Deliberately independent of the legacy GameState
// until VM block boundaries and LocalHolder ownership are implemented.
class RegisterState {
public:
    RegisterState() : story(2048), system(5120), text(256) {}
    void configure(size_t numbers,size_t strings) { story.assign(numbers,0);text.assign(strings,{});local.clear(); }
    const std::vector<std::string>& textSnapshot() const { return text; }
    bool restoreText(const std::vector<std::string>& values) { if(values.size()!=text.size())return false;text=values;return true; }
    int32_t getR(int index) const {
        auto it = local.find(index);
        return it == local.end() ? read(story, index) : it->second;
    }
    int32_t getStoryR(int index) const { return read(story, index); }
    void setLocalR(int index, int32_t value) {
        if (index >= 0 && static_cast<size_t>(index) < story.size()) local[index] = value;
    }
    void setStoryR(int index, int32_t value) { write(story, index, value); }
    int32_t getS(int index) const { return read(system, index); }
    void setS(int index, int32_t value) { write(system, index, value); }
    int32_t getL(int index) const { return getS(localSystemIndex(index)); }
    void setL(int index, int32_t value) { setS(localSystemIndex(index), value); }
    const std::string& getT(int index) const {
        static const std::string empty;
        return index >= 0 && static_cast<size_t>(index) < text.size() ? text[index] : empty;
    }
    void setT(int index, std::string value) {
        if (index >= 0 && static_cast<size_t>(index) < text.size()) text[index] = std::move(value);
    }
    void flushLocalR() {
        for (const auto& item : local) write(story, item.first, item.second);
        local.clear();
    }
    void discardLocalR() { local.clear(); }
    std::vector<int32_t> storySnapshot() const {
        auto result = story;
        for (const auto& item : local) result[item.first] = item.second;
        return result;
    }
    bool restoreStory(const std::vector<int32_t>& values) {
        if (values.size() != story.size()) return false;
        story = values; local.clear(); return true;
    }
    int32_t decodeNumericArgument(int32_t value) const {
        if (value >= 200000000) {
            const int index = value - 200000000;
            return index >= 1000000 ? getL(index - 1000000) : getS(index);
        }
        if (value >= 100000000) return getR(value - 100000000);
        return value;
    }
private:
    static int32_t read(const std::vector<int32_t>& bank, int index) {
        return index >= 0 && static_cast<size_t>(index) < bank.size() ? bank[index] : 0;
    }
    static void write(std::vector<int32_t>& bank, int index, int32_t value) {
        if (index >= 0 && static_cast<size_t>(index) < bank.size()) bank[index] = value;
    }
    int localSystemIndex(int index) const {
        const int64_t result = static_cast<int64_t>(getS(15)) + index;
        return result >= 0 && result < static_cast<int64_t>(system.size()) ? static_cast<int>(result) : -1;
    }
    std::vector<int32_t> story, system;
    std::vector<std::string> text;
    std::map<int, int32_t> local;
};
} // namespace OpenEXhibit
