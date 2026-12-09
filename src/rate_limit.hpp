// Hard safety rate limit (DDoS protection): against any public (globally routable) target SuperPing never sends
// more than 1 ping per second. Enforced in the shared core engine, so the CLI and the desktop app both inherit it
// and no flag can bypass it. Only private, loopback, link-local and CGNAT addresses may go faster.
//   IPv4: 10/8, 172.16/12, 192.168/16 (RFC 1918), 127/8, 169.254/16, 100.64/10
//   IPv6: ::1, fc00::/7, fe80::/10
#pragma once
#include <cstdint>
#include <string>

namespace sp {

enum class AddressScope {
    PrivateOrLocal,   // may be pinged faster than 1/s
    Public,           // limited to 1 ping per second
};

// Classifies a resolved numeric address (IPv4 or IPv6 text, optional "[...]", zone id or :port on IPv4).
// Anything that does not parse as an IP address counts as Public (the safe choice).
AddressScope classify_address(const std::string& ip);
bool is_public_address(const std::string& ip);

inline constexpr double kPublicMinIntervalS = 1.0;
// Smallest interval SuperPing accepts for any target (100 pings/s). A faster request is raised to this and says so.
inline constexpr double kMinIntervalS = 0.01;

struct RateLimitResult {
    double interval_s = 1.0;   // interval to use
    bool clamped = false;      // true when a faster interval was raised to 1 s (public target)
    bool floor_clamped = false; // true when the interval was below the 0.01 s floor and was raised to it
};
// Applies the 0.01 s floor, then the public-target limit, to a requested interval. Private / loopback / link-local /
// CGNAT / ULA targets keep any interval from 0.01 s up (sub-second included).
RateLimitResult apply_rate_limit(double requested_interval_s, AddressScope scope);

// The one-line notice shown whenever the limit clamps, shared by the CLI (stderr) and the GUI (status bar):
// "Rate limited to 1 ping/sec: 203.0.113.5 is a public address (protects public hosts from flooding). Faster intervals work on private/LAN addresses."
std::string rate_limit_notice(const std::string& ip, double requested_interval_s);
// One-line notice when the requested interval was below the 0.01 s floor and was raised to it (never silent).
std::string interval_floor_notice(double requested_interval_s);

}  // namespace sp
