// Running session statistics: sent / received / loss % / min / avg / max / jitter.
#pragma once
#include "sample.hpp"

namespace sp {

struct Stats {
    long sent = 0;
    long received = 0;
    double min_ms = 0, max_ms = 0, sum_ms = 0;
    double jitter_ms = 0;     // mean absolute difference between consecutive replies (RFC 3550 style, unsmoothed)
    long jitter_n = 0;
    double last_rtt = -1;
    std::int64_t first_ms = 0, last_ms = 0;

    void add(const Sample& s);
    void reset() { *this = Stats{}; }
    long lost() const { return sent - received; }
    double loss_pct() const { return sent ? 100.0 * static_cast<double>(lost()) / static_cast<double>(sent) : 0.0; }
    double avg_ms() const { return received ? sum_ms / static_cast<double>(received) : 0.0; }
};

}  // namespace sp
