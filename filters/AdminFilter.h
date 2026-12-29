#pragma once

#include <drogon/HttpFilter.h>

/**
 * @brief Route filter that requires an authenticated session with role == "admin".
 */
class AdminFilter : public drogon::HttpFilter<AdminFilter>
{
  public:
    AdminFilter() = default;

    void doFilter(const drogon::HttpRequestPtr &req,
                  drogon::FilterCallback &&fcb,
                  drogon::FilterChainCallback &&fccb) override;
};
