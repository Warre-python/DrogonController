#include "filters/AuthFilter.h"
#include "db/Database.h"

void AuthFilter::doFilter(const drogon::HttpRequestPtr &req,
                          drogon::FilterCallback &&fcb,
                          drogon::FilterChainCallback &&fccb)
{
    auto session = req->session();
    if (session && session->find("user_id"))
    {
        fccb();
        return;
    }

    if (req->path().rfind("/api/", 0) == 0)
    {
        fcb(db::errorResponse(drogon::k401Unauthorized, "Authentication required"));
        return;
    }

    fcb(drogon::HttpResponse::newRedirectionResponse("/auth/login?error=Please+sign+in+first"));
}
