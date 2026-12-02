#include "services/BillingRateService.h"

#include <drogon/drogon.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <optional>

#include "dto/BillingRateDto.h"
#include "repositories/BillingRateRepository.h"
#include "utils/ApiResponse.h"

namespace services
{
namespace
{
repositories::ErrorCb rateErrorHandler(ResponseCb cb)
{
    return [cb](const repositories::RepoError& err) {
        if (err.business)
        {
            cb(api::validationError(err.userMessage));
            return;
        }
        LOG_ERROR << "Database error: " << err.message;
        cb(api::internalError());
    };
}

// Positive integer from a query string; nullopt when present but invalid.
std::optional<uint64_t> parsePositive(const std::string& s)
{
    if (s.empty() || s.size() > 18 || !std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isdigit(c) != 0; }))
        return std::nullopt;
    const uint64_t v = std::strtoull(s.c_str(), nullptr, 10);
    if (v == 0)
        return std::nullopt;
    return v;
}
}  // namespace

void BillingRateService::current(const drogon::HttpRequestPtr& req, ResponseCb cb)
{
    auto product = parsePositive(req->getParameter("product_id"));
    if (!product)
    {
        cb(api::badRequest("product_id is required and must be a positive integer"));
        return;
    }
    uint64_t farmer = 0;
    const std::string f = req->getParameter("farmer_id");
    if (!f.empty())
    {
        auto parsed = parsePositive(f);
        if (!parsed)
        {
            cb(api::badRequest("farmer_id must be a positive integer"));
            return;
        }
        farmer = *parsed;
    }
    repositories::BillingRateRepository::current(
        *product, farmer,
        [cb](std::optional<Json::Value> rate) {
            if (!rate)
                cb(api::notFound("No billing rate set for this product (or farmer)"));
            else
                cb(api::ok(*rate));
        },
        rateErrorHandler(cb));
}

void BillingRateService::set(const drogon::HttpRequestPtr& req, uint64_t userId, ResponseCb cb)
{
    auto body = req->getJsonObject();
    if (!body)
    {
        cb(api::badRequest("Request body must be valid JSON"));
        return;
    }
    dto::BillingRateInput input;
    Json::Value details = dto::parseBillingRateInput(*body, input);
    if (!details.empty())
    {
        cb(api::validationError("Invalid billing rate", details));
        return;
    }
    repositories::BillingRateRepository::set(
        input, userId, [cb](Json::Value rate) { cb(api::ok(rate, "Billing rate updated")); }, rateErrorHandler(cb));
}
}  // namespace services
