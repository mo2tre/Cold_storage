#pragma once

#include <drogon/HttpRequest.h>

#include <cstdint>

#include "services/ServiceCommon.h"

namespace services
{
class OperationsService
{
  public:
    // POST /temperature-logs
    static void addTemperature(const drogon::HttpRequestPtr& req, uint64_t userId, ResponseCb cb);
    // GET /cold-rooms/{id}/temperature-logs
    static void listTemperatures(const drogon::HttpRequestPtr& req, uint64_t roomId, ResponseCb cb);
    // POST /inspections
    static void addInspection(const drogon::HttpRequestPtr& req, uint64_t userId, ResponseCb cb);
    // GET /cold-rooms/{id}/inspections
    static void listInspections(const drogon::HttpRequestPtr& req, uint64_t roomId, ResponseCb cb);
    // GET /cold-rooms/{id}/storage-alerts
    static void storageAlerts(uint64_t roomId, ResponseCb cb);
    // POST /damaged-stock-cases
    static void openCase(const drogon::HttpRequestPtr& req, uint64_t userId, ResponseCb cb);
    // GET /damaged-stock-cases?status=open|all
    static void listCases(const drogon::HttpRequestPtr& req, ResponseCb cb);
    // GET /damaged-stock-cases/{id}
    static void getCase(uint64_t caseId, ResponseCb cb);
    // POST /damaged-stock-cases/{id}/disposition
    static void disposition(uint64_t caseId, const drogon::HttpRequestPtr& req, uint64_t userId, ResponseCb cb);
    // PUT /cold-rooms/{id}/quarantine  body: {"is_quarantine": true|false}
    static void setQuarantine(uint64_t roomId, const drogon::HttpRequestPtr& req, ResponseCb cb);
};
}  // namespace services
