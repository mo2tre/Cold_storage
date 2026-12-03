#include "repositories/OperationsRepository.h"

#include <drogon/drogon.h>
#include <drogon/orm/DbClient.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "dto/ExitDto.h"
#include "repositories/Db.h"
#include "repositories/ExitRepository.h"
#include "repositories/RowUtil.h"
#include "repositories/TxSteps.h"

namespace repositories
{
namespace
{
using drogon::orm::DrogonDbException;
using drogon::orm::Result;
using drogon::orm::Row;
using txsteps::execIn;
using txsteps::kgText;
using txsteps::kgToGrams;
using txsteps::Next;
using txsteps::runSteps;
using txsteps::Step;
using txsteps::Tx;

// Local (Tunisia, UTC+1) day, as used by billing.
const char* const kLocalToday = "DATE(DATE_ADD(UTC_TIMESTAMP(3), INTERVAL 1 HOUR))";
const char* const kLocalEntryDay = "DATE(DATE_ADD(l.entry_at, INTERVAL 1 HOUR))";

// 450 -> "4.50", -50 -> "-0.50"
std::string centiText(int64_t centi)
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%s%lld.%02lld", centi < 0 ? "-" : "", static_cast<long long>(std::llabs(centi) / 100),
                  static_cast<long long>(std::llabs(centi) % 100));
    return buf;
}

Json::Value strOrNull(const Row& row, const char* col)
{
    if (row[col].isNull())
        return Json::Value(Json::nullValue);
    return Json::Value(row[col].as<std::string>());
}

Json::Value uintOf(const Row& row, const char* col)
{
    return Json::Value(static_cast<Json::UInt64>(row[col].as<uint64_t>()));
}

Json::Value temperatureJson(const Row& row)
{
    Json::Value j;
    j["id"] = uintOf(row, "id");
    j["room_id"] = uintOf(row, "room_id");
    j["reading_day"] = row["reading_day"].as<std::string>();
    j["temperature_c"] = std::strtod(row["temperature_c"].as<std::string>().c_str(), nullptr);
    j["is_out_of_range"] = row["is_out_of_range"].as<int>() != 0;
    j["note"] = strOrNull(row, "note");
    j["created_by"] = uintOf(row, "created_by");
    return j;
}

Json::Value inspectionJson(const Row& row)
{
    Json::Value j;
    j["id"] = uintOf(row, "id");
    j["room_id"] = uintOf(row, "room_id");
    j["lot_id"] = uintOf(row, "lot_id");
    j["condition_code"] = row["condition_code"].as<std::string>();
    j["note"] = strOrNull(row, "note");
    j["inspected_day"] = row["inspected_day"].as<std::string>();
    j["created_by"] = uintOf(row, "created_by");
    j["created_at"] = isoUtc(row["created_at"].as<std::string>());
    return j;
}

Json::Value caseJson(const Row& row)
{
    Json::Value j;
    j["id"] = uintOf(row, "id");
    j["farmer_id"] = uintOf(row, "farmer_id");
    j["product_id"] = uintOf(row, "product_id");
    j["lot_id"] = uintOf(row, "lot_id");
    j["source_room_id"] = uintOf(row, "source_room_id");
    j["quarantine_room_id"] = uintOf(row, "quarantine_room_id");
    j["quantity_kg"] = kgText(kgToGrams(row["quantity_kg"].as<std::string>()));
    j["reason"] = row["reason"].as<std::string>();
    j["spoiled_day"] = row["spoiled_day"].as<std::string>();
    j["status"] = row["status"].as<std::string>();
    j["decision"] = strOrNull(row, "decision");
    j["decision_note"] = strOrNull(row, "decision_note");
    j["exit_id"] = row["exit_id"].isNull() ? Json::Value(Json::nullValue) : uintOf(row, "exit_id");
    j["created_at"] = isoUtc(row["created_at"].as<std::string>());
    j["closed_at"] = row["closed_at"].isNull() ? Json::Value(Json::nullValue)
                                               : Json::Value(isoUtc(row["closed_at"].as<std::string>()));
    return j;
}

const char* const kCaseColumns =
    "id, farmer_id, product_id, lot_id, source_room_id, quarantine_room_id, quantity_kg, reason, spoiled_day, status, "
    "decision, decision_note, exit_id, created_at, closed_at";

Json::Value itemsOf(const Result& r, Json::Value (*toJson)(const Row&))
{
    Json::Value items(Json::arrayValue);
    for (const auto& row : r)
        items.append(toJson(row));
    Json::Value data;
    data["items"] = items;
    return data;
}

}  // namespace

// ---------------------------------------------------------------- temperatures

void OperationsRepository::addTemperature(const dto::TemperatureInput& in, uint64_t userId,
                                          std::function<void(Json::Value)> onOk, ErrorCb onErr)
{
    auto db = dbClient();
    if (!db)
    {
        onErr(noDbError());
        return;
    }
    // The room limits are compared inside the same statement. No row inserted means the room does not exist.
    const std::string sql =
        std::string("INSERT INTO temperature_logs (room_id, reading_day, temperature_c, is_out_of_range, note, created_by) "
                    "SELECT id, ") +
        kLocalToday +
        ", ?, (? < min_temp_c OR ? > max_temp_c), NULLIF(?, ''), ? FROM cold_rooms WHERE id = ? AND is_active = 1";
    const std::string t = centiText(in.centiC);
    const uint64_t roomId = in.roomId;
    db->execSqlAsync(
        sql,
        [db, onOk, onErr, roomId](const Result& r) {
            if (r.affectedRows() == 0)
            {
                onErr(businessError("Cold room #" + std::to_string(roomId) + " not found or inactive"));
                return;
            }
            db->execSqlAsync(
                "SELECT id, room_id, reading_day, temperature_c, is_out_of_range, note, created_by "
                "FROM temperature_logs WHERE id = ?",
                [onOk](const Result& rr) { onOk(temperatureJson(rr[0])); },
                [onErr](const DrogonDbException& e) { onErr(makeRepoError(e)); }, r.insertId());
        },
        [onErr](const DrogonDbException& e) { onErr(makeRepoError(e)); }, t, t, t, in.note, userId, roomId);
}

void OperationsRepository::listTemperatures(uint64_t roomId, uint64_t limit, std::function<void(Json::Value)> onOk,
                                            ErrorCb onErr)
{
    auto db = dbClient();
    if (!db)
    {
        onErr(noDbError());
        return;
    }
    const std::string sql =
        std::string("SELECT id, room_id, reading_day, temperature_c, is_out_of_range, note, created_by "
                    "FROM temperature_logs WHERE room_id = ? ORDER BY reading_day DESC LIMIT ") +
        std::to_string(limit);
    db->execSqlAsync(
        sql, [onOk](const Result& r) { onOk(itemsOf(r, temperatureJson)); },
        [onErr](const DrogonDbException& e) { onErr(makeRepoError(e)); }, roomId);
}

// ---------------------------------------------------------------- inspections

void OperationsRepository::addInspection(const dto::InspectionInput& in, uint64_t userId,
                                         std::function<void(Json::Value)> onOk, ErrorCb onErr)
{
    auto db = dbClient();
    if (!db)
    {
        onErr(noDbError());
        return;
    }
    // The lot must currently be stored in that room: the INSERT ... SELECT inserts nothing otherwise.
    const std::string sql =
        std::string("INSERT INTO inspections (room_id, lot_id, condition_code, note, inspected_day, created_by) "
                    "SELECT a.room_id, a.lot_id, ?, NULLIF(?, ''), ") +
        kLocalToday + ", ? FROM stock_allocations a WHERE a.room_id = ? AND a.lot_id = ?";
    const uint64_t roomId = in.roomId;
    const uint64_t lotId = in.lotId;
    db->execSqlAsync(
        sql,
        [db, onOk, onErr, roomId, lotId](const Result& r) {
            if (r.affectedRows() == 0)
            {
                onErr(businessError("Lot #" + std::to_string(lotId) + " is not stored in cold room #" +
                                    std::to_string(roomId)));
                return;
            }
            db->execSqlAsync(
                "SELECT id, room_id, lot_id, condition_code, note, inspected_day, created_by, created_at "
                "FROM inspections WHERE id = ?",
                [onOk](const Result& rr) { onOk(inspectionJson(rr[0])); },
                [onErr](const DrogonDbException& e) { onErr(makeRepoError(e)); }, r.insertId());
        },
        [onErr](const DrogonDbException& e) { onErr(makeRepoError(e)); }, in.conditionCode, in.note, userId, roomId,
        lotId);
}

void OperationsRepository::listInspections(uint64_t roomId, uint64_t limit, std::function<void(Json::Value)> onOk,
                                           ErrorCb onErr)
{
    auto db = dbClient();
    if (!db)
    {
        onErr(noDbError());
        return;
    }
    const std::string sql =
        std::string("SELECT id, room_id, lot_id, condition_code, note, inspected_day, created_by, created_at "
                    "FROM inspections WHERE room_id = ? ORDER BY id DESC LIMIT ") +
        std::to_string(limit);
    db->execSqlAsync(
        sql, [onOk](const Result& r) { onOk(itemsOf(r, inspectionJson)); },
        [onErr](const DrogonDbException& e) { onErr(makeRepoError(e)); }, roomId);
}

// ---------------------------------------------------------------- storage alerts

void OperationsRepository::storageAlerts(uint64_t roomId, std::function<void(Json::Value)> onOk, ErrorCb onErr)
{
    auto db = dbClient();
    if (!db)
    {
        onErr(noDbError());
        return;
    }
    const std::string overLimit =
        std::string("SELECT a.lot_id, l.product_id, l.farmer_id, a.quantity_kg, ") +
        kLocalEntryDay + " AS entry_day, DATEDIFF(" + kLocalToday + ", " + kLocalEntryDay +
        ") + 1 AS stored_days, p.max_storage_days "
        "FROM stock_allocations a JOIN stock_lots l ON l.id = a.lot_id JOIN products p ON p.id = l.product_id "
        "WHERE a.room_id = ? AND p.max_storage_days IS NOT NULL "
        "AND DATEDIFF(" + std::string(kLocalToday) + ", " + kLocalEntryDay + ") + 1 > p.max_storage_days "
        "ORDER BY l.entry_at ASC";

    db->execSqlAsync(
        overLimit,
        [db, onOk, onErr, roomId](const Result& r) {
            Json::Value lots(Json::arrayValue);
            for (const auto& row : r)
            {
                Json::Value j;
                j["alert"] = "storage_duration_exceeded";
                j["lot_id"] = uintOf(row, "lot_id");
                j["product_id"] = uintOf(row, "product_id");
                j["farmer_id"] = uintOf(row, "farmer_id");
                j["quantity_kg"] = kgText(kgToGrams(row["quantity_kg"].as<std::string>()));
                j["entry_date"] = row["entry_day"].as<std::string>();
                j["stored_days"] = static_cast<Json::Int64>(row["stored_days"].as<int64_t>());
                j["max_storage_days"] = static_cast<Json::Int64>(row["max_storage_days"].as<int64_t>());
                lots.append(j);
            }
            db->execSqlAsync(
                std::string("SELECT temperature_c, is_out_of_range, reading_day, (reading_day = ") + kLocalToday +
                    ") AS is_today FROM temperature_logs WHERE room_id = ? ORDER BY reading_day DESC LIMIT 1",
                [onOk, lots](const Result& rr) {
                    Json::Value data;
                    data["storage_alerts"] = lots;
                    if (rr.empty())
                    {
                        data["latest_temperature"] = Json::Value(Json::nullValue);
                    }
                    else
                    {
                        const Row& t = rr[0];
                        Json::Value lt;
                        lt["temperature_c"] = std::strtod(t["temperature_c"].as<std::string>().c_str(), nullptr);
                        lt["is_out_of_range"] = t["is_out_of_range"].as<int>() != 0;
                        lt["reading_day"] = t["reading_day"].as<std::string>();
                        lt["recorded_today"] = t["is_today"].as<int>() != 0;
                        data["latest_temperature"] = lt;
                    }
                    onOk(data);
                },
                [onErr](const DrogonDbException& e) { onErr(makeRepoError(e)); }, roomId);
        },
        [onErr](const DrogonDbException& e) { onErr(makeRepoError(e)); }, roomId);
}

// ---------------------------------------------------------------- damaged-stock cases

namespace
{
struct OpenCaseState
{
    dto::DamagedCaseInput in;
    uint64_t userId = 0;
    bool srcExists = false;
    bool dstExists = false;
    bool dstIsQuarantine = false;
    bool dstActive = false;
    bool srcIsQuarantine = true;
    int64_t dstCapG = 0;
    uint64_t farmerId = 0;
    uint64_t productId = 0;
    std::string entryDay;
    std::string today;
    int64_t stockG = 0;
    int64_t usedG = 0;
    uint64_t caseId = 0;
};
}  // namespace

void OperationsRepository::openCase(const dto::DamagedCaseInput& in, uint64_t userId,
                                    std::function<void(Json::Value)> onOk, ErrorCb onErr)
{
    auto db = dbClient();
    if (!db)
    {
        onErr(noDbError());
        return;
    }
    auto st = std::make_shared<OpenCaseState>();
    st->in = in;
    st->userId = userId;

    db->newTransactionAsync([st, onOk, onErr](const Tx& t) {
        const ErrorCb fail = [t, onErr](const RepoError& e) {
            // Never leave the quarantine-intake flag on for this pooled connection (see V008).
            t->execSqlAsync("SET @allow_quarantine_intake = NULL", [](const Result&) {}, [](const DrogonDbException&) {});
            t->execSqlAsync("ROLLBACK", [](const Result&) {}, [](const DrogonDbException&) {});
            onErr(e);
        };
        auto steps = std::make_shared<std::vector<Step>>();

        // 1. Lock both rooms (ascending id, same order as the other transactions).
        steps->push_back([st](const Tx& tx, Next next, ErrorCb failCb) {
            if (st->in.sourceRoomId == st->in.quarantineRoomId)
            {
                failCb(businessError("The source room and the quarantine room must be different"));
                return;
            }
            execIn(tx, "SELECT id, is_quarantine, is_active, capacity_kg FROM cold_rooms WHERE id IN (?, ?) "
                       "ORDER BY id FOR UPDATE",
                   failCb,
                   [st, next, failCb](const Result& r) {
                       for (const auto& row : r)
                       {
                           const uint64_t id = row["id"].as<uint64_t>();
                           if (id == st->in.sourceRoomId)
                           {
                               st->srcExists = true;
                               st->srcIsQuarantine = row["is_quarantine"].as<int>() != 0;
                           }
                           if (id == st->in.quarantineRoomId)
                           {
                               st->dstExists = true;
                               st->dstIsQuarantine = row["is_quarantine"].as<int>() != 0;
                               st->dstActive = row["is_active"].as<int>() != 0;
                               st->dstCapG = kgToGrams(row["capacity_kg"].as<std::string>());
                           }
                       }
                       const std::string src = "cold room #" + std::to_string(st->in.sourceRoomId);
                       const std::string dst = "cold room #" + std::to_string(st->in.quarantineRoomId);
                       if (!st->srcExists)
                       {
                           failCb(businessError("Source " + src + " not found"));
                           return;
                       }
                       if (!st->dstExists)
                       {
                           failCb(businessError("Quarantine " + dst + " not found"));
                           return;
                       }
                       if (!st->dstIsQuarantine)
                       {
                           failCb(businessError(dst + " is not a quarantine room"));
                           return;
                       }
                       if (!st->dstActive)
                       {
                           failCb(businessError("Quarantine " + dst + " is inactive"));
                           return;
                       }
                       if (st->srcIsQuarantine)
                       {
                           failCb(businessError("The source " + src + " is a quarantine room"));
                           return;
                       }
                       next();
                   },
                   st->in.sourceRoomId, st->in.quarantineRoomId);
        });

        // 2. The lot must be in the source room with enough quantity; spoiled day must be within the stored period.
        steps->push_back([st](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx,
                   std::string("SELECT l.farmer_id, l.product_id, a.quantity_kg, ") + kLocalEntryDay +
                       " AS entry_day, " + kLocalToday +
                       " AS today FROM stock_allocations a JOIN stock_lots l ON l.id = a.lot_id "
                       "WHERE a.lot_id = ? AND a.room_id = ? FOR UPDATE",
                   failCb,
                   [st, next, failCb](const Result& r) {
                       const std::string lot = "Lot #" + std::to_string(st->in.lotId);
                       const std::string src = "cold room #" + std::to_string(st->in.sourceRoomId);
                       if (r.empty())
                       {
                           failCb(businessError(lot + " is not stored in " + src));
                           return;
                       }
                       const auto& row = r[0];
                       st->farmerId = row["farmer_id"].as<uint64_t>();
                       st->productId = row["product_id"].as<uint64_t>();
                       st->stockG = kgToGrams(row["quantity_kg"].as<std::string>());
                       st->entryDay = row["entry_day"].as<std::string>();
                       st->today = row["today"].as<std::string>();
                       if (st->in.grams > st->stockG)
                       {
                           failCb(businessError(lot + " has " + kgText(st->stockG) + " kg in " + src + ", " +
                                                kgText(st->in.grams) + " kg requested"));
                           return;
                       }
                       if (st->in.spoiledDay < st->entryDay)
                       {
                           failCb(businessError("spoiled_day cannot be before the entry day (" + st->entryDay + ")"));
                           return;
                       }
                       if (st->in.spoiledDay > st->today)
                       {
                           failCb(businessError("spoiled_day cannot be in the future (today is " + st->today + ")"));
                           return;
                       }
                       next();
                   },
                   st->in.lotId, st->in.sourceRoomId);
        });

        // 3. One open case per lot in a quarantine room (the billing cap relies on it).
        steps->push_back([st](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx,
                   "SELECT id FROM damaged_stock_cases WHERE lot_id = ? AND quarantine_room_id = ? "
                   "AND status = 'open' FOR UPDATE",
                   failCb,
                   [st, next, failCb](const Result& r) {
                       if (!r.empty())
                       {
                           failCb(businessError("Lot #" + std::to_string(st->in.lotId) +
                                                " already has an open damaged-stock case in this quarantine room"));
                           return;
                       }
                       next();
                   },
                   st->in.lotId, st->in.quarantineRoomId);
        });

        // 4. Quarantine room capacity.
        steps->push_back([st](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx, "SELECT quantity_kg FROM stock_allocations WHERE room_id = ? FOR UPDATE", failCb,
                   [st, next, failCb](const Result& r) {
                       int64_t used = 0;
                       for (const auto& row : r)
                           used += kgToGrams(row["quantity_kg"].as<std::string>());
                       st->usedG = used;
                       const int64_t freeG = st->dstCapG - used;
                       if (st->in.grams > freeG)
                       {
                           failCb(businessError("Quarantine cold room #" + std::to_string(st->in.quarantineRoomId) +
                                                " has " + kgText(freeG < 0 ? 0 : freeG) + " kg free, " +
                                                kgText(st->in.grams) + " kg requested"));
                           return;
                       }
                       next();
                   },
                   st->in.quarantineRoomId);
        });

        // 5. Take the quantity out of the source room.
        steps->push_back([st](const Tx& tx, Next next, ErrorCb failCb) {
            if (st->in.grams == st->stockG)
            {
                execIn(tx, "DELETE FROM stock_allocations WHERE lot_id = ? AND room_id = ?", failCb,
                       [next](const Result&) { next(); }, st->in.lotId, st->in.sourceRoomId);
            }
            else
            {
                execIn(tx,
                       "UPDATE stock_allocations SET quantity_kg = quantity_kg - ? WHERE lot_id = ? AND room_id = ?",
                       failCb, [next](const Result&) { next(); }, kgText(st->in.grams), st->in.lotId,
                       st->in.sourceRoomId);
            }
        });

        // 5b. Allow the quarantine intake for this transaction only (trigger in V008).
        steps->push_back([](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx, "SET @allow_quarantine_intake = 1", failCb, [next](const Result&) { next(); });
        });

        // 6. Put it in the quarantine room.
        steps->push_back([st](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx,
                   "INSERT INTO stock_allocations (lot_id, room_id, quantity_kg) VALUES (?, ?, ?) "
                   "ON DUPLICATE KEY UPDATE quantity_kg = quantity_kg + VALUES(quantity_kg)",
                   failCb, [next](const Result&) { next(); }, st->in.lotId, st->in.quarantineRoomId,
                   kgText(st->in.grams));
        });

        // 6b. Close the intake flag again.
        steps->push_back([](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx, "SET @allow_quarantine_intake = NULL", failCb, [next](const Result&) { next(); });
        });

        // 7. Ledger entry.
        steps->push_back([st](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx,
                   "INSERT INTO stock_movements (movement_type, lot_id, room_id, quantity_kg, entry_id, exit_id, "
                   "created_by) VALUES ('quarantine', ?, ?, ?, NULL, NULL, ?)",
                   failCb, [next](const Result&) { next(); }, st->in.lotId, st->in.quarantineRoomId,
                   kgText(st->in.grams), st->userId);
        });

        // 8. The case itself.
        steps->push_back([st](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx,
                   "INSERT INTO damaged_stock_cases (farmer_id, product_id, lot_id, source_room_id, "
                   "quarantine_room_id, quantity_kg, reason, spoiled_day, status, created_by) "
                   "VALUES (?, ?, ?, ?, ?, ?, ?, ?, 'open', ?)",
                   failCb,
                   [st, next](const Result& r) {
                       st->caseId = r.insertId();
                       next();
                   },
                   st->farmerId, st->productId, st->in.lotId, st->in.sourceRoomId, st->in.quarantineRoomId,
                   kgText(st->in.grams), st->in.reason, st->in.spoiledDay, st->userId);
        });

        // 9. Commit and answer.
        steps->push_back([st, onOk](const Tx& tx, Next, ErrorCb failCb) {
            execIn(tx, "COMMIT", failCb, [st, onOk](const Result&) {
                Json::Value j;
                j["id"] = static_cast<Json::UInt64>(st->caseId);
                j["farmer_id"] = static_cast<Json::UInt64>(st->farmerId);
                j["product_id"] = static_cast<Json::UInt64>(st->productId);
                j["lot_id"] = static_cast<Json::UInt64>(st->in.lotId);
                j["source_room_id"] = static_cast<Json::UInt64>(st->in.sourceRoomId);
                j["quarantine_room_id"] = static_cast<Json::UInt64>(st->in.quarantineRoomId);
                j["quantity_kg"] = kgText(st->in.grams);
                j["reason"] = st->in.reason;
                j["spoiled_day"] = st->in.spoiledDay;
                j["status"] = "open";
                onOk(j);
            });
        });

        runSteps(t, steps, 0, fail);
    });
}

void OperationsRepository::listCases(bool openOnly, std::function<void(Json::Value)> onOk, ErrorCb onErr)
{
    auto db = dbClient();
    if (!db)
    {
        onErr(noDbError());
        return;
    }
    const std::string sql = std::string("SELECT ") + kCaseColumns + " FROM damaged_stock_cases WHERE " +
                            (openOnly ? "status = 'open'" : "1 = 1") + " ORDER BY id DESC LIMIT 200";
    db->execSqlAsync(
        sql, [onOk](const Result& r) { onOk(itemsOf(r, caseJson)); },
        [onErr](const DrogonDbException& e) { onErr(makeRepoError(e)); });
}

void OperationsRepository::getCase(uint64_t caseId, std::function<void(std::optional<Json::Value>)> onOk, ErrorCb onErr)
{
    auto db = dbClient();
    if (!db)
    {
        onErr(noDbError());
        return;
    }
    const std::string sql = std::string("SELECT ") + kCaseColumns + " FROM damaged_stock_cases WHERE id = ?";
    db->execSqlAsync(
        sql,
        [onOk](const Result& r) {
            if (r.empty())
                onOk(std::nullopt);
            else
                onOk(caseJson(r[0]));
        },
        [onErr](const DrogonDbException& e) { onErr(makeRepoError(e)); }, caseId);
}

void OperationsRepository::disposition(uint64_t caseId, const dto::DispositionInput& in, uint64_t userId,
                                       std::function<void(Json::Value)> onOk, ErrorCb onErr)
{
    auto db = dbClient();
    if (!db)
    {
        onErr(noDbError());
        return;
    }
    // Read the case, then release it through the normal exit. The exit re-checks everything inside its transaction.
    db->execSqlAsync(
        "SELECT farmer_id, lot_id, quantity_kg, quarantine_room_id, status FROM damaged_stock_cases WHERE id = ?",
        [in, userId, caseId, onOk, onErr](const Result& r) {
            if (r.empty())
            {
                onErr(businessError("Damaged-stock case #" + std::to_string(caseId) + " not found"));
                return;
            }
            const auto& row = r[0];
            if (row["status"].as<std::string>() != "open")
            {
                onErr(businessError("Damaged-stock case #" + std::to_string(caseId) + " is already closed"));
                return;
            }
            dto::ExitInput ex;
            ex.roomId = row["quarantine_room_id"].as<uint64_t>();
            ex.farmerId = row["farmer_id"].as<uint64_t>();
            ex.lines.push_back(dto::ExitLineInput{row["lot_id"].as<uint64_t>(),
                                                  kgToGrams(row["quantity_kg"].as<std::string>())});
            ex.payment.milli = in.paymentMilli;
            ex.payment.method = in.paymentMethod;
            ex.payment.reference = in.paymentReference;
            ex.damagedCaseId = caseId;
            ex.decision = in.decision;
            ex.decisionNote = in.note;
            ExitRepository::create(ex, userId, onOk, onErr);
        },
        [onErr](const DrogonDbException& e) { onErr(makeRepoError(e)); }, caseId);
}
// ---------------------------------------------------------------- quarantine status

void OperationsRepository::setQuarantine(uint64_t roomId, bool isQuarantine, std::function<void(Json::Value)> onOk,
                                         ErrorCb onErr)
{
    auto db = dbClient();
    if (!db)
    {
        onErr(noDbError());
        return;
    }
    const std::string label = "Cold room #" + std::to_string(roomId);
    db->execSqlAsync(
        "SELECT id FROM cold_rooms WHERE id = ?",
        [db, roomId, isQuarantine, label, onOk, onErr](const Result& found) {
            if (found.empty())
            {
                onErr(businessError(label + " not found"));
                return;
            }
            db->execSqlAsync(
                "SELECT COUNT(*) AS c FROM stock_allocations WHERE room_id = ?",
                [db, roomId, isQuarantine, label, onOk, onErr](const Result& cnt) {
                    if (cnt[0]["c"].as<int64_t>() > 0)
                    {
                        onErr(businessError(label + " still holds stock: empty it before changing its quarantine status"));
                        return;
                    }
                    db->execSqlAsync(
                        "UPDATE cold_rooms SET is_quarantine = ? WHERE id = ?",
                        [roomId, isQuarantine, onOk](const Result&) {
                            Json::Value j;
                            j["id"] = static_cast<Json::UInt64>(roomId);
                            j["is_quarantine"] = isQuarantine;
                            onOk(j);
                        },
                        [onErr](const DrogonDbException& e) { onErr(makeRepoError(e)); },
                        static_cast<int>(isQuarantine ? 1 : 0), roomId);
                },
                [onErr](const DrogonDbException& e) { onErr(makeRepoError(e)); }, roomId);
        },
        [onErr](const DrogonDbException& e) { onErr(makeRepoError(e)); }, roomId);
}
}  // namespace repositories
