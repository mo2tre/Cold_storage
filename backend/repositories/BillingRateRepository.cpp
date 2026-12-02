#include "repositories/BillingRateRepository.h"

#include <drogon/drogon.h>
#include <drogon/orm/DbClient.h>

#include <cstdio>
#include <string>

#include "repositories/Db.h"
#include "repositories/RowUtil.h"

namespace repositories
{
namespace
{
using drogon::orm::DrogonDbException;
using drogon::orm::Result;
using drogon::orm::Row;

Json::Value rateJson(const Row& r)
{
    Json::Value j;
    j["id"] = static_cast<Json::UInt64>(r["id"].as<uint64_t>());
    j["product_id"] = static_cast<Json::UInt64>(r["product_id"].as<uint64_t>());
    j["farmer_id"] = r["farmer_id"].isNull() ? Json::Value(Json::nullValue)
                                             : Json::Value(static_cast<Json::UInt64>(r["farmer_id"].as<uint64_t>()));
    j["rate_per_kg_per_day"] = decimalOrNull(r, "rate_per_kg_per_day");
    j["currency"] = r["currency"].as<std::string>();
    j["effective_from"] = isoUtc(r["effective_from"].as<std::string>());
    return j;
}

void insertRate(const drogon::orm::DbClientPtr& db, const dto::BillingRateInput& in, uint64_t userId,
                std::function<void(Json::Value)> onOk, ErrorCb onErr)
{
    char text[32];
    std::snprintf(text, sizeof(text), "%lld.%03lld", static_cast<long long>(in.milli / 1000),
                  static_cast<long long>(in.milli % 1000));
    db->execSqlAsync(
        "INSERT INTO billing_rates (product_id, farmer_id, rate_per_kg_per_day, currency, effective_from, created_by) "
        "VALUES (?, NULLIF(?, 0), ?, ?, UTC_TIMESTAMP(3), ?)",
        [in, onOk, onErr](const Result&) {
            BillingRateRepository::current(
                in.productId, in.farmerId,
                [onOk, onErr](std::optional<Json::Value> v) {
                    if (v)
                        onOk(*v);
                    else
                        onErr(RepoError{false, "saved billing rate not found"});
                },
                onErr);
        },
        [onErr](const DrogonDbException& e) { onErr(makeRepoError(e)); }, in.productId, in.farmerId,
        std::string(text), in.currency, userId);
}
}  // namespace

void BillingRateRepository::current(uint64_t productId, uint64_t farmerId,
                                    std::function<void(std::optional<Json::Value>)> onOk, ErrorCb onErr)
{
    auto db = dbClient();
    if (!db)
    {
        onErr(noDbError());
        return;
    }
    const std::string tail = " AND effective_from <= UTC_TIMESTAMP(3) ORDER BY effective_from DESC, id DESC LIMIT 1";
    const std::string head =
        "SELECT id, product_id, farmer_id, rate_per_kg_per_day, currency, effective_from FROM billing_rates "
        "WHERE product_id = ? AND ";

    if (farmerId == 0)
    {
        db->execSqlAsync(
            head + "farmer_id IS NULL" + tail,
            [onOk](const Result& r) {
                if (r.empty())
                    onOk(std::nullopt);
                else
                    onOk(rateJson(r[0]));
            },
            [onErr](const DrogonDbException& e) { onErr(makeRepoError(e)); }, productId);
    }
    else
    {
        db->execSqlAsync(
            head + "farmer_id = ?" + tail,
            [onOk](const Result& r) {
                if (r.empty())
                    onOk(std::nullopt);
                else
                    onOk(rateJson(r[0]));
            },
            [onErr](const DrogonDbException& e) { onErr(makeRepoError(e)); }, productId, farmerId);
    }
}

void BillingRateRepository::set(const dto::BillingRateInput& in, uint64_t userId,
                                std::function<void(Json::Value)> onOk, ErrorCb onErr)
{
    auto db = dbClient();
    if (!db)
    {
        onErr(noDbError());
        return;
    }
    db->execSqlAsync(
        "SELECT id FROM products WHERE id = ?",
        [db, in, userId, onOk, onErr](const Result& pr) {
            if (pr.empty())
            {
                onErr(businessError("Product #" + std::to_string(in.productId) + " not found"));
                return;
            }
            if (in.farmerId == 0)
            {
                insertRate(db, in, userId, onOk, onErr);
                return;
            }
            db->execSqlAsync(
                "SELECT id FROM farmers WHERE id = ?",
                [db, in, userId, onOk, onErr](const Result& fr) {
                    if (fr.empty())
                    {
                        onErr(businessError("Farmer #" + std::to_string(in.farmerId) + " not found"));
                        return;
                    }
                    insertRate(db, in, userId, onOk, onErr);
                },
                [onErr](const DrogonDbException& e) { onErr(makeRepoError(e)); }, in.farmerId);
        },
        [onErr](const DrogonDbException& e) { onErr(makeRepoError(e)); }, in.productId);
}
}  // namespace repositories
