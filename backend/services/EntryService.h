#pragma once

#include <drogon/HttpRequest.h>

#include <cstdint>

#include "services/ServiceCommon.h"

namespace services
{
class EntryService
{
  public:
    static void list(const drogon::HttpRequestPtr& req, ResponseCb cb);
    static void getById(uint64_t id, ResponseCb cb);
    // userId is the logged-in user (recorded as created_by on the entry and its movements).
    static void create(const drogon::HttpRequestPtr& req, uint64_t userId, ResponseCb cb);
};
}  // namespace services
