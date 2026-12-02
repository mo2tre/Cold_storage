#pragma once

#include <json/json.h>

#include <functional>

#include "dto/TransferDto.h"
#include "repositories/RepoError.h"

namespace repositories
{
class TransferRepository
{
  public:
    // Moves stock between two cold rooms in ONE transaction. Any failure rolls everything back.
    static void create(const dto::TransferInput& in, uint64_t userId, std::function<void(Json::Value)> onOk,
                       ErrorCb onErr);
};
}  // namespace repositories
