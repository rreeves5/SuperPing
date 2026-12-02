// Small wall-clock helpers (local time is what the user cares about for "when do outages happen").
#pragma once
#include <cstdint>
#include <string>

namespace sp {

std::int64_t now_ms();                                   // wall clock, ms since epoch

struct LocalTime { int year, month, day, hour, minute, second, weekday; };  // weekday: 0=Mon .. 6=Sun
LocalTime to_local(std::int64_t t_ms);
std::int64_t from_local(int year, int month, int day, int hour, int minute, int second);  // -1 on error

std::string fmt_time(std::int64_t t_ms);                // "14:22:06"
std::string fmt_datetime(std::int64_t t_ms);            // "2026-12-01 14:22:06"
std::string fmt_short_day(std::int64_t t_ms);           // "Mon 11/24"
std::string fmt_duration(double seconds);               // "8.5 s", "3 m 22 s", "1 h 04 m"
std::string fmt_hhmm(int minutes_of_day);               // "18:14"
const char* weekday_name(int wd);
std::string fmt_ms(double ms);                           // "16.2", sub-ms as "0.06"                       // "Mon"
// Parses "YYYY-MM-DD HH:MM:SS[.mmm]" or "YYYY-MM-DDTHH:MM:SS" as local time. -1 on failure.
std::int64_t parse_local_datetime(const std::string& s);

}  // namespace sp
