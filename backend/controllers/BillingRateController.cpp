#include "controllers/BillingRateController.h"

#include <drogon/drogon.h>

#include <functional>

#include "services/AuthService.h"
#include "services/BillingRateService.h"
#include "utils/ApiResponse.h"

namespace controllers
{
namespace
{
using Callback = std::function<void(const drogon::HttpResponsePtr&)>;
}

void registerBillingRateRoutes()
{
    drogon::app().registerHandler(
        "/api/v1/billing/rates",
        [](const drogon::HttpRequestPtr& req, Callback&& callback) {
            Callback cb = std::move(callback);
            if (req->method() == drogon::Put)
            {
                services::AuthService::authorize(
                    req, "config.manage",
                    [req, cb](const services::AuthUser& u) { services::BillingRateService::set(req, u.id, cb); }, cb);
            }
            else
            {
                services::AuthService::authorize(
                    req, "config.manage",
                    [req, cb](const services::AuthUser&) { services::BillingRateService::current(req, cb); }, cb);
            }
        },
        {drogon::Get, drogon::Put});
}
}  // namespace controllers
