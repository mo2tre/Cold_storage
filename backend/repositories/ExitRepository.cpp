#include "repositories/ExitRepository.h"

#include <drogon/drogon.h>
#include <drogon/orm/DbClient.h>

#include <cmath>
#include <functional>
#include <map>
#include <set>
#include <memory>
#include <string>
#include <vector>

#include "repositories/Db.h"
#include "repositories/TxSteps.h"

namespace repositories
{
namespace
{
using drogon::orm::DrogonDbException;
using drogon::orm::Result;
using txsteps::csvOf;
using txsteps::execIn;
using txsteps::kgText;
using txsteps::kgToGrams;
using txsteps::Next;
using txsteps::runSteps;
using txsteps::Step;
using txsteps::Tx;

constexpr const char* kCurrency = "TND";

// Stock of one line's lot in the exit room, plus what billing needs.
struct LotRow
{
    uint64_t lotId = 0;
    int64_t grams = 0;
    uint64_t productId = 0;
    uint64_t farmerId = 0;
    int64_t days = 0;
    std::string entryDay;
};

struct State
{
    dto::ExitInput input;
    uint64_t userId = 0;
    std::string productCsv;
    std::string exitDay;
    std::vector<LotRow> rows;  // per input line
    std::vector<int64_t> rateMilli;
    std::vector<int64_t> amountMilli;
    std::map<uint64_t, int64_t> overrideRates;
    std::map<uint64_t, int64_t> defaultRates;
    int64_t totalMilli = 0;
    uint64_t exitId = 0;
    uint64_t invoiceId = 0;
};

Json::Value summaryJson(const State& st)
{
    Json::Value exit;
    exit["id"] = static_cast<Json::UInt64>(st.exitId);
    exit["farmer_id"] = static_cast<Json::UInt64>(st.input.farmerId);
    exit["room_id"] = static_cast<Json::UInt64>(st.input.roomId);

    Json::Value lines(Json::arrayValue);
    for (size_t i = 0; i < st.input.lines.size(); ++i)
    {
        Json::Value l;
        l["lot_id"] = static_cast<Json::UInt64>(st.rows[i].lotId);
        l["product_id"] = static_cast<Json::UInt64>(st.rows[i].productId);
        l["quantity_kg"] = st.input.lines[i].grams / 1000.0;
        l["rate_per_kg_per_day"] = st.rateMilli[i] / 1000.0;
        l["entry_date"] = st.rows[i].entryDay;
        l["exit_date"] = st.exitDay;
        l["billable_days"] = static_cast<Json::Int64>(st.rows[i].days);
        l["amount"] = st.amountMilli[i] / 1000.0;
        lines.append(l);
    }

    Json::Value pay;
    pay["amount"] = st.input.payment.milli / 1000.0;
    pay["method"] = st.input.payment.method;
    pay["reference"] = st.input.payment.reference.empty() ? Json::Value(Json::nullValue)
                                                          : Json::Value(st.input.payment.reference);

    Json::Value invoice;
    invoice["id"] = static_cast<Json::UInt64>(st.invoiceId);
    invoice["total_amount"] = st.totalMilli / 1000.0;
    invoice["currency"] = kCurrency;
    invoice["lines"] = lines;
    invoice["payment"] = pay;

    Json::Value j;
    j["exit"] = exit;
    j["invoice"] = invoice;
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
    st->rows.assign(in.lines.size(), LotRow{});
    st->rateMilli.assign(in.lines.size(), 0);
    st->amountMilli.assign(in.lines.size(), 0);

    const uint64_t roomId = in.roomId;
    const uint64_t farmerId = in.farmerId;
    const size_t lineCount = in.lines.size();

    db->newTransactionAsync([st, onOk, onErr, roomId, farmerId, lineCount](const Tx& t) {
        const ErrorCb fail = [t, onErr](const RepoError& e) {
            t->execSqlAsync("ROLLBACK", [](const Result&) {}, [](const DrogonDbException&) {});
            onErr(e);
        };

        auto steps = std::make_shared<std::vector<Step>>();

        // 1. Lock the room; check the farmer exists.
        steps->push_back([roomId](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx, "SELECT id FROM cold_rooms WHERE id = ? FOR UPDATE", failCb,
                   [roomId, next, failCb](const Result& r) {
                       if (r.empty())
                       {
                           failCb(businessError("Cold room #" + std::to_string(roomId) + " not found"));
                           return;
                       }
                       next();
                   },
                   roomId);
        });

        steps->push_back([farmerId](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx, "SELECT id FROM farmers WHERE id = ?", failCb,
                   [farmerId, next, failCb](const Result& r) {
                       if (r.empty())
                       {
                           failCb(businessError("Farmer #" + std::to_string(farmerId) + " not found"));
                           return;
                       }
                       next();
                   },
                   farmerId);
        });

        // 1b. Damaged-stock case: open, in this quarantine room, same farmer, same lot, released in full.
        steps->push_back([st, roomId](const Tx& tx, Next next, ErrorCb failCb) {
            if (st->input.damagedCaseId == 0)
            {
                next();
                return;
            }
            const std::string caseLabel = "Damaged-stock case #" + std::to_string(st->input.damagedCaseId);
            execIn(tx,
                   "SELECT lot_id, farmer_id, quantity_kg, quarantine_room_id, status FROM damaged_stock_cases "
                   "WHERE id = ? FOR UPDATE",
                   failCb,
                   [st, next, failCb, roomId, caseLabel](const Result& r) {
                       if (r.empty())
                       {
                           failCb(businessError(caseLabel + " not found"));
                           return;
                       }
                       const auto& row = r[0];
                       if (row["status"].as<std::string>() != "open")
                       {
                           failCb(businessError(caseLabel + " is already closed"));
                           return;
                       }
                       if (row["quarantine_room_id"].as<uint64_t>() != roomId)
                       {
                           failCb(businessError(caseLabel + " is not stored in cold room #" + std::to_string(roomId)));
                           return;
                       }
                       if (st->input.lines.size() != 1 ||
                           st->input.lines[0].lotId != row["lot_id"].as<uint64_t>())
                       {
                           failCb(businessError(caseLabel + " must be released as one line: its own lot"));
                           return;
                       }
                       if (st->input.lines[0].grams != kgToGrams(row["quantity_kg"].as<std::string>()))
                       {
                           failCb(businessError(caseLabel + " must be released in full"));
                           return;
                       }
                       if (row["farmer_id"].as<uint64_t>() != st->input.farmerId)
                       {
                           failCb(businessError(caseLabel + " does not belong to farmer #" +
                                                std::to_string(st->input.farmerId)));
                           return;
                       }
                       next();
                   },
                   st->input.damagedCaseId);
        });

        // 2. Locking read of the stock in this room; checks: lot present, quantity, same farmer.
        steps->push_back([st, roomId](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx,
                   "SELECT a.lot_id, a.quantity_kg, l.product_id, l.farmer_id, "
                   "DATE(DATE_ADD(l.entry_at, INTERVAL 1 HOUR)) AS entry_day, "
                   "DATE(DATE_ADD(UTC_TIMESTAMP(3), INTERVAL 1 HOUR)) AS exit_day, "
                   "DATEDIFF(LEAST(DATE(DATE_ADD(UTC_TIMESTAMP(3), INTERVAL 1 HOUR)), "
                   "COALESCE(c.spoiled_day, DATE(DATE_ADD(UTC_TIMESTAMP(3), INTERVAL 1 HOUR)))), "
                   "DATE(DATE_ADD(l.entry_at, INTERVAL 1 HOUR))) + 1 AS billable_days "
                   "FROM stock_allocations a JOIN stock_lots l ON l.id = a.lot_id "
                   "LEFT JOIN damaged_stock_cases c ON c.lot_id = a.lot_id "
                   "AND c.quarantine_room_id = a.room_id AND c.status = 'open' "
                   "WHERE a.room_id = ? FOR UPDATE",
                   failCb,
                   [st, next, failCb](const Result& r) {
                       std::map<uint64_t, LotRow> inRoom;
                       std::string exitDay;
                       std::set<uint64_t> products;
                       for (const auto& row : r)
                       {
                           LotRow x;
                           x.lotId = row["lot_id"].as<uint64_t>();
                           x.grams = kgToGrams(row["quantity_kg"].as<std::string>());
                           x.productId = row["product_id"].as<uint64_t>();
                           x.farmerId = row["farmer_id"].as<uint64_t>();
                           x.days = row["billable_days"].as<int64_t>();
                           x.entryDay = row["entry_day"].as<std::string>();
                           exitDay = row["exit_day"].as<std::string>();
                           inRoom[x.lotId] = x;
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
                           if (it->second.farmerId != st->input.farmerId)
                           {
                               failCb(businessError(lot + " does not belong to farmer #" +
                                                    std::to_string(st->input.farmerId)));
                               return;
                           }
                           st->rows[i] = it->second;
                           products.insert(it->second.productId);
                       }
                       st->exitDay = exitDay;
                       st->productCsv = csvOf(products);
                       next();
                   },
                   roomId);
        });

        // 3. Farmer surcharge overrides the product default. Load the two scopes separately
        // so a NULL farmer_id can never affect the override lookup.
        st->rateMilli.assign(lineCount, 0);
        steps->push_back([st](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx,
                   "SELECT product_id, rate_per_kg_per_day FROM billing_rates "
                   "WHERE FIND_IN_SET(product_id, ?) AND farmer_id = ? "
                   "AND effective_from <= UTC_TIMESTAMP(3) ORDER BY product_id ASC, effective_from ASC, id ASC",
                   failCb,
                   [st, next](const Result& r) {
                       for (const auto& row : r)
                       {
                           const uint64_t product = row["product_id"].as<uint64_t>();
                            st->overrideRates[product] =
                                kgToGrams(row["rate_per_kg_per_day"].as<std::string>());
                       }
                       next();
                   },
                   st->productCsv, st->input.farmerId);
        });

        steps->push_back([st](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx,
                   "SELECT product_id, rate_per_kg_per_day FROM billing_rates "
                   "WHERE FIND_IN_SET(product_id, ?) AND farmer_id IS NULL "
                   "AND effective_from <= UTC_TIMESTAMP(3) ORDER BY product_id ASC, effective_from ASC, id ASC",
                   failCb,
                   [st, next, failCb](const Result& r) {
                       for (const auto& row : r)
                       {
                           const uint64_t product = row["product_id"].as<uint64_t>();
                           st->defaultRates[product] =
                               kgToGrams(row["rate_per_kg_per_day"].as<std::string>());
                       }

                       int64_t total = 0;
                       for (size_t i = 0; i < st->input.lines.size(); ++i)
                       {
                           const LotRow& x = st->rows[i];
                           int64_t rate = 0;
                           const auto overrideIt = st->overrideRates.find(x.productId);
                           const auto defaultIt = st->defaultRates.find(x.productId);
                           if (overrideIt != st->overrideRates.end())
                               rate = overrideIt->second;
                           else if (defaultIt != st->defaultRates.end())
                               rate = defaultIt->second;
                           else
                           {
                               failCb(businessError("No billing rate set for product #" + std::to_string(x.productId)));
                               return;
                           }

                           st->rateMilli[i] = rate;
                           const long double raw = static_cast<long double>(st->input.lines[i].grams) *
                                                   static_cast<long double>(rate) *
                                                   static_cast<long double>(x.days) / 1000.0L;
                           st->amountMilli[i] = static_cast<int64_t>(std::llroundl(raw));
                           total += st->amountMilli[i];
                       }
                       st->totalMilli = total;

                       if (st->input.payment.milli != total)
                       {
                           failCb(businessError("Full payment of " + kgText(total) + " " + kCurrency +
                                                " is required before release (received " +
                                                kgText(st->input.payment.milli) + ")"));
                           return;
                       }
                       next();
                   },
                   st->productCsv);
        });

        // 4. Writes: exit document.
        steps->push_back([st](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx, "INSERT INTO exits (farmer_id, room_id, created_by) VALUES (?, ?, ?)", failCb,
                   [st, next](const Result& r) {
                       st->exitId = r.insertId();
                       next();
                   },
                   st->input.farmerId, st->input.roomId, st->userId);
        });

        // 5. Per line: take the quantity out of the room, lower the lot, record the exit movement.
        for (size_t i = 0; i < lineCount; ++i)
        {
            steps->push_back([st, i, roomId](const Tx& tx, Next next, ErrorCb failCb) {
                const auto& line = st->input.lines[i];
                if (st->rows[i].grams == line.grams)
                {
                    execIn(tx, "DELETE FROM stock_allocations WHERE lot_id = ? AND room_id = ?", failCb,
                           [next](const Result&) { next(); }, line.lotId, roomId);
                }
                else
                {
                    execIn(tx,
                           "UPDATE stock_allocations SET quantity_kg = quantity_kg - ? WHERE lot_id = ? AND room_id = ?",
                           failCb, [next](const Result&) { next(); }, kgText(line.grams), line.lotId, roomId);
                }
            });

            steps->push_back([st, i](const Tx& tx, Next next, ErrorCb failCb) {
                const auto& line = st->input.lines[i];
                execIn(tx, "UPDATE stock_lots SET remaining_kg = remaining_kg - ? WHERE id = ?", failCb,
                       [next](const Result&) { next(); }, kgText(line.grams), line.lotId);
            });

            steps->push_back([st, i, roomId](const Tx& tx, Next next, ErrorCb failCb) {
                const auto& line = st->input.lines[i];
                execIn(tx,
                       "INSERT INTO stock_movements (movement_type, lot_id, room_id, quantity_kg, entry_id, exit_id, "
                       "created_by) VALUES ('exit', ?, ?, ?, NULL, ?, ?)",
                       failCb, [next](const Result&) { next(); }, line.lotId, roomId, kgText(line.grams),
                       st->exitId, st->userId);
            });
        }

        // 6. Invoice for the exit.
        steps->push_back([st](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx,
                   "INSERT INTO invoices (exit_id, farmer_id, total_amount, currency, status, created_by) "
                   "VALUES (?, ?, ?, ?, 'paid', ?)",
                   failCb,
                   [st, next](const Result& r) {
                       st->invoiceId = r.insertId();
                       next();
                   },
                   st->exitId, st->input.farmerId, kgText(st->totalMilli), std::string(kCurrency), st->userId);
        });

        // 7. Invoice lines, one per lot.
        for (size_t i = 0; i < lineCount; ++i)
        {
            steps->push_back([st, i](const Tx& tx, Next next, ErrorCb failCb) {
                const auto& line = st->input.lines[i];
                const LotRow& x = st->rows[i];
                execIn(tx,
                       "INSERT INTO invoice_lines (invoice_id, lot_id, product_id, quantity_kg, rate_per_kg_per_day, "
                       "entry_date, exit_date, billable_days, amount) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)",
                       failCb, [next](const Result&) { next(); }, st->invoiceId, x.lotId, x.productId,
                       kgText(line.grams), kgText(st->rateMilli[i]), x.entryDay, st->exitDay,
                       static_cast<uint64_t>(x.days), kgText(st->amountMilli[i]));
            });
        }

        // 8. Payment (full amount, recorded now).
        steps->push_back([st](const Tx& tx, Next next, ErrorCb failCb) {
            execIn(tx,
                   "INSERT INTO payments (invoice_id, amount, method, reference, paid_at, created_by) "
                   "VALUES (?, ?, ?, NULLIF(?, ''), UTC_TIMESTAMP(3), ?)",
                   failCb, [next](const Result&) { next(); }, st->invoiceId, kgText(st->input.payment.milli),
                   st->input.payment.method, st->input.payment.reference, st->userId);
        });

        // 8b. Close the damaged-stock case if this exit releases one.
        steps->push_back([st](const Tx& tx, Next next, ErrorCb failCb) {
            if (st->input.damagedCaseId == 0)
            {
                next();
                return;
            }
            execIn(tx,
                   "UPDATE damaged_stock_cases SET status = 'closed', decision = ?, decision_note = NULLIF(?, ''), "
                   "exit_id = ?, closed_at = UTC_TIMESTAMP(3), closed_by = ? WHERE id = ?",
                   failCb, [next](const Result&) { next(); }, st->input.decision, st->input.decisionNote,
                   st->exitId, st->userId, st->input.damagedCaseId);
        });

        // 9. Commit and answer.
        steps->push_back([st, onOk](const Tx& tx, Next, ErrorCb failCb) {
            execIn(tx, "COMMIT", failCb, [st, onOk](const Result&) { onOk(summaryJson(*st)); });
        });

        runSteps(t, steps, 0, fail);
    });
}
}  // namespace repositories
