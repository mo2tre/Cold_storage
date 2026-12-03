#pragma once

#include <json/json.h>

#include <cstdint>
#include <string>
#include <vector>

namespace dto
{
struct ExitLineInput
{
    uint64_t lotId = 0;
    int64_t grams = 0;
};

struct PaymentInput
{
    int64_t milli = 0;  // amount in millimes (1 TND = 1000)
    std::string method;
    std::string reference;
};

struct ExitInput
{
    uint64_t roomId = 0;
    uint64_t farmerId = 0;
    std::vector<ExitLineInput> lines;
    PaymentInput payment;  // full payment is required before release
};

// Returns an array of {field, message}; empty means valid.
Json::Value parseExitInput(const Json::Value& body, ExitInput& out);
}  // namespace dto
