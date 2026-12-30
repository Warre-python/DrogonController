#pragma once

#include <drogon/HttpController.h>

class DrogonController : public drogon::HttpController<DrogonController>
{
public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(DrogonController::homePage, "/", drogon::Get);
    ADD_METHOD_TO(DrogonController::dashboard, "/dashboard", drogon::Get);
    ADD_METHOD_TO(DrogonController::dashboard, "/dashboard/create_server", drogon::Get);
    ADD_METHOD_TO(DrogonController::dashboard, "/dashboard/create_server", drogon::Post);
    METHOD_LIST_END

    void homePage(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback);
    void dashboard(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback);

    void createServerPage(const drogon::HttpRequestPtr& req,
        std::function<void(const drogon::HttpResponsePtr&)>&& callback);

    void createServerPost(const drogon::HttpRequestPtr& req,
        std::function<void(const drogon::HttpResponsePtr&)>&& callback);
    
};
