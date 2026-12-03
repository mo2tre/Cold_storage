#include "services/OperationsService.h"

#include <drogon/drogon.h>

#include "dto/OperationsDto.h"
#include "repositories/OperationsRepository.h"
#include "utils/ApiResponse.h"

namespace services
{
namespace
{
// Business rule errors -> 422, duplicates -> 409, anything else logged and hidden.
repositories::ErrorCb opsErrorHandler(ResponseCb cb, const std::string& duplicateMessage)
{
    return [cb, duplicateMessage](const repositories::RepoError& err) {
        if (err.business)
        {
            cb(api::validationError(err.userMessage));
            return;
        }
        if (err.duplicate)
        {
            cb(api::conflict(duplicateMessage));
            return;
        }
        LOG_ERROR << "Database error: " << err.message;
        cb(api::internalError());
    };
}

uint64_t limitParam(const drogon::HttpRequestPtr& req, bool& ok)
{
    ok = true;
    auto v = common::parseUInt(req->getParameter("limit"), 30);
    if (!v || *v < 1 || *v > 365)
    {
        ok = false;
        return 0;
    }
    return *v;
}
}  // namespace

void OperationsService::addTemperature(const drogon::HttpRequestPtr& req, uint64_t userId, ResponseCb cb)
{
    auto body = req->getJsonObject();
    if (!body)
    {
        cb(api::badRequest("Request body must be valid JSON"));
        return;
    }
    dto::TemperatureInput in;
    Json::Value details = dto::parseTemperatureInput(*body, in);
    if (!details.empty())
    {
        cb(api::validationError("Invalid temperature reading", details));
        return;
    }
    repositories::OperationsRepository::addTemperature(
        in, userId, [cb](Json::Value data) { cb(api::created(data, "Temperature recorded")); },
        opsErrorHandler(cb, "A temperature reading already exists for this room today"));
}

void OperationsService::listTemperatures(const drogon::HttpRequestPtr& req, uint64_t roomId, ResponseCb cb)
{
    bool ok = false;
    const uint64_t limit = limitParam(req, ok);
    if (!ok)
    {
        cb(api::badRequest("limit must be between 1 and 365"));
        return;
    }
    repositories::OperationsRepository::listTemperatures(
        roomId, limit, [cb](Json::Value data) { cb(api::ok(data)); }, opsErrorHandler(cb, ""));
}

void OperationsService::addInspection(const drogon::HttpRequestPtr& req, uint64_t userId, ResponseCb cb)
{
    auto body = req->getJsonObject();
    if (!body)
    {
        cb(api::badRequest("Request body must be valid JSON"));
        return;
    }
    dto::InspectionInput in;
    Json::Value details = dto::parseInspectionInput(*body, in);
    if (!details.empty())
    {
        cb(api::validationError("Invalid inspection", details));
        return;
    }
    repositories::OperationsRepository::addInspection(
        in, userId, [cb](Json::Value data) { cb(api::created(data, "Inspection recorded")); },
        opsErrorHandler(cb, ""));
}

void OperationsService::listInspections(const drogon::HttpRequestPtr& req, uint64_t roomId, ResponseCb cb)
{
    bool ok = false;
    const uint64_t limit = limitParam(req, ok);
    if (!ok)
    {
        cb(api::badRequest("limit must be between 1 and 365"));
        return;
    }
    repositories::OperationsRepository::listInspections(
        roomId, limit, [cb](Json::Value data) { cb(api::ok(data)); }, opsErrorHandler(cb, ""));
}

void OperationsService::storageAlerts(uint64_t roomId, ResponseCb cb)
{
    repositories::OperationsRepository::storageAlerts(
        roomId, [cb](Json::Value data) { cb(api::ok(data)); }, opsErrorHandler(cb, ""));
}

void OperationsService::openCase(const drogon::HttpRequestPtr& req, uint64_t userId, ResponseCb cb)
{
    auto body = req->getJsonObject();
    if (!body)
    {
        cb(api::badRequest("Request body must be valid JSON"));
        return;
    }
    dto::DamagedCaseInput in;
    Json::Value details = dto::parseDamagedCaseInput(*body, in);
    if (!details.empty())
    {
        cb(api::validationError("Invalid damaged-stock case", details));
        return;
    }
    repositories::OperationsRepository::openCase(
        in, userId, [cb](Json::Value data) { cb(api::created(data, "Damaged-stock case opened")); },
        opsErrorHandler(cb, ""));
}

void OperationsService::listCases(const drogon::HttpRequestPtr& req, ResponseCb cb)
{
    const std::string status = req->getParameter("status");
    if (!status.empty() && status != "open" && status != "all")
    {
        cb(api::badRequest("status must be open or all"));
        return;
    }
    repositories::OperationsRepository::listCases(
        status != "all", [cb](Json::Value data) { cb(api::ok(data)); }, opsErrorHandler(cb, ""));
}

void OperationsService::getCase(uint64_t caseId, ResponseCb cb)
{
    repositories::OperationsRepository::getCase(
        caseId,
        [cb](std::optional<Json::Value> c) {
            if (!c)
                cb(api::notFound("Damaged-stock case not found"));
            else
                cb(api::ok(*c));
        },
        opsErrorHandler(cb, ""));
}

void OperationsService::disposition(uint64_t caseId, const drogon::HttpRequestPtr& req, uint64_t userId, ResponseCb cb)
{
    auto body = req->getJsonObject();
    if (!body)
    {
        cb(api::badRequest("Request body must be valid JSON"));
        return;
    }
    dto::DispositionInput in;
    Json::Value details = dto::parseDispositionInput(*body, in);
    if (!details.empty())
    {
        cb(api::validationError("Invalid disposition", details));
        return;
    }
    repositories::OperationsRepository::disposition(
        caseId, in, userId, [cb](Json::Value data) { cb(api::created(data, "Case closed: goods released")); },
        opsErrorHandler(cb, ""));
}

void OperationsService::setQuarantine(uint64_t roomId, const drogon::HttpRequestPtr& req, ResponseCb cb)
{
    auto body = req->getJsonObject();
    if (!body || !body->isObject() || !body->isMember("is_quarantine") || !(*body)["is_quarantine"].isBool())
    {
        cb(api::badRequest("Body must be {\"is_quarantine\": true or false}"));
        return;
    }
    repositories::OperationsRepository::setQuarantine(
        roomId, (*body)["is_quarantine"].asBool(),
        [cb](Json::Value data) { cb(api::ok(data, "Quarantine status updated")); }, opsErrorHandler(cb, ""));
}
}  // namespace services
