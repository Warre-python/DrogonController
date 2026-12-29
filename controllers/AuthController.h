#pragma once

#include <drogon/HttpController.h>

/**
 * @brief Handles authentication pages (/login, /register, /logout) and JSON endpoints (/api/auth/*).
 */
class AuthController : public drogon::HttpController<AuthController>
{
  public:
    METHOD_LIST_BEGIN
    // Page routes
    ADD_METHOD_TO(AuthController::loginPage, "auth/login", drogon::Get);
    ADD_METHOD_TO(AuthController::loginForm, "auth/login", drogon::Post);
    ADD_METHOD_TO(AuthController::registerPage, "auth/register", drogon::Get);
    ADD_METHOD_TO(AuthController::registerForm, "auth/register", drogon::Post);
    ADD_METHOD_TO(AuthController::logoutForm, "auth/logout", drogon::Post);
    ADD_METHOD_TO(AuthController::accountPage, "auth/account", drogon::Get, "AuthFilter");
    ADD_METHOD_TO(AuthController::changePasswordForm, "auth/account/password", drogon::Post, "AuthFilter");

    // JSON API routes
    ADD_METHOD_TO(AuthController::registerUser, "/api/auth/register", drogon::Post);
    ADD_METHOD_TO(AuthController::login, "/api/auth/login", drogon::Post);
    ADD_METHOD_TO(AuthController::logout, "/api/auth/logout", drogon::Post);
    ADD_METHOD_TO(AuthController::me, "/api/auth/me", drogon::Get);
    ADD_METHOD_TO(AuthController::changePassword, "/api/auth/password", drogon::Post, "AuthFilter");
    METHOD_LIST_END

    void loginPage(const drogon::HttpRequestPtr &req,
                   std::function<void(const drogon::HttpResponsePtr &)> &&callback);
    void loginForm(const drogon::HttpRequestPtr &req,
                   std::function<void(const drogon::HttpResponsePtr &)> &&callback);
    void registerPage(const drogon::HttpRequestPtr &req,
                      std::function<void(const drogon::HttpResponsePtr &)> &&callback);
    void registerForm(const drogon::HttpRequestPtr &req,
                      std::function<void(const drogon::HttpResponsePtr &)> &&callback);
    void logoutForm(const drogon::HttpRequestPtr &req,
                    std::function<void(const drogon::HttpResponsePtr &)> &&callback);
    void accountPage(const drogon::HttpRequestPtr &req,
                     std::function<void(const drogon::HttpResponsePtr &)> &&callback);
    void changePasswordForm(const drogon::HttpRequestPtr &req,
                            std::function<void(const drogon::HttpResponsePtr &)> &&callback);

    void registerUser(const drogon::HttpRequestPtr &req,
                      std::function<void(const drogon::HttpResponsePtr &)> &&callback);
    void login(const drogon::HttpRequestPtr &req,
               std::function<void(const drogon::HttpResponsePtr &)> &&callback);
    void logout(const drogon::HttpRequestPtr &req,
                std::function<void(const drogon::HttpResponsePtr &)> &&callback);
    void me(const drogon::HttpRequestPtr &req,
            std::function<void(const drogon::HttpResponsePtr &)> &&callback);
    void changePassword(const drogon::HttpRequestPtr &req,
                        std::function<void(const drogon::HttpResponsePtr &)> &&callback);
};
