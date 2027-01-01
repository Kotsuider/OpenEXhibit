#include "engine_config.h"
#include <iostream>
#include <fstream>
#include <sstream>
#include <filesystem>
#include <algorithm>

namespace fs = std::filesystem;

namespace OpenEXhibit {

EngineConfig& EngineConfig::instance() {
    static EngineConfig s_instance;
    return s_instance;
}

std::string EngineConfig::resolvePath(const std::string& path) const {
    return m_paths.resolve(path, priorityFolders);
}

std::string EngineConfig::getUserPath(const std::string& filename) const {
    if(filename.empty())return userFolder;
    std::string norm=filename;
    std::replace(norm.begin(),norm.end(),'\\','/');
    const fs::path file(norm);
    if(file.is_absolute())return file.lexically_normal().string();
    return (utf8Path(userFolder)/file).lexically_normal().u8string();
}

std::vector<std::string> EngineConfig::splitUtf8Chars(const std::string& str) {
    std::vector<std::string> chars;
    size_t i = 0;
    while (i < str.size()) {
        unsigned char c = static_cast<unsigned char>(str[i]);
        size_t len = 1;
        if ((c & 0x80) == 0x00) {
            len = 1;
        } else if ((c & 0xE0) == 0xC0) {
            len = 2;
        } else if ((c & 0xF0) == 0xE0) {
            len = 3;
        } else if ((c & 0xF8) == 0xF0) {
            len = 4;
        } else {
            len = 1;
        }
        if (i + len > str.size()) {
            len = str.size() - i;
        }
        chars.push_back(str.substr(i, len));
        i += len;
    }
    return chars;
}

void EngineConfig::buildCharMap() {
    charMap.clear();
    if (sourceCharacters.empty() || targetCharacters.empty()) {
        return;
    }

    std::vector<std::string> srcChars = splitUtf8Chars(sourceCharacters);
    std::vector<std::string> tgtChars = splitUtf8Chars(targetCharacters);

    size_t count = std::min(srcChars.size(), tgtChars.size());
    for (size_t i = 0; i < count; ++i) {
        charMap[srcChars[i]] = tgtChars[i];
    }

    std::cout << "[EngineConfig] Built character remapping table with " << charMap.size() << " pairs." << std::endl;
}

std::string EngineConfig::remapText(const std::string& input) const {
    if (charMap.empty() || input.empty()) {
        return input;
    }

    std::string result;
    result.reserve(input.size() * 2);
    size_t i = 0;
    while (i < input.size()) {
        unsigned char c = static_cast<unsigned char>(input[i]);
        size_t len = 1;
        if ((c & 0x80) == 0x00) len = 1;
        else if ((c & 0xE0) == 0xC0) len = 2;
        else if ((c & 0xF0) == 0xE0) len = 3;
        else if ((c & 0xF8) == 0xF0) len = 4;
        else len = 1;

        if (i + len > input.size()) len = input.size() - i;
        std::string ch = input.substr(i, len);

        auto it = charMap.find(ch);
        if (it != charMap.end()) {
            result += it->second;
        } else {
            result += ch;
        }
        i += len;
    }
    return result;
}

void EngineConfig::parseLine(const std::string& line, std::string& currentSection) {
    std::string s = line;
    size_t start = s.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return;
    s = s.substr(start);

    // Comments (; or //)
    if (s[0] == ';' || (s.size() >= 2 && s[0] == '/' && s[1] == '/')) {
        return;
    }

    // Section header [section]
    if (s[0] == '[') {
        size_t close = s.find(']');
        if (close != std::string::npos) {
            currentSection = s.substr(1, close - 1);
            std::transform(currentSection.begin(), currentSection.end(), currentSection.begin(), ::tolower);
            return;
        }
    }

    // Find separator = or :
    size_t eqPos = s.find('=');
    size_t colPos = s.find(':');
    size_t sep = std::string::npos;
    if (eqPos != std::string::npos && colPos != std::string::npos) {
        sep = std::min(eqPos, colPos);
    } else if (eqPos != std::string::npos) {
        sep = eqPos;
    } else if (colPos != std::string::npos) {
        sep = colPos;
    }

    if (sep == std::string::npos) return;

    std::string key = s.substr(0, sep);
    std::string val = s.substr(sep + 1);

    auto trimStr = [](std::string& str) {
        size_t b = str.find_first_not_of(" \t\r\n");
        if (b == std::string::npos) { str.clear(); return; }
        size_t e = str.find_last_not_of(" \t\r\n");
        str = str.substr(b, e - b + 1);
    };

    trimStr(key);
    if (key.size() >= 2 && ((key.front() == '"' && key.back() == '"') || (key.front() == '\'' && key.back() == '\''))) {
        key = key.substr(1, key.size() - 2);
    }
    trimStr(key);
    std::transform(key.begin(), key.end(), key.begin(), ::tolower);

    trimStr(val);
    if (!val.empty() && val.back() == ',') {
        val.pop_back();
        trimStr(val);
    }
    if (val.size() >= 2 && ((val.front() == '"' && val.back() == '"') || (val.front() == '\'' && val.back() == '\''))) {
        val = val.substr(1, val.size() - 2);
    }

    applySetting(currentSection, key, val);
}

RldEncoding EngineConfig::rldEncodingFor(const std::string& path) const {
    auto name = fs::path(path).filename().string();
    std::transform(name.begin(), name.end(), name.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const auto found = m_rldEncodings.find(name);
    return found == m_rldEncodings.end() ? m_rldEncoding : found->second;
}

void EngineConfig::applySetting(const std::string& section, const std::string& key, const std::string& val) {
    if (section == "graphics" && (key == "modern-animation" || key == "modern_animation")) {
        if (val == "1" || val == "0") modernAnimation = val == "1";
        else std::cerr << "[EngineConfig] graphics.modern-animation expects 0 or 1\n";
        return;
    }
    if (section == "graphics" && (key == "modern-rule" || key == "modern_rule")) {
        if (val == "1" || val == "0") modernRule = val == "1";
        else std::cerr << "[EngineConfig] graphics.modern-rule expects 0 or 1\n";
        return;
    }
    if (section == "debug" && key == "overlay") {
        if (val == "1" || val == "0") debugOverlay = val == "1";
        else std::cerr << "[EngineConfig] debug.overlay expects 0 or 1\n";
        return;
    }
    if (section == "debug" && key == "console") {
        if (val == "1" || val == "0") debugConsole = val == "1";
        else std::cerr << "[EngineConfig] debug.console expects 0 or 1\n";
        return;
    }
    if (section == "encoding") {
        std::string value = val;
        std::transform(value.begin(), value.end(), value.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        RldEncoding encoding;
        if (value == "auto") encoding = RldEncoding::Auto;
        else if (value == "utf-8" || value == "utf8") encoding = RldEncoding::Utf8;
        else if (value == "cp932" || value == "shift-jis" || value == "shift_jis") encoding = RldEncoding::Cp932;
        else if (value == "gbk" || value == "cp936") encoding = RldEncoding::Gbk;
        else if (value == "gb18030") encoding = RldEncoding::Gb18030;
        else {
            std::cerr << "[EngineConfig] Unknown RLD encoding: " << val << '\n';
            return;
        }
        if (key == "rld") m_rldEncoding = encoding;
        else if (fs::path(key).extension() == ".rld") m_rldEncodings[key] = encoding;
        else std::cerr << "[EngineConfig] Expected rld or an RLD filename: " << key << '\n';
        return;
    }
    if (section == "setting" && key == "eudc") {
        eudcPath = val;
        return;
    }
    if (key == "legacy_retouch") { legacyRetouch = val=="1"; return; }
    if (key == "priority_folders") {
        priorityFolders.clear();
        std::istringstream folders(val);
        std::string folder;
        while (std::getline(folders, folder, ';')) {
            const auto first = folder.find_first_not_of(" \t");
            if (first == std::string::npos) continue;
            folder = folder.substr(first, folder.find_last_not_of(" \t") - first + 1);
            std::replace(folder.begin(), folder.end(), '\\', '/');
            priorityFolders.push_back(folder);
        }
    } else if (key == "save_mode") {
        std::string mode=val;
        std::transform(mode.begin(),mode.end(),mode.begin(),::tolower);
        if (mode=="original" || mode=="enhanced") enhancedSaves=mode=="enhanced";
        else std::cerr << "[EngineConfig] Unknown save_mode: " << val << '\n';
    } else if (key == "class") {
        className=val;
    } else if (key == "scenario") {
        scenarioModule=val;
    } else if (key == "n_cg" || key == "n_scene" || key == "n_sound" || key == "n_sysreg") {
        try {
            const int count = std::stoi(val);
            if (count >= 0 && count <= 1000000) {
                if (key == "n_cg") cgCount = count;
                if (key == "n_scene") sceneCount = count;
                if (key == "n_sound") soundCount = count;
                if (key == "n_sysreg" && count >= 512) systemRegisterCount = count;
            }
        } catch (const std::exception&) {}
    } else if (key == "n_message" || key == "n_locreg") {
        try { const int n=std::stoi(val); if(n>0 && n<=1000000){if(key=="n_message")messageCount=n;else localRegisterCount=n;} } catch (...) {}
    } else if (key == "characters") {
        try { const int n=std::stoi(val); if(n>0 && n<=2000)characterCount=n; } catch (...) {}
    } else if (key == "n_reg" || key == "n_strreg") {
        try { const int n=std::stoi(val); if(n>0 && n<=1000000) {
            if(key=="n_reg") storyRegisterCount=n; else textRegisterCount=n;
        }} catch (...) {}
    } else if (key == "n_usave" || key == "n_asave" || key == "n_qsave") {
        try {
            size_t end = 0;
            const int count = std::stoi(val, &end);
            if (end == val.size() && count >= 0 && count <= 1000000) {
                if (key == "n_usave") userSaveCount = count;
                else if (key == "n_asave") autoSaveCount = count;
                else originalQuickSaveCount = count;
            }
        } catch (...) {}
    } else if (key == "entry") {
        entry = val;
    } else if (key == "user_folder" || key == "userfolder" || key == "user_dir") {
        std::string clean = val;
        while (!clean.empty() && (clean.back() == '/' || clean.back() == '\\')) {
            clean.pop_back();
        }
        if (!clean.empty()) {
            userFolder = clean;
        }
    } else if (key == "title") {
        title = val;
    } else if (key == "w_view" || key == "width" || key == "view_width") {
        try {
            int w = std::stoi(val);
            if (w > 0) viewWidth = w;
        } catch (...) {}
    } else if (key == "h_view" || key == "height" || key == "view_height") {
        try {
            int h = std::stoi(val);
            if (h > 0) viewHeight = h;
        } catch (...) {}
    } else if (key == "font" || key == "font_path" || key == "main_font") {
        fontPath = val;
    } else if (key == "dialogue_font" || key == "dialog_font" || key == "textbox_font") {
        dialogueFontPath = val;
    } else if (key == "history_font" || key == "backlog_font" || key == "log_font") {
        historyFontPath = val;
    } else if (key == "font_size") {
        try {
            int sz = std::stoi(val);
            if (sz > 0) fontSize = sz;
        } catch (...) {}
    } else if (key == "history_font_size" || key == "backlog_font_size") {
        try {
            int sz = std::stoi(val);
            if (sz > 0) historyFontSize = sz;
        } catch (...) {}
    } else if (key == "source_characters" || key == "sourcecharacters" || key == "src_chars") {
        sourceCharacters = val;
    } else if (key == "target_characters" || key == "targetcharacters" || key == "dst_chars" || key == "tgt_chars") {
        targetCharacters = val;
    }
}

void EngineConfig::parseIniFile(const std::string& filePath) {
    std::ifstream file(utf8Path(filePath), std::ios::binary);
    if (!file.is_open()) return;

    std::string currentSection;
    std::string line;
    while (std::getline(file, line)) {
        parseLine(line, currentSection);
    }
}

bool EngineConfig::load(const std::string& exhibitIniPath, const std::string& openExhibitIniPath) {
    eudcPath.clear();
    debugConsole = true;
    debugOverlay = true;
    modernRule = false;
    modernAnimation = false;
    m_rldEncoding = RldEncoding::Auto;
    m_rldEncodings.clear();
    // 1. Try to load original ExHIBIT.ini
    std::vector<std::string> exhibitCandidates = {
        exhibitIniPath,
        "ExHIBIT.ini",
        "exhibit.ini",
    };

    bool exhibitLoaded = false;
    for (const auto& path : exhibitCandidates) {
        if (!path.empty() && fs::is_regular_file(m_paths.gameFile(path))) {
            std::cout << "[EngineConfig] Loading original config: " << path << std::endl;
            parseIniFile(m_paths.gameFile(path));
            exhibitLoaded = true;
            break;
        }
    }

    // 2. Try to load custom OpenExHIBIT.ini (overrides and custom font/remap settings)
    std::vector<std::string> openExhibitCandidates = {
        openExhibitIniPath,
        "OpenExHIBIT.ini",
        "OpenEXhibit.ini",
        "openexhibit.ini",
    };

    bool openExhibitLoaded = false;
    for (const auto& path : openExhibitCandidates) {
        if (!path.empty() && fs::is_regular_file(m_paths.gameFile(path))) {
            std::cout << "[EngineConfig] Loading custom config: " << path << std::endl;
            parseIniFile(m_paths.gameFile(path));
            openExhibitLoaded = true;
            break;
        }
    }

    // Load optional data-driven asset alias map (e.g., generated for legacy layouts).
    if (const auto mapPath = m_paths.resolve("rld/asset_map.txt", priorityFolders); !mapPath.empty()) {
        if (m_paths.loadAliases(mapPath)) {
            std::cout << "[EngineConfig] Loaded asset alias map: " << mapPath << std::endl;
        }
    }

    layerImages.clear();
    if(legacyRetouch){
        const auto file=resolvePath("rld/layer_images.txt");
        if(!file.empty()){
            std::ifstream meta(utf8Path(file));
            std::string path;
            uint32_t value;
            while(meta>>path>>value){
                auto resolved=resolvePath(path);
                if(!resolved.empty())layerImages[resolved]=value;
            }
        }
    }
    userFolder = m_paths.userDirectory(userFolder);

    // Ensure userFolder directory exists
    std::error_code ec;
    fs::create_directories(utf8Path(userFolder), ec);

    // Build remapping lookup table
    buildCharMap();

    std::cout << "[EngineConfig] Config loaded: Title='" << title
              << "', View=" << viewWidth << "x" << viewHeight
              << ", Entry='" << entry
              << "', UserFolder='" << userFolder << "'" << std::endl;

    if (!fontPath.empty()) {
        std::cout << "[EngineConfig] Font override: '" << fontPath << "' (" << fontSize << "pt)" << std::endl;
    }
    if (!dialogueFontPath.empty()) {
        std::cout << "[EngineConfig] Dialogue font override: '" << dialogueFontPath << "'" << std::endl;
    }
    if (!historyFontPath.empty()) {
        std::cout << "[EngineConfig] History font override: '" << historyFontPath << "' (" << historyFontSize << "pt)" << std::endl;
    }

    return exhibitLoaded || openExhibitLoaded;
}

} // namespace OpenEXhibit
