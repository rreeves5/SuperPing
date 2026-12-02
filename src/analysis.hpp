// Heuristic outage analysis over a ping log (current session or a loaded CSV).
//   outage   = at least `min_consecutive` lost packets in a row (single drops are counted separately)
//   duration = from the first lost probe to the next reply (or last lost probe + interval at the end of data)
// Heuristics produce plain-English Findings: time-of-day / weekday clustering, median and longest duration,
// recurring cadence (e.g. "every ~4 h"), same-time-daily repeats, short-blip vs long-outage mix, total downtime.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "sample.hpp"

namespace sp {

struct AnalysisOptions {
    int min_consecutive = 2;        // lost packets in a row that make an outage
    std::int64_t from_ms = 0;       // only samples at/after this time (0 = no limit)
    std::int64_t to_ms = 0;         // only samples before this time (0 = no limit)
};

struct Outage {
    std::int64_t start_ms = 0;
    std::int64_t end_ms = 0;
    double duration_s = 0;
    int packets_lost = 0;
    bool ongoing = false;           // still down at the end of the data
    std::string note;
};

enum class Severity { Info, Notice, Warning };

struct Finding {
    std::string title;
    std::string detail;
    Severity severity = Severity::Info;
};

struct Analysis {
    long samples = 0;
    long lost_packets = 0;
    long isolated_losses = 0;       // lost packets that were not part of an outage
    std::int64_t first_ms = 0, last_ms = 0;
    double span_s = 0;
    double interval_s = 0;          // median probe spacing
    std::vector<Outage> outages;
    std::array<std::array<int, 24>, 7> heat{};   // [weekday Mon=0][hour] outage starts
    std::array<int, 24> by_hour{};
    std::array<int, 7> by_weekday{};
    double total_down_s = 0;
    double availability_pct = 100;
    double median_s = 0, mean_s = 0, longest_s = 0;
    int longest_index = -1;
    // Clustering result (cluster_count == 0 when nothing clusters).
    int cluster_start_hour = 0, cluster_hours = 0, cluster_count = 0;
    std::string cluster_days;       // "weekdays", "weekends" or "" (every day)
    // Cadence (period_s == 0 when no repeating interval was found).
    double cadence_s = 0;
    int cadence_matches = 0;
    int daily_minute = -1;          // minute of day for "daily at ~HH:MM", -1 when none
    int daily_days = 0;
    std::vector<Finding> findings;
};

Analysis analyze(const std::vector<Sample>& samples, const AnalysisOptions& opt = {});

// Multi-line plain-text report for the CLI (--analyze).
std::string format_report(const Analysis& a, bool color = false);

// "4 h", "30 min", "1 h 30 min", "45 s" - used in findings and notes.
std::string fmt_period(double seconds);
// "6–8 PM", "11 PM–1 AM": an hour range in 12-hour clock.
std::string fmt_hour_range(int start_hour, int hours);

}  // namespace sp
