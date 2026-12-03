#include "dto/OperationsDto.h"

#include <cctype>
#include <cmath>

#include "utils/Validation.h"

namespace dto
{
namespace
{
using validation::addError;
using validation::requiredString;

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

// Number with at most `decimals` decimals (2 or 3), scaled to an integer (x100 or x1000).
bool readScaled(const Json::Value& v, const std::string& label, int decimals, double lo, double hi, int64_t& out,
                Json::Value& d)
{
    if (!v.isNumeric())
    {
        addError(d, label, "must be a number");
        return false;
    }
    const double x = v.asDouble();
    if (!(x >= lo && x <= hi))
    {
        addError(d, label, "must be between " + std::to_string(lo) + " and " + std::to_string(hi));
        return false;
    }
    const double scale = decimals == 2 ? 100.0 : 1000.0;
    const double scaled = x * scale;
    const double rounded = std::round(scaled);
    if (std::fabs(scaled - rounded) > 1e-6)
    {
        addError(d, label, "must have at most " + std::to_string(decimals) + " decimal places");
        return false;
    }
    out = static_cast<int64_t>(rounded);
    return true;
}

bool isIsoDay(const std::string& s)
{
    if (s.size() != 10 || s[4] != '-' || s[7] != '-')
        return false;
    const size_t digits[] = {0, 1, 2, 3, 5, 6, 8, 9};
    for (size_t i : digits)
    {
        if (!std::isdigit(static_cast<unsigned char>(s[i])))
            return false;
    }
    return true;
}

void readOptionalNote(const Json::Value& body, const char* field, size_t maxLen, std::string& out, Json::Value& d)
{
    if (!body.isMember(field) || body[field].isNull())
        return;
    if (!body[field].isString() || body[field].asString().size() > maxLen)
    {
        addError(d, field, "must be a string of at most " + std::to_string(maxLen) + " characters");
        return;
    }
    out = validation::trim(body[field].asString());
}
}  // namespace

Json::Value parseTemperatureInput(const Json::Value& body, TemperatureInput& out)
{
    Json::Value d(Json::arrayValue);
    if (!body.isObject())
    {
        addError(d, "body", "must be a JSON object");
        return d;
    }
    readId(body, "room_id", "room_id", out.roomId, d);
    if (!body.isMember("temperature_c") || body["temperature_c"].isNull())
        addError(d, "temperature_c", "is required");
    else
        readScaled(body["temperature_c"], "temperature_c", 2, -60.0, 60.0, out.centiC, d);
    readOptionalNote(body, "note", 255, out.note, d);
    return d;
}

Json::Value parseInspectionInput(const Json::Value& body, InspectionInput& out)
{
    Json::Value d(Json::arrayValue);
    if (!body.isObject())
    {
        addError(d, "body", "must be a JSON object");
        return d;
    }
    readId(body, "room_id", "room_id", out.roomId, d);
    readId(body, "lot_id", "lot_id", out.lotId, d);
    out.conditionCode = requiredString(body, "condition_code", 30, d);
    if (!out.conditionCode.empty())
    {
        const std::string c = out.conditionCode;
        const bool known = c == "bon_etat" || c == "a_surveiller" || c == "deterioration" || c == "pourriture" ||
                           c == "risque_perte";
        if (!known)
            addError(d, "condition_code",
                     "must be one of: bon_etat, a_surveiller, deterioration, pourriture, risque_perte");
    }
    readOptionalNote(body, "note", 255, out.note, d);
    return d;
}

Json::Value parseDamagedCaseInput(const Json::Value& body, DamagedCaseInput& out)
{
    Json::Value d(Json::arrayValue);
    if (!body.isObject())
    {
        addError(d, "body", "must be a JSON object");
        return d;
    }
    readId(body, "source_room_id", "source_room_id", out.sourceRoomId, d);
    readId(body, "quarantine_room_id", "quarantine_room_id", out.quarantineRoomId, d);
    readId(body, "lot_id", "lot_id", out.lotId, d);
    if (!body.isMember("quantity_kg") || body["quantity_kg"].isNull())
        addError(d, "quantity_kg", "is required");
    else
        readScaled(body["quantity_kg"], "quantity_kg", 3, 0.001, 999999999.999, out.grams, d);
    out.reason = requiredString(body, "reason", 255, d);
    out.spoiledDay = requiredString(body, "spoiled_day", 10, d);
    if (!out.spoiledDay.empty() && !isIsoDay(out.spoiledDay))
        addError(d, "spoiled_day", "must be a date in YYYY-MM-DD format");
    return d;
}

Json::Value parseDispositionInput(const Json::Value& body, DispositionInput& out)
{
    Json::Value d(Json::arrayValue);
    if (!body.isObject())
    {
        addError(d, "body", "must be a JSON object");
        return d;
    }
    out.decision = requiredString(body, "decision", 20, d);
    if (!out.decision.empty())
    {
        const std::string c = out.decision;
        const bool known = c == "destruction" || c == "collection" || c == "return" || c == "other";
        if (!known)
            addError(d, "decision", "must be one of: destruction, collection, return, other");
    }
    readOptionalNote(body, "note", 255, out.note, d);

    if (!body.isMember("payment") || !body["payment"].isObject())
    {
        addError(d, "payment", "is required: the full amount must be paid before release");
        return d;
    }
    const Json::Value& p = body["payment"];
    if (!p.isMember("amount") || p["amount"].isNull())
        addError(d, "payment.amount", "is required");
    else
        readScaled(p["amount"], "payment.amount", 3, 0.001, 999999999.999, out.paymentMilli, d);

    if (!p.isMember("method") || !p["method"].isString() || p["method"].asString().empty() ||
        p["method"].asString().size() > 30)
        addError(d, "payment.method", "is required (1 to 30 characters, e.g. cash)");
    else
        out.paymentMethod = p["method"].asString();

    readOptionalNote(p, "reference", 60, out.paymentReference, d);
    return d;
}
}  // namespace dto
