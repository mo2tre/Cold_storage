#pragma once

#include <drogon/HttpRequest.h>

#include <cstdint>

#include "services/ServiceCommon.h"

namespace services
{
class BillingRateService
{
  public:
    // GET /billing/rates?product_id=X[&farmer_id=Y]
    static void current(const drogon::HttpRequestPtr& req, ResponseCb cb);
    // PUT /billing/rates
    static void set(const drogon::HttpRequestPtr& req, uint64_t userId, ResponseCb cb);
};
}  // namespace services
