#pragma once
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace OpenEXhibit {
// Convert an internal UTF-8 path string to std::filesystem::path safely on
// Windows (where fs::path(const std::string&) and std::ifstream(const std::string&)
// otherwise interpret bytes using the ANSI code page instead of UTF-8).
inline std::filesystem::path utf8Path(const std::string& path) {
#ifdef _WIN32
    return std::filesystem::u8path(path);
#else
    return std::filesystem::path(path);
#endif
}

// Filesystem-backed game location. Platform launchers select roots before
// loading configuration; resource readers do not depend on the process CWD.
class ProjectPaths {
public:
    void configure(const std::string& gameRoot, const std::string& userRoot = {});
    bool loadAliases(const std::string& mapFilePath);
    void clearAliases() { m_aliases.clear(); }
    std::string gameFile(const std::string& path) const;
    std::string userDirectory(const std::string& configuredFolder) const;
    std::string resolve(const std::string& path, const std::vector<std::string>& overlays) const;
    const std::string& gameRoot() const { return m_gameRoot; }
private:
    std::string m_gameRoot;
    std::string m_userRoot;
    std::unordered_map<std::string, std::string> m_aliases; // lowercased logical rel path -> exact target rel path
};
}
