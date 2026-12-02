#include "controllers/ExitController.h"

#include <drogon/drogon.h>

#include <functional>

#include "services/AuthService.h"
#include "services/ExitService.h"
#include "utils/ApiResponse.h"

namespace controllers
{
namespace
{
using Callback = std::function<void(const drogon::HttpResponsePtr&)>;
}

void registerExitRoutes()
{
    drogon::app().registerHandler(
        "/api/v1/exits",
        [](const drogon::HttpRequestPtr& req, Callback&& callback) {
            Callback cb = std::move(callback);
            services::AuthService::authorize(
                req, "exits.write",
                [req, cb](const services::AuthUser& u) { services::ExitService::create(req, u.id, cb); }, cb);
        },
        {drogon::Post});
}
}  // namespace controllers
