#include "controllers/ReportsController.h"

#include <drogon/drogon.h>

#include <functional>

#include "services/AuthService.h"
#include "services/ReportsService.h"

namespace controllers
{
namespace
{
using Callback = std::function<void(const drogon::HttpResponsePtr&)>;

// Every report is GET + reports.read; run() is the service call.
template <typename Run>
void addReport(const char* path, Run run)
{
    drogon::app().registerHandler(
        path,
        [run](const drogon::HttpRequestPtr& req, Callback&& callback) {
            Callback cb = std::move(callback);
            services::AuthService::authorize(
                req, "reports.read", [req, cb, run](const services::AuthUser&) { run(req, cb); }, cb);
        },
        {drogon::Get});
}
}  // namespace

void registerReportsRoutes()
{
    addReport("/api/v1/reports/occupancy",
              [](const drogon::HttpRequestPtr&, Callback cb) { services::ReportsService::occupancy(cb); });
    addReport("/api/v1/reports/stock",
              [](const drogon::HttpRequestPtr&, Callback cb) { services::ReportsService::stockByProduct(cb); });
    addReport("/api/v1/reports/entries",
              [](const drogon::HttpRequestPtr& req, Callback cb) { services::ReportsService::entries(req, cb); });
    addReport("/api/v1/reports/exits",
              [](const drogon::HttpRequestPtr& req, Callback cb) { services::ReportsService::exits(req, cb); });
    addReport("/api/v1/reports/invoices",
              [](const drogon::HttpRequestPtr& req, Callback cb) { services::ReportsService::invoices(req, cb); });
    addReport("/api/v1/reports/temperatures",
              [](const drogon::HttpRequestPtr& req, Callback cb) { services::ReportsService::temperatures(req, cb); });
    addReport("/api/v1/reports/quality",
              [](const drogon::HttpRequestPtr& req, Callback cb) { services::ReportsService::quality(req, cb); });
}
}  // namespace controllers
