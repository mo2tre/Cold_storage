#include "services/ExitService.h"

#include <drogon/drogon.h>

#include "dto/ExitDto.h"
#include "repositories/ExitRepository.h"
#include "utils/ApiResponse.h"

namespace services
{
namespace
{
using repositories::RepoError;

repositories::ErrorCb exitErrorHandler(ResponseCb cb)
{
    return [cb](const RepoError& err) {
        if (err.business)
        {
            cb(api::validationError(err.userMessage));
            return;
        }
        if (err.duplicate)
        {
            cb(api::conflict("Duplicate exit"));
            return;
        }
        LOG_ERROR << "Database error: " << err.message;
        cb(api::internalError());
    };
}
}  // namespace

void ExitService::create(const drogon::HttpRequestPtr& req, uint64_t userId, ResponseCb cb)
{
    auto body = req->getJsonObject();
    if (!body)
    {
        cb(api::badRequest("Request body must be valid JSON"));
        return;
    }
    dto::ExitInput input;
    Json::Value details = dto::parseExitInput(*body, input);
    if (!details.empty())
    {
        cb(api::validationError("Invalid exit data", details));
        return;
    }
    repositories::ExitRepository::create(
        input, userId, [cb](Json::Value summary) { cb(api::created(summary, "Exit recorded")); },
        exitErrorHandler(cb));
}
}  // namespace services
