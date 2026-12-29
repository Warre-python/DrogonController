#include "controllers/AuthController.h"
#include "db/Database.h"

#include <cctype>
#include <chrono>
#include <drogon/utils/Utilities.h>
#include <json/json.h>
#include <mutex>
#include <string>
#include <trantor/utils/Logger.h>
#include <unordered_map>

namespace
{
struct RateEntry
{
    int failures = 0;
    std::chrono::steady_clock::time_point windowStart;
};

std::mutex g_rateMutex;
std::unordered_map<std::string, RateEntry> g_loginFailures;
constexpr int kMaxLoginFailures = 5;
constexpr auto kRateWindow = std::chrono::seconds(60);

bool isRateLimited(const std::string &key)
{
    std::lock_guard<std::mutex> lock(g_rateMutex);
    const auto now = std::chrono::steady_clock::now();
    auto it = g_loginFailures.find(key);
    if (it == g_loginFailures.end())
    {
        return false;
    }
    if (now - it->second.windowStart > kRateWindow)
    {
        g_loginFailures.erase(it);
        return false;
    }
    return it->second.failures >= kMaxLoginFailures;
}

void recordLoginFailure(const std::string &key)
{
    std::lock_guard<std::mutex> lock(g_rateMutex);
    const auto now = std::chrono::steady_clock::now();
    auto &entry = g_loginFailures[key];
    if (entry.failures == 0 || now - entry.windowStart > kRateWindow)
    {
        entry.failures = 1;
        entry.windowStart = now;
    }
    else
    {
        ++entry.failures;
    }
}

void clearLoginFailures(const std::string &key)
{
    std::lock_guard<std::mutex> lock(g_rateMutex);
    g_loginFailures.erase(key);
}

bool constantTimeEquals(const std::string &a, const std::string &b)
{
    if (a.size() != b.size())
    {
        return false;
    }
    unsigned char diff = 0;
    for (size_t i = 0; i < a.size(); ++i)
    {
        diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    }
    return diff == 0;
}

bool isValidUsername(const std::string &u)
{
    if (u.size() < 3 || u.size() > 32)
    {
        return false;
    }
    for (unsigned char c : u)
    {
        if (!std::isalnum(c) && c != '_' && c != '-')
        {
            return false;
        }
    }
    return true;
}

bool isReservedOrBlockedUsername(const std::string &u)
{
    std::string lower;
    lower.reserve(u.size());
    for (unsigned char c : u)
    {
        lower.push_back(static_cast<char>(std::tolower(c)));
    }
    return lower == "admin";
}

bool updatePasswordForUser(int userId,
                           const std::string &currentPassword,
                           const std::string &newPassword,
                           drogon::HttpStatusCode &errCode,
                           std::string &errMsg)
{
    if (newPassword.size() < 8 || newPassword.size() > 128)
    {
        errCode = drogon::k400BadRequest;
        errMsg = "New password must be between 8 and 128 characters";
        return false;
    }

    auto client = db::client();
    auto rows = client->execSqlSync("SELECT salt, password_hash FROM users WHERE id = ?;", userId);
    if (rows.empty())
    {
        errCode = drogon::k404NotFound;
        errMsg = "Account not found";
        return false;
    }

    const std::string oldSalt = rows[0]["salt"].as<std::string>();
    const std::string oldHash = rows[0]["password_hash"].as<std::string>();
    if (!constantTimeEquals(drogon::utils::getSha256(oldSalt + currentPassword), oldHash))
    {
        errCode = drogon::k401Unauthorized;
        errMsg = "Current password is incorrect";
        return false;
    }

    const std::string newSalt = drogon::utils::getUuid();
    const std::string newHash = drogon::utils::getSha256(newSalt + newPassword);
    client->execSqlSync("UPDATE users SET salt = ?, password_hash = ? WHERE id = ?;", newSalt, newHash, userId);
    return true;
}

void establishAuthenticatedSession(const drogon::HttpRequestPtr &req,
                                 int userId,
                                 const std::string &username,
                                 const std::string &role)
{
    auto session = req->session();
    session->changeSessionIdToClient();
    session->insert("user_id", userId);
    session->insert("username", username);
    session->insert("role", role);
    session->insert("csrf_token", drogon::utils::getUuid() + drogon::utils::getUuid());
}
} // namespace

void AuthController::loginPage(const drogon::HttpRequestPtr &req,
                               std::function<void(const drogon::HttpResponsePtr &)> &&callback)
{
    drogon::HttpViewData data;
    db::populateLayoutData(data, req, "Sign In");
    callback(drogon::HttpResponse::newHttpViewResponse("LoginPage", data));
}

void AuthController::registerPage(const drogon::HttpRequestPtr &req,
                                  std::function<void(const drogon::HttpResponsePtr &)> &&callback)
{
    drogon::HttpViewData data;
    db::populateLayoutData(data, req, "Register");
    callback(drogon::HttpResponse::newHttpViewResponse("RegisterPage", data));
}

void AuthController::loginForm(const drogon::HttpRequestPtr &req,
                               std::function<void(const drogon::HttpResponsePtr &)> &&callback)
{
    if (!db::verifyCsrf(req))
    {
        callback(drogon::HttpResponse::newRedirectionResponse("/auth/login?error=Invalid+security+token"));
        return;
    }

    const std::string username = req->getParameter("username");
    const std::string password = req->getParameter("password");
    if (username.empty() || password.empty())
    {
        callback(drogon::HttpResponse::newRedirectionResponse("/auth/login?error=Username+and+password+are+required"));
        return;
    }

    const std::string rateKey = req->peerAddr().toIp() + ":" + username;
    if (isRateLimited(rateKey))
    {
        callback(drogon::HttpResponse::newRedirectionResponse(
            "/auth/login?error=Too+many+login+attempts.+Please+wait+a+minute."));
        return;
    }

    try
    {
        if (isReservedOrBlockedUsername(username))
        {
            callback(drogon::HttpResponse::newRedirectionResponse("/auth/login?error=This+account+is+blocked"));
            return;
        }

        auto rows = db::client()->execSqlSync(
            "SELECT id, username, salt, password_hash, role, is_blocked FROM users WHERE username = ?;",
            username);

        if (!rows.empty() && rows[0]["is_blocked"].as<int>() != 0)
        {
            callback(drogon::HttpResponse::newRedirectionResponse("/auth/login?error=This+account+is+blocked"));
            return;
        }

        if (rows.empty() ||
            !constantTimeEquals(
                drogon::utils::getSha256(rows[0]["salt"].as<std::string>() + password),
                rows[0]["password_hash"].as<std::string>()))
        {
            recordLoginFailure(rateKey);
            callback(drogon::HttpResponse::newRedirectionResponse("/auth/login?error=Invalid+username+or+password"));
            return;
        }

        clearLoginFailures(rateKey);
        establishAuthenticatedSession(
            req,
            rows[0]["id"].as<int>(),
            username,
            rows[0]["role"].as<std::string>());
        callback(drogon::HttpResponse::newRedirectionResponse("/?success=Welcome+back"));
    }
    catch (const drogon::orm::DrogonDbException &e)
    {
        LOG_ERROR << "Login DB error: " << e.base().what();
        callback(drogon::HttpResponse::newRedirectionResponse("/auth/login?error=Unable+to+sign+in+right+now"));
    }
}

void AuthController::registerForm(const drogon::HttpRequestPtr &req,
                                  std::function<void(const drogon::HttpResponsePtr &)> &&callback)
{
    if (!db::verifyCsrf(req))
    {
        callback(drogon::HttpResponse::newRedirectionResponse("/auth/register?error=Invalid+security+token"));
        return;
    }

    const std::string username = req->getParameter("username");
    const std::string password = req->getParameter("password");
    if (isReservedOrBlockedUsername(username))
    {
        callback(drogon::HttpResponse::newRedirectionResponse("/auth/register?error=This+username+is+not+allowed"));
        return;
    }
    if (!isValidUsername(username))
    {
        callback(drogon::HttpResponse::newRedirectionResponse(
            "/auth/register?error=Username+must+be+3-32+letters%2C+numbers%2C+_+or+-"));
        return;
    }
    if (password.size() < 8 || password.size() > 128)
    {
        callback(drogon::HttpResponse::newRedirectionResponse(
            "/auth/register?error=Password+must+be+between+8+and+128+characters"));
        return;
    }

    try
    {
        auto client = db::client();
        auto existing = client->execSqlSync("SELECT id FROM users WHERE username = ?;", username);
        if (!existing.empty())
        {
            callback(drogon::HttpResponse::newRedirectionResponse("/auth/register?error=Username+already+exists"));
            return;
        }

        const std::string salt = drogon::utils::getUuid();
        const std::string hash = drogon::utils::getSha256(salt + password);
        auto res = client->execSqlSync(
            "INSERT INTO users (username, salt, password_hash, role) VALUES (?, ?, ?, 'user');",
            username,
            salt,
            hash);

        establishAuthenticatedSession(req, static_cast<int>(res.insertId()), username, "user");
        callback(drogon::HttpResponse::newRedirectionResponse("/?success=Account+created"));
    }
    catch (const drogon::orm::DrogonDbException &e)
    {
        LOG_ERROR << "Register DB error: " << e.base().what();
        callback(drogon::HttpResponse::newRedirectionResponse("/auth/register?error=Unable+to+create+account"));
    }
}

void AuthController::logoutForm(const drogon::HttpRequestPtr &req,
                                std::function<void(const drogon::HttpResponsePtr &)> &&callback)
{
    if (!db::verifyCsrf(req))
    {
        callback(drogon::HttpResponse::newRedirectionResponse("/?error=Invalid+security+token"));
        return;
    }

    if (auto session = req->session())
    {
        session->clear();
        session->changeSessionIdToClient();
    }
    callback(drogon::HttpResponse::newRedirectionResponse("/?success=Logged+out"));
}

void AuthController::accountPage(const drogon::HttpRequestPtr &req,
                                 std::function<void(const drogon::HttpResponsePtr &)> &&callback)
{
    drogon::HttpViewData data;
    db::populateLayoutData(data, req, "Account Settings");
    callback(drogon::HttpResponse::newHttpViewResponse("AccountPage", data));
}

void AuthController::changePasswordForm(const drogon::HttpRequestPtr &req,
                                        std::function<void(const drogon::HttpResponsePtr &)> &&callback)
{
    if (!db::verifyCsrf(req))
    {
        callback(drogon::HttpResponse::newRedirectionResponse("/auth/account?error=Invalid+security+token"));
        return;
    }

    const std::string currentPass = req->getParameter("current_password");
    const std::string newPass = req->getParameter("new_password");
    const std::string confirmPass = req->getParameter("confirm_password");
    if (newPass != confirmPass)
    {
        callback(drogon::HttpResponse::newRedirectionResponse("/auth/account?error=New+passwords+do+not+match"));
        return;
    }

    try
    {
        const int userId = req->session()->get<int>("user_id");
        drogon::HttpStatusCode code{};
        std::string err;
        if (!updatePasswordForUser(userId, currentPass, newPass, code, err))
        {
            callback(drogon::HttpResponse::newRedirectionResponse("/auth/account?error=" + drogon::utils::urlEncode(err)));
            return;
        }

        auto session = req->session();
        session->changeSessionIdToClient();
        session->insert("csrf_token", drogon::utils::getUuid() + drogon::utils::getUuid());
        callback(drogon::HttpResponse::newRedirectionResponse("/auth/account?success=Password+updated"));
    }
    catch (const drogon::orm::DrogonDbException &e)
    {
        LOG_ERROR << "Password change DB error: " << e.base().what();
        callback(drogon::HttpResponse::newRedirectionResponse("/auth/account?error=Unable+to+update+password"));
    }
}

void AuthController::registerUser(const drogon::HttpRequestPtr &req,
                                  std::function<void(const drogon::HttpResponsePtr &)> &&callback)
{
    auto json = req->getJsonObject();
    if (!json || !(*json)["username"].isString() || !(*json)["password"].isString())
    {
        callback(db::errorResponse(drogon::k400BadRequest, "JSON body with string 'username' and 'password' is required"));
        return;
    }

    const std::string username = (*json)["username"].asString();
    const std::string password = (*json)["password"].asString();
    if (isReservedOrBlockedUsername(username))
    {
        callback(db::errorResponse(drogon::k403Forbidden, "This username is not allowed"));
        return;
    }
    if (!isValidUsername(username))
    {
        callback(db::errorResponse(drogon::k400BadRequest, "Username must be 3-32 alphanumeric, '_', or '-' characters"));
        return;
    }
    if (password.size() < 8 || password.size() > 128)
    {
        callback(db::errorResponse(drogon::k400BadRequest, "Password must be between 8 and 128 characters"));
        return;
    }

    const std::string salt = drogon::utils::getUuid();
    const std::string hash = drogon::utils::getSha256(salt + password);

    try
    {
        auto client = db::client();
        auto existing = client->execSqlSync("SELECT id FROM users WHERE username = ?;", username);
        if (!existing.empty())
        {
            callback(db::errorResponse(drogon::k409Conflict, "Username already exists"));
            return;
        }

        auto res = client->execSqlSync(
            "INSERT INTO users (username, salt, password_hash, role) VALUES (?, ?, ?, 'user');",
            username,
            salt,
            hash);

        Json::Value body;
        body["id"] = static_cast<Json::Int64>(res.insertId());
        body["username"] = username;
        body["role"] = "user";
        callback(db::jsonResponse(drogon::k201Created, body));
    }
    catch (const drogon::orm::DrogonDbException &e)
    {
        LOG_ERROR << "API register DB error: " << e.base().what();
        callback(db::errorResponse(drogon::k500InternalServerError, "Unable to process request"));
    }
}

void AuthController::login(const drogon::HttpRequestPtr &req,
                           std::function<void(const drogon::HttpResponsePtr &)> &&callback)
{
    auto json = req->getJsonObject();
    if (!json || !(*json)["username"].isString() || !(*json)["password"].isString())
    {
        callback(db::errorResponse(drogon::k400BadRequest, "JSON body with string 'username' and 'password' is required"));
        return;
    }

    const std::string username = (*json)["username"].asString();
    const std::string password = (*json)["password"].asString();
    const std::string rateKey = req->peerAddr().toIp() + ":" + username;
    if (isRateLimited(rateKey))
    {
        callback(db::errorResponse(drogon::k429TooManyRequests, "Too many login attempts. Please wait a minute."));
        return;
    }

    try
    {
        if (isReservedOrBlockedUsername(username))
        {
            callback(db::errorResponse(drogon::k403Forbidden, "This account is blocked"));
            return;
        }

        auto rows = db::client()->execSqlSync(
            "SELECT id, username, salt, password_hash, role, is_blocked FROM users WHERE username = ?;",
            username);

        if (!rows.empty() && rows[0]["is_blocked"].as<int>() != 0)
        {
            callback(db::errorResponse(drogon::k403Forbidden, "This account is blocked"));
            return;
        }

        if (rows.empty() ||
            !constantTimeEquals(
                drogon::utils::getSha256(rows[0]["salt"].as<std::string>() + password),
                rows[0]["password_hash"].as<std::string>()))
        {
            recordLoginFailure(rateKey);
            callback(db::errorResponse(drogon::k401Unauthorized, "Invalid username or password"));
            return;
        }

        clearLoginFailures(rateKey);
        const int userId = rows[0]["id"].as<int>();
        const std::string role = rows[0]["role"].as<std::string>();
        establishAuthenticatedSession(req, userId, username, role);

        Json::Value userJson;
        userJson["id"] = userId;
        userJson["username"] = username;
        userJson["role"] = role;

        Json::Value body;
        body["message"] = "Logged in";
        body["user"] = userJson;
        callback(db::jsonResponse(drogon::k200OK, body));
    }
    catch (const drogon::orm::DrogonDbException &e)
    {
        LOG_ERROR << "API login DB error: " << e.base().what();
        callback(db::errorResponse(drogon::k500InternalServerError, "Unable to process request"));
    }
}

void AuthController::logout(const drogon::HttpRequestPtr &req,
                            std::function<void(const drogon::HttpResponsePtr &)> &&callback)
{
    if (auto session = req->session())
    {
        session->clear();
        session->changeSessionIdToClient();
    }

    Json::Value body;
    body["message"] = "Logged out";
    callback(db::jsonResponse(drogon::k200OK, body));
}

void AuthController::me(const drogon::HttpRequestPtr &req,
                        std::function<void(const drogon::HttpResponsePtr &)> &&callback)
{
    auto session = req->session();
    if (!session || !session->find("user_id"))
    {
        callback(db::errorResponse(drogon::k401Unauthorized, "Not authenticated"));
        return;
    }

    Json::Value body;
    body["id"] = session->get<int>("user_id");
    body["username"] = session->get<std::string>("username");
    body["role"] = session->find("role") ? session->get<std::string>("role") : "user";
    callback(db::jsonResponse(drogon::k200OK, body));
}

void AuthController::changePassword(const drogon::HttpRequestPtr &req,
                                    std::function<void(const drogon::HttpResponsePtr &)> &&callback)
{
    auto json = req->getJsonObject();
    if (!json || !(*json)["current_password"].isString() || !(*json)["new_password"].isString())
    {
        callback(db::errorResponse(
            drogon::k400BadRequest,
            "JSON body with 'current_password' and 'new_password' is required"));
        return;
    }

    try
    {
        const int userId = req->session()->get<int>("user_id");
        drogon::HttpStatusCode code{};
        std::string err;
        if (!updatePasswordForUser(
                userId,
                (*json)["current_password"].asString(),
                (*json)["new_password"].asString(),
                code,
                err))
        {
            callback(db::errorResponse(code, err));
            return;
        }

        req->session()->changeSessionIdToClient();
        Json::Value body;
        body["message"] = "Password updated";
        callback(db::jsonResponse(drogon::k200OK, body));
    }
    catch (const drogon::orm::DrogonDbException &e)
    {
        LOG_ERROR << "API password change DB error: " << e.base().what();
        callback(db::errorResponse(drogon::k500InternalServerError, "Unable to process request"));
    }
}
