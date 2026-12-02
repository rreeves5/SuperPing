#include <chrono>
#include <thread>
#include <algorithm>
#include <mutex>

#include "cli.hpp"
#include "doctest.h"
#include "icmp.hpp"
#include "version.hpp"

using namespace sp;

TEST_CASE("cli defaults and options") {
    CliOptions o;
    std::string err;
    REQUIRE(parse_cli({"8.8.8.8"}, o, err));
    CHECK(o.ping.host == "8.8.8.8");
    CHECK(o.ping.interval_s == 1.0);
    CHECK(o.ping.size == 32);
    CHECK(o.ping.timeout_ms == 1000);
    CHECK(o.ping.count == 0);
    CHECK_FALSE(o.interval_given);

    CliOptions p;
    REQUIRE(parse_cli({"-i", "0.25", "example.com", "-s", "64", "-t", "500", "-c", "10", "--log", "ping.csv"}, p, err));
    CHECK(p.ping.host == "example.com");
    CHECK(p.ping.interval_s == 0.25);
    CHECK(p.interval_given);
    CHECK(p.ping.size == 64);
    CHECK(p.ping.timeout_ms == 500);
    CHECK(p.ping.count == 10);
    CHECK(p.log_path == "ping.csv");

    CliOptions q;
    REQUIRE(parse_cli({"--analyze=ping.csv", "--min-outage", "3"}, q, err));
    CHECK(q.analyze_path == "ping.csv");
    CHECK(q.min_outage == 3);
}

TEST_CASE("cli errors") {
    std::string err;
    CliOptions o;
    CHECK_FALSE(parse_cli({}, o, err));
    CHECK_FALSE(parse_cli({"8.8.8.8", "-i", "zero"}, o, err));
    CHECK_FALSE(parse_cli({"8.8.8.8", "-i", "-1"}, o, err));
    CHECK_FALSE(parse_cli({"8.8.8.8", "-s", "70000"}, o, err));
    CHECK_FALSE(parse_cli({"8.8.8.8", "-c"}, o, err));
    CHECK_FALSE(parse_cli({"8.8.8.8", "--bogus"}, o, err));
    CHECK_FALSE(parse_cli({"a", "b"}, o, err));
    CliOptions h;
    CHECK(parse_cli({"--help"}, h, err));
    CHECK(h.show_help);
}

TEST_CASE("version and credits") {
    CHECK(std::string(VERSION_LABEL) == "Beta 0.01");
    CHECK(std::string(COPYRIGHT) == "\xC2\xA9 2026 Richard Reeves");
    CHECK(cli_usage().find("Beta 0.01") != std::string::npos);
}

TEST_CASE("internet checksum (RFC 1071 example)") {
    const unsigned char d[] = {0x00, 0x01, 0xf2, 0x03, 0xf4, 0xf5, 0xf6, 0xf7};
    CHECK(inet_checksum(d, sizeof d) == static_cast<std::uint16_t>(~0xddf2 & 0xFFFF));
    // A packet with its checksum filled in sums to zero.
    unsigned char e[8] = {8, 0, 0, 0, 0x12, 0x34, 0x00, 0x01};
    std::uint16_t c = inet_checksum(e, 8);
    e[2] = static_cast<unsigned char>(c >> 8);
    e[3] = static_cast<unsigned char>(c & 0xFF);
    CHECK(inet_checksum(e, 8) == 0);
}

TEST_CASE("resolve numeric address") {
    Target t;
    std::string err;
    REQUIRE(resolve_target("127.0.0.1", t, err));
    CHECK(t.ip == "127.0.0.1");
    CHECK_FALSE(resolve_target("", t, err));
}

TEST_CASE("engine pings localhost in order (skipped without ICMP permission)") {
    PingEngine e;
    PingConfig c;
    c.host = "127.0.0.1";
    c.interval_s = 0.05;
    c.count = 6;
    c.timeout_ms = 500;
    std::mutex mu;
    std::vector<Sample> got;
    std::string err, done_err = "not called";
    REQUIRE(e.start(c, [&](const Sample& s) { std::lock_guard<std::mutex> lk(mu); got.push_back(s); },
                    [&](const std::string& de) { std::lock_guard<std::mutex> lk(mu); done_err = de; }, err));
    while (e.running()) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    e.stop();
    REQUIRE_FALSE(got.empty());
    if (got[0].status == Status::Error) {
        MESSAGE("no ICMP permission here: " << got[0].detail);
        CHECK_FALSE(done_err.empty());
        return;
    }
    CHECK(done_err.empty());
    REQUIRE(got.size() == 6);
    for (size_t i = 0; i < got.size(); ++i) {
        CHECK(got[i].seq == static_cast<long>(i + 1));
        CHECK(got[i].status == Status::Reply);
    }
    // a resumed session continues the numbering
    got.clear();
    c.first_seq = 100;
    c.count = 3;
    REQUIRE(e.start(c, [&](const Sample& s) { std::lock_guard<std::mutex> lk(mu); got.push_back(s); }, nullptr, err));
    while (e.running()) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    e.stop();
    REQUIRE(got.size() == 3);
    CHECK(got[0].seq == 100);
    CHECK(got[2].seq == 102);
}
