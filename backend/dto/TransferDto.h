#pragma once

#include <json/json.h>

#include <cstdint>
#include <vector>

namespace dto
{
struct TransferLineInput
{
    uint64_t lotId = 0;
    int64_t grams = 0;
};

struct TransferInput
{
    uint64_t fromRoomId = 0;
    uint64_t toRoomId = 0;
    std::vector<TransferLineInput> lines;
};

// Returns an array of {field, message}; empty means valid.
Json::Value parseTransferInput(const Json::Value& body, TransferInput& out);
}  // namespace dto
