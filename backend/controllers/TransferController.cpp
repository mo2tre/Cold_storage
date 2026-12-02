#include "controllers/TransferController.h"

#include <drogon/drogon.h>

#include <functional>

#include "services/AuthService.h"
#include "services/TransferService.h"
#include "utils/ApiResponse.h"

namespace controllers
{
namespace
{
using Callback = std::function<void(const drogon::HttpResponsePtr&)>;
}

void registerTransferRoutes()
{
    drogon::app().registerHandler(
        "/api/v1/transfers",
        [](const drogon::HttpRequestPtr& req, Callback&& callback) {
            Callback cb = std::move(callback);
            services::AuthService::authorize(
                req, "transfers.write",
                [req, cb](const services::AuthUser& u) { services::TransferService::create(req, u.id, cb); }, cb);
        },
        {drogon::Post});
}
}  // namespace controllers
