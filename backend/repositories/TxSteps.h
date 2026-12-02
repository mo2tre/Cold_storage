#pragma once

#include <drogon/drogon.h>
#include <drogon/orm/DbClient.h>

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <initializer_list>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "repositories/Db.h"
#include "repositories/RepoError.h"

// Helpers for multi-step transactions: each step runs after the previous one succeeds.
namespace repositories::txsteps
{
using drogon::orm::DrogonDbException;
using drogon::orm::Result;
using drogon::orm::Transaction;
using Tx = std::shared_ptr<Transaction>;
using Next = std::function<void()>;
using Step = std::function<void(const Tx&, Next, ErrorCb)>;

template <typename... Args>
void execIn(const Tx& t, const std::string& sql, const ErrorCb& fail, std::function<void(const Result&)> ok,
            Args&&... args)
{
    t->execSqlAsync(
        sql,
        [ok](const Result& r) { ok(r); },
        [fail](const DrogonDbException& e) { fail(makeRepoError(e)); },
        std::forward<Args>(args)...);
}

inline void runSteps(const Tx& t, const std::shared_ptr<std::vector<Step>>& steps, size_t i, const ErrorCb& fail)
{
    if (i >= steps->size())
        return;
    (*steps)[i](t, [t, steps, i, fail]() { runSteps(t, steps, i + 1, fail); }, fail);
}

// 5000 grams -> "5.000"
inline std::string kgText(int64_t g)
{
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%lld.%03lld", static_cast<long long>(g / 1000), static_cast<long long>(g % 1000));
    return buf;
}

// DECIMAL text such as "1234.500" -> grams.
inline int64_t kgToGrams(const std::string& s)
{
    const size_t dot = s.find('.');
    const int64_t whole = std::strtoll(s.substr(0, dot).c_str(), nullptr, 10);
    int64_t frac = 0;
    if (dot != std::string::npos)
    {
        std::string f = s.substr(dot + 1);
        f.resize(3, '0');
        frac = std::strtoll(f.c_str(), nullptr, 10);
    }
    return whole * 1000 + frac;
}

inline std::string csvOf(const std::set<uint64_t>& ids)
{
    std::string csv;
    for (uint64_t id : ids)
    {
        if (!csv.empty())
            csv += ',';
        csv += std::to_string(id);
    }
    return csv;
}
}  // namespace repositories::txsteps
