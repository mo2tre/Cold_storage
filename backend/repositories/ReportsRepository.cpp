#include "repositories/ReportsRepository.h"

#include <drogon/drogon.h>
#include <drogon/orm/DbClient.h>

#include <cmath>
#include <utility>

#include "repositories/Db.h"
#include "repositories/RowUtil.h"
#include "repositories/TxSteps.h"

namespace repositories
{
namespace
{
using drogon::orm::DrogonDbException;
using drogon::orm::Result;
using drogon::orm::Row;
using txsteps::kgText;
using txsteps::kgToGrams;  // also used for money: millimes share the 3-decimal format

// Local (UTC+1) day of a UTC DATETIME column.
std::string localDay(const char* column)
{
    return std::string("DATE(DATE_ADD(") + column + ", INTERVAL 1 HOUR))";
}

// Runs one query asynchronously and maps its rows to JSON.
template <typename Map, typename... Args>
void runQuery(const std::string& sql, Map map, std::function<void(Json::Value)> onOk, ErrorCb onErr, Args&&... args)
{
    auto db = dbClient();
    if (!db)
    {
        onErr(noDbError());
        return;
    }
    db->execSqlAsync(
        sql,
        [map, onOk](const Result& r) { onOk(map(r)); },
        [onErr](const DrogonDbException& e) { onErr(makeRepoError(e)); },
        std::forward<Args>(args)...);
}

Json::Value idOf(const Row& row, const char* col)
{
    return Json::Value(static_cast<Json::UInt64>(row[col].as<uint64_t>()));
}

Json::Value textOrNull(const Row& row, const char* col)
{
    if (row[col].isNull())
        return Json::Value(Json::nullValue);
    return Json::Value(row[col].as<std::string>());
}
}  // namespace

void ReportsRepository::occupancy(std::function<void(Json::Value)> onOk, ErrorCb onErr)
{
    runQuery(
        "SELECT r.id, r.code, r.name, r.capacity_kg, r.is_quarantine, COALESCE(SUM(a.quantity_kg), 0) AS used_kg "
        "FROM cold_rooms r LEFT JOIN stock_allocations a ON a.room_id = r.id "
        "WHERE r.is_active = 1 GROUP BY r.id, r.code, r.name, r.capacity_kg, r.is_quarantine ORDER BY r.code",
        [](const Result& r) {
            Json::Value items(Json::arrayValue);
            int64_t capTotal = 0;
            int64_t usedTotal = 0;
            for (const auto& row : r)
            {
                const int64_t cap = kgToGrams(row["capacity_kg"].as<std::string>());
                const int64_t used = kgToGrams(row["used_kg"].as<std::string>());
                const int64_t freeG = cap > used ? cap - used : 0;
                capTotal += cap;
                usedTotal += used;
                Json::Value j;
                j["id"] = idOf(row, "id");
                j["code"] = row["code"].as<std::string>();
                j["name"] = row["name"].as<std::string>();
                j["is_quarantine"] = row["is_quarantine"].as<int>() != 0;
                j["capacity_kg"] = kgText(cap);
                j["used_kg"] = kgText(used);
                j["free_kg"] = kgText(freeG);
                j["occupancy_pct"] = cap > 0 ? std::round(used * 1000.0 / cap) / 10.0 : 0.0;
                items.append(j);
            }
            Json::Value data;
            data["rooms"] = items;
            data["total_capacity_kg"] = kgText(capTotal);
            data["total_used_kg"] = kgText(usedTotal);
            return data;
        },
        std::move(onOk), std::move(onErr));
}

void ReportsRepository::stockByProduct(std::function<void(Json::Value)> onOk, ErrorCb onErr)
{
    runQuery(
        "SELECT p.id, p.name, COALESCE(SUM(a.quantity_kg), 0) AS kg FROM products p "
        "JOIN stock_lots l ON l.product_id = p.id JOIN stock_allocations a ON a.lot_id = l.id "
        "GROUP BY p.id, p.name ORDER BY p.name",
        [](const Result& r) {
            Json::Value items(Json::arrayValue);
            int64_t totalG = 0;
            for (const auto& row : r)
            {
                const int64_t g = kgToGrams(row["kg"].as<std::string>());
                totalG += g;
                Json::Value j;
                j["id"] = idOf(row, "id");
                j["name"] = row["name"].as<std::string>();
                j["kg"] = kgText(g);
                items.append(j);
            }
            Json::Value data;
            data["items"] = items;
            data["total_kg"] = kgText(totalG);
            return data;
        },
        std::move(onOk), std::move(onErr));
}

void ReportsRepository::entries(const std::string& from, const std::string& to, std::function<void(Json::Value)> onOk,
                                ErrorCb onErr)
{
    const std::string sql =
        "SELECT e.id, e.reference, " + localDay("e.entry_at") + " AS day, f.full_name, "
        "COALESCE(SUM(d.net_weight_kg), 0) AS kg FROM entries e "
        "JOIN farmers f ON f.id = e.farmer_id JOIN entry_details d ON d.entry_id = e.id "
        "WHERE e.status = 'confirmed' AND " + localDay("e.entry_at") + " BETWEEN ? AND ? "
        "GROUP BY e.id, e.reference, e.entry_at, f.full_name ORDER BY e.id DESC";
    runQuery(
        sql,
        [](const Result& r) {
            Json::Value items(Json::arrayValue);
            int64_t totalG = 0;
            for (const auto& row : r)
            {
                const int64_t g = kgToGrams(row["kg"].as<std::string>());
                totalG += g;
                Json::Value j;
                j["id"] = idOf(row, "id");
                j["reference"] = textOrNull(row, "reference");
                j["day"] = row["day"].as<std::string>();
                j["farmer"] = row["full_name"].as<std::string>();
                j["kg"] = kgText(g);
                items.append(j);
            }
            Json::Value data;
            data["count"] = static_cast<Json::UInt64>(r.size());
            data["total_kg"] = kgText(totalG);
            data["items"] = items;
            return data;
        },
        std::move(onOk), std::move(onErr), from, to);
}

void ReportsRepository::exits(const std::string& from, const std::string& to, std::function<void(Json::Value)> onOk,
                              ErrorCb onErr)
{
    const std::string sql =
        "SELECT x.id, " + localDay("x.created_at") + " AS day, f.full_name, r.code AS room_code, "
        "i.id AS invoice_id, i.total_amount FROM exits x "
        "JOIN farmers f ON f.id = x.farmer_id JOIN cold_rooms r ON r.id = x.room_id "
        "LEFT JOIN invoices i ON i.exit_id = x.id "
        "WHERE " + localDay("x.created_at") + " BETWEEN ? AND ? ORDER BY x.id DESC";
    runQuery(
        sql,
        [](const Result& r) {
            Json::Value items(Json::arrayValue);
            int64_t invoicedMilli = 0;
            for (const auto& row : r)
            {
                Json::Value j;
                j["id"] = idOf(row, "id");
                j["day"] = row["day"].as<std::string>();
                j["farmer"] = row["full_name"].as<std::string>();
                j["room_code"] = row["room_code"].as<std::string>();
                j["invoice_id"] = row["invoice_id"].isNull() ? Json::Value(Json::nullValue) : idOf(row, "invoice_id");
                if (!row["total_amount"].isNull())
                {
                    const int64_t m = kgToGrams(row["total_amount"].as<std::string>());
                    invoicedMilli += m;
                    j["total_amount"] = kgText(m);
                }
                else
                {
                    j["total_amount"] = Json::Value(Json::nullValue);
                }
                items.append(j);
            }
            Json::Value data;
            data["count"] = static_cast<Json::UInt64>(r.size());
            data["invoiced_total"] = kgText(invoicedMilli);
            data["items"] = items;
            return data;
        },
        std::move(onOk), std::move(onErr), from, to);
}

void ReportsRepository::invoices(const std::string& from, const std::string& to, std::function<void(Json::Value)> onOk,
                                 ErrorCb onErr)
{
    const std::string sql =
        "SELECT i.id, i.exit_id, " + localDay("i.created_at") + " AS day, f.full_name, i.total_amount, i.currency, "
        "COALESCE((SELECT SUM(p.amount) FROM payments p WHERE p.invoice_id = i.id), 0) AS paid "
        "FROM invoices i JOIN farmers f ON f.id = i.farmer_id "
        "WHERE " + localDay("i.created_at") + " BETWEEN ? AND ? ORDER BY i.id DESC";
    runQuery(
        sql,
        [](const Result& r) {
            Json::Value items(Json::arrayValue);
            int64_t totalMilli = 0;
            int64_t paidMilli = 0;
            for (const auto& row : r)
            {
                const int64_t total = kgToGrams(row["total_amount"].as<std::string>());
                const int64_t paid = kgToGrams(row["paid"].as<std::string>());
                totalMilli += total;
                paidMilli += paid;
                Json::Value j;
                j["id"] = idOf(row, "id");
                j["exit_id"] = idOf(row, "exit_id");
                j["day"] = row["day"].as<std::string>();
                j["farmer"] = row["full_name"].as<std::string>();
                j["currency"] = row["currency"].as<std::string>();
                j["total_amount"] = kgText(total);
                j["paid"] = kgText(paid);
                j["balance"] = kgText(total - paid);
                items.append(j);
            }
            Json::Value data;
            data["count"] = static_cast<Json::UInt64>(r.size());
            data["total_amount"] = kgText(totalMilli);
            data["paid"] = kgText(paidMilli);
            data["balance"] = kgText(totalMilli - paidMilli);
            data["items"] = items;
            return data;
        },
        std::move(onOk), std::move(onErr), from, to);
}

void ReportsRepository::temperatures(const std::string& from, const std::string& to, int64_t periodDays,
                                     std::function<void(Json::Value)> onOk, ErrorCb onErr)
{
    // Rooms with no reading in the period still appear, with readings = 0 and every day counted as missing.
    runQuery(
        "SELECT r.id, r.code, COUNT(t.id) AS readings, "
        "CAST(COALESCE(SUM(t.is_out_of_range), 0) AS SIGNED) AS out_of_range "
        "FROM cold_rooms r LEFT JOIN temperature_logs t ON t.room_id = r.id AND t.reading_day BETWEEN ? AND ? "
        "WHERE r.is_active = 1 GROUP BY r.id, r.code ORDER BY r.code",
        [periodDays](const Result& r) {
            Json::Value items(Json::arrayValue);
            for (const auto& row : r)
            {
                const int64_t readings = row["readings"].as<int64_t>();
                const int64_t outOfRange = row["out_of_range"].as<int64_t>();
                Json::Value j;
                j["id"] = idOf(row, "id");
                j["code"] = row["code"].as<std::string>();
                j["period_days"] = static_cast<Json::Int64>(periodDays);
                j["readings"] = static_cast<Json::Int64>(readings);
                j["missing_days"] = static_cast<Json::Int64>(periodDays > readings ? periodDays - readings : 0);
                j["out_of_range"] = static_cast<Json::Int64>(outOfRange);
                items.append(j);
            }
            Json::Value data;
            data["rooms"] = items;
            return data;
        },
        std::move(onOk), std::move(onErr), from, to);
}

void ReportsRepository::quality(const std::string& from, const std::string& to, std::function<void(Json::Value)> onOk,
                                ErrorCb onErr)
{
    // Two small queries, chained: inspections by condition, then damaged-stock cases by status.
    runQuery(
        "SELECT condition_code, COUNT(*) AS n FROM inspections WHERE inspected_day BETWEEN ? AND ? "
        "GROUP BY condition_code ORDER BY condition_code",
        [](const Result& r) {
            Json::Value items(Json::arrayValue);
            for (const auto& row : r)
            {
                Json::Value j;
                j["condition"] = row["condition_code"].as<std::string>();
                j["count"] = static_cast<Json::Int64>(row["n"].as<int64_t>());
                items.append(j);
            }
            return items;
        },
        [from, to, onOk, onErr](Json::Value inspections) {
            runQuery(
                "SELECT status, COUNT(*) AS n, COALESCE(SUM(quantity_kg), 0) AS kg FROM damaged_stock_cases WHERE " +
                    localDay("created_at") + " BETWEEN ? AND ? GROUP BY status ORDER BY status",
                [](const Result& r) {
                    Json::Value items(Json::arrayValue);
                    for (const auto& row : r)
                    {
                        Json::Value j;
                        j["status"] = row["status"].as<std::string>();
                        j["count"] = static_cast<Json::Int64>(row["n"].as<int64_t>());
                        j["kg"] = kgText(kgToGrams(row["kg"].as<std::string>()));
                        items.append(j);
                    }
                    return items;
                },
                [inspections, onOk](Json::Value damaged) {
                    Json::Value data;
                    data["inspections"] = inspections;
                    data["damaged_cases"] = damaged;
                    onOk(data);
                },
                onErr, from, to);
        },
        std::move(onErr), from, to);
}
}  // namespace repositories
