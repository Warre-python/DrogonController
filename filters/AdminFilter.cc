#include "filters/AdminFilter.h"
#include "db/Database.h"

void AdminFilter::doFilter(const drogon::HttpRequestPtr &req,
                           drogon::FilterCallback &&fcb,
                           drogon::FilterChainCallback &&fccb)
{
    auto session = req->session();
    const bool isApi = req->path().rfind("/api/", 0) == 0;

    if (!session || !session->find("user_id"))
    {
        if (isApi)
        {
            fcb(db::errorResponse(drogon::k401Unauthorized, "Authentication required"));
        }
        else
        {
            fcb(drogon::HttpResponse::newRedirectionResponse("/auth/login?error=Please+sign+in+as+admin"));
        }
        return;
    }

    if (!session->find("role") || session->get<std::string>("role") != "admin")
    {
        if (isApi)
        {
            fcb(db::errorResponse(drogon::k403Forbidden, "Admin privileges required"));
        }
        else
        {
            fcb(drogon::HttpResponse::newRedirectionResponse("/?error=Admin+privileges+required"));
        }
        return;
    }

    fccb();
}
