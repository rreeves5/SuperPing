#include "timeutil.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>

namespace sp {

std::int64_t now_ms() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

static std::tm local_tm(std::int64_t t_ms) {
    std::time_t t = static_cast<std::time_t>(t_ms / 1000 - (t_ms < 0 && t_ms % 1000 ? 1 : 0));
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    return tm;
}

LocalTime to_local(std::int64_t t_ms) {
    std::tm tm = local_tm(t_ms);
    return LocalTime{tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec,
                     (tm.tm_wday + 6) % 7};
}

std::int64_t from_local(int year, int month, int day, int hour, int minute, int second) {
    std::tm tm{};
    tm.tm_year = year - 1900;
    tm.tm_mon = month - 1;
    tm.tm_mday = day;
    tm.tm_hour = hour;
    tm.tm_min = minute;
    tm.tm_sec = second;
    tm.tm_isdst = -1;
    std::time_t t = std::mktime(&tm);
    if (t == static_cast<std::time_t>(-1)) return -1;
    return static_cast<std::int64_t>(t) * 1000;
}

std::string fmt_time(std::int64_t t_ms) {
    LocalTime l = to_local(t_ms);
    char b[64];
    std::snprintf(b, sizeof b, "%02d:%02d:%02d", l.hour, l.minute, l.second);
    return b;
}

std::string fmt_datetime(std::int64_t t_ms) {
    LocalTime l = to_local(t_ms);
    char b[64];
    std::snprintf(b, sizeof b, "%04d-%02d-%02d %02d:%02d:%02d", l.year, l.month, l.day, l.hour, l.minute, l.second);
    return b;
}

const char* weekday_name(int wd) {
    static const char* n[] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
    return wd >= 0 && wd < 7 ? n[wd] : "?";
}

std::string fmt_short_day(std::int64_t t_ms) {
    LocalTime l = to_local(t_ms);
    char b[64];
    std::snprintf(b, sizeof b, "%s %d/%d", weekday_name(l.weekday), l.month, l.day);
    return b;
}

std::string fmt_duration(double s) {
    char b[48];
    if (s < 60) {
        std::snprintf(b, sizeof b, "%.1f s", s);
    } else if (s < 3600) {
        long t = std::lround(s);
        std::snprintf(b, sizeof b, "%ld m %02ld s", t / 60, t % 60);
    } else {
        long t = std::lround(s / 60);
        std::snprintf(b, sizeof b, "%ld h %02ld m", t / 60, t % 60);
    }
    return b;
}

std::string fmt_ms(double ms) {
    char b[32];
    std::snprintf(b, sizeof b, ms < 1.0 ? "%.2f" : "%.1f", ms);
    return b;
}

std::string fmt_hhmm(int m) {
    m = ((m % 1440) + 1440) % 1440;
    char b[64];
    std::snprintf(b, sizeof b, "%02d:%02d", m / 60, m % 60);
    return b;
}

std::int64_t parse_local_datetime(const std::string& s) {
    int y, mo, d, h, mi, se;
    char sep;
    if (std::sscanf(s.c_str(), "%d-%d-%d%c%d:%d:%d", &y, &mo, &d, &sep, &h, &mi, &se) != 7) return -1;
    if (sep != ' ' && sep != 'T') return -1;
    if (mo < 1 || mo > 12 || d < 1 || d > 31 || h < 0 || h > 23 || mi < 0 || mi > 59 || se < 0 || se > 60) return -1;
    std::int64_t base = from_local(y, mo, d, h, mi, se);
    if (base < 0) return -1;
    // optional fractional seconds
    auto dot = s.find('.', 17);
    if (dot != std::string::npos) {
        int ms = 0, digits = 0;
        for (size_t i = dot + 1; i < s.size() && digits < 3 && s[i] >= '0' && s[i] <= '9'; ++i, ++digits)
            ms = ms * 10 + (s[i] - '0');
        while (digits++ < 3) ms *= 10;
        base += ms;
    }
    return base;
}

}  // namespace sp
