#include <chrono>
#include <thread>
#include <algorithm>
#include <mutex>

#include "cli.hpp"
#include "doctest.h"
#include "icmp.hpp"
#include "version.hpp"

using namespace sp;

TEST_CASE("Linux iputils flag dialect") {
    CliOptions o;
    std::string err;
    REQUIRE(parse_cli({"8.8.8.8"}, o, err, PingDialect::Linux));
    CHECK(o.ping.host == "8.8.8.8");
    CHECK(o.ping.interval_s == 1.0);
    CHECK(o.ping.size == 56);
    CHECK(o.ping.timeout_ms == 1000);
    CHECK(o.ping.count == 0);

    CliOptions p;
    REQUIRE(parse_cli({"-i", "0.25", "example.com", "-s", "64", "-W", "0.5", "-c", "10", "--log", "ping.csv"}, p, err,
                      PingDialect::Linux));
    CHECK(p.ping.host == "example.com");
    CHECK(p.ping.interval_s == 0.25);
    CHECK(p.interval_given);
    CHECK(p.ping.size == 64);
    CHECK(p.ping.timeout_ms == 500);
    CHECK(p.ping.count == 10);
    CHECK(p.log_path == "ping.csv");

    CliOptions q;
    REQUIRE(parse_cli({"-c4", "-t", "64", "-w", "30", "-qDO", "8.8.8.8"}, q, err, PingDialect::Linux));
    CHECK(q.ping.count == 4);
    CHECK(q.ping.ttl == 64);
    CHECK(q.ping.deadline_s == 30);
    CHECK(q.quiet);
    CHECK(q.timestamps);
    CHECK(q.outstanding);

    CliOptions a;
    REQUIRE(parse_cli({"--analyze=ping.csv", "--min-outage", "3"}, a, err, PingDialect::Linux));
    CHECK(a.analyze_path == "ping.csv");
    CHECK(a.min_outage == 3);

    CHECK_FALSE(parse_cli({"8.8.8.8", "-i", "zero"}, o, err, PingDialect::Linux));
    CHECK_FALSE(parse_cli({"8.8.8.8", "-s", "70000"}, o, err, PingDialect::Linux));
    CHECK_FALSE(parse_cli({"8.8.8.8", "-c"}, o, err, PingDialect::Linux));
    {
        CliOptions fl;   // flood is accepted: fastest interval, then the engine safety limit applies
        REQUIRE(parse_cli({"8.8.8.8", "-f"}, fl, err, PingDialect::Linux));
        CHECK(fl.burst_requested);
        CHECK(fl.ping.interval_s == 0.01);
    }
    CHECK_FALSE(parse_cli({"8.8.8.8", "-6"}, o, err, PingDialect::Linux));
    CHECK(err.find("IPv6") != std::string::npos);
    CHECK_FALSE(parse_cli({"8.8.8.8", "-I", "eth0"}, o, err, PingDialect::Linux));
}

TEST_CASE("Windows ping.exe flag dialect") {
    CliOptions o;
    std::string err;
    REQUIRE(parse_cli({"8.8.8.8"}, o, err, PingDialect::Windows));
    CHECK(o.ping.size == 32);
    CHECK(o.ping.timeout_ms == 4000);
    CHECK(o.ping.count == 4);  // Windows default is 4 echoes, not infinite

    CliOptions t;
    REQUIRE(parse_cli({"-t", "8.8.8.8"}, t, err, PingDialect::Windows));
    CHECK(t.until_stopped);
    CHECK(t.ping.count == 0);

    CliOptions p;
    REQUIRE(parse_cli({"-n", "10", "-l", "64", "-w", "500", "-i", "32", "-a", "-f", "-v", "16", "-4", "example.com"}, p, err,
                      PingDialect::Windows));
    CHECK(p.ping.host == "example.com");
    CHECK(p.ping.count == 10);
    CHECK(p.ping.size == 64);
    CHECK(p.ping.timeout_ms == 500);
    CHECK(p.ping.ttl == 32);
    CHECK(p.resolve_names);
    CHECK(p.ping.dont_fragment);
    CHECK(p.ping.tos == 16);

    CliOptions c;
    REQUIRE(parse_cli({"/N", "3", "/L", "32", "8.8.8.8"}, c, err, PingDialect::Windows));  // case and slash
    CHECK(c.ping.count == 3);
    CHECK(c.ping.size == 32);

    REQUIRE(parse_cli({"8.8.8.8", "--interval", "0.25", "--log", "ping.csv"}, p, err, PingDialect::Windows));
    CHECK(p.ping.interval_s == 0.25);
    CHECK(p.log_path == "ping.csv");

    CHECK_FALSE(parse_cli({"8.8.8.8", "-c", "4"}, o, err, PingDialect::Windows));  // -c is compartment, not count
    CHECK(err.find("-n") != std::string::npos);
    CHECK_FALSE(parse_cli({"8.8.8.8", "-r", "4"}, o, err, PingDialect::Windows));
    CHECK(err.find("record route") != std::string::npos);
    CHECK_FALSE(parse_cli({"8.8.8.8", "-6"}, o, err, PingDialect::Windows));
    // Beta 0.05: -i is still TTL when it is a whole number, but a fractional -i is read as the interval in seconds.
    CHECK_FALSE(parse_cli({"8.8.8.8", "-i", "0.x"}, o, err, PingDialect::Windows));
    CliOptions fi;
    REQUIRE(parse_cli({"8.8.8.8", "-i", "0.25"}, fi, err, PingDialect::Windows));
    CHECK(fi.ping.interval_s == 0.25);
    CHECK(fi.interval_from_i);
    CHECK(fi.ping.ttl == 0);
}

TEST_CASE("macOS/BSD ping flag dialect") {
    CliOptions o;
    std::string err;
    REQUIRE(parse_cli({"8.8.8.8"}, o, err, PingDialect::MacOS));
    CHECK(o.ping.size == 56);
    CHECK(o.ping.timeout_ms == 1000);
    CHECK(o.ping.count == 0);

    CliOptions p;
    REQUIRE(parse_cli({"-c", "5", "-i", "0.25", "-s", "32", "-t", "20", "-m", "64", "-W", "750", "-qno", "host.local"}, p, err,
                      PingDialect::MacOS));
    CHECK(p.ping.host == "host.local");
    CHECK(p.ping.count == 5);
    CHECK(p.ping.interval_s == 0.25);
    CHECK(p.ping.size == 32);
    CHECK(p.ping.deadline_s == 20);
    CHECK(p.ping.ttl == 64);
    CHECK(p.ping.timeout_ms == 750);
    CHECK(p.quiet);
    CHECK(p.numeric);
    CHECK(p.ping.stop_after_reply);

    CliOptions dflag;
    REQUIRE(parse_cli({"-D", "8.8.8.8"}, dflag, err, PingDialect::MacOS));
    CHECK(dflag.ping.dont_fragment);

    {
        CliOptions fl;
        REQUIRE(parse_cli({"8.8.8.8", "-l"}, fl, err, PingDialect::MacOS));
        CHECK(fl.burst_requested);
        CHECK(fl.ping.interval_s == 0.01);
    }
    CHECK_FALSE(parse_cli({"8.8.8.8", "-S", "1.2.3.4"}, o, err, PingDialect::MacOS));
    CHECK_FALSE(parse_cli({"8.8.8.8", "-6"}, o, err, PingDialect::MacOS));
}

TEST_CASE("cli common long options and errors") {
    std::string err;
    CliOptions h;
    CHECK(parse_cli({"--help"}, h, err, PingDialect::Linux));
    CHECK(h.show_help);
    CHECK(parse_cli({"--version"}, h, err, PingDialect::Windows));
    CHECK(h.show_version);
    CHECK_FALSE(parse_cli({}, h, err, PingDialect::Linux));
    CHECK_FALSE(parse_cli({"8.8.8.8", "--bogus"}, h, err, PingDialect::MacOS));
    CHECK_FALSE(parse_cli({"a", "b"}, h, err, PingDialect::Windows));
    CHECK(cli_usage(PingDialect::Windows).find("-n count") != std::string::npos);
    CHECK(cli_usage(PingDialect::Linux).find("-W timeout") != std::string::npos);
    CHECK(cli_usage(PingDialect::MacOS).find("-m TTL") != std::string::npos);
}

TEST_CASE("version and credits") {
    CHECK(std::string(VERSION_LABEL) == "Beta 0.05");
    CHECK(std::string(COPYRIGHT) == "\xC2\xA9 2026 Richard Reeves");
    CHECK(cli_usage(PingDialect::Linux).find("Beta 0.05") != std::string::npos);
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


TEST_CASE("Windows -i with a fractional value is the interval; a whole number stays TTL") {
    CliOptions o;
    std::string err;
    REQUIRE(parse_cli({"192.168.1.1", "-i", "0.2"}, o, err, PingDialect::Windows));
    CHECK(o.ping.interval_s == 0.2);
    CHECK(o.interval_given);
    CHECK(o.interval_from_i);
    CHECK(o.ping.ttl == 0);

    CliOptions t;
    REQUIRE(parse_cli({"192.168.1.1", "-i", "64"}, t, err, PingDialect::Windows));
    CHECK(t.ping.ttl == 64);
    CHECK_FALSE(t.interval_from_i);
    CHECK_FALSE(t.interval_given);

    CliOptions l;
    REQUIRE(parse_cli({"192.168.1.1", "--interval", "0.2"}, l, err, PingDialect::Windows));
    CHECK(l.ping.interval_s == 0.2);
    CHECK_FALSE(l.interval_from_i);
}

TEST_CASE("engine keeps a sub-second interval on private targets and raises it on none of them") {
    for (const char* host : {"127.0.0.1", "192.168.1.1", "10.0.0.1", "172.16.0.1", "169.254.1.1", "100.64.0.1"}) {
        PingEngine e;
        PingConfig c;
        c.host = host;
        c.interval_s = 0.2;
        c.count = 1;
        c.timeout_ms = 50;
        std::string err;
        REQUIRE(e.start(c, [](const Sample&) {}, [](const std::string&) {}, err));
        INFO(host);
        CHECK(e.effective_interval_s() == 0.2);
        CHECK_FALSE(e.rate_clamped());
        CHECK_FALSE(e.floor_clamped());
        e.stop();
    }
}

TEST_CASE("engine raises a public target to 1 s and anything under 0.01 s to the floor, flagging both") {
    PingEngine e;
    PingConfig c;
    c.host = "8.8.8.8";
    c.interval_s = 0.2;
    c.count = 1;
    c.timeout_ms = 50;
    std::string err;
    REQUIRE(e.start(c, [](const Sample&) {}, [](const std::string&) {}, err));
    CHECK(e.effective_interval_s() == 1.0);
    CHECK(e.rate_clamped());
    CHECK(e.requested_interval_s() == 0.2);
    e.stop();

    PingEngine f;
    c.host = "127.0.0.1";
    c.interval_s = 0.001;
    REQUIRE(f.start(c, [](const Sample&) {}, [](const std::string&) {}, err));
    CHECK(f.effective_interval_s() == kMinIntervalS);
    CHECK(f.floor_clamped());
    CHECK_FALSE(f.rate_clamped());
    f.stop();
}

