#include "db/Database.h"

#include <cstdlib>
#include <drogon/utils/Utilities.h>
#include <iostream>

namespace db
{
void initSchema()
{
    auto db = client();

    db->execSqlSync("PRAGMA foreign_keys = ON;");

    db->execSqlSync(
        "CREATE TABLE IF NOT EXISTS users ("
        "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  username TEXT UNIQUE NOT NULL,"
        "  salt TEXT NOT NULL,"
        "  password_hash TEXT NOT NULL,"
        "  role TEXT NOT NULL DEFAULT 'user',"
        "  is_blocked INTEGER NOT NULL DEFAULT 0,"
        "  created_at DATETIME DEFAULT CURRENT_TIMESTAMP"
        ");");


    db->execSqlSync(
        "CREATE TABLE IF NOT EXISTS servers ("
        "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  uuid TEXT NOT NULL UNIQUE,"
        "  name TEXT NOT NULL,"
        "  software TEXT NOT NULL,"
        "  version TEXT NOT NULL,"
        "  port INTEGER NOT NULL DEFAULT 25565,"
        "  max_ram TEXT NOT NULL DEFAULT '2G',"
        "  eula_accepted INTEGER NOT NULL DEFAULT 0,"
        "  status TEXT NOT NULL DEFAULT 'creating',"
        "  created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP"
        ");");
   

}

void populateLayoutData(drogon::HttpViewData &data,
                        const drogon::HttpRequestPtr &req,
                        const std::string &title)
{
    data.insert("title", title);
    data.insert("error", req->getParameter("error"));
    data.insert("success", req->getParameter("success"));
    data.insert("csrfToken", getOrCreateCsrfToken(req));

    auto session = req->session();
    const bool loggedIn = session && session->find("user_id");
    data.insert("loggedIn", loggedIn);

    if (loggedIn)
    {
        const int userId = session->get<int>("user_id");
        const std::string username = session->get<std::string>("username");
        const std::string role = session->find("role") ? session->get<std::string>("role") : "user";
        data.insert("userId", userId);
        data.insert("username", username);
        data.insert("role", role);
        data.insert("isAdmin", role == "admin");
    }
    else
    {
        data.insert("userId", 0);
        data.insert("username", std::string(""));
        data.insert("role", std::string(""));
        data.insert("isAdmin", false);
        data.insert("cartCount", 0);
    }
}

std::string getOrCreateCsrfToken(const drogon::HttpRequestPtr &req)
{
    auto session = req->session();
    if (!session)
    {
        return "";
    }
    if (!session->find("csrf_token"))
    {
        session->insert("csrf_token", drogon::utils::getUuid() + drogon::utils::getUuid());
    }
    return session->get<std::string>("csrf_token");
}

bool verifyCsrf(const drogon::HttpRequestPtr &req)
{
    return verifyCsrf(req, req->getParameter("_csrf"));
}

bool verifyCsrf(const drogon::HttpRequestPtr &req, const std::string &providedToken)
{
    auto session = req->session();
    if (!session || !session->find("csrf_token"))
    {
        std::cout << "[CSRF] Verification failed: no session csrf_token" << std::endl;
        return false;
    }
    const std::string expected = session->get<std::string>("csrf_token");
    const std::string &provided = providedToken;
    if (expected.empty() || expected.size() != provided.size())
    {
        std::cout << "[CSRF] Verification failed: token length mismatch (expected="
                  << expected.size() << ", provided=" << provided.size() << ")" << std::endl;
        return false;
    }
    // Constant-time comparison to prevent timing side-channels
    unsigned char diff = 0;
    for (size_t i = 0; i < expected.size(); ++i)
    {
        diff |= static_cast<unsigned char>(expected[i] ^ provided[i]);
    }
    std::cout << "[CSRF] Token verified: " << (diff == 0 ? "OK" : "MISMATCH") << std::endl;
    return diff == 0;
}
} // namespace db
