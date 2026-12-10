#pragma once
#include <cstdint>
#include <string>
#include <set>
#include <vector>
#include "register_state.h"

namespace OpenEXhibit {

class GameState {
public:
    static constexpr size_t NUM_REGISTERS = 5120;
    static constexpr size_t NUM_Q_FLAGS = 64;

    GameState();

    int32_t getR(size_t index) const;
    void setR(size_t index, int32_t value);

    int32_t getQ(size_t index) const;
    void setQ(size_t index, int32_t value);

    int32_t getScriptR(int index) const { return m_scriptRegisters.getR(index); }
    int32_t getCommittedScriptR(int index) const { return m_scriptRegisters.getStoryR(index); }
    void setCommittedScriptR(int index, int32_t value) { m_scriptRegisters.setStoryR(index, value); }
    void setScriptR(int index, int32_t value) { m_scriptRegisters.setLocalR(index, value); }
    void flushScriptRegisters() { m_scriptRegisters.flushLocalR(); }
    int32_t evaluateScriptValue(const std::string& expression) const;
    bool applyScriptAssignment(int opcode, const std::vector<int32_t>& args, const std::vector<std::string>& strings);
    bool applyScriptTextAssignment(const std::vector<int32_t>& args,
                                   const std::vector<std::string>& strings, uint8_t parameterVersion);
    bool applyScriptTitleCommand(const std::string& csv);
    std::vector<int32_t> storySnapshot() const { return m_scriptRegisters.storySnapshot(); }
    bool restoreStory(const std::vector<int32_t>& values) { return m_scriptRegisters.restoreStory(values); }
    void configureStory(size_t numbers,size_t strings) { m_scriptRegisters.configure(numbers,strings); }
    const std::vector<std::string>& textSnapshot() const { return m_scriptRegisters.textSnapshot(); }
    bool restoreText(const std::vector<std::string>& values) { return m_scriptRegisters.restoreText(values); }
    void setText(int index,const std::string& value) { m_scriptRegisters.setT(index,value); }
    const std::string& getText(int index) const { return m_scriptRegisters.getT(index); }

    bool evalCondition(const std::string& raw) const;
    void recordExperience(int domain, int id);
    const std::set<size_t>& dirtyProgress() const { return m_dirtyProgress; }
    void clearDirtyProgress() { m_dirtyProgress.clear(); }
    bool hasExperiencedResource(int domain,int id) const;
    bool evalInstructionConditions(const std::vector<int32_t>& args,
                                   const std::vector<std::string>& strings) const;

    bool loadSystemDat(const std::string& filepath = "userdata/Clear.system.dat");
    bool saveSystemDat(const std::string& filepath = "userdata/Clear.system.dat");

    const std::vector<int32_t>& getAllRegisters() const { return m_registers; }
    void setAllRegisters(const std::vector<int32_t>& regs) { m_registers = regs; }

    void reset();

private:
    std::set<size_t> m_dirtyProgress;
    void setProgress(size_t index, int32_t value);
    int experienceIndex(int domain, int id) const;
    RegisterState m_scriptRegisters;
    std::vector<int32_t> m_registers;
    std::vector<int32_t> m_qFlags;
};

} // namespace OpenEXhibit
