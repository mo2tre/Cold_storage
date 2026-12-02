#include "services/TransferService.h"

#include <drogon/drogon.h>

#include "dto/TransferDto.h"
#include "repositories/TransferRepository.h"
#include "utils/ApiResponse.h"

namespace services
{
namespace
{
using repositories::RepoError;

repositories::ErrorCb transferErrorHandler(ResponseCb cb)
{
    return [cb](const RepoError& err) {
        if (err.business)
        {
            cb(api::validationError(err.userMessage));
            return;
        }
        if (err.duplicate)
        {
            cb(api::conflict("Duplicate transfer"));
            return;
        }
        LOG_ERROR << "Database error: " << err.message;
        cb(api::internalError());
    };
}
}  // namespace

void TransferService::create(const drogon::HttpRequestPtr& req, uint64_t userId, ResponseCb cb)
{
    auto body = req->getJsonObject();
    if (!body)
    {
        cb(api::badRequest("Request body must be valid JSON"));
        return;
    }
    dto::TransferInput input;
    Json::Value details = dto::parseTransferInput(*body, input);
    if (!details.empty())
    {
        cb(api::validationError("Invalid transfer data", details));
        return;
    }
    repositories::TransferRepository::create(
        input, userId, [cb](Json::Value summary) { cb(api::created(summary, "Transfer recorded")); },
        transferErrorHandler(cb));
}
}  // namespace services
