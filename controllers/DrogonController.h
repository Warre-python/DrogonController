#pragma once

#include <drogon/HttpController.h>

class DrogonController : public drogon::HttpController<DrogonController>
{
public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(DrogonController::homePage, "/", drogon::Get);
    ADD_METHOD_TO(DrogonController::dashboard, "/dashboard", drogon::Get);
    ADD_METHOD_TO(DrogonController::createServerPage, "/dashboard/create_server", drogon::Get, "AuthFilter");
    ADD_METHOD_TO(DrogonController::createServerForm, "/dashboard/create_server", drogon::Post, "AuthFilter");
    ADD_METHOD_TO(DrogonController::serverPage, "/dashboard/server/{uuid}", drogon::Get, "AuthFilter");
    METHOD_LIST_END

    void homePage(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback);
    void dashboard(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback);
    void createServerPage(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback);
    void createServerForm(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback);
    void serverPage(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback);
};
