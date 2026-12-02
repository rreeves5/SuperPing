// ICMP echo (ping), one probe at a time. Thread-safe: each call uses its own socket / ICMP handle,
// so the engine can have several probes in flight for sub-second intervals.
//   Windows:      IcmpSendEcho (iphlpapi) - no administrator rights needed.
//   Linux/macOS:  unprivileged SOCK_DGRAM ICMP socket; falls back to a SOCK_RAW socket
//                 (root / CAP_NET_RAW) when the OS does not allow unprivileged ICMP.
#pragma once
#include <cstdint>
#include <string>

#include "sample.hpp"

namespace sp {

struct Target {
    std::string host;          // as typed
    std::string ip;            // dotted IPv4
    std::uint32_t addr = 0;    // IPv4, network byte order
};

// Resolves a hostname or dotted IPv4 address (IPv4 only in Beta 0.01).
bool resolve_target(const std::string& host, Target& out, std::string& err);

// Reverse-DNS of a dotted IPv4 address; empty when none is found (Windows ping -a).
std::string reverse_dns_ipv4(const std::string& ip);

struct EchoResult {
    Status status = Status::Timeout;
    double rtt_ms = 0;
    int ttl = 0;
    int bytes = 0;
    std::string detail;
    bool fatal = false;   // no ICMP access at all (no point in sending more)
};

struct EchoOptions {
    int payload = 32;
    int timeout_ms = 1000;
    std::uint16_t seq = 0;
    int ttl = 0;              // 0 = OS default
    int tos = -1;             // -1 = unset
    bool dont_fragment = false;
};

// Sends one echo request and waits up to timeout_ms for the reply.
EchoResult icmp_echo(const Target& t, const EchoOptions& opt);

// Which mechanism the last successful socket used: "IcmpSendEcho", "ICMP datagram socket", "raw ICMP socket".
std::string icmp_backend();

// One-time socket library init (WSAStartup on Windows; no-op elsewhere).
void net_init();

// RFC 1071 Internet checksum (exposed for the tests).
std::uint16_t inet_checksum(const void* data, std::size_t len);

}  // namespace sp
