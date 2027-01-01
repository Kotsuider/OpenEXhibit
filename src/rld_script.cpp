#include "engine_config.h"
#include "rld_script.h"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <cstring>
#include <SDL.h>
#ifdef __ANDROID__
#include "android_platform.h"
#endif

#ifdef _WIN32
#include <windows.h>
#endif

namespace OpenEXhibit {

namespace {

// ─────────────────────────────────────────────────────────────────────────────
// Text encoding normalization.
//
// The engine renders every string as UTF-8 (TTF_RenderUTF8_*). Original
// Japanese ExHIBIT scripts store their strings in Shift-JIS (CP932), while
// localized builds may store either UTF-8 or a custom single-byte encoding
// designed for a bundled font. Every string is therefore normalized once,
// at load time:
//   * pure ASCII (paths, numbers, font-encoded Latin) -> left untouched
//   * valid UTF-8                                       -> left untouched
//   * anything else that looks like Shift-JIS           -> converted to UTF-8
// ─────────────────────────────────────────────────────────────────────────────

bool isPureAscii(const std::string& s) {
    for (unsigned char c : s) {
        if (c >= 0x80) return false;
    }
    return true;
}

bool isValidUtf8(const std::string& text) {
    for (size_t i = 0; i < text.size();) {
        const auto lead = static_cast<unsigned char>(text[i++]);
        if (lead < 0x80) continue;
        if (lead < 0xC2 || lead > 0xF4) return false;
        const size_t count = lead < 0xE0 ? 1 : lead < 0xF0 ? 2 : 3;
        if (count > text.size() - i) return false;
        const auto first = static_cast<unsigned char>(text[i]);
        if ((lead == 0xE0 && first < 0xA0) || (lead == 0xED && first > 0x9F) ||
            (lead == 0xF0 && first < 0x90) || (lead == 0xF4 && first > 0x8F)) return false;
        for (size_t j = 0; j < count; ++j) {
            if ((static_cast<unsigned char>(text[i++]) & 0xC0) != 0x80) return false;
        }
    }
    return true;
}

// Shift-JIS text virtually always contains lead bytes 0x81..0x9F
// (kana, kanji and CJK punctuation). Strings without them are never
// treated as Shift-JIS, which protects single-byte encodings such as
// CP1251 (high bytes 0xC0..0xFF only) from being mangled.
bool looksLikeShiftJis(const std::string& s) {
    for (unsigned char c : s) {
        if (c >= 0x81 && c <= 0x9F) return true;
    }
    return false;
}

bool convertToUtf8(std::string& text, RldEncoding encoding) {
#ifdef _WIN32
    UINT codePage = 932;
    if (encoding == RldEncoding::Gbk) codePage = 936;
    if (encoding == RldEncoding::Gb18030) codePage = 54936;
    const int bytes = static_cast<int>(text.size());
    const int count = MultiByteToWideChar(codePage, MB_ERR_INVALID_CHARS, text.data(), bytes, nullptr, 0);
    if (count <= 0) return false;
    std::wstring wide(count, L'\0');
    if (!MultiByteToWideChar(codePage, MB_ERR_INVALID_CHARS, text.data(), bytes, wide.data(), count)) return false;
    const int length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), count, nullptr, 0, nullptr, nullptr);
    if (length <= 0) return false;
    std::string result(length, '\0');
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), count, result.data(), length, nullptr, nullptr)) return false;
#else
    const char* source = "CP932";
    if (encoding == RldEncoding::Gbk) source = "GBK";
    if (encoding == RldEncoding::Gb18030) source = "GB18030";
#ifdef __ANDROID__
    std::string result;
    if (!android::convertText(text, source, "UTF-8", result)) return false;
#else
    auto converter = SDL_iconv_open("UTF-8", source);
    if (converter == reinterpret_cast<SDL_iconv_t>(-1)) return false;
    std::string result(text.size() * 4, '\0');
    const char* input = text.data();
    size_t inputSize = text.size();
    char* output = result.data();
    size_t outputSize = result.size();
    const auto status = SDL_iconv(converter, &input, &inputSize, &output, &outputSize);
    SDL_iconv_close(converter);
    if (inputSize != 0 || status == SDL_ICONV_ERROR || status == SDL_ICONV_EILSEQ ||
        status == SDL_ICONV_EINVAL || status == SDL_ICONV_E2BIG) return false;
    result.resize(result.size() - outputSize);
#endif
#endif
    text = std::move(result);
    return true;
}

bool normalizeTextEncoding(std::string& text, RldEncoding encoding) {
    if (isPureAscii(text)) return true;
    if (encoding == RldEncoding::Utf8) return isValidUtf8(text);
    if (encoding == RldEncoding::Auto) {
        if (!isValidUtf8(text) && looksLikeShiftJis(text)) convertToUtf8(text, RldEncoding::Cp932);
        return true;
    }
    return convertToUtf8(text, encoding);
}

} // namespace

bool RldScript::loadFromFile(const std::string& filepath) {
    const auto& config = EngineConfig::instance();
    const auto resolvedPath = config.resolvePath(filepath);
    const auto encoding = config.rldEncodingFor(resolvedPath);
    std::ifstream file(utf8Path(resolvedPath), std::ios::binary);
    if (!file.is_open()) {
        std::cerr << "[RldScript] Failed to open: " << filepath << std::endl;
        return false;
    }

    file.seekg(0, std::ios::end);
    size_t fileSize = static_cast<size_t>(file.tellg());
    file.seekg(0, std::ios::beg);

    if (fileSize < 16) {
        std::cerr << "[RldScript] File too small: " << filepath << std::endl;
        return false;
    }

    std::vector<uint8_t> buffer(fileSize);
    file.read(reinterpret_cast<char*>(buffer.data()), fileSize);

    // Verify magic: byte 0 is 0x00, followed by 'D', 'L', 'R' (0x524C4400)
    static const uint8_t expectedMagic[4] = {0x00, 'D', 'L', 'R'};
    if (std::memcmp(buffer.data(), expectedMagic, 4) != 0) {
        std::cerr << "[RldScript] Invalid magic header in: " << filepath << std::endl;
        return false;
    }

    // Read header fields (little endian)
    m_version = *reinterpret_cast<const uint32_t*>(buffer.data() + 4);
    m_opOffset = *reinterpret_cast<const uint32_t*>(buffer.data() + 8);
    m_opCount = *reinterpret_cast<const uint32_t*>(buffer.data() + 12);

    if (m_opOffset >= fileSize) {
        std::cerr << "[RldScript] Invalid op offset: " << m_opOffset << std::endl;
        return false;
    }

    if (m_opCount > (fileSize - m_opOffset) / 4) return false;
    std::vector<RldOpcode> decoded;
    decoded.reserve(m_opCount);

    size_t curr = m_opOffset;
    for (uint32_t i = 0; i <= m_opCount && curr + 4 <= fileSize; ++i) {
        uint32_t opVal = *reinterpret_cast<const uint32_t*>(buffer.data() + curr);
        // Clear stores a final jump or return after the counted instructions.
        if (i == m_opCount && opVal != 0x12000011 && opVal != 0x21000011 && opVal != 0x05100017) break;
        curr += 4;
        if (i == m_opCount && opVal == 0x21000011) {
            // A trailer is optional. An unrelated or truncated tail must not
            // invalidate a complete counted stream.
            if (curr >= fileSize || buffer[fileSize-1] != 0 ||
                std::find(buffer.begin()+curr,buffer.begin()+fileSize-1,0) != buffer.begin()+fileSize-1) break;
        }

        uint16_t opCode = static_cast<uint16_t>(opVal & 0xFFFF);
        uint8_t intCount = static_cast<uint8_t>((opVal >> 16) & 0xFF);
        uint8_t strCount = static_cast<uint8_t>((opVal >> 24) & 0x0F);

        RldOpcode op;
        op.op = opCode;
        op.parameterVersion = static_cast<uint8_t>((opVal >> 28) & 7);

        // Read integer arguments
        if (curr + intCount * 4 > fileSize) {
            std::cerr << "[RldScript] Truncated integer arguments at op " << i << std::endl;
            return false;
        }

        op.args.resize(intCount);
        for (uint8_t j = 0; j < intCount; ++j) {
            op.args[j] = *reinterpret_cast<const int32_t*>(buffer.data() + curr);
            curr += 4;
        }

        // Read string arguments (null-terminated)
        op.strs.reserve(strCount);
        for (uint8_t j = 0; j < strCount; ++j) {
            size_t strEnd = curr;
            while (strEnd < fileSize && buffer[strEnd] != 0) {
                strEnd++;
            }

            if (strEnd == fileSize) return false;
            std::string s(reinterpret_cast<const char*>(buffer.data() + curr), strEnd - curr);
            if (!normalizeTextEncoding(s, encoding)) {
                std::cerr << "[RldScript] Cannot decode " << resolvedPath << " at opcode " << i
                          << ", string " << int(j) << " with the configured encoding\n";
                return false;
            }
            op.strs.push_back(std::move(s));
            curr = strEnd + 1; // skip null byte
        }

        if (i == m_opCount && curr != fileSize) break;
        if (i == m_opCount && opVal == 0x21000011) {
            const auto& jump = op.strs.front();
            if (jump.empty() || jump.front() == ',' || std::count(jump.begin(), jump.end(), ',') != 2) break;
        }
        decoded.push_back(std::move(op));
    }

    if (decoded.size() < m_opCount) return false;
    m_opcodes.swap(decoded);
    return true;
}

} // namespace OpenEXhibit
