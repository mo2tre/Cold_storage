#include "services/EntryService.h"

#include <drogon/drogon.h>

#include "dto/EntryDto.h"
#include "repositories/EntryRepository.h"

namespace services
{
namespace
{
using repositories::EntryRepository;
using repositories::RepoError;

repositories::ErrorCb entryErrorHandler(ResponseCb cb)
{
    return [cb](const RepoError& err) {
        if (err.business)
        {
            cb(api::validationError(err.userMessage));
            return;
        }
        if (err.duplicate)
        {
            cb(api::conflict("Duplicate entry reference"));
            return;
        }
        LOG_ERROR << "Database error: " << err.message;
        cb(api::internalError());
    };
}
}  // namespace

void EntryService::list(const drogon::HttpRequestPtr& req, ResponseCb cb)
{
    common::ListParams p;
    if (!common::parseListParams(req, cb, p))
        return;
    EntryRepository::list(
        p.page, p.pageSize,
        [cb, p](Json::Value items, uint64_t total) { cb(api::ok(common::pageJson(items, p.page, p.pageSize, total))); },
        entryErrorHandler(cb));
}

void EntryService::getById(uint64_t id, ResponseCb cb)
{
    EntryRepository::findById(
        id,
        [cb](std::optional<Json::Value> entry) {
            if (!entry)
                cb(api::notFound("Entry not found"));
            else
                cb(api::ok(*entry));
        },
        entryErrorHandler(cb));
}

void EntryService::create(const drogon::HttpRequestPtr& req, uint64_t userId, ResponseCb cb)
{
    auto body = req->getJsonObject();
    if (!body)
    {
        cb(api::badRequest("Request body must be valid JSON"));
        return;
    }
    dto::EntryInput input;
    Json::Value details = dto::parseEntryInput(*body, input);
    if (!details.empty())
    {
        cb(api::validationError("Invalid entry data", details));
        return;
    }
    EntryRepository::create(
        input, userId, [cb](Json::Value entry) { cb(api::created(entry, "Entry recorded")); },
        entryErrorHandler(cb));
}
}  // namespace services
