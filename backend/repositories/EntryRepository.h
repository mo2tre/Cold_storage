#pragma once

#include <json/json.h>

#include <cstdint>
#include <functional>
#include <optional>

#include "dto/EntryDto.h"
#include "repositories/RepoError.h"

namespace repositories
{
class EntryRepository
{
  public:
    static void list(uint64_t page, uint64_t pageSize, std::function<void(Json::Value, uint64_t)> onOk,
                     ErrorCb onErr);
    static void findById(uint64_t id, std::function<void(std::optional<Json::Value>)> onOk, ErrorCb onErr);

    // Receiving: validates everything, then writes entry, details, lots, allocations and movements
    // in ONE database transaction. Any failure rolls the whole entry back.
    static void create(const dto::EntryInput& in, uint64_t userId, std::function<void(Json::Value)> onOk,
                       ErrorCb onErr);
};
}  // namespace repositories
