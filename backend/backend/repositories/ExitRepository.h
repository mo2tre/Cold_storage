#pragma once

#include <json/json.h>

#include <functional>

#include "dto/ExitDto.h"
#include "repositories/RepoError.h"

namespace repositories
{
class ExitRepository
{
  public:
    // Takes stock OUT of a cold room (goods leaving the facility) in ONE transaction.
    // Lot remaining_kg goes down; the movement is recorded as 'exit'.
    static void create(const dto::ExitInput& in, uint64_t userId, std::function<void(Json::Value)> onOk,
                       ErrorCb onErr);
};
}  // namespace repositories
