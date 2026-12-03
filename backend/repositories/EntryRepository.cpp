#include "repositories/EntryRepository.h"

#include <drogon/drogon.h>
#include <drogon/orm/DbClient.h>

#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "repositories/Db.h"
#include "repositories/RowUtil.h"

namespace repositories
{
namespace
{
using drogon::orm::DrogonDbException;
using drogon::orm::Result;
using drogon::orm::Row;
using drogon::orm::Transaction;
using Tx = std::shared_ptr<Transaction>;
using Next = std::function<void()>;
using Step = std::function<void(const Tx&, Next, ErrorCb)>;

const std::string kHeaderSql =
    "SELECT e.id, e.reference, e.farmer_id, f.full_name AS farmer_name, e.entry_at, e.status, e.notes, e.created_at "
    "FROM entries e JOIN farmers f ON f.id = e.farmer_id";

struct RoomInfo
{
    bool active = false;
    int64_t capacityG = 0;
    bool quarantine = false;
};

// Everything one receiving transaction needs; filled step by step.
struct State
{
    dto::EntryInput input;
    uint64_t userId = 0;
    uint64_t entryId = 0;
    std::map<uint64_t, bool> products;                // product id -> is_active
    std::map<uint64_t, RoomInfo> rooms;              // room id -> info
    std::set<std::pair<uint64_t, uint64_t>> compat;  // (room, product) allowed
    std::map<uint64_t, int64_t> incoming;            // room id -> grams this entry puts there
    std::vector<uint64_t> detailIds;                 // per line
    std::vector<uint64_t> lotIds;                    // per line
};

std::string kgText(int64_t g)
{
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%lld.%03lld", static_cast<long long>(g / 1000),
                  static_cast<long long>(g % 1000));
    return buf;
}

// DECIMAL text such as "1234.500" -> grams.
int64_t kgToGrams(const std::string& s)
{
    const size_t dot = s.find('.');
    const int64_t whole = std::strtoll(s.substr(0, dot).c_str(), nullptr, 10);
    int64_t frac = 0;
    if (dot != std::string::npos)
    {
        std::string f = s.substr(dot + 1);
        f.resize(3, '0');
        frac = std::strtoll(f.c_str(), nullptr, 10);
    }
    return whole * 1000 + frac;
}

std::string csvOf(const std::set<uint64_t>& ids)
{
    std::string csv;
    for (uint64_t id : ids)
    {
        if (!csv.empty())
            csv += ',';
        csv += std::to_string(id);
    }
    return csv;
}

template <typename OkFn, typename... Args>
void execIn(const Tx& t, const std::string& sql, const ErrorCb& fail, OkFn ok, Args&&... args)
{
    t->execSqlAsync(
        sql,
        [ok](const Result& r) { ok(r); },
        [fail](const DrogonDbException& e) { fail(makeRepoError(e)); },
        std::forward<Args>(args)...);
}

// Runs the steps one after another; a failing step calls fail() and stops the chain.
void runSteps(const Tx& t, const std::shared_ptr<std::vector<Step>>& steps, size_t i, const ErrorCb& fail)
{
    if (i >= steps->size())
        return;
    (*steps)[i](t, [t, steps, i, fail]() { runSteps(t, steps, i + 1, fail); }, fail);
}

Json::Value headerToJson(const Row& r)
{
    Json::Value j;
    j["id"] = static_cast<Json::UInt64>(r["id"].as<uint64_t>());
    j["reference"] = r["reference"].isNull() ? Json::Value(Json::nullValue) : Json::Value(r["reference"].as<std::string>());
    j["entry_at"] = isoUtc(r["entry_at"].as<std::string>());
    j["status"] = r["status"].as<std::string>();
    j["notes"] = r["notes"].isNull() ? Json::Value(Json::nullValue) : Json::Value(r["notes"].as<std::string>());
    j["created_at"] = isoUtc(r["created_at"].as<std::string>());
    Json::Value farmer;
    farmer["id"] = static_cast<Json::UInt64>(r["farmer_id"].as<uint64_t>());
    farmer["full_name"] = r["farmer_name"].as<std::string>();
    j["farmer"] = farmer;
    return j;
}
}  // namespace

void EntryRepository::list(uint64_t page, uint64_t pageSize, std::function<void(Json::Value, uint64_t)> onOk,
                           ErrorCb onErr)
{
    auto db = dbClient();
    if (!db)
    {
        onErr(noDbError());
        return;
    }
    const uint64_t offset = (page - 1) * pageSize;
    db->execSqlAsync(
        "SELECT COUNT(*) AS c FROM entries",
        [=](const Result& countRes) {
            const uint64_t total = countRes.empty() ? 0 : countRes[0]["c"].as<uint64_t>();
            db->execSqlAsync(
                kHeaderSql + " ORDER BY e.id DESC LIMIT ? OFFSET ?",
                [=](const Result& res) {
                    Json::Value items(Json::arrayValue);
                    for (const auto& row : res)
                        items.append(headerToJson(row));
                    onOk(items, total);
                },
                [=](const DrogonDbException& e) { onErr(makeRepoError(e)); }, pageSize, offset);
        },
        [=](const DrogonDbException& e) { onErr(makeRepoError(e)); });
}

void EntryRepository::findById(uint64_t id, std::function<void(std::optional<Json::Value>)> onOk, ErrorCb onErr)
{
    auto db = dbClient();
    if (!db)
    {
        onErr(noDbError());
        return;
    }
    db->execSqlAsync(
        kHeaderSql + " WHERE e.id = ?",
        [=](const Result& head) {
            if (head.empty())
            {
                onOk(std::nullopt);
                return;
            }
            Json::Value entry = headerToJson(head[0]);
            db->execSqlAsync(
                "SELECT d.id AS detail_id, l.id AS lot_id, d.product_id, p.name AS product_name, d.net_weight_kg "
                "FROM entry_details d JOIN stock_lots l ON l.entry_detail_id = d.id "
                "JOIN products p ON p.id = d.product_id WHERE d.entry_id = ? ORDER BY d.id",
                [=](const Result& lines) mutable {
                    db->execSqlAsync(
                        "SELECT l.id AS lot_id, a.room_id, r.code AS room_code, a.quantity_kg "
                        "FROM stock_allocations a JOIN stock_lots l ON l.id = a.lot_id "
                        "JOIN entry_details d ON d.id = l.entry_detail_id "
                        "JOIN cold_rooms r ON r.id = a.room_id WHERE d.entry_id = ? ORDER BY a.lot_id, a.room_id",
                        [=](const Result& allocs) mutable {
                            Json::Value linesJson(Json::arrayValue);
                            for (const auto& ln : lines)
                            {
                                Json::Value j;
                                j["product_id"] = static_cast<Json::UInt64>(ln["product_id"].as<uint64_t>());
                                j["lot_id"] = static_cast<Json::UInt64>(ln["lot_id"].as<uint64_t>());
                                j["product_name"] = ln["product_name"].as<std::string>();
                                j["net_weight_kg"] = decimalOrNull(ln, "net_weight_kg");
                                const uint64_t lotId = ln["lot_id"].as<uint64_t>();
                                Json::Value al(Json::arrayValue);
                                for (const auto& a : allocs)
                                {
                                    if (a["lot_id"].as<uint64_t>() != lotId)
                                        continue;
                                    Json::Value x;
                                    x["room_id"] = static_cast<Json::UInt64>(a["room_id"].as<uint64_t>());
                                    x["room_code"] = a["room_code"].as<std::string>();
                                    x["quantity_kg"] = decimalOrNull(a, "quantity_kg");
                                    al.append(x);
                                }
                                j["allocations"] = al;
                                linesJson.append(j);
                            }
                            entry["lines"] = linesJson;
                            onOk(entry);
                        },
                        [=](const DrogonDbException& e) { onErr(makeRepoError(e)); }, id);
                },
                [=](const DrogonDbException& e) { onErr(makeRepoError(e)); }, id);
        },
        [=](const DrogonDbException& e) { onErr(makeRepoError(e)); }, id);
}

void EntryRepository::create(const dto::EntryInput& in, uint64_t userId, std::function<void(Json::Value)> onOk,
                             ErrorCb onErr)
{
    auto db = dbClient();
    if (!db)
    {
        onErr(noDbError());
        return;
    }

    auto st = std::make_shared<State>();
    st->input = in;
    st->userId = userId;
    st->detailIds.assign(in.lines.size(), 0);
    st->lotIds.assign(in.lines.size(), 0);

    std::set<uint64_t> productIds, roomIds;
    for (const auto& line : in.lines)
    {
        productIds.insert(line.productId);
        for (const auto& al : line.allocations)
        {
            roomIds.insert(al.roomId);
            st->incoming[al.roomId] += al.grams;
        }
    }
    const std::string productCsv = csvOf(productIds);
    const std::string roomCsv = csvOf(roomIds);  // ascending order: consistent lock order
    const uint64_t farmerId = in.farmerId;
    const size_t lineCount = in.lines.size();

    db->newTransactionAsync([st, onOk, onErr, productCsv, roomCsv, farmerId, lineCount](const Tx& t) {
        // Any failure: roll back explicitly, then report.
        const ErrorCb fail = [t, onErr](const RepoError& e) {
            t->execSqlAsync("ROLLBACK", [](const Result&) {}, [](const DrogonDbException&) {});
            onErr(e);
        };

        auto steps = std::make_shared<std::vector<Step>>();

        // ---- checks (rows locked where it matters) ----
        steps->push_back([farmerId](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx, "SELECT is_active FROM farmers WHERE id = ?", failCb,
                   [next, failCb](const Result& r) {
                       if (r.empty())
                           failCb(businessError("Farmer not found"));
                       else if (r[0]["is_active"].as<int>() == 0)
                           failCb(businessError("Farmer is inactive"));
                       else
                           next();
                   },
                   farmerId);
        });

        steps->push_back([st, productCsv](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx, "SELECT id, is_active FROM products WHERE FIND_IN_SET(id, ?)", failCb,
                   [st, next, failCb](const Result& r) {
                       for (const auto& row : r)
                           st->products[row["id"].as<uint64_t>()] = row["is_active"].as<int>() != 0;
                       for (const auto& line : st->input.lines)
                       {
                           const std::string label = "Product #" + std::to_string(line.productId);
                           auto it = st->products.find(line.productId);
                           if (it == st->products.end())
                           {
                               failCb(businessError(label + " not found"));
                               return;
                           }
                           if (!it->second)
                           {
                               failCb(businessError(label + " is inactive"));
                               return;
                           }
                       }
                       next();
                   },
                   productCsv);
        });

        steps->push_back([st, roomCsv](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx,
                   "SELECT id, is_active, is_quarantine, capacity_kg FROM cold_rooms WHERE FIND_IN_SET(id, ?) ORDER BY id FOR UPDATE",
                   failCb,
                   [st, next, failCb](const Result& r) {
                       for (const auto& row : r)
                           st->rooms[row["id"].as<uint64_t>()] = RoomInfo{
                               row["is_active"].as<int>() != 0,
                               kgToGrams(row["capacity_kg"].as<std::string>()),
                               row["is_quarantine"].as<int>() != 0};
                       for (const auto& kv : st->incoming)
                       {
                           const std::string label = "Cold room #" + std::to_string(kv.first);
                           auto it = st->rooms.find(kv.first);
                           if (it == st->rooms.end())
                           {
                               failCb(businessError(label + " not found"));
                               return;
                           }
                           if (!it->second.active)
                           {
                               failCb(businessError(label + " is inactive"));
                               return;
                           }
                           if (it->second.quarantine)
                           {
                               failCb(businessError(label + " is a quarantine room: damaged goods only enter it through a damaged-stock case"));
                               return;
                           }
                       }
                       next();
                   },
                   roomCsv);
        });

        steps->push_back([st, roomCsv](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx, "SELECT room_id, product_id FROM room_products WHERE FIND_IN_SET(room_id, ?)", failCb,
                   [st, next, failCb](const Result& r) {
                       for (const auto& row : r)
                           st->compat.insert({row["room_id"].as<uint64_t>(), row["product_id"].as<uint64_t>()});
                       for (const auto& line : st->input.lines)
                           for (const auto& al : line.allocations)
                               if (st->compat.count({al.roomId, line.productId}) == 0)
                               {
                                   failCb(businessError("Product #" + std::to_string(line.productId) +
                                                        " is not allowed in cold room #" + std::to_string(al.roomId)));
                                   return;
                               }
                       next();
                   },
                   roomCsv);
        });

        // Locking read of what is already stored in those rooms (rooms are locked above).
        steps->push_back([st, roomCsv](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx, "SELECT room_id, quantity_kg FROM stock_allocations WHERE FIND_IN_SET(room_id, ?) FOR UPDATE",
                   failCb,
                   [st, next, failCb](const Result& r) {
                       std::map<uint64_t, int64_t> used;
                       for (const auto& row : r)
                           used[row["room_id"].as<uint64_t>()] += kgToGrams(row["quantity_kg"].as<std::string>());
                       for (const auto& kv : st->incoming)
                       {
                           const int64_t capacity = st->rooms[kv.first].capacityG;
                           const int64_t freeG = capacity - used[kv.first];
                           if (kv.second > freeG)
                           {
                               failCb(businessError("Cold room #" + std::to_string(kv.first) + " has " +
                                                    kgText(freeG < 0 ? 0 : freeG) + " kg free, " +
                                                    kgText(kv.second) + " kg requested"));
                               return;
                           }
                       }
                       next();
                   },
                   roomCsv);
        });

        // ---- writes ----
        steps->push_back([st](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx,
                   "INSERT INTO entries (reference, farmer_id, entry_at, notes, created_by) "
                   "VALUES (NULL, ?, UTC_TIMESTAMP(3), NULLIF(?, ''), ?)",
                   failCb, [st, next](const Result& r) { st->entryId = r.insertId(); next(); },
                   st->input.farmerId, st->input.notes, st->userId);
        });

        steps->push_back([st](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx,
                   "UPDATE entries SET reference = CONCAT('BE-', DATE_FORMAT(entry_at, '%Y'), '-', LPAD(id, 6, '0')) "
                   "WHERE id = ?",
                   failCb, [next](const Result&) { next(); }, st->entryId);
        });

        for (size_t i = 0; i < lineCount; ++i)
        {
            steps->push_back([st, i](const Tx& tx, Next next, ErrorCb failCb) {
                const auto& line = st->input.lines[i];
                execIn(tx, "INSERT INTO entry_details (entry_id, product_id, net_weight_kg) VALUES (?, ?, ?)", failCb,
                       [st, i, next](const Result& r) { st->detailIds[i] = r.insertId(); next(); },
                       st->entryId, line.productId, kgText(line.grams));
            });

            steps->push_back([st, i](const Tx& tx, Next next, ErrorCb failCb) {
                execIn(tx,
                       "INSERT INTO stock_lots (entry_detail_id, farmer_id, product_id, entry_at, received_kg, "
                       "remaining_kg) SELECT d.id, e.farmer_id, d.product_id, e.entry_at, d.net_weight_kg, "
                       "d.net_weight_kg FROM entry_details d JOIN entries e ON e.id = d.entry_id WHERE d.id = ?",
                       failCb, [st, i, next](const Result& r) { st->lotIds[i] = r.insertId(); next(); },
                       st->detailIds[i]);
            });

            const size_t allocCount = st->input.lines[i].allocations.size();
            for (size_t j = 0; j < allocCount; ++j)
            {
                steps->push_back([st, i, j](const Tx& tx, Next next, ErrorCb failCb) {
                    const auto& al = st->input.lines[i].allocations[j];
                    execIn(tx, "INSERT INTO stock_allocations (lot_id, room_id, quantity_kg) VALUES (?, ?, ?)", failCb,
                           [next](const Result&) { next(); }, st->lotIds[i], al.roomId, kgText(al.grams));
                });
                steps->push_back([st, i, j](const Tx& tx, Next next, ErrorCb failCb) {
                    const auto& al = st->input.lines[i].allocations[j];
                    execIn(tx,
                           "INSERT INTO stock_movements (movement_type, lot_id, room_id, quantity_kg, entry_id, "
                           "created_by) VALUES ('receive', ?, ?, ?, ?, ?)",
                           failCb, [next](const Result&) { next(); }, st->lotIds[i], al.roomId, kgText(al.grams),
                           st->entryId, st->userId);
                });
            }
        }

        // ---- commit, then read the saved entry ----
        steps->push_back([st, onOk, onErr](const Tx& tx, Next, ErrorCb failCb) {
            execIn(tx, "COMMIT", failCb, [st, onOk, onErr](const Result&) {
                EntryRepository::findById(
                    st->entryId,
                    [onOk, onErr](std::optional<Json::Value> entry) {
                        if (entry)
                            onOk(*entry);
                        else
                            onErr(RepoError{false, "committed entry not found"});
                    },
                    onErr);
            });
        });

        runSteps(t, steps, 0, fail);
    });
}
}  // namespace repositories
