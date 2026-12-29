#include "DrogonController.h"
#include "db/Database.h"

void DrogonController::homePage(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
    drogon::HttpViewData data;
    db::populateLayoutData(data, req, "Home");
    callback(drogon::HttpResponse::newHttpViewResponse("HomePage", data));
}

void DrogonController::dashboard(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
    drogon::HttpViewData data;
    db::populateLayoutData(data, req, "Dashboard");
    callback(drogon::HttpResponse::newHttpViewResponse("Dashboard", data));
}
