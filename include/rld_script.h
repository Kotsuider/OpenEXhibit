#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <memory>

namespace OpenEXhibit {

// Structure for a single decoded instruction
struct RldOpcode {
    uint16_t op;                  // Opcode ID (e.g. 0x1C for dialogue, 0x11 for jump)
    uint8_t parameterVersion{0};  // Bits 28..30 select versioned definition layouts
    std::vector<int32_t> args;    // Integer arguments
    std::vector<std::string> strs;// String arguments (decoded as Shift-JIS or UTF-8)
};

// Represents a complete parsed RLD scenario script
class RldScript {
public:
    RldScript() = default;
    ~RldScript() = default;

    // Load and parse an .rld binary file directly from disk
    bool loadFromFile(const std::string& filepath);

    // Get all parsed instructions
    const std::vector<RldOpcode>& getOpcodes() const { return m_opcodes; }
    size_t size() const { return m_opcodes.size(); }
    const RldOpcode& operator[](size_t index) const { return m_opcodes[index]; }

    // Header info
    uint32_t getVersion() const { return m_version; }
    uint32_t getOpCount() const { return m_opCount; }

private:
    uint32_t m_version{0};
    uint32_t m_opOffset{0};
    uint32_t m_opCount{0};
    std::vector<RldOpcode> m_opcodes;
};

} // namespace OpenEXhibit
