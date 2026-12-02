#pragma once

#include <json/json.h>

#include <cstdint>
#include <vector>

namespace dto
{
struct ExitLineInput
{
    uint64_t lotId = 0;
    int64_t grams = 0;
};

struct ExitInput
{
    uint64_t roomId = 0;
    std::vector<ExitLineInput> lines;
};

// Returns an array of {field, message}; empty means valid.
Json::Value parseExitInput(const Json::Value& body, ExitInput& out);
}  // namespace dto
