#pragma once
#include <string>
#include <vector>

namespace OpenEXhibit {
// Filesystem-backed game location. Platform launchers select roots before
// loading configuration; resource readers do not depend on the process CWD.
class ProjectPaths {
public:
    void configure(const std::string& gameRoot, const std::string& userRoot = {});
    std::string gameFile(const std::string& path) const;
    std::string userDirectory(const std::string& configuredFolder) const;
    std::string resolve(const std::string& path, const std::vector<std::string>& overlays) const;
    const std::string& gameRoot() const { return m_gameRoot; }
private:
    std::string m_gameRoot;
    std::string m_userRoot;
};
}
