#include "dto/EntryDto.h"

#include <cmath>
#include <set>

#include "utils/Validation.h"

namespace dto
{
namespace
{
using validation::addError;
using validation::trim;

bool readId(const Json::Value& obj, const char* key, const std::string& label, uint64_t& out, Json::Value& d)
{
    if (!obj.isMember(key))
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

bool readKgMember(const Json::Value& obj, const char* key, const std::string& label, int64_t& grams, Json::Value& d)
{
    if (!obj.isMember(key) || obj[key].isNull())
    {
        addError(d, label, "is required");
        return false;
    }
    return readKg(obj[key], label, grams, d);
}
}  // namespace

Json::Value parseEntryInput(const Json::Value& body, EntryInput& out)
{
    Json::Value d(Json::arrayValue);
    if (!body.isObject())
    {
        addError(d, "body", "must be a JSON object");
        return d;
    }

    readId(body, "farmer_id", "farmer_id", out.farmerId, d);

    if (body.isMember("notes") && !body["notes"].isNull())
    {
        if (!body["notes"].isString())
            addError(d, "notes", "must be a string");
        else
        {
            out.notes = trim(body["notes"].asString());
            if (out.notes.size() > 500)
                addError(d, "notes", "must be at most 500 characters");
        }
    }

    if (!body.isMember("lines") || !body["lines"].isArray() || body["lines"].empty())
    {
        addError(d, "lines", "must be a non-empty array of product lines");
        return d;
    }
    if (body["lines"].size() > 50)
    {
        addError(d, "lines", "at most 50 product lines per entry");
        return d;
    }

    for (Json::ArrayIndex i = 0; i < body["lines"].size(); ++i)
    {
        const Json::Value& ln = body["lines"][i];
        const std::string p = "lines[" + std::to_string(i) + "].";
        if (!ln.isObject())
        {
            addError(d, "lines[" + std::to_string(i) + "]", "must be an object");
            continue;
        }

        LineInput line;
        readId(ln, "product_id", p + "product_id", line.productId, d);

        if (!ln.isMember("allocations") || !ln["allocations"].isArray() || ln["allocations"].empty() ||
            ln["allocations"].size() > 50)
        {
            addError(d, p + "allocations", "must be an array of 1 to 50 room allocations");
            continue;
        }

        std::set<uint64_t> rooms;
        int64_t sum = 0;
        for (Json::ArrayIndex j = 0; j < ln["allocations"].size(); ++j)
        {
            const Json::Value& a = ln["allocations"][j];
            const std::string ap = p + "allocations[" + std::to_string(j) + "].";
            if (!a.isObject())
            {
                addError(d, ap.substr(0, ap.size() - 1), "must be an object");
                continue;
            }
            AllocationInput al;
            readId(a, "room_id", ap + "room_id", al.roomId, d);
            readKgMember(a, "quantity_kg", ap + "quantity_kg", al.grams, d);
            if (al.roomId != 0 && !rooms.insert(al.roomId).second)
                addError(d, ap + "room_id", "room listed twice in the same line");
            sum += al.grams;
            line.allocations.push_back(al);
        }

        readKgMember(ln, "net_weight_kg", p + "net_weight_kg", line.grams, d);
        if (line.grams > 0 && sum != line.grams)
            addError(d, p + "allocations", "quantities must add up to net_weight_kg");

        out.lines.push_back(line);
    }
    return d;
}
}  // namespace dto
