#pragma once

#include <drogon/HttpAppFramework.h>
#include <drogon/HttpRequest.h>
#include <drogon/HttpResponse.h>
#include <drogon/HttpViewData.h>
#include <drogon/orm/DbClient.h>
#include <iomanip>
#include <json/json.h>
#include <sstream>
#include <string>

namespace db
{
/**
 * @brief Initializes SQLite tables and seeds default admin & sample products if empty.
 */
void initSchema();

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
