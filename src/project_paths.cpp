#include "project_paths.h"
#include <algorithm>
#include <filesystem>

namespace OpenEXhibit {
namespace {
namespace fs = std::filesystem;
fs::path normalized(std::string value) {
    std::replace(value.begin(), value.end(), '\\', '/');
    return fs::path(value).lexically_normal();
}
bool regular(const fs::path& path) {
    std::error_code error;
    return fs::is_regular_file(path, error);
}
}
void ProjectPaths::configure(const std::string& gameRoot, const std::string& userRoot) {
    m_gameRoot = fs::absolute(normalized(gameRoot.empty() ? "." : gameRoot)).lexically_normal().string();
    m_userRoot = userRoot.empty() ? "" : fs::absolute(normalized(userRoot)).lexically_normal().string();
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
    // Resolved absolute game assets can be passed back by loaders; keep overlay
    // selection idempotent. External absolute paths are never redirected.
    if(!relative.empty() && !relative.is_absolute() && name!=".." && name.rfind("../",0)!=0 &&
       (name.rfind("res/",0)==0 || name.rfind("rld/",0)==0 || relative.extension()==".ttf" || relative.extension()==".ttc")) {
        for(const auto& overlay:overlays) {
            const auto base=normalized(gameFile(overlay));
            const auto candidate=(base/relative).lexically_normal();
            if(regular(candidate))return candidate.string();
        }
    }
    const auto candidate=normalized(gameFile(path));
    return regular(candidate)?candidate.string():std::string{};
}
}
