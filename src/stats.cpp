#include "stats.hpp"

#include <cmath>
#include <cstring>

namespace sp {

const char* status_name(Status s) {
    switch (s) {
        case Status::Reply: return "reply";
        case Status::Timeout: return "timeout";
        case Status::Unreachable: return "unreachable";
        case Status::Error: return "error";
    }
    return "error";
}

bool parse_status(const std::string& in, Status& out) {
    std::string s;
    for (char c : in) s += static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    if (s == "reply" || s == "ok" || s == "success") out = Status::Reply;
    else if (s == "timeout" || s == "lost" || s == "request timed out") out = Status::Timeout;
    else if (s == "unreachable") out = Status::Unreachable;
    else if (s == "error") out = Status::Error;
    else return false;
    return true;
}

void Stats::add(const Sample& s) {
    if (sent == 0) first_ms = s.t_ms;
    last_ms = s.t_ms;
    ++sent;
    if (s.status != Status::Reply) return;
    ++received;
    if (received == 1 || s.rtt_ms < min_ms) min_ms = s.rtt_ms;
    if (received == 1 || s.rtt_ms > max_ms) max_ms = s.rtt_ms;
    sum_ms += s.rtt_ms;
    if (last_rtt >= 0) {
        double d = std::fabs(s.rtt_ms - last_rtt);
        ++jitter_n;
        jitter_ms += (d - jitter_ms) / static_cast<double>(jitter_n);
    }
    last_rtt = s.rtt_ms;
}

}  // namespace sp
