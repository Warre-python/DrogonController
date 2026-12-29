#pragma once

#include <drogon/HttpFilter.h>

/**
 * @brief Route filter that requires an authenticated user session.
 */
class AuthFilter : public drogon::HttpFilter<AuthFilter>
{
  public:
    AuthFilter() = default;

    void doFilter(const drogon::HttpRequestPtr &req,
                  drogon::FilterCallback &&fcb,
                  drogon::FilterChainCallback &&fccb) override;
};
