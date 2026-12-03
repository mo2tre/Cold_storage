#pragma once
// Calendar days as plain integers (days since 1970-01-01), used for report periods.
// "Today" is the local day in Tunisia (UTC+1, fixed), the same rule as billing.

#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>

namespace utils::civil
{
// Howard Hinnant's days_from_civil: exact for the proleptic Gregorian calendar.
inline int64_t daysFromCivil(int64_t y, unsigned m, unsigned d)
{
    y -= m <= 2 ? 1 : 0;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

// Inverse of daysFromCivil, returned as "YYYY-MM-DD".
inline std::string formatDay(int64_t z)
{
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int64_t y = static_cast<int64_t>(yoe) + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    const unsigned d = doy - (153 * mp + 2) / 5 + 1;
    const unsigned m = mp < 10 ? mp + 3 : mp - 9;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04lld-%02u-%02u", static_cast<long long>(m <= 2 ? y + 1 : y), m, d);
    return buf;
}

inline bool isLeap(int64_t y)
{
    return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

inline unsigned daysInMonth(int64_t y, unsigned m)
{
    static const unsigned kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return (m == 2 && isLeap(y)) ? 29 : kDays[m - 1];
}

// "YYYY-MM-DD" -> day number. False unless it is a real calendar date (no 2026-02-30).
inline bool parseIsoDay(const std::string& s, int64_t& day)
{
    if (s.size() != 10 || s[4] != '-' || s[7] != '-')
        return false;
    static const size_t kDigits[] = {0, 1, 2, 3, 5, 6, 8, 9};
    for (size_t i : kDigits)
    {
        if (!std::isdigit(static_cast<unsigned char>(s[i])))
            return false;
    }
    const int64_t y = std::stoll(s.substr(0, 4));
    const unsigned m = static_cast<unsigned>(std::stoi(s.substr(5, 2)));
    const unsigned d = static_cast<unsigned>(std::stoi(s.substr(8, 2)));
    if (m < 1 || m > 12 || d < 1 || d > daysInMonth(y, m))
        return false;
    day = daysFromCivil(y, m, d);
    return true;
}

// Current local day (UTC+1) as a day number.
inline int64_t todayLocalDay()
{
    const auto now = std::chrono::system_clock::now();
    const int64_t secs = std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count() + 3600;
    return secs / 86400;
}
}  // namespace utils::civil
