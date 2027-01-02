#include "utils/ServerFetcher.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <fstream>
#include <iomanip>
#include <memory>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <unordered_set>

#include <drogon/HttpClient.h>
#include <drogon/HttpRequest.h>
#include <drogon/HttpResponse.h>
#include <drogon/drogon.h>
#include <openssl/evp.h>
#include <trantor/net/EventLoopThread.h>

namespace fs = std::filesystem;

namespace utils {
namespace {

std::string toLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

bool isPaperProject(const std::string& sw) {
    return sw == "paper" || sw == "folia" || sw == "velocity" || sw == "waterfall";
}

struct ParsedUrl {
    std::string origin;   // e.g. "https://api.papermc.io"
    std::string target;   // e.g. "/v2/projects/paper?foo=bar"
    bool valid{false};
};

ParsedUrl splitUrl(const std::string& url) {
    ParsedUrl out;
    auto schemeEnd = url.find("://");
    if (schemeEnd == std::string::npos) return out;

    auto pathStart = url.find('/', schemeEnd + 3);
    if (pathStart == std::string::npos) {
        out.origin = url;
        out.target = "/";
    } else {
        out.origin = url.substr(0, pathStart);
        out.target = url.substr(pathStart);
    }
    out.valid = !out.origin.empty();
    return out;
}

std::string resolveRedirectUrl(const ParsedUrl& current, const std::string& location) {
    if (location.empty()) return "";
    if (location.find("://") != std::string::npos) {
        return location;
    }
    if (location.front() == '/') {
        return current.origin + location;
    }
    auto lastSlash = current.target.rfind('/');
    std::string baseDir = (lastSlash == std::string::npos) ? "/" : current.target.substr(0, lastSlash + 1);
    return current.origin + baseDir + location;
}

std::string urlEncode(const std::string& value) {
    std::ostringstream escaped;
    escaped << std::hex << std::uppercase << std::setfill('0');
    for (unsigned char c : value) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            escaped << static_cast<char>(c);
        } else {
            escaped << '%' << std::setw(2) << static_cast<int>(c);
        }
    }
    return escaped.str();
}

struct SyncHttpResponse {
    bool ok{false};
    int statusCode{0};
    std::string body;
    std::string error;
};

SyncHttpResponse httpGetSync(
    const std::string& url,
    const FetcherConfig& config,
    double timeoutSeconds,
    int redirectsLeft) {

    ParsedUrl parsed = splitUrl(url);
    if (!parsed.valid) {
        return {false, 0, {}, "Invalid URL: " + url};
    }

    // Run on a dedicated loop thread so synchronous callers on Drogon's IO loop won't deadlock.
    trantor::EventLoopThread loopThread;
    loopThread.run();
    auto client = drogon::HttpClient::newHttpClient(parsed.origin, loopThread.getLoop());
    auto req = drogon::HttpRequest::newHttpRequest();
    req->setMethod(drogon::Get);
    req->setPathEncode(false);
    req->setPath(parsed.target);
    req->addHeader("User-Agent", config.userAgent);

    auto [result, resp] = client->sendRequest(req, timeoutSeconds);
    if (result != drogon::ReqResult::Ok || !resp) {
        return {false, 0, {},
                "HTTP request failed for " + url + ": " + std::string(drogon::to_string_view(result))};
    }

    int code = static_cast<int>(resp->getStatusCode());
    if ((code == 301 || code == 302 || code == 303 || code == 307 || code == 308) &&
        redirectsLeft > 0) {
        const std::string loc = resp->getHeader("location");
        const std::string nextUrl = resolveRedirectUrl(parsed, loc);
        if (!nextUrl.empty()) {
            return httpGetSync(nextUrl, config, timeoutSeconds, redirectsLeft - 1);
        }
    }

    if (code < 200 || code >= 300) {
        return {false, code, {}, "HTTP " + std::to_string(code) + " from " + url};
    }

    return {true, code, std::string(resp->getBody()), {}};
}

Json::Value httpGetJsonSync(const std::string& url, const FetcherConfig& config) {
    SyncHttpResponse resp = httpGetSync(url, config, config.requestTimeoutSeconds, config.maxRedirects);
    if (!resp.ok) {
        throw std::runtime_error(resp.error);
    }

    Json::CharReaderBuilder readerBuilder;
    std::string parseErrors;
    Json::Value root;
    std::unique_ptr<Json::CharReader> reader(readerBuilder.newCharReader());
    if (!reader->parse(resp.body.data(), resp.body.data() + resp.body.size(), &root, &parseErrors)) {
        throw std::runtime_error("Failed to parse JSON from " + url + ": " + parseErrors);
    }
    return root;
}

void httpGetWithRedirects(
    const std::string& url,
    const FetcherConfig& config,
    double timeoutSeconds,
    int redirectsLeft,
    std::function<void(bool ok, int statusCode, std::string body, std::string error)> callback) {

    ParsedUrl parsed = splitUrl(url);
    if (!parsed.valid) {
        callback(false, 0, {}, "Invalid URL: " + url);
        return;
    }

    auto client = drogon::HttpClient::newHttpClient(parsed.origin);
    auto req = drogon::HttpRequest::newHttpRequest();
    req->setMethod(drogon::Get);
    req->setPathEncode(false);
    req->setPath(parsed.target);
    req->addHeader("User-Agent", config.userAgent);

    client->sendRequest(
        req,
        [parsed, config, timeoutSeconds, redirectsLeft, url, callback = std::move(callback)](
            drogon::ReqResult result,
            const drogon::HttpResponsePtr& resp) mutable {
            if (result != drogon::ReqResult::Ok || !resp) {
                callback(false, 0, {},
                         "HTTP request failed for " + url + ": " + drogon::to_string_view(result).data());
                return;
            }

            int code = static_cast<int>(resp->getStatusCode());
            if ((code == 301 || code == 302 || code == 303 || code == 307 || code == 308) &&
                redirectsLeft > 0) {
                const std::string loc = resp->getHeader("location");
                const std::string nextUrl = resolveRedirectUrl(parsed, loc);
                if (!nextUrl.empty()) {
                    httpGetWithRedirects(nextUrl, config, timeoutSeconds, redirectsLeft - 1, std::move(callback));
                    return;
                }
            }

            if (code < 200 || code >= 300) {
                callback(false, code, {}, "HTTP " + std::to_string(code) + " from " + url);
                return;
            }

            callback(true, code, std::string(resp->getBody()), {});
        },
        timeoutSeconds);
}

void httpGetJson(
    const std::string& url,
    const FetcherConfig& config,
    std::function<void(bool ok, Json::Value json, std::string error)> callback) {

    httpGetWithRedirects(
        url, config, config.requestTimeoutSeconds, config.maxRedirects,
        [url, callback = std::move(callback)](bool ok, int /*statusCode*/, std::string body, std::string error) mutable {
            if (!ok) {
                callback(false, {}, std::move(error));
                return;
            }

            Json::CharReaderBuilder readerBuilder;
            std::string parseErrors;
            Json::Value root;
            std::unique_ptr<Json::CharReader> reader(readerBuilder.newCharReader());
            if (!reader->parse(body.data(), body.data() + body.size(), &root, &parseErrors)) {
                callback(false, {}, "Failed to parse JSON from " + url + ": " + parseErrors);
                return;
            }

            callback(true, std::move(root), {});
        });
}

bool parseVersionKey(const std::string& s, std::vector<int>& out) {
    out.clear();
    size_t i = 0;
    while (i < s.size()) {
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) break;
        int num = 0;
        while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) {
            num = num * 10 + (s[i] - '0');
            ++i;
        }
        out.push_back(num);
        if (i < s.size() && (s[i] == '.' || s[i] == '-')) {
            ++i;
        } else {
            break;
        }
    }
    return !out.empty();
}

void sortVersionsNewestFirst(std::vector<std::string>& versions) {
    std::stable_sort(versions.begin(), versions.end(), [](const std::string& a, const std::string& b) {
        std::vector<int> pa, pb;
        bool ha = parseVersionKey(a, pa);
        bool hb = parseVersionKey(b, pb);
        if (ha && hb) {
            size_t n = (std::max)(pa.size(), pb.size());
            for (size_t i = 0; i < n; ++i) {
                int va = (i < pa.size()) ? pa[i] : 0;
                int vb = (i < pb.size()) ? pb[i] : 0;
                if (va != vb) return va > vb;
            }
        }
        return a > b;
    });
}

void appendUnique(std::vector<std::string>& list, std::unordered_set<std::string>& seen, const std::string& v) {
    if (!v.empty() && seen.insert(v).second) {
        list.push_back(v);
    }
}

std::string safeFilename(const std::string& name) {
    std::string out;
    out.reserve(name.size());
    for (char c : name) {
        if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') {
            out.push_back('_');
        } else {
            out.push_back(c);
        }
    }
    return out;
}

std::string pickLatestStableFromList(const Json::Value& arr, const std::string& keyName = "version") {
    if (!arr.isArray()) return "";
    std::string fallback;
    for (const auto& item : arr) {
        if (!item.isObject() || !item[keyName].isString()) continue;
        std::string ver = item[keyName].asString();
        if (fallback.empty()) fallback = ver;
        if (item.get("stable", false).asBool()) {
            return ver;
        }
    }
    return fallback;
}

std::string pickLatestLoaderVersion(const Json::Value& arr) {
    if (!arr.isArray()) return "";
    std::string fallback;
    for (const auto& item : arr) {
        if (!item.isObject()) continue;
        const Json::Value& loader = item["loader"];
        if (!loader.isObject() || !loader["version"].isString()) continue;
        std::string ver = loader["version"].asString();
        if (fallback.empty()) fallback = ver;
        if (loader.get("stable", false).asBool()) {
            return ver;
        }
    }
    return fallback;
}

} // namespace

ServerFetcher::ServerFetcher(FetcherConfig config)
    : config_(std::move(config)) {}

const std::vector<std::string>& ServerFetcher::supportedSoftware() {
    static const std::vector<std::string> list = {
        "vanilla",
        "paper",
        "folia",
        "velocity",
        "waterfall",
        "purpur",
        "fabric",
        "quilt",
        "forge",
        "neoforge"
    };
    return list;
}

VersionCatalog& ServerFetcher::globalCatalog() {
    static VersionCatalog catalog;
    return catalog;
}

// ---------- Pure JSON parsing helpers ----------

std::vector<std::string> ServerFetcher::parseVanillaVersions(const Json::Value& json, bool includeSnapshots) {
    std::vector<std::string> out;
    std::unordered_set<std::string> seen;
    const auto& versions = json["versions"];
    if (!versions.isArray()) return out;

    for (const auto& entry : versions) {
        if (!entry.isObject() || !entry["id"].isString()) continue;
        if (!includeSnapshots && entry["type"].asString() != "release") continue;
        appendUnique(out, seen, entry["id"].asString());
    }
    return out;
}

std::vector<std::string> ServerFetcher::parsePaperVersions(const Json::Value& json) {
    std::vector<std::string> out;
    std::unordered_set<std::string> seen;
    const auto& versions = json["versions"];

    if (versions.isObject()) {
        // PaperMC Fill v3: { "versions": { "1.21": ["1.21.4", "1.21.3"], ... } }
        for (const auto& group : versions.getMemberNames()) {
            const auto& arr = versions[group];
            if (!arr.isArray()) continue;
            for (const auto& entry : arr) {
                if (!entry.isString()) continue;
                appendUnique(out, seen, entry.asString());
            }
        }
        sortVersionsNewestFirst(out);
        return out;
    }

    if (versions.isArray()) {
        // Legacy PaperMC v2 fallback: { "versions": ["1.20.4", "1.21.4"] }
        for (const auto& entry : versions) {
            if (!entry.isString()) continue;
            appendUnique(out, seen, entry.asString());
        }
        std::reverse(out.begin(), out.end());
    }
    return out;
}

std::vector<std::string> ServerFetcher::parsePurpurVersions(const Json::Value& json) {
    return parsePaperVersions(json);
}

std::vector<std::string> ServerFetcher::parseFabricGameVersions(const Json::Value& json, bool includeSnapshots) {
    std::vector<std::string> out;
    std::unordered_set<std::string> seen;
    if (!json.isArray()) return out;

    for (const auto& entry : json) {
        if (!entry.isObject() || !entry["version"].isString()) continue;
        if (!includeSnapshots && !entry.get("stable", false).asBool()) continue;
        appendUnique(out, seen, entry["version"].asString());
    }
    return out;
}

std::vector<std::string> ServerFetcher::parseQuiltGameVersions(const Json::Value& json, bool includeSnapshots) {
    return parseFabricGameVersions(json, includeSnapshots);
}

std::vector<std::string> ServerFetcher::parseForgeVersions(const Json::Value& json) {
    std::vector<std::string> out;
    std::unordered_set<std::string> seen;
    const auto& promos = json["promos"];
    if (!promos.isObject()) return out;

    for (const auto& key : promos.getMemberNames()) {
        static const std::string recSuffix = "-recommended";
        static const std::string latSuffix = "-latest";
        std::string mcVer;
        if (key.size() > recSuffix.size() &&
            key.compare(key.size() - recSuffix.size(), recSuffix.size(), recSuffix) == 0) {
            mcVer = key.substr(0, key.size() - recSuffix.size());
        } else if (key.size() > latSuffix.size() &&
                   key.compare(key.size() - latSuffix.size(), latSuffix.size(), latSuffix) == 0) {
            mcVer = key.substr(0, key.size() - latSuffix.size());
        } else {
            continue;
        }
        appendUnique(out, seen, mcVer);
    }
    sortVersionsNewestFirst(out);
    return out;
}

std::vector<std::string> ServerFetcher::parseNeoForgeVersions(const Json::Value& json) {
    std::vector<std::string> out;
    std::unordered_set<std::string> seen;
    const auto& versions = json["versions"];
    if (!versions.isArray()) return out;

    for (const auto& entry : versions) {
        if (!entry.isString()) continue;
        appendUnique(out, seen, entry.asString());
    }
    std::reverse(out.begin(), out.end());
    return out;
}

// ---------- Checksum helpers ----------

std::string ServerFetcher::computeFileHash(const fs::path& path, const std::string& algo) {
    const std::string lowerAlgo = toLower(algo);
    const EVP_MD* md = nullptr;
    if (lowerAlgo == "sha1") {
        md = EVP_sha1();
    } else if (lowerAlgo == "sha256") {
        md = EVP_sha256();
    } else if (lowerAlgo == "md5") {
        md = EVP_md5();
    } else {
        return "";
    }

    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) return "";

    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    if (!ctx) return "";

    if (EVP_DigestInit_ex(ctx, md, nullptr) != 1) {
        EVP_MD_CTX_free(ctx);
        return "";
    }

    std::array<char, 65536> buf{};
    while (file.read(buf.data(), static_cast<std::streamsize>(buf.size())) || file.gcount() > 0) {
        EVP_DigestUpdate(ctx, buf.data(), static_cast<size_t>(file.gcount()));
    }

    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int digestLen = 0;
    bool ok = EVP_DigestFinal_ex(ctx, digest, &digestLen) == 1;
    EVP_MD_CTX_free(ctx);
    if (!ok) return "";

    std::ostringstream oss;
    oss << std::hex << std::setfill('0');
    for (unsigned int i = 0; i < digestLen; ++i) {
        oss << std::setw(2) << static_cast<int>(digest[i]);
    }
    return oss.str();
}

bool ServerFetcher::verifyFileHash(const fs::path& path,
                                   const std::string& expectedHash,
                                   const std::string& algo,
                                   std::string& actualHashOut) {
    actualHashOut.clear();
    if (expectedHash.empty() || algo.empty()) {
        return true;
    }
    actualHashOut = computeFileHash(path, algo);
    if (actualHashOut.empty()) {
        return false;
    }
    return toLower(actualHashOut) == toLower(expectedHash);
}

// ---------- Version fetching ----------

void ServerFetcher::fetchVersions(const std::string& softwareRaw,
                                  std::function<void(FetchVersionsResult)> callback) const {
    const std::string sw = toLower(softwareRaw);
    const bool includeSnapshots = config_.includeSnapshots;

    auto finishParse = [sw, includeSnapshots, callback = std::move(callback)](
                           bool ok, Json::Value json, std::string error) mutable {
        FetchVersionsResult res;
        res.software = sw;
        if (!ok) {
            res.error = std::move(error);
            callback(std::move(res));
            return;
        }

        if (sw == "vanilla") {
            res.versions = parseVanillaVersions(json, includeSnapshots);
        } else if (isPaperProject(sw)) {
            res.versions = parsePaperVersions(json);
        } else if (sw == "purpur") {
            res.versions = parsePurpurVersions(json);
        } else if (sw == "fabric") {
            res.versions = parseFabricGameVersions(json, includeSnapshots);
        } else if (sw == "quilt") {
            res.versions = parseQuiltGameVersions(json, includeSnapshots);
        } else if (sw == "forge") {
            res.versions = parseForgeVersions(json);
        } else if (sw == "neoforge") {
            res.versions = parseNeoForgeVersions(json);
        }

        res.ok = !res.versions.empty();
        if (!res.ok && res.error.empty()) {
            res.error = "No versions returned for " + sw;
        }
        callback(std::move(res));
    };

    if (sw == "vanilla") {
        httpGetJson("https://piston-meta.mojang.com/mc/game/version_manifest_v2.json",
                    config_, std::move(finishParse));
    } else if (isPaperProject(sw)) {
        httpGetJson("https://fill.papermc.io/v3/projects/" + sw,
                    config_, std::move(finishParse));
    } else if (sw == "purpur") {
        httpGetJson("https://api.purpurmc.org/v2/purpur",
                    config_, std::move(finishParse));
    } else if (sw == "fabric") {
        httpGetJson("https://meta.fabricmc.net/v2/versions/game",
                    config_, std::move(finishParse));
    } else if (sw == "quilt") {
        httpGetJson("https://meta.quiltmc.org/v3/versions/game",
                    config_, std::move(finishParse));
    } else if (sw == "forge") {
        httpGetJson("https://files.minecraftforge.net/net/minecraftforge/forge/promotions_slim.json",
                    config_, std::move(finishParse));
    } else if (sw == "neoforge") {
        httpGetJson("https://maven.neoforged.net/api/maven/versions/releases/net/neoforged/neoforge",
                    config_, std::move(finishParse));
    } else {
        FetchVersionsResult res;
        res.software = sw;
        res.error = "Unsupported software: " + softwareRaw;
        callback(std::move(res));
    }
}

void ServerFetcher::fetchAllVersions(
    VersionCatalog& catalog,
    std::function<void(bool allOk, std::vector<std::string> errors)> callback) const {

    const auto& list = supportedSoftware();
    struct BatchState {
        std::mutex mutex;
        size_t remaining{0};
        std::vector<std::string> errors;
        VersionCatalog* catalog{nullptr};
        std::function<void(bool, std::vector<std::string>)> callback;
    };

    auto state = std::make_shared<BatchState>();
    state->remaining = list.size();
    state->catalog = &catalog;
    state->callback = std::move(callback);

    for (const auto& sw : list) {
        fetchVersions(sw, [state, sw](FetchVersionsResult res) {
            std::function<void(bool, std::vector<std::string>)> cb;
            bool allOk = false;
            std::vector<std::string> errorsCopy;
            {
                std::lock_guard<std::mutex> lock(state->mutex);
                if (res.ok) {
                    state->catalog->setVersions(res.software, std::move(res.versions));
                } else {
                    state->errors.push_back(sw + ": " + res.error);
                }
                if (--state->remaining == 0) {
                    allOk = state->errors.empty();
                    errorsCopy = std::move(state->errors);
                    cb = std::move(state->callback);
                }
            }
            if (cb) {
                cb(allOk, std::move(errorsCopy));
            }
        });
    }
}

// ---------- JAR resolution ----------

void ServerFetcher::resolveJar(const std::string& softwareRaw,
                               const std::string& version,
                               std::function<void(ResolveJarResult)> callback) const {
    const std::string sw = toLower(softwareRaw);
    const FetcherConfig cfg = config_;

    if (sw == "vanilla") {
        httpGetJson("https://piston-meta.mojang.com/mc/game/version_manifest_v2.json", cfg,
                    [cfg, version, callback = std::move(callback)](bool ok, Json::Value manifest, std::string error) mutable {
                        ResolveJarResult res;
                        if (!ok) {
                            res.error = std::move(error);
                            callback(std::move(res));
                            return;
                        }
                        std::string versionUrl;
                        for (const auto& entry : manifest["versions"]) {
                            if (entry["id"].asString() == version) {
                                versionUrl = entry["url"].asString();
                                break;
                            }
                        }
                        if (versionUrl.empty()) {
                            res.error = "Vanilla version not found: " + version;
                            callback(std::move(res));
                            return;
                        }
                        httpGetJson(versionUrl, cfg,
                                    [version, callback = std::move(callback)](bool ok2, Json::Value meta, std::string err2) mutable {
                                        ResolveJarResult r;
                                        if (!ok2) {
                                            r.error = std::move(err2);
                                            callback(std::move(r));
                                            return;
                                        }
                                        const auto& serverDl = meta["downloads"]["server"];
                                        if (!serverDl.isObject() || !serverDl["url"].isString()) {
                                            r.error = "Vanilla version " + version + " has no server download";
                                            callback(std::move(r));
                                            return;
                                        }
                                        r.ok = true;
                                        r.info.software = "vanilla";
                                        r.info.version = version;
                                        r.info.build = version;
                                        r.info.filename = "vanilla-" + safeFilename(version) + ".jar";
                                        r.info.downloadUrl = serverDl["url"].asString();
                                        r.info.hash = serverDl["sha1"].asString();
                                        r.info.hashAlgo = r.info.hash.empty() ? "" : "sha1";
                                        callback(std::move(r));
                                    });
                    });
        return;
    }

    if (isPaperProject(sw)) {
        const std::string buildsUrl = "https://fill.papermc.io/v3/projects/" + sw +
                                      "/versions/" + version + "/builds";
        httpGetJson(buildsUrl, cfg,
                    [sw, version, callback = std::move(callback)](bool ok, Json::Value json, std::string error) mutable {
                        ResolveJarResult res;
                        if (!ok) {
                            res.error = std::move(error);
                            callback(std::move(res));
                            return;
                        }

                        // Fill v3 returns a top-level array of builds (newest first).
                        const Json::Value& builds = json.isArray() ? json : json["builds"];
                        if (!builds.isArray() || builds.empty()) {
                            res.error = "No builds found for " + sw + " " + version;
                            callback(std::move(res));
                            return;
                        }

                        auto pickChannel = [&](const std::string& wanted) -> Json::Value {
                            for (const auto& candidate : builds) {
                                if (toLower(candidate["channel"].asString()) == wanted) {
                                    return candidate;
                                }
                            }
                            return Json::Value();
                        };

                        Json::Value chosen = pickChannel("recommended");
                        if (chosen.isNull()) chosen = pickChannel("stable");
                        if (chosen.isNull()) chosen = pickChannel("default");
                        if (chosen.isNull()) chosen = builds[0];

                        const int buildId = chosen.isMember("id") ? chosen["id"].asInt() : chosen["build"].asInt();
                        const Json::Value& downloads = chosen["downloads"];
                        const Json::Value& serverDl = downloads.isMember("server:default")
                                                          ? downloads["server:default"]
                                                          : downloads["application"];
                        const std::string filename = serverDl["name"].asString();
                        const std::string directUrl = serverDl["url"].asString();
                        if (filename.empty() || directUrl.empty()) {
                            res.error = "Missing server:default download metadata for " + sw + " " + version;
                            callback(std::move(res));
                            return;
                        }

                        std::string sha256;
                        if (serverDl.isMember("checksums") && serverDl["checksums"].isMember("sha256")) {
                            sha256 = serverDl["checksums"]["sha256"].asString();
                        } else if (serverDl.isMember("sha256")) {
                            sha256 = serverDl["sha256"].asString();
                        }

                        res.ok = true;
                        res.info.software = sw;
                        res.info.version = version;
                        res.info.build = std::to_string(buildId);
                        res.info.filename = safeFilename(filename);
                        res.info.downloadUrl = directUrl;
                        res.info.hash = sha256;
                        res.info.hashAlgo = res.info.hash.empty() ? "" : "sha256";
                        callback(std::move(res));
                    });
        return;
    }

    if (sw == "purpur") {
        const std::string url = "https://api.purpurmc.org/v2/purpur/" + version;
        httpGetJson(url, cfg,
                    [cfg, version, callback = std::move(callback)](bool ok, Json::Value json, std::string error) mutable {
                        ResolveJarResult res;
                        if (!ok) {
                            res.error = std::move(error);
                            callback(std::move(res));
                            return;
                        }
                        const std::string latestBuild = json["builds"]["latest"].asString();
                        if (latestBuild.empty()) {
                            res.error = "No latest build found for purpur " + version;
                            callback(std::move(res));
                            return;
                        }
                        const std::string buildMetaUrl = "https://api.purpurmc.org/v2/purpur/" + version + "/" + latestBuild;
                        httpGetJson(buildMetaUrl, cfg,
                                    [version, latestBuild, callback = std::move(callback)](bool ok2, Json::Value bmeta, std::string /*err2*/) mutable {
                                        ResolveJarResult r;
                                        r.ok = true;
                                        r.info.software = "purpur";
                                        r.info.version = version;
                                        r.info.build = latestBuild;
                                        r.info.filename = "purpur-" + safeFilename(version) + "-" + safeFilename(latestBuild) + ".jar";
                                        r.info.downloadUrl = "https://api.purpurmc.org/v2/purpur/" + version + "/" + latestBuild + "/download";
                                        if (ok2 && bmeta["md5"].isString()) {
                                            r.info.hash = bmeta["md5"].asString();
                                            r.info.hashAlgo = "md5";
                                        }
                                        callback(std::move(r));
                                    });
                    });
        return;
    }

    if (sw == "fabric") {
        const std::string loaderUrl = "https://meta.fabricmc.net/v2/versions/loader/" + version;
        httpGetJson(loaderUrl, cfg,
                    [cfg, version, callback = std::move(callback)](bool ok, Json::Value loaders, std::string error) mutable {
                        ResolveJarResult res;
                        if (!ok) {
                            res.error = std::move(error);
                            callback(std::move(res));
                            return;
                        }
                        const std::string loaderVer = pickLatestLoaderVersion(loaders);
                        if (loaderVer.empty()) {
                            res.error = "No Fabric loader version found for " + version;
                            callback(std::move(res));
                            return;
                        }
                        httpGetJson("https://meta.fabricmc.net/v2/versions/installer", cfg,
                                    [version, loaderVer, callback = std::move(callback)](bool ok2, Json::Value installers, std::string err2) mutable {
                                        ResolveJarResult r;
                                        if (!ok2) {
                                            r.error = std::move(err2);
                                            callback(std::move(r));
                                            return;
                                        }
                                        const std::string installerVer = pickLatestStableFromList(installers, "version");
                                        if (installerVer.empty()) {
                                            r.error = "No Fabric installer version found";
                                            callback(std::move(r));
                                            return;
                                        }
                                        r.ok = true;
                                        r.info.software = "fabric";
                                        r.info.version = version;
                                        r.info.build = loaderVer + "+" + installerVer;
                                        r.info.filename = "fabric-server-mc." + safeFilename(version) +
                                                          "-loader." + safeFilename(loaderVer) +
                                                          "-launcher." + safeFilename(installerVer) + ".jar";
                                        r.info.downloadUrl = "https://meta.fabricmc.net/v2/versions/loader/" +
                                                             version + "/" + loaderVer + "/" + installerVer + "/server/jar";
                                        callback(std::move(r));
                                    });
                    });
        return;
    }

    if (sw == "quilt") {
        httpGetJson("https://meta.quiltmc.org/v3/versions/installer", cfg,
                    [version, callback = std::move(callback)](bool ok, Json::Value installers, std::string error) mutable {
                        ResolveJarResult res;
                        if (!ok) {
                            res.error = std::move(error);
                            callback(std::move(res));
                            return;
                        }
                        const std::string installerVer = pickLatestStableFromList(installers, "version");
                        if (installerVer.empty()) {
                            res.error = "No Quilt installer version found";
                            callback(std::move(res));
                            return;
                        }
                        res.ok = true;
                        res.info.software = "quilt";
                        res.info.version = version;
                        res.info.build = installerVer;
                        res.info.filename = "quilt-installer-" + safeFilename(installerVer) + ".jar";
                        res.info.downloadUrl =
                            "https://maven.quiltmc.org/repository/release/org/quiltmc/quilt-installer/" +
                            installerVer + "/quilt-installer-" + installerVer + ".jar";
                        res.info.requiresInstaller = true;
                        callback(std::move(res));
                    });
        return;
    }

    if (sw == "forge") {
        httpGetJson("https://files.minecraftforge.net/net/minecraftforge/forge/promotions_slim.json", cfg,
                    [version, callback = std::move(callback)](bool ok, Json::Value json, std::string error) mutable {
                        ResolveJarResult res;
                        if (!ok) {
                            res.error = std::move(error);
                            callback(std::move(res));
                            return;
                        }
                        const auto& promos = json["promos"];
                        std::string forgeVer = promos[version + "-recommended"].asString();
                        if (forgeVer.empty()) {
                            forgeVer = promos[version + "-latest"].asString();
                        }
                        if (forgeVer.empty()) {
                            res.error = "No Forge build found for Minecraft " + version;
                            callback(std::move(res));
                            return;
                        }
                        const std::string fullVer = version + "-" + forgeVer;
                        res.ok = true;
                        res.info.software = "forge";
                        res.info.version = version;
                        res.info.build = forgeVer;
                        res.info.filename = "forge-" + safeFilename(fullVer) + "-installer.jar";
                        res.info.downloadUrl =
                            "https://maven.minecraftforge.net/net/minecraftforge/forge/" +
                            fullVer + "/forge-" + fullVer + "-installer.jar";
                        res.info.requiresInstaller = true;
                        callback(std::move(res));
                    });
        return;
    }

    if (sw == "neoforge") {
        ResolveJarResult res;
        res.ok = true;
        res.info.software = "neoforge";
        res.info.version = version;
        res.info.build = version;
        res.info.filename = "neoforge-" + safeFilename(version) + "-installer.jar";
        res.info.downloadUrl =
            "https://maven.neoforged.net/releases/net/neoforged/neoforge/" +
            version + "/neoforge-" + version + "-installer.jar";
        res.info.requiresInstaller = true;
        callback(std::move(res));
        return;
    }

    ResolveJarResult res;
    res.error = "Unsupported software: " + softwareRaw;
    callback(std::move(res));
}



std::string toCompactJson(const Json::Value& value) {
    Json::StreamWriterBuilder builder;
    builder["indentation"] = "";
    return Json::writeString(builder, value);
}

std::string buildModrinthSearchUrl(const std::string& query,
                                   const std::string& version,
                                   const std::string& loader,
                                   int limit,
                                   const std::string& index) {
    const int safeLimit = (std::max)(1, (std::min)(limit, 100));
    std::string url = "https://api.modrinth.com/v2/search?limit=" + std::to_string(safeLimit);
    if (!query.empty()) {
        url += "&query=" + urlEncode(query);
    }
    if (!index.empty()) {
        url += "&index=" + urlEncode(index);
    }

    Json::Value facets(Json::arrayValue);
    if (!version.empty()) {
        Json::Value verFacet(Json::arrayValue);
        verFacet.append("versions:" + version);
        facets.append(verFacet);
    }
    const std::string loaderLower = toLower(loader);
    if (!loaderLower.empty() && loaderLower != "vanilla") {
        Json::Value loaderFacet(Json::arrayValue);
        loaderFacet.append("categories:" + loaderLower);
        facets.append(loaderFacet);
    }
    if (!facets.empty()) {
        url += "&facets=" + urlEncode(toCompactJson(facets));
    }
    return url;
}

std::string buildModrinthVersionsUrl(const std::string& projectId,
                                     const std::string& version,
                                     const std::string& loader) {
    std::string url = "https://api.modrinth.com/v2/project/" + urlEncode(projectId) + "/version";
    std::vector<std::string> params;

    if (!version.empty()) {
        Json::Value gameVersions(Json::arrayValue);
        gameVersions.append(version);
        params.push_back("game_versions=" + urlEncode(toCompactJson(gameVersions)));
    }
    const std::string loaderLower = toLower(loader);
    if (!loaderLower.empty() && loaderLower != "vanilla") {
        Json::Value loaders(Json::arrayValue);
        loaders.append(loaderLower);
        params.push_back("loaders=" + urlEncode(toCompactJson(loaders)));
    }

    if (!params.empty()) {
        url += "?";
        for (size_t i = 0; i < params.size(); ++i) {
            if (i > 0) url += "&";
            url += params[i];
        }
    }
    return url;
}

std::vector<db::ModrinthResult> ServerFetcher::searchModrinthMany(const std::string& query,
                                                                  const std::string& version,
                                                                  const std::string& loader,
                                                                  int limit,
                                                                  const std::string& index) const {
    std::vector<db::ModrinthResult> results;
    const std::string url = buildModrinthSearchUrl(query, version, loader, limit, index);
    const Json::Value json = httpGetJsonSync(url, config_);
    const Json::Value& hits = json["hits"];
    if (!hits.isArray()) {
        return results;
    }

    const std::string loaderLower = toLower(loader);
    for (const auto& hit : hits) {
        if (!hit.isObject()) continue;
        db::ModrinthResult item;
        item.name = hit["title"].asString();
        item.id = hit["project_id"].asString();
        item.description = hit["description"].asString();
        item.iconUrl = hit["icon_url"].asString();
        item.author = hit["author"].asString();
        item.downloads = hit["downloads"].asInt64();
        item.version = version;
        item.loader = loaderLower;

        const std::string slug = hit["slug"].asString();
        const std::string projectType = hit.get("project_type", "mod").asString();
        item.url = "https://modrinth.com/" + projectType + "/" + (slug.empty() ? item.id : slug);
        results.push_back(std::move(item));
    }
    return results;
}

db::ModrinthResult ServerFetcher::searchModrinth(const std::string& query,
                                                 const std::string& version,
                                                 const std::string& loader) const {
    if (query.empty()) {
        return {};
    }
    auto results = searchModrinthMany(query, version, loader, 1, "relevance");
    if (results.empty()) {
        return {};
    }
    return std::move(results[0]);
}

db::ModrinthResult ServerFetcher::installModrinthJar(const std::string& projectId,
                                                     const std::string& version,
                                                     const std::string& loader,
                                                     const fs::path& targetDir) const {
    if (projectId.empty()) {
        throw std::invalid_argument("Modrinth projectId cannot be empty");
    }

    const std::string versionsUrl = buildModrinthVersionsUrl(projectId, version, loader);
    const Json::Value versions = httpGetJsonSync(versionsUrl, config_);
    if (!versions.isArray() || versions.empty()) {
        std::string msg = "No versions found for Modrinth project: " + projectId;
        if (!version.empty()) msg += " (mc=" + version + ")";
        if (!loader.empty()) msg += " (loader=" + loader + ")";
        throw std::runtime_error(msg);
    }

    const Json::Value& latestVersion = versions[0];
    const Json::Value& files = latestVersion["files"];
    if (!files.isArray() || files.empty()) {
        throw std::runtime_error("No files found for Modrinth project: " + projectId);
    }

    const Json::Value* chosenFile = &files[0];
    for (const auto& f : files) {
        if (f.isObject() && f.get("primary", false).asBool()) {
            chosenFile = &f;
            break;
        }
    }

    const std::string downloadUrl = (*chosenFile)["url"].asString();
    const std::string filename = safeFilename((*chosenFile)["filename"].asString());
    if (downloadUrl.empty() || filename.empty()) {
        throw std::runtime_error("Missing download URL or filename for Modrinth project: " + projectId);
    }

    const std::string resolvedLoader = [&]() {
        const std::string lower = toLower(loader);
        if (!lower.empty()) return lower;
        const Json::Value& loaders = latestVersion["loaders"];
        if (loaders.isArray() && !loaders.empty() && loaders[0].isString()) {
            return toLower(loaders[0].asString());
        }
        return std::string();
    }();
    const std::string resolvedVersion = version.empty()
                                            ? latestVersion["version_number"].asString()
                                            : version;

    const std::string expectedSha1 = (*chosenFile)["hashes"]["sha1"].asString();
    const fs::path cachePath = config_.cacheDir / "modrinth" / safeFilename(projectId) / filename;

    std::error_code ec;
    bool useCache = fs::exists(cachePath, ec) && fs::is_regular_file(cachePath, ec) && fs::file_size(cachePath, ec) > 0;
    if (useCache && !expectedSha1.empty()) {
        std::string actualSha1;
        if (!verifyFileHash(cachePath, expectedSha1, "sha1", actualSha1)) {
            fs::remove(cachePath, ec);
            useCache = false;
        }
    }

    if (!useCache) {
        const SyncHttpResponse dlResp =
            httpGetSync(downloadUrl, config_, config_.downloadTimeoutSeconds, config_.maxRedirects);
        if (!dlResp.ok) {
            throw std::runtime_error(dlResp.error);
        }

        fs::create_directories(cachePath.parent_path(), ec);
        if (ec) {
            throw std::runtime_error("Failed to create Modrinth cache directory: " + ec.message());
        }

        fs::path partPath = cachePath;
        partPath += ".part";
        {
            std::ofstream out(partPath, std::ios::binary | std::ios::trunc);
            if (!out.is_open()) {
                throw std::runtime_error("Failed to open temp file for writing: " + partPath.string());
            }
            out.write(dlResp.body.data(), static_cast<std::streamsize>(dlResp.body.size()));
            if (!out.good()) {
                out.close();
                fs::remove(partPath, ec);
                throw std::runtime_error("Failed to write Modrinth JAR to disk: " + partPath.string());
            }
        }

        if (!expectedSha1.empty()) {
            std::string actualSha1;
            if (!verifyFileHash(partPath, expectedSha1, "sha1", actualSha1)) {
                fs::remove(partPath, ec);
                throw std::runtime_error("SHA-1 checksum mismatch for " + filename +
                                         " (expected " + expectedSha1 + ", got " + actualSha1 + ")");
            }
        }

        fs::rename(partPath, cachePath, ec);
        if (ec) {
            fs::remove(partPath, ec);
            throw std::runtime_error("Failed to finalize Modrinth JAR: " + ec.message());
        }
    }

    fs::path finalPath = cachePath;
    if (!targetDir.empty()) {
        fs::create_directories(targetDir, ec);
        if (ec) {
            throw std::runtime_error("Failed to create target directory: " + ec.message());
        }
        finalPath = targetDir / filename;
        fs::copy_file(cachePath, finalPath, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            throw std::runtime_error("Failed to copy Modrinth JAR to target directory: " + ec.message());
        }
    }

    db::ModrinthResult result;
    result.id = projectId;
    result.name = filename;
    result.url = downloadUrl;
    result.description = finalPath.string();
    result.version = resolvedVersion;
    result.loader = resolvedLoader;
    return result;
}


// ---------- JAR downloading with cache & verification ----------

void ServerFetcher::downloadJar(const std::string& software,
                                const std::string& version,
                                const fs::path& targetPath,
                                std::function<void(DownloadResult)> callback) const {
    const FetcherConfig cfg = config_;

    resolveJar(software, version,
               [cfg, targetPath, callback = std::move(callback)](ResolveJarResult resolved) mutable {
                   if (!resolved.ok) {
                       DownloadResult res;
                       res.error = std::move(resolved.error);
                       callback(std::move(res));
                       return;
                   }

                   const ServerJarInfo info = std::move(resolved.info);
                   const fs::path cachePath =
                       cfg.cacheDir / safeFilename(info.software) / safeFilename(info.version) / safeFilename(info.filename);

                   auto finalizeToTarget = [targetPath, info](const fs::path& cached,
                                                              bool fromCache,
                                                              const std::string& actualHash) -> DownloadResult {
                       DownloadResult res;
                       res.info = info;
                       res.fromCache = fromCache;
                       res.actualHash = actualHash;

                       if (targetPath.empty()) {
                           res.ok = true;
                           res.filePath = cached;
                           return res;
                       }

                       std::error_code ec;
                       if (!targetPath.parent_path().empty()) {
                           fs::create_directories(targetPath.parent_path(), ec);
                           if (ec) {
                               res.error = "Failed to create target directory: " + ec.message();
                               return res;
                           }
                       }

                       fs::copy_file(cached, targetPath, fs::copy_options::overwrite_existing, ec);
                       if (ec) {
                           res.error = "Failed to copy JAR to target path: " + ec.message();
                           return res;
                       }

                       res.ok = true;
                       res.filePath = targetPath;
                       return res;
                   };

                   // Check cache first.
                   std::error_code ec;
                   if (fs::exists(cachePath, ec) && fs::is_regular_file(cachePath, ec) && fs::file_size(cachePath, ec) > 0) {
                       std::string actualHash;
                       if (verifyFileHash(cachePath, info.hash, info.hashAlgo, actualHash)) {
                           callback(finalizeToTarget(cachePath, true, actualHash));
                           return;
                       }
                       fs::remove(cachePath, ec);
                   }

                   httpGetWithRedirects(
                       info.downloadUrl, cfg, cfg.downloadTimeoutSeconds, cfg.maxRedirects,
                       [cachePath, info, finalizeToTarget, callback = std::move(callback)](
                           bool ok, int /*statusCode*/, std::string body, std::string error) mutable {
                           if (!ok) {
                               DownloadResult res;
                               res.info = info;
                               res.error = std::move(error);
                               callback(std::move(res));
                               return;
                           }

                           std::error_code fsEc;
                           fs::create_directories(cachePath.parent_path(), fsEc);
                           if (fsEc) {
                               DownloadResult res;
                               res.info = info;
                               res.error = "Failed to create cache directory: " + fsEc.message();
                               callback(std::move(res));
                               return;
                           }

                           fs::path partPath = cachePath;
                           partPath += ".part";
                           {
                               std::ofstream out(partPath, std::ios::binary | std::ios::trunc);
                               if (!out.is_open()) {
                                   DownloadResult res;
                                   res.info = info;
                                   res.error = "Failed to open temp file for writing: " + partPath.string();
                                   callback(std::move(res));
                                   return;
                               }
                               out.write(body.data(), static_cast<std::streamsize>(body.size()));
                               if (!out.good()) {
                                   out.close();
                                   fs::remove(partPath, fsEc);
                                   DownloadResult res;
                                   res.info = info;
                                   res.error = "Failed to write downloaded JAR to disk";
                                   callback(std::move(res));
                                   return;
                               }
                           }

                           std::string actualHash;
                           if (!verifyFileHash(partPath, info.hash, info.hashAlgo, actualHash)) {
                               fs::remove(partPath, fsEc);
                               DownloadResult res;
                               res.info = info;
                               res.actualHash = std::move(actualHash);
                               res.error = "Checksum mismatch for " + info.filename +
                                           " (expected " + info.hash + ", got " + res.actualHash + ")";
                               callback(std::move(res));
                               return;
                           }

                           fs::rename(partPath, cachePath, fsEc);
                           if (fsEc) {
                               fs::remove(partPath, fsEc);
                               DownloadResult res;
                               res.info = info;
                               res.error = "Failed to finalize cached JAR: " + fsEc.message();
                               callback(std::move(res));
                               return;
                           }

                           callback(finalizeToTarget(cachePath, false, actualHash));
                       });
               });
}

} // namespace utils
