#pragma once

#include <drogon/HttpAppFramework.h>
#include <drogon/HttpRequest.h>
#include <drogon/HttpResponse.h>
#include <drogon/HttpViewData.h>
#include <drogon/orm/DbClient.h>
#include <cstdint>
#include <iomanip>
#include <json/json.h>
#include <sstream>
#include <string>
#include <vector>

namespace db
{
struct ServerRecord
{
    int id{0};
    std::string uuid;
    int ownerId{0};
    std::string name;
    std::string software;
    std::string version;
    int port{25565};
    std::string maxRam{"2G"};
    bool eulaAccepted{false};
    std::string jarName{"server.jar"};
    std::string status{"creating"};
    std::string errorMessage;
    std::string createdAt;
};

struct ModrinthResult
{
	std::string name;
	std::string id;
	std::string url;
	std::string description;
	std::string version;
	std::string loader;
	std::string iconUrl;
	std::string author;
	std::int64_t downloads{0};
};

/**
 * @brief Initializes SQLite tables and applies lightweight additive migrations.
 */
void initSchema();

/**
 * @brief Checks whether a Minecraft server port is already assigned in the servers table.
 */
bool isPortInUse(int port);

/**
 * @brief Inserts a new server record into the servers table.
 */
void insertServer(const ServerRecord &server);

/**
 * @brief Updates status (and optionally jar_name / error_message) for a server by UUID.
 */
void updateServerStatus(const std::string &uuid,
                        const std::string &status,
                        const std::string &jarName = "",
                        const std::string &errorMessage = "");

/**
 * @brief Returns all server records ordered newest first.
 */
std::vector<ServerRecord> listServers();

std::vector<ServerRecord> getServersByUserId(int userId);

std::optional<ServerRecord> getServerByUuid(const std::string& uuid);

void deleteServerByUuid(const std::string& uuid);

/**
 * @brief Returns the default Drogon SQLite database client.
 */
inline drogon::orm::DbClientPtr client()
{
    return drogon::app().getDbClient("default");
}

inline drogon::HttpResponsePtr jsonResponse(drogon::HttpStatusCode code, const Json::Value &body)
{
    auto resp = drogon::HttpResponse::newHttpJsonResponse(body);
    resp->setStatusCode(code);
    return resp;
}

inline drogon::HttpResponsePtr errorResponse(drogon::HttpStatusCode code, const std::string &message)
{
    Json::Value body;
    body["error"] = message;
    return jsonResponse(code, body);
}

/**
 * @brief Populates common layout fields (title, user session, cart count, CSRF token, flash messages) for CSP views.
 */
void populateLayoutData(drogon::HttpViewData &data,
                        const drogon::HttpRequestPtr &req,
                        const std::string &title);

/**
 * @brief Returns or creates the per-session CSRF token.
 */
std::string getOrCreateCsrfToken(const drogon::HttpRequestPtr &req);

/**
 * @brief Verifies the submitted `_csrf` form parameter against the session token using constant-time comparison.
 */
bool verifyCsrf(const drogon::HttpRequestPtr &req);

/**
 * @brief Verifies an explicitly extracted CSRF token (e.g. parsed from a multipart form body).
 */
bool verifyCsrf(const drogon::HttpRequestPtr &req, const std::string &providedToken);

inline std::string htmlEscape(const std::string &s)
{
    std::string out;
    out.reserve(s.size());
    for (char c : s)
    {
        switch (c)
        {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        case '\'': out += "&#39;"; break;
        default: out += c; break;
        }
    }
    return out;
}

inline std::string formatMoney(double val)
{
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2) << val;
    return oss.str();
}
} // namespace db
