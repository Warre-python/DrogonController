#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

class VersionCatalog {
public:
    void setVersions(const std::string& software, std::vector<std::string> versions) {
        orderedVersions_[software] = versions;
        supportedSet_[software] = std::set<std::string>(versions.begin(), versions.end());
    }

    std::vector<std::string> getVersions(const std::string& software) const {
        auto it = orderedVersions_.find(software);
        if (it == orderedVersions_.end()) return {};
        return it->second;
    }

    bool supports(const std::string& software, const std::string& version) const {
        auto it = supportedSet_.find(software);
        if (it == supportedSet_.end()) return false;
        return it->second.count(version) > 0;
    }

private:
    std::map<std::string, std::vector<std::string>> orderedVersions_;
    std::map<std::string, std::set<std::string>> supportedSet_;
};