#include "db/Database.h"

#include <cstdlib>
#include <drogon/utils/Utilities.h>
#include <iostream>

namespace db
{
namespace
{
void ensureColumn(const drogon::orm::DbClientPtr &db,
                  const std::string &table,
                  const std::string &column,
                  const std::string &definition)
{
    auto rows = db->execSqlSync("PRAGMA table_info(" + table + ");");
    for (const auto &row : rows)
    {
        if (row["name"].as<std::string>() == column)
        {
            return;
        }
    }
    db->execSqlSync("ALTER TABLE " + table + " ADD COLUMN " + column + " " + definition + ";");
}
} // namespace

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
        "  owner_id INTEGER,"
        "  name TEXT NOT NULL,"
        "  software TEXT NOT NULL,"
        "  version TEXT NOT NULL,"
        "  port INTEGER NOT NULL DEFAULT 25565,"
        "  max_ram TEXT NOT NULL DEFAULT '2G',"
        "  eula_accepted INTEGER NOT NULL DEFAULT 0,"
        "  jar_name TEXT NOT NULL DEFAULT 'server.jar',"
        "  status TEXT NOT NULL DEFAULT 'creating',"
        "  error_message TEXT NOT NULL DEFAULT '',"
        "  created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,"
        "  FOREIGN KEY(owner_id) REFERENCES users(id) ON DELETE SET NULL"
        ");");

    // Additive migrations for pre-existing databases created before these columns existed.
    ensureColumn(db, "servers", "owner_id", "INTEGER");
    ensureColumn(db, "servers", "jar_name", "TEXT NOT NULL DEFAULT 'server.jar'");
    ensureColumn(db, "servers", "error_message", "TEXT NOT NULL DEFAULT ''");
}

bool isPortInUse(int port)
{
    auto res = client()->execSqlSync("SELECT 1 FROM servers WHERE port = ? LIMIT 1;", port);
    return !res.empty();
}

void insertServer(const ServerRecord &server)
{
    if (server.ownerId > 0)
    {
        client()->execSqlSync(
            "INSERT INTO servers (uuid, owner_id, name, software, version, port, max_ram, eula_accepted, jar_name, status, error_message) "
            "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?);",
            server.uuid,
            server.ownerId,
            server.name,
            server.software,
            server.version,
            server.port,
            server.maxRam,
            server.eulaAccepted ? 1 : 0,
            server.jarName,
            server.status,
            server.errorMessage);
    }
    else
    {
        client()->execSqlSync(
            "INSERT INTO servers (uuid, name, software, version, port, max_ram, eula_accepted, jar_name, status, error_message) "
            "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?);",
            server.uuid,
            server.name,
            server.software,
            server.version,
            server.port,
            server.maxRam,
            server.eulaAccepted ? 1 : 0,
            server.jarName,
            server.status,
            server.errorMessage);
    }
}

void updateServerStatus(const std::string &uuid,
                        const std::string &status,
                        const std::string &jarName,
                        const std::string &errorMessage)
{
    if (!jarName.empty())
    {
        client()->execSqlSync(
            "UPDATE servers SET status = ?, jar_name = ?, error_message = ? WHERE uuid = ?;",
            status,
            jarName,
            errorMessage,
            uuid);
    }
    else
    {
        client()->execSqlSync(
            "UPDATE servers SET status = ?, error_message = ? WHERE uuid = ?;",
            status,
            errorMessage,
            uuid);
    }
}

std::vector<ServerRecord> listServers()
{
    std::vector<ServerRecord> out;
    auto rows = client()->execSqlSync(
        "SELECT id, uuid, COALESCE(owner_id, 0) AS owner_id, name, software, version, port, "
        "       max_ram, eula_accepted, COALESCE(jar_name, 'server.jar') AS jar_name, "
        "       status, COALESCE(error_message, '') AS error_message, created_at "
        "FROM servers ORDER BY id DESC;");
    out.reserve(rows.size());
    for (const auto &row : rows)
    {
        ServerRecord rec;
        rec.id = row["id"].as<int>();
        rec.uuid = row["uuid"].as<std::string>();
        rec.ownerId = row["owner_id"].as<int>();
        rec.name = row["name"].as<std::string>();
        rec.software = row["software"].as<std::string>();
        rec.version = row["version"].as<std::string>();
        rec.port = row["port"].as<int>();
        rec.maxRam = row["max_ram"].as<std::string>();
        rec.eulaAccepted = row["eula_accepted"].as<int>() != 0;
        rec.jarName = row["jar_name"].as<std::string>();
        rec.status = row["status"].as<std::string>();
        rec.errorMessage = row["error_message"].as<std::string>();
        rec.createdAt = row["created_at"].as<std::string>();
        out.push_back(std::move(rec));
    }
    return out;
}

std::vector<ServerRecord> getServersByUserId(int userId)
{
    std::vector<ServerRecord> out;
    auto rows = client()->execSqlSync(
        "SELECT id, uuid, COALESCE(owner_id, 0) AS owner_id, name, software, version, port, "
        "       max_ram, eula_accepted, COALESCE(jar_name, 'server.jar') AS jar_name, "
        "       status, COALESCE(error_message, '') AS error_message, created_at "
        "FROM servers WHERE owner_id = ? ORDER BY id DESC;",
        userId);
    out.reserve(rows.size());
    for (const auto &row : rows)
    {
        ServerRecord rec;
        rec.id = row["id"].as<int>();
        rec.uuid = row["uuid"].as<std::string>();
        rec.ownerId = row["owner_id"].as<int>();
        rec.name = row["name"].as<std::string>();
        rec.software = row["software"].as<std::string>();
        rec.version = row["version"].as<std::string>();
        rec.port = row["port"].as<int>();
        rec.maxRam = row["max_ram"].as<std::string>();
        rec.eulaAccepted = row["eula_accepted"].as<int>() != 0;
        rec.jarName = row["jar_name"].as<std::string>();
        rec.status = row["status"].as<std::string>();
        rec.errorMessage = row["error_message"].as<std::string>();
        rec.createdAt = row["created_at"].as<std::string>();
        out.push_back(std::move(rec));
    }
    return out;
}

std::optional<ServerRecord> getServerByUuid(const std::string& uuid)
{
    auto rows = client()->execSqlSync(
        "SELECT id, uuid, COALESCE(owner_id, 0) AS owner_id, name, software, version, port, "
        "       max_ram, eula_accepted, COALESCE(jar_name, 'server.jar') AS jar_name, "
        "       status, COALESCE(error_message, '') AS error_message, created_at "
        "FROM servers WHERE uuid = ?;",
        uuid);
    if (rows.empty())
    {
        return std::nullopt;
    }
    const auto &row = rows[0];
    ServerRecord rec;
    rec.id = row["id"].as<int>();
    rec.uuid = row["uuid"].as<std::string>();
    rec.ownerId = row["owner_id"].as<int>();
    rec.name = row["name"].as<std::string>();
    rec.software = row["software"].as<std::string>();
    rec.version = row["version"].as<std::string>();
    rec.port = row["port"].as<int>();
    rec.maxRam = row["max_ram"].as<std::string>();
    rec.eulaAccepted = row["eula_accepted"].as<int>() != 0;
    rec.jarName = row["jar_name"].as<std::string>();
    rec.status = row["status"].as<std::string>();
    rec.errorMessage = row["error_message"].as<std::string>();
    rec.createdAt = row["created_at"].as<std::string>();
    return std::make_optional(std::move(rec));
}

void deleteServerByUuid(const std::string& uuid)
{
	client()->execSqlSync("DELETE FROM servers WHERE uuid = ?;", uuid);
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
