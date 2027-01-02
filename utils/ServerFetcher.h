#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include <json/json.h>

#include "utils/VersionCatalog.h"
#include "db/Database.h"



namespace utils {

struct ServerJarInfo {
    std::string software;
    std::string version;
    std::string build;            // build number, loader version, or installer version
    std::string filename;         // e.g. "paper-1.21.4-222.jar"
    std::string downloadUrl;
    std::string hash;             // expected hash (may be empty if upstream does not supply one)
    std::string hashAlgo;         // "sha1", "sha256", "md5", or ""
    bool requiresInstaller{false};
};

struct FetchVersionsResult {
    bool ok{false};
    std::string software;
    std::vector<std::string> versions;
    std::string error;
};

struct ResolveJarResult {
    bool ok{false};
    ServerJarInfo info;
    std::string error;
};

struct DownloadResult {
    bool ok{false};
    std::filesystem::path filePath;
    ServerJarInfo info;
    std::string error;
    std::string actualHash;
    bool fromCache{false};
};

struct FetcherConfig {
#ifdef _WIN32
    std::filesystem::path cacheDir{"./data/cache/jars"};
#else
    std::filesystem::path cacheDir{"/data/cache/jars"};
#endif
    std::string userAgent{"DrogonController/1.0.0"};
    double requestTimeoutSeconds{30.0};
    double downloadTimeoutSeconds{300.0};
    int maxRedirects{5};
    bool includeSnapshots{true};
};

class ServerFetcher {
public:
    explicit ServerFetcher(FetcherConfig config = {});

    static const std::vector<std::string>& supportedSoftware();
    static VersionCatalog& globalCatalog();

    // Fetch all supported versions for a single software type.
    void fetchVersions(const std::string& software,
                       std::function<void(FetchVersionsResult)> callback) const;

    // Fetch all supported versions across all providers in parallel and populate catalog.
    void fetchAllVersions(VersionCatalog& catalog,
                          std::function<void(bool allOk, std::vector<std::string> errors)> callback) const;

    // Resolve build metadata, download URL, and checksum for (software, version).
    void resolveJar(const std::string& software,
                    const std::string& version,
                    std::function<void(ResolveJarResult)> callback) const;

    // Resolve and download the .jar (with cache, atomic .part -> rename, and hash verification).
    // If targetPath is empty, the cached file path is returned directly.
    void downloadJar(const std::string& software,
                     const std::string& version,
                     const std::filesystem::path& targetPath,
                     std::function<void(DownloadResult)> callback) const;

	db::ModrinthResult searchModrinth(const std::string& query,
	                                  const std::string& version = "",
	                                  const std::string& loader = "") const;
	std::vector<db::ModrinthResult> searchModrinthMany(const std::string& query,
	                                                   const std::string& version = "",
	                                                   const std::string& loader = "",
	                                                   int limit = 12,
	                                                   const std::string& index = "downloads") const;
	db::ModrinthResult installModrinthJar(const std::string& projectId,
	                                      const std::string& version = "",
	                                      const std::string& loader = "",
	                                      const std::filesystem::path& targetDir = {}) const;

    // Pure JSON parsing helpers (unit-testable without network access).
    static std::vector<std::string> parseVanillaVersions(const Json::Value& json, bool includeSnapshots = true);
    static std::vector<std::string> parsePaperVersions(const Json::Value& json);
    static std::vector<std::string> parsePurpurVersions(const Json::Value& json);
    static std::vector<std::string> parseFabricGameVersions(const Json::Value& json, bool includeSnapshots = true);
    static std::vector<std::string> parseQuiltGameVersions(const Json::Value& json, bool includeSnapshots = true);
    static std::vector<std::string> parseForgeVersions(const Json::Value& json);
    static std::vector<std::string> parseNeoForgeVersions(const Json::Value& json);

    // Pure URL / checksum helpers.
    static std::string computeFileHash(const std::filesystem::path& path, const std::string& algo);
    static bool verifyFileHash(const std::filesystem::path& path,
                               const std::string& expectedHash,
                               const std::string& algo,
                               std::string& actualHashOut);

    const FetcherConfig& config() const { return config_; }

private:
    FetcherConfig config_;
};

} // namespace utils
