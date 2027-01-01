#pragma once

#include <string>
#include <cstdint>
#include <vector>
#include <map>
#include "project_paths.h"

namespace OpenEXhibit {

enum class RldEncoding { Auto, Utf8, Cp932, Gbk, Gb18030 };

class EngineConfig {
public:
    std::vector<std::string> priorityFolders; // Ordered overlays, relative to game directory
    // Core engine settings (from ExHIBIT.ini and OpenExHIBIT.ini)
    std::string entry{"start"};               // Boot script entry (e.g. "start" -> "rld/start.rld")
    std::string userFolder{"userdata"};       // User data / saves folder
    std::string title{"Clear"};               // Window title
    int viewWidth{800};                       // Logical viewport width
    int viewHeight{600};                      // Logical viewport height
    int userSaveCount{15};                    // Original defaults; overridden by N_*SAVE
    int autoSaveCount{15};
    int originalQuickSaveCount{15};
    bool debugConsole{true};
    bool debugOverlay{true}; // Top-left location/Quick Load diagnostic badge
    bool modernRule{false}; // Soft mask edge instead of the native threshold reveal
    bool modernAnimation{false}; // Continuous UI fades and subpixel layer movement
    RldEncoding rldEncodingFor(const std::string& path) const;
    std::map<std::string,uint32_t> layerImages;
    bool legacyRetouch{false}; // Legacy PC resources and generated scenario definitions
    bool enhancedSaves{false}; // save_mode=original|enhanced; quick saves are independent
    int storyRegisterCount{2048}, textRegisterCount{256};
    int characterCount{100};
    int systemRegisterCount{5120};
    int cgCount{1500}, sceneCount{400}, soundCount{100};
    int messageCount{48000}, localRegisterCount{20};
    std::string scenarioModule{"sc00.dll"};
    std::string className{"Clear"};
    bool clearCS() const {
        if(className.size()!=7)return false;
        for(size_t i=0;i<7;++i)if((className[i]|32)!="clearfd"[i])return false;
        return true;
    }
    int nativeActorBase() const { return clearCS()?100:29; }
    int nativeActorCount() const { return clearCS()?5:4; }

    // Supplemental CP932 glyphs, configured independently of the text font.
    std::string eudcPath;
    // Font settings (from OpenExHIBIT.ini)
    std::string fontPath;                     // Main/default font override (replaces OUCTSfontD1.ttf if set)
    std::string dialogueFontPath;             // Specific dialogue textbox font override
    std::string historyFontPath;              // Specific history/backlog font override
    int fontSize{24};                         // Default font point size
    int historyFontSize{24};                  // Backlog font point size

    // Character remapping table (from OpenExHIBIT.ini)
    std::string sourceCharacters;             // e.g. "><+%#^@"
    std::string targetCharacters;             // e.g. "ÓÕ¹²É«»"
    std::map<std::string, std::string> charMap; // UTF-8 source char -> UTF-8 target char

    // Singleton access
    static EngineConfig& instance();
    void configurePaths(const std::string& gameRoot, const std::string& userRoot = {}) {
        m_paths.configure(gameRoot,userRoot);
    }
    const ProjectPaths& paths() const { return m_paths; }

    // Load configuration files (first ExHIBIT.ini, then OpenExHIBIT.ini)
    bool load(const std::string& exhibitIniPath = "ExHIBIT.ini",
              const std::string& openExhibitIniPath = "OpenExHIBIT.ini");

    // Remap characters in text according to configured charMap
    std::string remapText(const std::string& input) const;

    // Helper: get full path for a file inside userFolder
    std::string getUserPath(const std::string& filename) const;

    // Helper: resolve file path against working dir and game dir
    std::string resolvePath(const std::string& path) const;

private:
    EngineConfig() = default;
    ProjectPaths m_paths;
    RldEncoding m_rldEncoding{RldEncoding::Auto};
    std::map<std::string, RldEncoding> m_rldEncodings;

    void parseIniFile(const std::string& filePath);
    void parseLine(const std::string& line, std::string& currentSection);
    void applySetting(const std::string& section, const std::string& key, const std::string& val);
    void buildCharMap();
    static std::vector<std::string> splitUtf8Chars(const std::string& str);
};

} // namespace OpenEXhibit
