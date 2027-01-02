#pragma once

#include <drogon/HttpController.h>

class DrogonController : public drogon::HttpController<DrogonController>
{
public:
    METHOD_LIST_BEGIN

    ADD_METHOD_TO(DrogonController::homePage, "/", drogon::Get);
    ADD_METHOD_TO(DrogonController::dashboard, "/dashboard", drogon::Get, "AuthFilter");
    ADD_METHOD_TO(DrogonController::createServerPage, "/dashboard/create_server", drogon::Get, "AuthFilter");
    ADD_METHOD_TO(DrogonController::createServerForm, "/dashboard/create_server", drogon::Post, "AuthFilter");
    ADD_METHOD_TO(DrogonController::serverPage, "/dashboard/server/{uuid}", drogon::Get, "AuthFilter");

    ADD_METHOD_TO(DrogonController::startServer, "/dashboard/server/{uuid}/start", drogon::Post, "AuthFilter");
    ADD_METHOD_TO(DrogonController::stopServer, "/dashboard/server/{uuid}/stop", drogon::Post, "AuthFilter");
    ADD_METHOD_TO(DrogonController::restartServer, "/dashboard/server/{uuid}/restart", drogon::Post, "AuthFilter");

    ADD_METHOD_TO(DrogonController::consolePage, "/dashboard/server/{uuid}/console", drogon::Get, "AuthFilter");
    ADD_METHOD_TO(DrogonController::serverLogs, "/dashboard/server/{uuid}/logs", drogon::Get, "AuthFilter");
    ADD_METHOD_TO(DrogonController::sendServerCommand, "/dashboard/server/{uuid}/command", drogon::Post, "AuthFilter");

    ADD_METHOD_TO(DrogonController::settingsPage, "/dashboard/server/{uuid}/settings", drogon::Get, "AuthFilter");
    ADD_METHOD_TO(DrogonController::updateSettings, "/dashboard/server/{uuid}/update_settings", drogon::Post, "AuthFilter");
    ADD_METHOD_TO(DrogonController::deleteServer, "/dashboard/server/{uuid}/delete", drogon::Post, "AuthFilter");

    ADD_METHOD_TO(DrogonController::modrinthPage, "/dashboard/server/{uuid}/modrinth", drogon::Get, "AuthFilter");
    ADD_METHOD_TO(DrogonController::modrinthSearch, "/dashboard/server/{uuid}/modrinth/search", drogon::Post, "AuthFilter");
    ADD_METHOD_TO(DrogonController::modrinthInstall, "/dashboard/server/{uuid}/modrinth/install", drogon::Post, "AuthFilter");

    METHOD_LIST_END

    void homePage(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback);
    void dashboard(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback);
    void createServerPage(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback);
    void createServerForm(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback);
    void serverPage(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback, const std::string& uuid);

    void startServer(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback, const std::string& uuid);
    void stopServer(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback, const std::string& uuid);
    void restartServer(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback, const std::string& uuid);

    void consolePage(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback, const std::string& uuid);
    void serverLogs(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback, const std::string& uuid);
    void sendServerCommand(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback, const std::string& uuid);

	void settingsPage(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback, const std::string& uuid);
	void updateSettings(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback, const std::string& uuid);
	void deleteServer(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback, const std::string& uuid);

	void modrinthPage(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback, const std::string& uuid);
	void modrinthSearch(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback, const std::string& uuid);
	void modrinthInstall(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback, const std::string& uuid);






};
