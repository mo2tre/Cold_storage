#pragma once

#include <json/json.h>

#include <cstdint>
#include <functional>
#include <string>

#include "repositories/RepoError.h"

namespace repositories
{
// Read-only reports. Periods are local days (UTC+1), both ends inclusive; from/to are validated YYYY-MM-DD by the service.
class ReportsRepository
{
  public:
    static void occupancy(std::function<void(Json::Value)> onOk, ErrorCb onErr);
    static void stockByProduct(std::function<void(Json::Value)> onOk, ErrorCb onErr);
    static void entries(const std::string& from, const std::string& to, std::function<void(Json::Value)> onOk,
                        ErrorCb onErr);
    static void exits(const std::string& from, const std::string& to, std::function<void(Json::Value)> onOk,
                      ErrorCb onErr);
    static void invoices(const std::string& from, const std::string& to, std::function<void(Json::Value)> onOk,
                         ErrorCb onErr);
    static void temperatures(const std::string& from, const std::string& to, int64_t periodDays,
                             std::function<void(Json::Value)> onOk, ErrorCb onErr);
    static void quality(const std::string& from, const std::string& to, std::function<void(Json::Value)> onOk,
                        ErrorCb onErr);
};
}  // namespace repositories
