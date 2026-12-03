#pragma once

#include <drogon/HttpRequest.h>

#include "services/ServiceCommon.h"

namespace services
{
// Read-only reports. Period reports take from/to (YYYY-MM-DD, local days, both inclusive).
// Default period: the last 30 days including today. Maximum: 366 days.
class ReportsService
{
  public:
    // GET /reports/occupancy          (current state, no period)
    static void occupancy(ResponseCb cb);
    // GET /reports/stock              (current state, no period)
    static void stockByProduct(ResponseCb cb);
    // GET /reports/entries?from&to
    static void entries(const drogon::HttpRequestPtr& req, ResponseCb cb);
    // GET /reports/exits?from&to
    static void exits(const drogon::HttpRequestPtr& req, ResponseCb cb);
    // GET /reports/invoices?from&to
    static void invoices(const drogon::HttpRequestPtr& req, ResponseCb cb);
    // GET /reports/temperatures?from&to
    static void temperatures(const drogon::HttpRequestPtr& req, ResponseCb cb);
    // GET /reports/quality?from&to
    static void quality(const drogon::HttpRequestPtr& req, ResponseCb cb);
};
}  // namespace services
