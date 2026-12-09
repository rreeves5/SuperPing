#include "rate_limit.hpp"

#include <cstdio>

namespace sp {

namespace {

std::string strip(std::string s) {
    if (s.size() >= 2 && s.front() == '[' && s.back() == ']') s = s.substr(1, s.size() - 2);
    std::size_t pct = s.find('%');
    if (pct != std::string::npos) s = s.substr(0, pct);   // IPv6 zone id
    return s;
}

bool parse_ipv4(const std::string& s, unsigned b[4]) {
    int n = 0;
    std::size_t i = 0;
    for (int part = 0; part < 4; ++part) {
        if (i >= s.size() || s[i] < '0' || s[i] > '9') return false;
        unsigned v = 0;
        int digits = 0;
        while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
            v = v * 10 + static_cast<unsigned>(s[i] - '0');
            ++i;
            if (++digits > 3) return false;
        }
        if (v > 255) return false;
        b[part] = v;
        ++n;
        if (part < 3) {
            if (i >= s.size() || s[i] != '.') return false;
            ++i;
        }
    }
    return n == 4 && i == s.size();
}

int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// Minimal IPv6 parser: returns the first 16-bit group, and whether the whole address is ::1 / ::.
bool parse_ipv6(const std::string& s, unsigned& first_group, bool& all_zero_but_last, unsigned& last_group) {
    if (s.find(':') == std::string::npos) return false;
    unsigned groups[8] = {0};
    int count = 0;
    int compress_at = -1;
    std::size_t i = 0;
    if (s[0] == ':') {
        if (s.size() < 2 || s[1] != ':') return false;
        compress_at = 0;
        i = 2;
    }
    while (i < s.size()) {
        unsigned v = 0;
        int digits = 0;
        while (i < s.size() && hexval(s[i]) >= 0) {
            v = v * 16 + static_cast<unsigned>(hexval(s[i]));
            ++i;
            if (++digits > 4) return false;
        }
        if (digits == 0) return false;
        if (count >= 8) return false;
        groups[count++] = v;
        if (i == s.size()) break;
        if (s[i] != ':') return false;
        ++i;
        if (i < s.size() && s[i] == ':') {
            if (compress_at >= 0) return false;
            compress_at = count;
            ++i;
            if (i == s.size()) break;
        } else if (i == s.size()) {
            return false;
        }
    }
    unsigned full[8] = {0};
    if (compress_at < 0) {
        if (count != 8) return false;
        for (int k = 0; k < 8; ++k) full[k] = groups[k];
    } else {
        int tail = count - compress_at;
        for (int k = 0; k < compress_at; ++k) full[k] = groups[k];
        for (int k = 0; k < tail; ++k) full[8 - tail + k] = groups[compress_at + k];
    }
    first_group = full[0];
    last_group = full[7];
    all_zero_but_last = true;
    for (int k = 0; k < 7; ++k)
        if (full[k] != 0) all_zero_but_last = false;
    return true;
}

}  // namespace

AddressScope classify_address(const std::string& ip_in) {
    std::string ip = strip(ip_in);
    unsigned b[4];
    if (parse_ipv4(ip, b)) {
        if (b[0] == 10) return AddressScope::PrivateOrLocal;                          // 10/8
        if (b[0] == 172 && b[1] >= 16 && b[1] <= 31) return AddressScope::PrivateOrLocal;  // 172.16/12
        if (b[0] == 192 && b[1] == 168) return AddressScope::PrivateOrLocal;           // 192.168/16
        if (b[0] == 127) return AddressScope::PrivateOrLocal;                         // 127/8
        if (b[0] == 169 && b[1] == 254) return AddressScope::PrivateOrLocal;           // 169.254/16
        if (b[0] == 100 && b[1] >= 64 && b[1] <= 127) return AddressScope::PrivateOrLocal; // 100.64/10
        return AddressScope::Public;
    }
    unsigned first = 0, last = 0;
    bool zero_head = false;
    if (parse_ipv6(ip, first, zero_head, last)) {
        if (zero_head && last == 1) return AddressScope::PrivateOrLocal;               // ::1
        if ((first & 0xFE00) == 0xFC00) return AddressScope::PrivateOrLocal;           // fc00::/7
        if ((first & 0xFFC0) == 0xFE80) return AddressScope::PrivateOrLocal;           // fe80::/10
        // IPv4-mapped ::ffff:a.b.c.d
        return AddressScope::Public;
    }
    return AddressScope::Public;
}

bool is_public_address(const std::string& ip) { return classify_address(ip) == AddressScope::Public; }

RateLimitResult apply_rate_limit(double requested_interval_s, AddressScope scope) {
    RateLimitResult r;
    r.interval_s = requested_interval_s;
    if (r.interval_s < kMinIntervalS) {
        r.interval_s = kMinIntervalS;
        r.floor_clamped = true;
    }
    if (scope == AddressScope::Public && r.interval_s < kPublicMinIntervalS) {
        r.interval_s = kPublicMinIntervalS;
        r.clamped = true;
    }
    return r;
}

std::string rate_limit_notice(const std::string& ip, double requested_interval_s) {
    char b[256];
    (void)requested_interval_s;
    std::snprintf(b, sizeof b,
                  "Rate limited to 1 ping/sec: %s is a public address. This limit prevents DoS/DDoS attacks on public hosts. "
                  "Faster intervals work on private/LAN addresses.",
                  ip.c_str());
    return b;
}

std::string interval_floor_notice(double requested_interval_s) {
    char b[200];
    std::snprintf(b, sizeof b,
                  "Interval raised to 0.01 s: %g s is below the smallest interval SuperPing allows (100 pings/sec), "
                  "which keeps the ping loop and the network from being overrun.",
                  requested_interval_s);
    return b;
}

}  // namespace sp
