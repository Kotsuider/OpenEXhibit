#include "game_state.h"
#include "engine_config.h"
#include "script_expression.h"
#include <iostream>
#include <fstream>
#include <filesystem>
#include <sstream>
#include <algorithm>
#include <cstring>
#include <cstdlib>
#include <limits>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace OpenEXhibit {

namespace {
// RetouchSystem::splitParam(..., false): preserve empty fields and stop at
// the requested count; no quoting or evaluation of string operands.
std::vector<std::string> textFields(const std::string& csv, size_t count) {
    std::vector<std::string> result(count);
    size_t start = 0;
    for (size_t i = 0; i < count; ++i) {
        const auto end = csv.find(',', start);
        result[i] = csv.substr(start, end == std::string::npos ? end : end - start);
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return result;
}

// FCString::toLong accepts decimal, 0x hex and 0b binary prefixes, and
// returns zero for nonnumeric text. In particular R0/T0 remain literals.
int32_t textInteger(const std::string& text) {
    const char* first = text.c_str();
    int base = 10;
    if (text.compare(0, 2, "0x") == 0) { first += 2; base = 16; }
    else if (text.compare(0, 2, "0b") == 0) { first += 2; base = 2; }
    const auto value = std::strtoll(first, nullptr, base);
    if (value < INT32_MIN || value > INT32_MAX)
        throw std::runtime_error("text register integer out of range");
    return static_cast<int32_t>(value);
}

std::string mapRegisterText(const std::string& input, int operation) {
    if (input.empty()) return input;
#ifdef _WIN32
    // Original FCString uses LCMapStringA under the Japanese locale emulator.
    // Our register strings are UTF-8, so perform the same mappings in Unicode
    // with an explicit Japanese locale, independent of the laptop's ACP.
    const DWORD flags[] = {LCMAP_HALFWIDTH, LCMAP_FULLWIDTH, LCMAP_UPPERCASE,
                           LCMAP_LOWERCASE, LCMAP_HIRAGANA, LCMAP_KATAKANA};
    if (input.size() > static_cast<size_t>(std::numeric_limits<int>::max()))
        throw std::runtime_error("text register too large");
    const auto size = static_cast<int>(input.size());
    const int wideSize = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input.data(), size, nullptr, 0);
    if (!wideSize) throw std::runtime_error("text mapping needs normalized UTF-8");
    std::wstring wide(wideSize, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input.data(), size, wide.data(), wideSize);
    const LCID japanese = MAKELCID(MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT), SORT_DEFAULT);
    const int mappedSize = LCMapStringW(japanese, flags[operation - 4], wide.data(), wideSize, nullptr, 0);
    if (!mappedSize) throw std::runtime_error("text mapping failed");
    std::wstring mapped(mappedSize, L'\0');
    if (!LCMapStringW(japanese, flags[operation - 4], wide.data(), wideSize, mapped.data(), mappedSize))
        throw std::runtime_error("text mapping failed");
    const int utf8Size = WideCharToMultiByte(CP_UTF8, 0, mapped.data(), mappedSize, nullptr, 0, nullptr, nullptr);
    if (!utf8Size) throw std::runtime_error("mapped text encoding failed");
    std::string result(utf8Size, '\0');
    WideCharToMultiByte(CP_UTF8, 0, mapped.data(), mappedSize, result.data(), utf8Size, nullptr, nullptr);
    return result;
#else
    throw std::runtime_error("text width/kana mapping requires a Unicode mapping backend");
#endif
}
} // namespace

bool GameState::applyScriptTextAssignment(const std::vector<int32_t>& args,
                                        const std::vector<std::string>& strings, uint8_t parameterVersion) {
    try {
        if (strings.empty()) return false;
        int destination, operation;
        std::string operand, replacement;
        if (parameterVersion == 1) {
            if (std::count(strings[0].begin(), strings[0].end(), ',') < 3) return false;
            const auto fields = textFields(strings[0], 6);
            // Field0 is read but not used by original liteSetReg: opcode0A
            // selects T. Field4 guards the operation; field5 is replacement.
            destination = textInteger(fields[1]); operation = textInteger(fields[2]) & 255;
            if (!evalCondition(fields[4])) return true;
            operand = fields[3]; replacement = fields[5];
        } else {
            if (args.size() < 3) return false;
            destination = args[1]; operation = args[2] & 255;
            operand = strings[0];
            if (strings.size() > 1) replacement = strings[1];
        }
        if (destination < 0 || static_cast<size_t>(destination) >= textSnapshot().size() || operation > 9)
            return false;
        const std::string old = getText(destination);
        std::string value = operand;
        if (!operand.empty() && (operand[0] == 'R' || operand[0] == 'S' || operand[0] == 'T')) {
            const int source = textInteger(operand.substr(1));
            if (source > 0) {
                // Unlike numeric expressions, original string assignment reads
                // UxAdvSystem::reg directly, bypassing LocalHolder's pending R.
                if (operand[0] == 'R') value = std::to_string(m_scriptRegisters.getStoryR(source));
                else if (operand[0] == 'S') value = std::to_string(getR(source));
                else value = getText(source);
            }
        }
        switch (operation) {
        case 0: break;
        case 1: value = old + value; break; // prepend old to the operand
        case 2: value += old; break;       // append old to the operand
        case 3: {
            const std::string pattern = value;
            value = old;
            if (!pattern.empty()) {
                size_t at = 0;
                while ((at = value.find(pattern, at)) != std::string::npos) {
                    value.replace(at, pattern.size(), replacement);
                    at += replacement.size();
                }
            }
            break;
        }
        default: value = mapRegisterText(old, operation); break;
        }
        setText(destination, value);
        return true;
    } catch (const std::exception& error) {
        std::cerr << "[GameState] Text assignment failed: " << error.what() << '\n';
        return false;
    }
}

bool GameState::applyScriptTitleCommand(const std::string& csv) {
    try {
        // cmdExHIBIT47: common header cmd,resultReg,payloadCount; then
        // sourceMode,value. Mode0 uses the literal, any other mode reads T.
        const auto fields = textFields(csv, 5);
        if (textInteger(fields[0]) != 47 || textInteger(fields[2]) < 2 || textSnapshot().size() <= 1)
            return false;
        const std::string value = textInteger(fields[3]) == 0 ? fields[4] : getText(textInteger(fields[4]));
        setText(1, value);
        return true;
    } catch (const std::exception& error) {
        std::cerr << "[GameState] Scenario title failed: " << error.what() << '\n';
        return false;
    }
}

GameState::GameState() {
    m_registers.assign(EngineConfig::instance().systemRegisterCount, 0);
    m_qFlags.assign(NUM_Q_FLAGS, 0);
    reset();
}

void GameState::reset() {
    m_dirtyProgress.clear();
    m_scriptRegisters = RegisterState{};
    std::fill(m_registers.begin(), m_registers.end(), 0);
    std::fill(m_qFlags.begin(), m_qFlags.end(), 0);

    // UxAdvSystem::initScenario defaults (resident.dll), before any user data.
    m_registers[1] = 100;
    m_registers[12] = 34;
    m_registers[13] = 1500;
    m_registers[17] = 250;
    m_registers[18] = m_registers[19] = m_registers[20] = 200;
    m_registers[21] = 150; m_registers[22] = 200;
    m_registers[23] = 1; m_registers[24] = 220;
    m_registers[32] = m_registers[33] = 96;
    m_registers[35] = m_registers[36] = 192;
    m_registers[38] = m_registers[39] = 192;
    m_registers[41] = m_registers[42] = 128;
    const int characters = EngineConfig::instance().characterCount;
    m_registers[30] = 1;
    m_registers[15] = (EngineConfig::instance().clearCS()?43:49) + characters * 2;
    const int resourceBase=m_registers[15]+EngineConfig::instance().localRegisterCount;
    const int words=(EngineConfig::instance().messageCount+31)/32;
    const auto& cfg = EngineConfig::instance();
    if(resourceBase>0 && size_t(resourceBase)+4+cfg.cgCount+cfg.sceneCount+cfg.soundCount+words<=m_registers.size()){
        m_registers[resourceBase] = cfg.cgCount;
        m_registers[resourceBase+1] = cfg.sceneCount;
        m_registers[resourceBase+2] = cfg.soundCount;
        m_registers[16]=resourceBase;
        if(cfg.clearCS() && cfg.localRegisterCount>=3)
            std::fill_n(m_registers.begin()+m_registers[15],3,1);
        m_registers[resourceBase+3]=words;
    }
    for (size_t i = 44; i < size_t(44 + characters * 2) && i < m_registers.size(); i += 2) {
        m_registers[i] = 128;
    }
}

int32_t GameState::getR(size_t index) const {
    if (index < m_registers.size()) {
        return m_registers[index];
    }
    return 0;
}

void GameState::setR(size_t index, int32_t value) {
    if (index < m_registers.size()) {
        m_registers[index] = value;
    }
}

int32_t GameState::getQ(size_t index) const {
    if (index < m_qFlags.size()) {
        return m_qFlags[index];
    }
    return 0;
}

void GameState::setQ(size_t index, int32_t value) {
    if (index < m_qFlags.size()) {
        m_qFlags[index] = value;
    }
}

int32_t GameState::evaluateScriptValue(const std::string& expression) const {
    return ScriptExpression(expression, [this](char type, int index) -> int32_t {
        if(type=='g')return hasExperiencedResource(0,index);
        if(type=='m')return hasExperiencedResource(1,index);
        if(type=='s')return hasExperiencedResource(2,index);
        if(type=='v')return hasExperiencedResource(3,index);
        if (type == 'R') return getScriptR(index);
        if (type == 'S') return getR(index >= 1000000 ? static_cast<size_t>(getR(15)) + index - 1000000 : index);
        if (type == 'L') return getR(static_cast<size_t>(getR(15)) + index);
        if (type == 'Q' && index == 0) return getQ(0);
        if (type == 'T') {
            const auto& value = m_scriptRegisters.getT(index);
            return value.empty() ? 0 : std::stoi(value);
        }
        throw std::runtime_error("unsupported register type");
    }).evaluate();
}

int GameState::experienceIndex(int domain, int id) const {
    if (domain < 0 || domain > 3 || id < 0) return -1;
    const int base = getR(16);
    if (base <= 0 || size_t(base) + 4 > m_registers.size()) return -1;
    const int fields[] = {0, 2, 1, 3}; // command domain order: CG, music, scene, message
    int64_t start = int64_t(base) + 4;
    for (int field = 0; field <= fields[domain]; ++field) {
        const int count = getR(base + field);
        if (count < 0 || start + count > int64_t(m_registers.size())) return -1;
        if (field == fields[domain]) {
            const int offset = domain == 3 ? id / 32 : id;
            return offset < count ? int(start + offset) : -1;
        }
        start += count;
    }
    return -1;
}

bool GameState::hasExperiencedResource(int domain, int id) const {
    const int index = experienceIndex(domain, id);
    if (index < 0) return false;
    if (domain == 3) return (uint32_t(getR(index)) & (1u << (id % 32))) != 0;
    return getR(index) > 0;
}

void GameState::setProgress(size_t index, int32_t value) {
    if (index < m_registers.size() && getR(index) != value) {
        setR(index, value);
        m_dirtyProgress.insert(index);
    }
}

void GameState::recordExperience(int domain, int id) {
    const int index = experienceIndex(domain, id);
    if (domain < 3 && index >= 0 && getR(index) < 0x7fffff00)
        setProgress(index, getR(index) + 1);
}

bool GameState::evalCondition(const std::string& raw) const {
    if (raw.empty() || raw == "*") return true;
    try { return evaluateScriptValue(raw) != 0; }
    catch (const std::exception& error) {
        std::cerr << "[GameState] Invalid condition '" << raw << "': " << error.what() << std::endl;
        return false;
    }
}

bool GameState::evalInstructionConditions(const std::vector<int32_t>& args,
                                         const std::vector<std::string>& strings) const {
    try {
        // liteCheckCondition(CMD_DATA): five ANDed type/index/comparison triples
        // following the command's target, with one RHS string per triple.
        for(size_t slot=0;slot<5;++slot) {
            const size_t at=1+slot*3;
            if(at>=args.size())break;
            const int type=args[at];
            if(type<0)continue;
            if(at+2>=args.size()||slot>=strings.size())throw std::runtime_error("truncated instruction condition");
            const int index=args[at+1],comparison=args[at+2];
            bool match=false;
            if(type==2) {
                if(comparison==0)match=getText(index)==strings[slot];
                else if(comparison==1)match=getText(index)!=strings[slot];
                else throw std::runtime_error("unsupported string comparison");
            } else {
                int32_t left;
                if(type==0)left=getScriptR(index);
                else if(type==1) {
                    const int64_t reg=index>=1000000?int64_t(getR(15))+index-1000000:index;
                    left=reg>=0?getR(size_t(reg)):0;
                } else throw std::runtime_error("unsupported instruction register type");
                const auto& rhs=strings[slot];
                const int32_t right=rhs.empty()?0:
                    rhs.compare(0,2,"0x")==0||rhs.compare(0,2,"0b")==0?textInteger(rhs):evaluateScriptValue(rhs);
                switch(comparison) {
                case 0: match=left==right;break;
                case 1: match=left!=right;break;
                case 2: match=left>right;break;
                case 3: match=left>=right;break;
                case 4: match=left<=right;break;
                case 5: match=left<right;break;
                default: throw std::runtime_error("unsupported numeric comparison");
                }
            }
            if(!match)return false;
        }
        return true;
    }catch(const std::exception& error) {
        std::cerr<<"[GameState] Instruction condition failed: "<<error.what()<<'\n';return false;
    }
}

bool GameState::applyScriptAssignment(int opcode, const std::vector<int32_t>& args, const std::vector<std::string>& strings) {
    try {
        if (opcode == 7) {
            if (args.size() < 7 || (args[0] != 1 && args[0] != 2)) return false;
            auto operand = [this](int type, int value) -> int32_t {
                if (type == 0) return value;
                if (type == 1) return getScriptR(value);
                if (type == 2) return getR(value);
                throw std::runtime_error("unsupported arithmetic operand type");
            };
            const int32_t left = operand(args[3], args[4]);
            const int32_t right = operand(args[5], args[6]);
            int32_t result = 0;
            switch (args[2]) {
            case 0: result = static_cast<int32_t>(static_cast<uint32_t>(left) + static_cast<uint32_t>(right)); break;
            case 1: result = static_cast<int32_t>(static_cast<uint32_t>(left) - static_cast<uint32_t>(right)); break;
            case 2: result = static_cast<int32_t>(static_cast<uint32_t>(left) * static_cast<uint32_t>(right)); break;
            case 3: if (!right) return false; result = static_cast<int32_t>(static_cast<int64_t>(left) / right); break;
            case 4: if (!right) return false; result = static_cast<int32_t>(static_cast<int64_t>(left) % right); break;
            default: return false;
            }
            if (args[0] == 1) setScriptR(args[1], result); else setProgress(args[1], result);
            return true;
        }
        int destination = 0, operation = 0;
        int32_t value = 0;
        if (!strings.empty() && strings[0].find(',') != std::string::npos) {
            std::vector<std::string> parts;
            std::stringstream input(strings[0]); std::string part;
            while (std::getline(input, part, ',')) parts.push_back(part);
            if (parts.size() < 4) return false;
            destination = std::stoi(parts[1]); operation = std::stoi(parts[2]);
            if (parts.size() > 4 && !evalCondition(parts[4])) return true;
            value = evaluateScriptValue(parts[3]);
        } else {
            if (args.size() < 3 || strings.empty()) return false;
            destination = args[1]; operation = args[2];
            value = evaluateScriptValue(strings[0]);
        }
        if (opcode != 6 && opcode != 8) return false;
        const bool system = opcode == 8;
        if (system && destination >= 1000000) destination = getR(15) + destination - 1000000;
        const int32_t old = system ? getR(destination) : getScriptR(destination);
        switch (operation & 255) {
        case 0: break;
        case 1: value = static_cast<int32_t>(static_cast<uint32_t>(old) + static_cast<uint32_t>(value)); break;
        case 2: value = static_cast<int32_t>(static_cast<uint32_t>(old) * static_cast<uint32_t>(value)); break;
        case 3: if (!value) return false; value = static_cast<int32_t>(static_cast<int64_t>(old) / value); break;
        case 4: if (value <= 0) return false; value = static_cast<int32_t>(static_cast<int64_t>(old) % value); break;
        case 5: value = old & value; break;
        case 6: value = old | value; break;
        case 7: value = old ^ value; break;
        default: return false;
        }
        if (system) setProgress(destination, value); else setScriptR(destination, value);
        return true;
    } catch (const std::exception& error) {
        std::cerr << "[GameState] Assignment failed: " << error.what() << std::endl;
        return false;
    }
}

bool GameState::loadSystemDat(const std::string& filepath) {
    std::ifstream file(utf8Path(filepath), std::ios::binary | std::ios::ate);
    if (!file) return false;
    const auto size = file.tellg();
    if (size < 14 || size > 64 * 1024 * 1024) return false;
    file.seekg(0);
    uint32_t magicLen = 0, count = 0;
    char magic[6]{};
    file.read(reinterpret_cast<char*>(&magicLen), 4);
    file.read(magic, 6);
    file.read(reinterpret_cast<char*>(&count), 4);
    if (!file || magicLen != 6 || std::memcmp(magic, "FCReg\0", 6) ||
        count == 0 || count > (static_cast<size_t>(size) - 14) / 4) {
        std::cerr << "[GameState] Invalid system data: " << filepath << '\n';
        return false;
    }
    // A truncated file must never partially replace live settings.
    auto registers = m_registers;
    registers.resize(std::max(registers.size(), size_t(count)));
    file.read(reinterpret_cast<char*>(registers.data()), size_t(count) * 4);
    if (!file) return false;
    m_registers.swap(registers);
    std::cout << "[*] Loaded " << count << " system registers from: " << filepath << '\n';
    return true;
}

bool GameState::saveSystemDat(const std::string& filepath) {
    fs::path p = utf8Path(filepath);
    if (p.has_parent_path() && !fs::exists(p.parent_path())) {
        fs::create_directories(p.parent_path());
    }

    std::ofstream file(p, std::ios::binary);
    if (!file.is_open()) return false;

    uint32_t magicLen = 6;
    char magic[6] = {'F', 'C', 'R', 'e', 'g', '\0'};
    uint32_t regCount = static_cast<uint32_t>(m_registers.size());

    file.write(reinterpret_cast<const char*>(&magicLen), 4);
    file.write(magic, 6);
    file.write(reinterpret_cast<const char*>(&regCount), 4);
    file.write(reinterpret_cast<const char*>(m_registers.data()), m_registers.size() * sizeof(int32_t));

    return true;
}

} // namespace OpenEXhibit
