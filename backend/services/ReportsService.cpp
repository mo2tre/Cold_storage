#include "services/ReportsService.h"

#include <drogon/drogon.h>

#include <functional>
#include <string>

#include "repositories/ReportsRepository.h"
#include "utils/ApiResponse.h"
#include "utils/CivilDay.h"

namespace services
{
namespace
{
using OkCb = std::function<void(Json::Value)>;

struct Period
{
    std::string from;
    std::string to;
    int64_t days = 0;
};

// Answers 400 and returns false when from/to are invalid.
bool parsePeriod(const drogon::HttpRequestPtr& req, Period& out, const ResponseCb& cb)
{
    const int64_t today = utils::civil::todayLocalDay();
    int64_t fromDay = today - 29;
    int64_t toDay = today;
    const std::string fromParam = req->getParameter("from");
    const std::string toParam = req->getParameter("to");
    if (!fromParam.empty() && !utils::civil::parseIsoDay(fromParam, fromDay))
    {
        cb(api::badRequest("from must be a real date in YYYY-MM-DD form"));
        return false;
    }
    if (!toParam.empty() && !utils::civil::parseIsoDay(toParam, toDay))
    {
        cb(api::badRequest("to must be a real date in YYYY-MM-DD form"));
        return false;
    }
    if (fromDay > toDay)
    {
        cb(api::badRequest("from must be on or before to"));
        return false;
    }
    if (toDay - fromDay > 365)
    {
        cb(api::badRequest("The period cannot be longer than 366 days"));
        return false;
    }
    out.from = utils::civil::formatDay(fromDay);
    out.to = utils::civil::formatDay(toDay);
    out.days = toDay - fromDay + 1;
    return true;
}

Json::Value periodJson(const Period& p)
{
    Json::Value v;
    v["from"] = p.from;
    v["to"] = p.to;
    v["days"] = static_cast<Json::Int64>(p.days);
    return v;
}

using PeriodQuery = std::function<void(const Period&, OkCb, repositories::ErrorCb)>;

// Parses the period, runs the query, and adds the period used to the answer.
void runPeriodReport(const drogon::HttpRequestPtr& req, const ResponseCb& cb, const PeriodQuery& query)
{
    Period p;
    if (!parsePeriod(req, p, cb))
        return;
    query(
        p,
        [cb, p](Json::Value data) {
            data["period"] = periodJson(p);
            cb(api::ok(data));
        },
        common::dbErrorHandler(cb, ""));
}
}  // namespace

void ReportsService::occupancy(ResponseCb cb)
{
    repositories::ReportsRepository::occupancy(
        [cb](Json::Value data) { cb(api::ok(data)); }, common::dbErrorHandler(cb, ""));
}

void ReportsService::stockByProduct(ResponseCb cb)
{
    repositories::ReportsRepository::stockByProduct(
        [cb](Json::Value data) { cb(api::ok(data)); }, common::dbErrorHandler(cb, ""));
}

void ReportsService::entries(const drogon::HttpRequestPtr& req, ResponseCb cb)
{
    runPeriodReport(req, cb, [](const Period& p, OkCb ok, repositories::ErrorCb err) {
        repositories::ReportsRepository::entries(p.from, p.to, std::move(ok), std::move(err));
    });
}

void ReportsService::exits(const drogon::HttpRequestPtr& req, ResponseCb cb)
{
    runPeriodReport(req, cb, [](const Period& p, OkCb ok, repositories::ErrorCb err) {
        repositories::ReportsRepository::exits(p.from, p.to, std::move(ok), std::move(err));
    });
}

void ReportsService::invoices(const drogon::HttpRequestPtr& req, ResponseCb cb)
{
    runPeriodReport(req, cb, [](const Period& p, OkCb ok, repositories::ErrorCb err) {
        repositories::ReportsRepository::invoices(p.from, p.to, std::move(ok), std::move(err));
    });
}

void ReportsService::temperatures(const drogon::HttpRequestPtr& req, ResponseCb cb)
{
    runPeriodReport(req, cb, [](const Period& p, OkCb ok, repositories::ErrorCb err) {
        repositories::ReportsRepository::temperatures(p.from, p.to, p.days, std::move(ok), std::move(err));
    });
}

void ReportsService::quality(const drogon::HttpRequestPtr& req, ResponseCb cb)
{
    runPeriodReport(req, cb, [](const Period& p, OkCb ok, repositories::ErrorCb err) {
        repositories::ReportsRepository::quality(p.from, p.to, std::move(ok), std::move(err));
    });
}
}  // namespace services
