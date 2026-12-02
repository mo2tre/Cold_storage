#include "dto/BillingRateDto.h"

#include <cctype>
#include <cmath>

#include "utils/Validation.h"

namespace dto
{
using validation::addError;

namespace
{
bool readOptionalId(const Json::Value& body, const char* key, uint64_t& out, Json::Value& d)
{
    if (!body.isMember(key) || body[key].isNull())
        return true;  // optional, stays 0
    if (!body[key].isIntegral() || body[key].asInt64() < 1)
    {
        addError(d, key, "must be a positive integer");
        return false;
    }
    out = static_cast<uint64_t>(body[key].asInt64());
    return true;
}
}  // namespace

Json::Value parseBillingRateInput(const Json::Value& body, BillingRateInput& out)
{
    Json::Value d(Json::arrayValue);
    if (!body.isObject())
    {
        addError(d, "body", "must be a JSON object");
        return d;
    }

    if (!body.isMember("product_id") || !body["product_id"].isIntegral() || body["product_id"].asInt64() < 1)
        addError(d, "product_id", "is required and must be a positive integer");
    else
        out.productId = static_cast<uint64_t>(body["product_id"].asInt64());

    readOptionalId(body, "farmer_id", out.farmerId, d);

    if (!body.isMember("rate_per_kg_per_day") || !body["rate_per_kg_per_day"].isNumeric())
    {
        addError(d, "rate_per_kg_per_day", "is required and must be a number");
    }
    else
    {
        const double v = body["rate_per_kg_per_day"].asDouble();
        const double scaled = v * 1000.0;
        if (!(v > 0.0) || v > 9999999.999)
            addError(d, "rate_per_kg_per_day", "must be greater than 0 and at most 9999999.999");
        else if (std::fabs(scaled - std::round(scaled)) > 1e-6)
            addError(d, "rate_per_kg_per_day", "must have at most 3 decimal places");
        else
            out.milli = static_cast<int64_t>(std::round(scaled));
    }

    if (body.isMember("currency") && !body["currency"].isNull())
    {
        const std::string c = body["currency"].isString() ? body["currency"].asString() : std::string();
        bool ok = c.size() == 3;
        for (char ch : c)
            ok = ok && std::isupper(static_cast<unsigned char>(ch));
        if (!ok)
            addError(d, "currency", "must be a 3-letter code such as TND");
        else
            out.currency = c;
    }
    return d;
}
}  // namespace dto
