// One ping result (a "sample"), shared by the engine, the CSV log, the stats and the outage analysis.
#pragma once
#include <cstdint>
#include <string>

namespace sp {

enum class Status { Reply, Timeout, Unreachable, Error };

const char* status_name(Status s);            // "reply", "timeout", "unreachable", "error"
bool parse_status(const std::string& s, Status& out);
inline bool is_loss(Status s) { return s != Status::Reply; }

struct Sample {
    long seq = 0;
    std::int64_t t_ms = 0;      // wall-clock send time, ms since the Unix epoch (UTC)
    std::string host;           // what the user typed
    std::string ip;             // resolved address
    Status status = Status::Timeout;
    int bytes = 0;              // payload bytes echoed (0 when lost)
    int ttl = 0;                // reply TTL (0 when unknown/lost)
    double rtt_ms = 0;          // round-trip time (0 when lost)
    std::string detail;         // error / unreachable text
};

}  // namespace sp
