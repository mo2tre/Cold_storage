#pragma once

#include <json/json.h>

#include <cstdint>
#include <functional>
#include <optional>

#include "dto/BillingRateDto.h"
#include "repositories/RepoError.h"

namespace repositories
{
class BillingRateRepository
{
  public:
    // Rate in force now for a product (farmerId 0) or for a product and farmer (farmerId > 0).
    static void current(uint64_t productId, uint64_t farmerId, std::function<void(std::optional<Json::Value>)> onOk,
                        ErrorCb onErr);
    // Adds a new rate row, effective now. Old rows stay untouched.
    static void set(const dto::BillingRateInput& in, uint64_t userId, std::function<void(Json::Value)> onOk,
                    ErrorCb onErr);
};
}  // namespace repositories
