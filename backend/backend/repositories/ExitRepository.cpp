#include "repositories/ExitRepository.h"

#include <drogon/drogon.h>
#include <drogon/orm/DbClient.h>

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "repositories/Db.h"
#include "repositories/TxSteps.h"

namespace repositories
{
namespace
{
using txsteps::execIn;
using txsteps::kgText;
using txsteps::kgToGrams;
using txsteps::Next;
using txsteps::runSteps;
using txsteps::Step;
using txsteps::Tx;

struct Stock
{
    uint64_t lotId;
    int64_t grams;
    uint64_t productId;
};

struct State
{
    dto::ExitInput input;
    uint64_t userId = 0;
    std::vector<int64_t> storedG;      // per line: grams the lot holds in this room
    std::vector<uint64_t> productIds;  // per line
};

Json::Value summaryJson(const State& st)
{
    Json::Value j;
    j["room_id"] = static_cast<Json::UInt64>(st.input.roomId);
    Json::Value lines(Json::arrayValue);
    for (size_t i = 0; i < st.input.lines.size(); ++i)
    {
        Json::Value l;
        l["lot_id"] = static_cast<Json::UInt64>(st.input.lines[i].lotId);
        l["product_id"] = static_cast<Json::UInt64>(st.productIds[i]);
        l["quantity_kg"] = st.input.lines[i].grams / 1000.0;
        lines.append(l);
    }
    j["lines"] = lines;
    return j;
}
}  // namespace

void ExitRepository::create(const dto::ExitInput& in, uint64_t userId, std::function<void(Json::Value)> onOk,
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
    st->storedG.assign(in.lines.size(), 0);
    st->productIds.assign(in.lines.size(), 0);

    const uint64_t roomId = in.roomId;
    const size_t lineCount = in.lines.size();

    db->newTransactionAsync([st, onOk, onErr, roomId, lineCount](const Tx& t) {
        const ErrorCb fail = [t, onErr](const RepoError& e) {
            t->execSqlAsync("ROLLBACK", [](const drogon::orm::Result&) {},
                            [](const drogon::orm::DrogonDbException&) {});
            onErr(e);
        };

        auto steps = std::make_shared<std::vector<Step>>();

        // 1. Lock the room and check it exists.
        steps->push_back([st, roomId](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx, "SELECT id FROM cold_rooms WHERE id = ? FOR UPDATE", failCb,
                   [st, next, failCb](const drogon::orm::Result& r) {
                       if (r.empty())
                       {
                           failCb(businessError("Cold room #" + std::to_string(st->input.roomId) + " not found"));
                           return;
                       }
                       next();
                   },
                   roomId);
        });

        // 2. Locking read of the stock in this room, then checks for every line.
        steps->push_back([st, roomId](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx,
                   "SELECT a.lot_id, a.quantity_kg, l.product_id FROM stock_allocations a "
                   "JOIN stock_lots l ON l.id = a.lot_id WHERE a.room_id = ? FOR UPDATE",
                   failCb,
                   [st, next, failCb](const drogon::orm::Result& r) {
                       std::map<uint64_t, Stock> inRoom;
                       for (const auto& row : r)
                       {
                           const uint64_t lot = row["lot_id"].as<uint64_t>();
                           inRoom[lot] = Stock{lot, kgToGrams(row["quantity_kg"].as<std::string>()),
                                               row["product_id"].as<uint64_t>()};
                       }

                       const std::string room = "cold room #" + std::to_string(st->input.roomId);
                       for (size_t i = 0; i < st->input.lines.size(); ++i)
                       {
                           const auto& line = st->input.lines[i];
                           const std::string lot = "Lot #" + std::to_string(line.lotId);
                           auto it = inRoom.find(line.lotId);
                           if (it == inRoom.end())
                           {
                               failCb(businessError(lot + " is not stored in " + room));
                               return;
                           }
                           if (line.grams > it->second.grams)
                           {
                               failCb(businessError(lot + " has " + kgText(it->second.grams) + " kg in " + room +
                                                    ", " + kgText(line.grams) + " kg requested"));
                               return;
                           }
                           st->storedG[i] = it->second.grams;
                           st->productIds[i] = it->second.productId;
                       }
                       next();
                   },
                   roomId);
        });

        // 3. Writes, per line: take the quantity out of the room, lower the lot's remaining_kg, record the movement.
        for (size_t i = 0; i < lineCount; ++i)
        {
            steps->push_back([st, i, roomId](const Tx& tx, Next next, ErrorCb failCb) {
                const auto& line = st->input.lines[i];
                if (st->storedG[i] == line.grams)
                {
                    execIn(tx, "DELETE FROM stock_allocations WHERE lot_id = ? AND room_id = ?", failCb,
                           [next](const drogon::orm::Result&) { next(); }, line.lotId, roomId);
                }
                else
                {
                    execIn(tx,
                           "UPDATE stock_allocations SET quantity_kg = quantity_kg - ? WHERE lot_id = ? AND room_id = ?",
                           failCb, [next](const drogon::orm::Result&) { next(); }, kgText(line.grams), line.lotId,
                           roomId);
                }
            });

            steps->push_back([st, i](const Tx& tx, Next next, ErrorCb failCb) {
                const auto& line = st->input.lines[i];
                execIn(tx, "UPDATE stock_lots SET remaining_kg = remaining_kg - ? WHERE id = ?", failCb,
                       [next](const drogon::orm::Result&) { next(); }, kgText(line.grams), line.lotId);
            });

            steps->push_back([st, i, roomId](const Tx& tx, Next next, ErrorCb failCb) {
                const auto& line = st->input.lines[i];
                execIn(tx,
                       "INSERT INTO stock_movements (movement_type, lot_id, room_id, quantity_kg, entry_id, created_by) "
                       "VALUES ('exit', ?, ?, ?, NULL, ?)",
                       failCb, [next](const drogon::orm::Result&) { next(); }, line.lotId, roomId,
                       kgText(line.grams), st->userId);
            });
        }

        // 4. Commit and answer with the summary.
        steps->push_back([st, onOk](const Tx& tx, Next, ErrorCb failCb) {
            execIn(tx, "COMMIT", failCb, [st, onOk](const drogon::orm::Result&) { onOk(summaryJson(*st)); });
        });

        runSteps(t, steps, 0, fail);
    });
}
}  // namespace repositories
