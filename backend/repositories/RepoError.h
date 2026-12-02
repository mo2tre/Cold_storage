#pragma once

#include <functional>
#include <string>
#include <utility>

namespace repositories
{
struct RepoError
{
    bool duplicate = false;      // unique constraint violated
    std::string message;         // for server logs only, never sent to clients
    bool business = false;       // a business rule was broken; userMessage is safe to show
    std::string userMessage;
};

using ErrorCb = std::function<void(const RepoError&)>;

inline RepoError businessError(std::string msg)
{
    RepoError e;
    e.business = true;
    e.userMessage = std::move(msg);
    return e;
}
}  // namespace repositories
