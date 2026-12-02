#pragma once

#include <json/json.h>

#include <cstdint>
#include <string>
#include <vector>

namespace dto
{
// Weights are kept as integer grams internally (no floating-point drift).
struct AllocationInput
{
    uint64_t roomId = 0;
    int64_t grams = 0;
};

struct LineInput
{
    uint64_t productId = 0;
    int64_t grams = 0;
    std::vector<AllocationInput> allocations;
};

struct EntryInput
{
    uint64_t farmerId = 0;
    std::string notes;
    std::vector<LineInput> lines;
};

// Returns an array of {field, message}; empty means valid.
Json::Value parseEntryInput(const Json::Value& body, EntryInput& out);
}  // namespace dto
