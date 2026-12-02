#include "controllers/EntryController.h"

#include <drogon/drogon.h>

#include "services/AuthService.h"
#include "services/EntryService.h"
#include "utils/ApiResponse.h"

namespace controllers
{
namespace
{
using Callback = std::function<void(const drogon::HttpResponsePtr&)>;
}

void registerEntryRoutes()
{
    // Reading entries uses inventory.read; receiving needs entries.write.
    drogon::app().registerHandler(
        "/api/v1/entries",
        [](const drogon::HttpRequestPtr& req, Callback&& callback) {
            Callback cb = std::move(callback);
            if (req->method() == drogon::Post)
            {
                services::AuthService::authorize(
                    req, "entries.write",
                    [req, cb](const services::AuthUser& u) { services::EntryService::create(req, u.id, cb); }, cb);
            }
            else
            {
                services::AuthService::authorize(
                    req, "inventory.read",
                    [req, cb](const services::AuthUser&) { services::EntryService::list(req, cb); }, cb);
            }
        },
        {drogon::Get, drogon::Post});

    drogon::app().registerHandler(
        "/api/v1/entries/{id}",
        [](const drogon::HttpRequestPtr& req, Callback&& callback, std::string id) {
            Callback cb = std::move(callback);
            uint64_t entryId = 0;
            if (!services::common::parseId(id, entryId))
            {
                cb(api::badRequest("Entry id must be a positive integer"));
                return;
            }
            services::AuthService::authorize(
                req, "inventory.read",
                [cb, entryId](const services::AuthUser&) { services::EntryService::getById(entryId, cb); }, cb);
        },
        {drogon::Get});
}
}  // namespace controllers
