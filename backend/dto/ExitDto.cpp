#include "dto/ExitDto.h"

#include <cmath>
#include <set>

#include "utils/Validation.h"

namespace dto
{
namespace
{
using validation::addError;

bool readId(const Json::Value& obj, const char* key, const std::string& label, uint64_t& out, Json::Value& d)
{
    if (!obj.isMember(key) || obj[key].isNull())
    {
        addError(d, label, "is required");
        return false;
    }
    if (!obj[key].isIntegral() || obj[key].asInt64() < 1)
    {
        addError(d, label, "must be a positive integer");
        return false;
    }
    out = static_cast<uint64_t>(obj[key].asInt64());
    return true;
}

// Number with at most 3 decimals -> thousandths (kg in grams, money in millimes).
bool readThousandths(const Json::Value& v, const std::string& label, int64_t& out, Json::Value& d)
{
    if (!v.isNumeric())
    {
        addError(d, label, "must be a number");
        return false;
    }
    const double x = v.asDouble();
    if (!(x > 0.0) || x > 999999999.999)
    {
        addError(d, label, "must be greater than 0 and at most 999999999.999");
        return false;
    }
    const double scaled = x * 1000.0;
    const double rounded = std::round(scaled);
    if (std::fabs(scaled - rounded) > 1e-6)
    {
        addError(d, label, "must have at most 3 decimal places");
        return false;
    }
    out = static_cast<int64_t>(rounded);
    return true;
}
}  // namespace

Json::Value parseExitInput(const Json::Value& body, ExitInput& out)
{
    Json::Value d(Json::arrayValue);
    if (!body.isObject())
    {
        addError(d, "body", "must be a JSON object");
        return d;
    }

    readId(body, "room_id", "room_id", out.roomId, d);
    readId(body, "farmer_id", "farmer_id", out.farmerId, d);

    if (!body.isMember("lines") || !body["lines"].isArray() || body["lines"].empty() || body["lines"].size() > 50)
    {
        addError(d, "lines", "must be an array of 1 to 50 items");
    }
    else
    {
        std::set<uint64_t> lots;
        for (Json::ArrayIndex i = 0; i < body["lines"].size(); ++i)
        {
            const Json::Value& ln = body["lines"][i];
            const std::string idx = "lines[" + std::to_string(i) + "]";
            if (!ln.isObject())
            {
                addError(d, idx, "must be an object");
                continue;
            }
            ExitLineInput line;
            readId(ln, "lot_id", idx + ".lot_id", line.lotId, d);
            if (line.lotId != 0 && !lots.insert(line.lotId).second)
                addError(d, idx + ".lot_id", "lot listed twice in the same exit");
            if (!ln.isMember("quantity_kg") || ln["quantity_kg"].isNull())
                addError(d, idx + ".quantity_kg", "is required");
            else
                readThousandths(ln["quantity_kg"], idx + ".quantity_kg", line.grams, d);
            out.lines.push_back(line);
        }
    }

    if (!body.isMember("payment") || !body["payment"].isObject())
    {
        addError(d, "payment", "is required: the full amount must be paid before release");
        return d;
    }
    const Json::Value& p = body["payment"];
    if (!p.isMember("amount") || p["amount"].isNull())
        addError(d, "payment.amount", "is required");
    else
        readThousandths(p["amount"], "payment.amount", out.payment.milli, d);

    if (!p.isMember("method") || !p["method"].isString() || p["method"].asString().empty() ||
        p["method"].asString().size() > 30)
        addError(d, "payment.method", "is required (1 to 30 characters, e.g. cash)");
    else
        out.payment.method = p["method"].asString();

    if (p.isMember("reference") && !p["reference"].isNull())
    {
        if (!p["reference"].isString() || p["reference"].asString().size() > 60)
            addError(d, "payment.reference", "must be a string of at most 60 characters");
        else
            out.payment.reference = p["reference"].asString();
    }
    return d;
}
}  // namespace dto
