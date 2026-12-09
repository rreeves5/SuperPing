#include "doctest.h"
#include "rate_limit.hpp"
#include "version.hpp"
#include "cli.hpp"

using namespace sp;

TEST_CASE("address classification: private, loopback, link-local and CGNAT are local") {
    for (const char* ip : {"10.0.0.1", "10.255.255.255", "172.16.0.1", "172.31.255.254", "192.168.1.1",
                           "127.0.0.1", "127.1.2.3", "169.254.10.20", "100.64.0.1", "100.127.255.255",
                           "::1", "[::1]", "0:0:0:0:0:0:0:1", "fc00::1", "fd12:3456:789a::1",
                           "fe80::1", "fe80::1%eth0", "febf::abcd"}) {
        INFO(ip);
        CHECK(classify_address(ip) == AddressScope::PrivateOrLocal);
        CHECK_FALSE(is_public_address(ip));
    }
}

TEST_CASE("address classification: public and unparseable addresses are public") {
    for (const char* ip : {"8.8.8.8", "1.1.1.1", "9.255.255.255", "11.0.0.1", "172.15.255.255",
                           "172.32.0.1", "192.167.1.1", "192.169.0.1", "100.63.255.255", "100.128.0.0",
                           "169.253.0.1", "126.255.255.255", "128.0.0.1", "224.0.0.1",
                           "2001:4860:4860::8888", "2606:4700::1111", "::", "fec0::1", "example.com", ""}) {
        INFO(ip);
        CHECK(classify_address(ip) == AddressScope::Public);
    }
}

TEST_CASE("rate limit: public targets are clamped to 1 s, local targets are not") {
    RateLimitResult r = apply_rate_limit(0.05, AddressScope::Public);
    CHECK(r.clamped);
    CHECK(r.interval_s == 1.0);
    r = apply_rate_limit(0.5, AddressScope::Public);
    CHECK(r.clamped);
    CHECK(r.interval_s == 1.0);
    r = apply_rate_limit(1.0, AddressScope::Public);
    CHECK_FALSE(r.clamped);
    r = apply_rate_limit(2.0, AddressScope::Public);
    CHECK_FALSE(r.clamped);
    CHECK(r.interval_s == 2.0);
    for (double iv : {0.05, 0.1, 0.25, 0.5}) {
        r = apply_rate_limit(iv, AddressScope::PrivateOrLocal);
        CHECK_FALSE(r.clamped);
        CHECK(r.interval_s == iv);
    }
    CHECK(rate_limit_notice("203.0.113.5", 0.1) ==
          "Rate limited to 1 ping/sec: 203.0.113.5 is a public address. This limit prevents DoS/DDoS attacks on public hosts. "
          "Faster intervals work on private/LAN addresses.");
}

TEST_CASE("rate limit is a soft clamp: interval falls back to 1 s, nothing fails") {
    // Public target, flood-speed request (0.01 s): clamped to 1 s, result is still a usable interval.
    RateLimitResult r = apply_rate_limit(0.01, classify_address("8.8.8.8"));
    CHECK(r.clamped);
    CHECK(r.interval_s == 1.0);
    CHECK(r.interval_s > 0);   // keeps running; the clamp never turns into an error
    // Private target, flood-speed request: unchanged.
    r = apply_rate_limit(0.01, classify_address("192.168.1.1"));
    CHECK_FALSE(r.clamped);
    CHECK(r.interval_s == 0.01);
}

TEST_CASE("support text: appeal first, then the Cash App and X donation links") {
    const std::string text = sp::SUPPORT_TEXT;
    const auto appeal = text.find(sp::SUPPORT_APPEAL);
    const auto label = text.find(sp::SUPPORT_LABEL);
    const auto cash = text.find(sp::DONATION_CASHAPP_URL);
    const auto x = text.find(sp::DONATION_X_URL);
    CHECK(appeal != std::string::npos);
    CHECK(label != std::string::npos);
    CHECK(appeal < label);
    CHECK(label < cash);
    CHECK(cash < x);
    CHECK(std::string(sp::SUPPORT_APPEAL) ==
          "SuperPing is free and built by one developer. If it's useful to you, please help support me "
          "so I can keep building it.");
    CHECK(std::string(sp::DONATION_CASHAPP_URL) == "https://cash.app/$RichardReeves5");
    CHECK(std::string(sp::DONATION_X_URL) == "https://x.com/rreeves5");
    for (PingDialect d : {PingDialect::Windows, PingDialect::Linux, PingDialect::MacOS}) {
        const std::string help = cli_usage(d);
        CHECK(help.size() >= text.size());
        CHECK(help.compare(help.size() - text.size(), text.size(), text) == 0);   // support block is the last thing in --help
    }
}


TEST_CASE("sub-second intervals are honored for every non-routable target type") {
    // RFC1918, loopback, link-local, CGNAT, IPv6 loopback / ULA / link-local: never limited, 0.01 s up.
    for (const char* ip : {"10.1.2.3", "172.16.5.5", "172.31.0.9", "192.168.1.1", "127.0.0.1", "169.254.1.1",
                           "100.64.1.1", "100.127.0.1", "::1", "fd00::1", "fc00::5", "fe80::1"}) {
        for (double iv : {0.5, 0.25, 0.2, 0.1, 0.05, 0.02, 0.01}) {
            INFO(ip << " " << iv);
            RateLimitResult r = apply_rate_limit(iv, classify_address(ip));
            CHECK_FALSE(r.clamped);
            CHECK_FALSE(r.floor_clamped);
            CHECK(r.interval_s == iv);
        }
    }
}

TEST_CASE("public targets are held to 1 ping per second for every sub-second interval") {
    for (const char* ip : {"8.8.8.8", "1.1.1.1", "172.32.0.1", "192.169.1.1", "100.128.0.1", "2001:4860:4860::8888"}) {
        for (double iv : {0.5, 0.25, 0.2, 0.1, 0.05, 0.02, 0.01}) {
            INFO(ip << " " << iv);
            RateLimitResult r = apply_rate_limit(iv, classify_address(ip));
            CHECK(r.clamped);
            CHECK(r.interval_s == 1.0);
        }
    }
}

TEST_CASE("interval floor: below 0.01 s is raised to 0.01 s and says why, on private and public targets") {
    RateLimitResult r = apply_rate_limit(0.001, classify_address("192.168.1.1"));
    CHECK(r.floor_clamped);
    CHECK_FALSE(r.clamped);
    CHECK(r.interval_s == kMinIntervalS);
    r = apply_rate_limit(0.001, classify_address("8.8.8.8"));
    CHECK(r.floor_clamped);
    CHECK(r.clamped);
    CHECK(r.interval_s == 1.0);
    const std::string n = interval_floor_notice(0.001);
    CHECK(n.find("0.01") != std::string::npos);
    CHECK(n.find("0.001") != std::string::npos);
    CHECK(n.find("allow") != std::string::npos);   // gives the reason
}

