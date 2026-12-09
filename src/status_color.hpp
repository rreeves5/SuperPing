// One status-to-colour rule shared by the CLI (per-reply lines and the live dashboard) and the desktop app
// (log rows and latency graph): a good ping (a reply) is green; timeouts, unreachable and errors are bad (red).
#pragma once

#include "sample.hpp"

namespace sp {

enum class StatusTone { Good, Bad };

inline StatusTone status_tone(Status s) { return s == Status::Reply ? StatusTone::Good : StatusTone::Bad; }
inline bool is_good_ping(Status s) { return status_tone(s) == StatusTone::Good; }

// ANSI SGR codes (the Windows console accepts them once VT processing is on, see console_init()).
inline constexpr const char* ANSI_GOOD = "32";   // green
inline constexpr const char* ANSI_BAD = "31";    // red
inline const char* ansi_status_code(Status s) { return is_good_ping(s) ? ANSI_GOOD : ANSI_BAD; }

}  // namespace sp
