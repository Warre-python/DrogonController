#include "DrogonController.h"
#include "db/Database.h"

void DrogonController::homePage(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
    drogon::HttpViewData data;
    db::populateLayoutData(data, req, "Home");
    callback(drogon::HttpResponse::newHttpViewResponse("HomePage", data));
}

void DrogonController::dashboard(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
    drogon::HttpViewData data;
    db::populateLayoutData(data, req, "Dashboar");
    callback(drogon::HttpResponse::newHttpViewResponse("DashboardPage", data));
}

void DrogonController::createServerPage(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {

    std::vector<std::string> softwareList = {
        "vanilla", "paper", "purpur", "fabric", "quilt", "forge", "neoforge"
    };

    // Ideally load this dynamically from your version fetcher/cache rather than hardcoding
    std::vector<std::string> versions = {
        "1.21.4", "1.21.3", "1.21.1", "1.20.4", "1.19.4", "1.18.2", "1.16.5"
    };


    drogon::HttpViewData data;
    db::populateLayoutData(data, req, "Create Server");
    data.insert("softwareList", softwareList);
    data.insert("versions", versions);
    callback(drogon::HttpResponse::newHttpViewResponse("CreateServerPage", data));
}

void DrogonController::createServerForm(const drogon::HttpRequestPtr& req, std::function<void(const drogon::HttpResponsePtr&)>&& callback) {

    if (!db::verifyCsrf(req))
    {
        callback(drogon::HttpResponse::newRedirectionResponse("/auth/login?error=Invalid+security+token"));
        return;
    }

    const std::string software = req->getParameter("software");
    const std::string version = req->getParameter("version");

    drogon::HttpViewData data;
    db::populateLayoutData(data, req, "Create Server");
    callback(drogon::HttpResponse::newHttpViewResponse("CreateServerPage", data));
}
