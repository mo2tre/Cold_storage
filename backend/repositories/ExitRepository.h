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
    // One transaction: checks stock and rates, computes the invoice, requires the full payment,
    // then writes the exit, stock movements, invoice, invoice lines and payment. Any failure rolls all back.
    static void create(const dto::ExitInput& in, uint64_t userId, std::function<void(Json::Value)> onOk,
                       ErrorCb onErr);
};
}  // namespace repositories
