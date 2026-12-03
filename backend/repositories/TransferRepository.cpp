#include "repositories/TransferRepository.h"

#include <drogon/drogon.h>
#include <drogon/orm/DbClient.h>

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "repositories/Db.h"
#include "repositories/TxSteps.h"

namespace repositories
{
namespace
{
using txsteps::csvOf;
using txsteps::execIn;
using txsteps::kgText;
using txsteps::kgToGrams;
using txsteps::Next;
using txsteps::runSteps;
using txsteps::Step;
using txsteps::Tx;

struct Stored
{
    uint64_t roomId;
    uint64_t lotId;
    int64_t grams;
    uint64_t productId;
};

struct State
{
    dto::TransferInput input;
    uint64_t userId = 0;
    int64_t toCapacityG = 0;
    std::set<uint64_t> allowedInTo;    // products allowed in the destination room
    std::vector<Stored> stored;        // stock rows of both rooms (locked)
    std::vector<int64_t> storedFromG;  // per line: grams the lot holds in the source room
    std::vector<uint64_t> productIds;  // per line
};

Json::Value summaryJson(const State& st)
{
    Json::Value j;
    j["from_room_id"] = static_cast<Json::UInt64>(st.input.fromRoomId);
    j["to_room_id"] = static_cast<Json::UInt64>(st.input.toRoomId);
    Json::Value lines(Json::arrayValue);
    for (size_t i = 0; i < st.input.lines.size(); ++i)
    {
        Json::Value l;
        l["lot_id"] = static_cast<Json::UInt64>(st.input.lines[i].lotId);
        l["product_id"] = static_cast<Json::UInt64>(st.input.lines[i].lotId == 0 ? 0 : st.productIds[i]);
        l["quantity_kg"] = st.input.lines[i].grams / 1000.0;
        lines.append(l);
    }
    j["lines"] = lines;
    return j;
}
}  // namespace

void TransferRepository::create(const dto::TransferInput& in, uint64_t userId, std::function<void(Json::Value)> onOk,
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
    st->storedFromG.assign(in.lines.size(), 0);
    st->productIds.assign(in.lines.size(), 0);

    const std::set<uint64_t> rooms{in.fromRoomId, in.toRoomId};  // ascending: consistent lock order
    const std::string roomCsv = csvOf(rooms);
    const uint64_t fromRoom = in.fromRoomId;
    const uint64_t toRoom = in.toRoomId;
    const size_t lineCount = in.lines.size();

    db->newTransactionAsync([st, onOk, onErr, roomCsv, fromRoom, toRoom, lineCount](const Tx& t) {
        const ErrorCb fail = [t, onErr](const RepoError& e) {
            t->execSqlAsync("ROLLBACK", [](const drogon::orm::Result&) {},
                            [](const drogon::orm::DrogonDbException&) {});
            onErr(e);
        };

        auto steps = std::make_shared<std::vector<Step>>();

        // 1. Lock both rooms and check they exist and are active.
        steps->push_back([st, roomCsv](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx, "SELECT id, is_active, is_quarantine, capacity_kg FROM cold_rooms WHERE FIND_IN_SET(id, ?) ORDER BY id FOR UPDATE",
                   failCb,
                   [st, next, failCb](const drogon::orm::Result& r) {
                       std::map<uint64_t, std::pair<bool, int64_t>> found;
                       std::set<uint64_t> quarantine;
                       for (const auto& row : r)
                       {
                           found[row["id"].as<uint64_t>()] = {row["is_active"].as<int>() != 0,
                                                              kgToGrams(row["capacity_kg"].as<std::string>())};
                           if (row["is_quarantine"].as<int>() != 0)
                               quarantine.insert(row["id"].as<uint64_t>());
                       }
                       for (uint64_t rid : {st->input.fromRoomId, st->input.toRoomId})
                       {
                           const std::string label = "Cold room #" + std::to_string(rid);
                           auto it = found.find(rid);
                           if (it == found.end())
                           {
                               failCb(businessError(label + " not found"));
                               return;
                           }
                           if (!it->second.first)
                           {
                               failCb(businessError(label + " is inactive"));
                               return;
                           }
                       }
                       if (quarantine.count(st->input.toRoomId) > 0)
                       {
                           failCb(businessError("Cold room #" + std::to_string(st->input.toRoomId) +
                                                " is a quarantine room: damaged goods only enter it through a damaged-stock case"));
                           return;
                       }
                       st->toCapacityG = found[st->input.toRoomId].second;
                       next();
                   },
                   roomCsv);
        });

        // 2. Locking read of every stock row in both rooms (with the product of each lot).
        steps->push_back([st, roomCsv](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx,
                   "SELECT a.room_id, a.lot_id, a.quantity_kg, l.product_id FROM stock_allocations a "
                   "JOIN stock_lots l ON l.id = a.lot_id WHERE FIND_IN_SET(a.room_id, ?) FOR UPDATE",
                   failCb,
                   [st, next](const drogon::orm::Result& r) {
                       for (const auto& row : r)
                           st->stored.push_back({row["room_id"].as<uint64_t>(), row["lot_id"].as<uint64_t>(),
                                                 kgToGrams(row["quantity_kg"].as<std::string>()),
                                                 row["product_id"].as<uint64_t>()});
                       next();
                   },
                   roomCsv);
        });

        // 3. Products allowed in the destination room, then all the business checks.
        steps->push_back([st](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx, "SELECT product_id FROM room_products WHERE room_id = ?", failCb,
                   [st, next, failCb](const drogon::orm::Result& r) {
                       for (const auto& row : r)
                           st->allowedInTo.insert(row["product_id"].as<uint64_t>());

                       int64_t usedToG = 0;
                       std::map<uint64_t, Stored> fromRows;  // lot id -> row in the source room
                       for (const auto& s : st->stored)
                       {
                           if (s.roomId == st->input.fromRoomId)
                               fromRows[s.lotId] = s;
                           else if (s.roomId == st->input.toRoomId)
                               usedToG += s.grams;
                       }

                       const std::string fromLabel = "cold room #" + std::to_string(st->input.fromRoomId);
                       const std::string toLabel = "cold room #" + std::to_string(st->input.toRoomId);
                       int64_t incomingG = 0;
                       for (size_t i = 0; i < st->input.lines.size(); ++i)
                       {
                           const auto& line = st->input.lines[i];
                           const std::string lot = "Lot #" + std::to_string(line.lotId);
                           auto it = fromRows.find(line.lotId);
                           if (it == fromRows.end())
                           {
                               failCb(businessError(lot + " is not stored in " + fromLabel));
                               return;
                           }
                           if (line.grams > it->second.grams)
                           {
                               failCb(businessError(lot + " has " + kgText(it->second.grams) + " kg in " + fromLabel +
                                                    ", " + kgText(line.grams) + " kg requested"));
                               return;
                           }
                           if (st->allowedInTo.count(it->second.productId) == 0)
                           {
                               failCb(businessError("Product #" + std::to_string(it->second.productId) +
                                                    " is not allowed in " + toLabel));
                               return;
                           }
                           st->storedFromG[i] = it->second.grams;
                           st->productIds[i] = it->second.productId;
                           incomingG += line.grams;
                       }

                       const int64_t freeG = st->toCapacityG - usedToG;
                       if (incomingG > freeG)
                       {
                           failCb(businessError(toLabel + " has " + kgText(freeG < 0 ? 0 : freeG) + " kg free, " +
                                                kgText(incomingG) + " kg requested"));
                           return;
                       }
                       next();
                   },
                   st->input.toRoomId);
        });

        // 4. Writes: for each line, take the lot out of the source room and put it in the destination room.
        for (size_t i = 0; i < lineCount; ++i)
        {
            steps->push_back([st, i, fromRoom](const Tx& tx, Next next, ErrorCb failCb) {
                const auto& line = st->input.lines[i];
                if (st->storedFromG[i] == line.grams)
                {
                    execIn(tx, "DELETE FROM stock_allocations WHERE lot_id = ? AND room_id = ?", failCb,
                           [next](const drogon::orm::Result&) { next(); }, line.lotId, fromRoom);
                }
                else
                {
                    execIn(tx, "UPDATE stock_allocations SET quantity_kg = quantity_kg - ? WHERE lot_id = ? AND room_id = ?",
                           failCb, [next](const drogon::orm::Result&) { next(); }, kgText(line.grams), line.lotId,
                           fromRoom);
                }
            });

            steps->push_back([st, i, toRoom](const Tx& tx, Next next, ErrorCb failCb) {
                const auto& line = st->input.lines[i];
                execIn(tx,
                       "INSERT INTO stock_allocations (lot_id, room_id, quantity_kg) VALUES (?, ?, ?) "
                       "ON DUPLICATE KEY UPDATE quantity_kg = quantity_kg + VALUES(quantity_kg)",
                       failCb, [next](const drogon::orm::Result&) { next(); }, line.lotId, toRoom,
                       kgText(line.grams));
            });

            steps->push_back([st, i, fromRoom](const Tx& tx, Next next, ErrorCb failCb) {
                const auto& line = st->input.lines[i];
                execIn(tx,
                       "INSERT INTO stock_movements (movement_type, lot_id, room_id, quantity_kg, entry_id, created_by) "
                       "VALUES ('transfer_out', ?, ?, ?, NULL, ?)",
                       failCb, [next](const drogon::orm::Result&) { next(); }, line.lotId, fromRoom,
                       kgText(line.grams), st->userId);
            });

            steps->push_back([st, i, toRoom](const Tx& tx, Next next, ErrorCb failCb) {
                const auto& line = st->input.lines[i];
                execIn(tx,
                       "INSERT INTO stock_movements (movement_type, lot_id, room_id, quantity_kg, entry_id, created_by) "
                       "VALUES ('transfer_in', ?, ?, ?, NULL, ?)",
                       failCb, [next](const drogon::orm::Result&) { next(); }, line.lotId, toRoom,
                       kgText(line.grams), st->userId);
            });
        }

        // 5. Commit and answer with the summary.
        steps->push_back([st, onOk](const Tx& tx, Next, ErrorCb failCb) {
            execIn(tx, "COMMIT", failCb, [st, onOk](const drogon::orm::Result&) { onOk(summaryJson(*st)); });
        });

        runSteps(t, steps, 0, fail);
    });
}
}  // namespace repositories

