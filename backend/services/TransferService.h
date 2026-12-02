#pragma once

#include <drogon/HttpRequest.h>

#include <cstdint>

#include "services/ServiceCommon.h"

namespace services
{
class TransferService
{
  public:
    // userId is the logged-in user (recorded as created_by on each movement).
    static void create(const drogon::HttpRequestPtr& req, uint64_t userId, ResponseCb cb);
};
}  // namespace services
