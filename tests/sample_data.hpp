// Deterministic synthetic week of pings (Mon 2026-11-23 00:00 to Sun 2026-11-29 24:00 local time, one probe every
// 2 s) with a known outage pattern, shared by the tests and tools/make_sample_log.cpp:
//   - weekdays: an outage between 18:07 and 18:41, and another ~4 h later (22:xx)
//   - early-morning blips Mon 06:02 and Fri 06:12, a 02:05 blip on Tue
//   - Sat 14:33 isolated blip, Sun 19:02 evening outage
//   - ~0.05% isolated single drops (not outages)
#pragma once
#include <random>
#include <vector>

#include "sample.hpp"
#include "timeutil.hpp"

namespace sp::testdata {

struct PlannedOutage { int day; int hour, minute, second; double duration_s; };   // day 0 = Mon 11/23

inline std::vector<PlannedOutage> planned_week() {
    return {
        {0, 6, 2, 11, 8.5},   {0, 18, 14, 44, 16.0}, {0, 22, 3, 18, 12.2},
        {1, 2, 5, 1, 9.8},    {1, 18, 31, 22, 21.5}, {1, 22, 28, 40, 14.0},
        {2, 18, 22, 9, 14.2}, {2, 22, 19, 55, 11.8},
        {3, 18, 41, 3, 18.7}, {3, 22, 38, 14, 14.0},
        {4, 6, 12, 33, 7.2},  {4, 18, 7, 51, 24.1}, {4, 22, 11, 8, 15.3},
        {5, 14, 33, 20, 6.4},
        {6, 19, 2, 47, 8.1},
    };
}

inline std::vector<Sample> sample_week(double interval_s = 2.0) {
    std::vector<Sample> out;
    const std::int64_t t0 = from_local(2026, 11, 23, 0, 0, 0);
    const std::int64_t t1 = from_local(2026, 11, 30, 0, 0, 0);
    std::vector<std::pair<std::int64_t, std::int64_t>> down;
    for (const auto& p : planned_week()) {
        std::int64_t s = from_local(2026, 11, 23 + p.day, p.hour, p.minute, p.second);
        down.push_back({s, s + static_cast<std::int64_t>(p.duration_s * 1000)});
    }
    std::mt19937 rng(42);
    std::uniform_real_distribution<double> u(0, 1);
    std::normal_distribution<double> lat(18.0, 2.5);
    const std::int64_t step = static_cast<std::int64_t>(interval_s * 1000);
    long seq = 0;
    size_t di = 0;
    for (std::int64_t t = t0; t < t1; t += step) {
        Sample s;
        s.seq = ++seq;
        s.t_ms = t;
        s.host = "8.8.8.8";
        s.ip = "8.8.8.8";
        while (di < down.size() && down[di].second <= t) ++di;
        bool in_outage = di < down.size() && t >= down[di].first && t < down[di].second;
        // Snap outage starts onto the probe grid: a probe at/after the planned start is the first lost one.
        if (in_outage || u(rng) < 0.0005) {
            s.status = Status::Timeout;
        } else {
            s.status = Status::Reply;
            s.rtt_ms = std::max(5.0, lat(rng));
            s.bytes = 32;
            s.ttl = 117;
        }
        out.push_back(s);
    }
    return out;
}

}  // namespace sp::testdata
