#include "project_paths.h"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>

namespace OpenEXhibit {
namespace {
namespace fs = std::filesystem;
fs::path normalized(std::string value) {
    std::replace(value.begin(), value.end(), '\\', '/');
    return fs::path(value).lexically_normal();
}
std::string toLowerAscii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}
std::string trimAscii(std::string s) {
    size_t b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    size_t e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}
bool regular(const fs::path& path) {
    std::error_code error;
    return fs::is_regular_file(path, error);
}
}
void ProjectPaths::configure(const std::string& gameRoot, const std::string& userRoot) {
    m_gameRoot = fs::absolute(normalized(gameRoot.empty() ? "." : gameRoot)).lexically_normal().string();
    m_userRoot = userRoot.empty() ? "" : fs::absolute(normalized(userRoot)).lexically_normal().string();
    m_aliases.clear();
}
bool ProjectPaths::loadAliases(const std::string& mapFilePath) {
    m_aliases.clear();
    if (mapFilePath.empty()) return false;
    std::ifstream file(utf8Path(mapFilePath));
    if (!file.is_open()) return false;
    std::string line;
    while (std::getline(file, line)) {
        line = trimAscii(line);
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = normalized(trimAscii(line.substr(0, eq))).generic_string();
        std::string val = normalized(trimAscii(line.substr(eq + 1))).generic_string();
        if (key.empty() || val.empty() || key == ".." || key.rfind("../", 0) == 0 ||
            val == ".." || val.rfind("../", 0) == 0 || fs::path(val).is_absolute()) {
            continue;
        }
        m_aliases[toLowerAscii(key)] = val;
    }
    return true;
}
std::string ProjectPaths::gameFile(const std::string& path) const {
    const auto p = normalized(path);
    return (p.is_absolute() ? p : normalized(m_gameRoot.empty()?".":m_gameRoot)/p).lexically_normal().string();
}
std::string ProjectPaths::userDirectory(const std::string& folder) const {
    return m_userRoot.empty() ? gameFile(folder) : m_userRoot;
}
std::string ProjectPaths::resolve(const std::string& path, const std::vector<std::string>& overlays) const {
    if(path.empty() || path == "*")return {};
    const auto root=normalized(m_gameRoot.empty()?".":m_gameRoot);
    const auto input=normalized(path);
    const auto relative=input.is_absolute()?input.lexically_relative(root):input;
    const auto name=relative.generic_string();
    auto resolveDirect = [&](const fs::path& rel, const std::string& relName, const std::string& rawPath) -> std::string {
        // Resolved absolute game assets can be passed back by loaders; keep overlay
        // selection idempotent. External absolute paths are never redirected.
        if(!rel.empty() && !rel.is_absolute() && relName!=".." && relName.rfind("../",0)!=0 &&
           (relName.rfind("res/",0)==0 || relName.rfind("rld/",0)==0 || rel.extension()==".ttf" || rel.extension()==".ttc" || toLowerAscii(rel.extension().string())==".tte")) {
            for(const auto& overlay:overlays) {
                const auto base=normalized(gameFile(overlay));
                const auto candidate=(base/rel).lexically_normal();
                if(regular(candidate))return candidate.string();
            }
        }
        const auto candidate=normalized(gameFile(rawPath));
        return regular(candidate)?candidate.string():std::string{};
    };
    if (auto found = resolveDirect(relative, name, path); !found.empty()) return found;
    if (!m_aliases.empty() && !relative.empty() && !relative.is_absolute()) {
        if (auto it = m_aliases.find(toLowerAscii(name)); it != m_aliases.end()) {
            const auto targetRel = normalized(it->second);
            return resolveDirect(targetRel, targetRel.generic_string(), it->second);
        }
    }
    return {};
}
}
