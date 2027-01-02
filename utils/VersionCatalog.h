#pragma once

#include <chrono>
#include <map>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <string>
#include <vector>

#include <json/json.h>

class VersionCatalog {
public:
    void setVersions(const std::string& software, std::vector<std::string> versions) {
        std::unique_lock<std::shared_mutex> lock(mutex_);
        orderedVersions_[software] = versions;
        supportedSet_[software] = std::set<std::string>(versions.begin(), versions.end());
        lastUpdated_ = std::chrono::system_clock::now();
    }

    std::vector<std::string> getVersions(const std::string& software) const {
        std::shared_lock<std::shared_mutex> lock(mutex_);
        auto it = orderedVersions_.find(software);
        if (it == orderedVersions_.end()) return {};
        return it->second;
    }

    bool supports(const std::string& software, const std::string& version) const {
        std::shared_lock<std::shared_mutex> lock(mutex_);
        auto it = supportedSet_.find(software);
        if (it == supportedSet_.end()) return false;
        return it->second.count(version) > 0;
    }

    bool hasSoftware(const std::string& software) const {
        std::shared_lock<std::shared_mutex> lock(mutex_);
        return orderedVersions_.count(software) > 0;
    }

    std::vector<std::string> getSoftwareList() const {
        std::shared_lock<std::shared_mutex> lock(mutex_);
        std::vector<std::string> result;
        result.reserve(orderedVersions_.size());
        for (const auto& [sw, _] : orderedVersions_) {
            result.push_back(sw);
        }
        return result;
    }

    std::map<std::string, std::vector<std::string>> getAllVersions() const {
        std::shared_lock<std::shared_mutex> lock(mutex_);
        return orderedVersions_;
    }

    Json::Value toJson() const {
        std::shared_lock<std::shared_mutex> lock(mutex_);
        Json::Value root(Json::objectValue);
        for (const auto& [sw, versions] : orderedVersions_) {
            Json::Value arr(Json::arrayValue);
            for (const auto& v : versions) {
                arr.append(v);
            }
            root[sw] = std::move(arr);
        }
        return root;
    }

    std::string toJsonString() const {
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "";
        return Json::writeString(builder, toJson());
    }

    std::chrono::system_clock::time_point lastUpdated() const {
        std::shared_lock<std::shared_mutex> lock(mutex_);
        return lastUpdated_;
    }

    void clear() {
        std::unique_lock<std::shared_mutex> lock(mutex_);
        orderedVersions_.clear();
        supportedSet_.clear();
        lastUpdated_ = {};
    }

private:
    mutable std::shared_mutex mutex_;
    std::map<std::string, std::vector<std::string>> orderedVersions_;
    std::map<std::string, std::set<std::string>> supportedSet_;
    std::chrono::system_clock::time_point lastUpdated_{};
};
