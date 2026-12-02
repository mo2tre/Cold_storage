#pragma once

#include <json/json.h>

#include <cstdint>
#include <string>

namespace dto
{
struct BillingRateInput
{
    uint64_t productId = 0;
    uint64_t farmerId = 0;  // 0 = default rate of the product
    int64_t milli = 0;      // rate in thousandths of the currency unit (2.000 -> 2000)
    std::string currency = "TND";
};

// Body of PUT /billing/rates. Returns an array of {field, message}; empty means valid.
Json::Value parseBillingRateInput(const Json::Value& body, BillingRateInput& out);
}  // namespace dto
