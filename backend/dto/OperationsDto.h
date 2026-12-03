#pragma once

#include <json/json.h>

#include <cstdint>
#include <string>

namespace dto
{
struct TemperatureInput
{
    uint64_t roomId = 0;
    int64_t centiC = 0;  // 4.50 C -> 450
    std::string note;
};

struct InspectionInput
{
    uint64_t roomId = 0;
    uint64_t lotId = 0;
    std::string conditionCode;  // bon_etat | a_surveiller | deterioration | pourriture | risque_perte
    std::string note;
};

struct DamagedCaseInput
{
    uint64_t sourceRoomId = 0;
    uint64_t quarantineRoomId = 0;
    uint64_t lotId = 0;
    int64_t grams = 0;
    std::string reason;
    std::string spoiledDay;  // YYYY-MM-DD, local day
};

struct DispositionInput
{
    std::string decision;  // destruction | collection | return | other
    std::string note;
    int64_t paymentMilli = 0;
    std::string paymentMethod;
    std::string paymentReference;
};

// Each returns an array of {field, message}; empty means valid.
Json::Value parseTemperatureInput(const Json::Value& body, TemperatureInput& out);
Json::Value parseInspectionInput(const Json::Value& body, InspectionInput& out);
Json::Value parseDamagedCaseInput(const Json::Value& body, DamagedCaseInput& out);
Json::Value parseDispositionInput(const Json::Value& body, DispositionInput& out);
}  // namespace dto
