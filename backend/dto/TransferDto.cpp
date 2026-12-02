#include "dto/TransferDto.h"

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

// Kilograms with at most 3 decimals -> grams.
bool readKg(const Json::Value& v, const std::string& label, int64_t& grams, Json::Value& d)
{
    if (!v.isNumeric())
    {
        addError(d, label, "must be a number");
        return false;
    }
    const double kg = v.asDouble();
    if (!(kg > 0.0) || kg > 999999999.999)
    {
        addError(d, label, "must be greater than 0 and at most 999999999.999");
        return false;
    }
    const double scaled = kg * 1000.0;
    const double rounded = std::round(scaled);
    if (std::fabs(scaled - rounded) > 1e-6)
    {
        addError(d, label, "must have at most 3 decimal places");
        return false;
    }
    grams = static_cast<int64_t>(rounded);
    return true;
}
}  // namespace

Json::Value parseTransferInput(const Json::Value& body, TransferInput& out)
{
    Json::Value d(Json::arrayValue);
    if (!body.isObject())
    {
        addError(d, "body", "must be a JSON object");
        return d;
    }

    readId(body, "from_room_id", "from_room_id", out.fromRoomId, d);
    readId(body, "to_room_id", "to_room_id", out.toRoomId, d);
    if (out.fromRoomId != 0 && out.fromRoomId == out.toRoomId)
        addError(d, "to_room_id", "must be different from from_room_id");

    if (!body.isMember("lines") || !body["lines"].isArray() || body["lines"].empty() || body["lines"].size() > 50)
    {
        addError(d, "lines", "must be an array of 1 to 50 items");
        return d;
    }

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

        TransferLineInput line;
        readId(ln, "lot_id", idx + ".lot_id", line.lotId, d);
        if (line.lotId != 0 && !lots.insert(line.lotId).second)
            addError(d, idx + ".lot_id", "lot listed twice in the same transfer");

        if (!ln.isMember("quantity_kg") || ln["quantity_kg"].isNull())
            addError(d, idx + ".quantity_kg", "is required");
        else
            readKg(ln["quantity_kg"], idx + ".quantity_kg", line.grams, d);

        out.lines.push_back(line);
    }
    return d;
}
}  // namespace dto
