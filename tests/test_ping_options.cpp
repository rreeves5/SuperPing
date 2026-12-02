#include <map>
#include <set>
#include <string>

#include "doctest.h"
#include "engine.hpp"
#include "ping_options.hpp"

using namespace sp;

TEST_CASE("catalog covers every group and every option id") {
    std::set<AdvGroup> groups;
    std::set<AdvOptionId> ids;
    for (AdvOptionId id : kAdvOptionIds) {
        const AdvOptionDesc& d = describe_option(id);
        CHECK(d.id == id);
        CHECK(d.label != nullptr);
        CHECK(d.label[0] != '\0');
        CHECK(d.group_name != nullptr);
        CHECK(d.group_name[0] != '\0');
        CHECK(std::string(d.group_name) == adv_group_name(d.group));
        groups.insert(d.group);
        CHECK(ids.insert(id).second);
    }
    CHECK(ids.size() == sizeof kAdvOptionIds / sizeof kAdvOptionIds[0]);
    CHECK(groups.count(AdvGroup::CountTiming));
    CHECK(groups.count(AdvGroup::Packet));
    CHECK(groups.count(AdvGroup::TtlTosDf));
    CHECK(groups.count(AdvGroup::Addressing));
    CHECK(groups.count(AdvGroup::Output));
    CHECK(groups.count(AdvGroup::IpVersion));
}

TEST_CASE("native flags are the union of the three CLI dialects") {
    auto flag = [](AdvOptionId id, PingDialect d) -> const char* {
        const AdvOptionDesc& x = describe_option(id);
        return d == PingDialect::Windows ? x.win_flag : d == PingDialect::Linux ? x.linux_flag : x.mac_flag;
    };
    CHECK(std::string(flag(AdvOptionId::UntilStopped, PingDialect::Windows)) == "-t");
    CHECK(std::string(flag(AdvOptionId::Count, PingDialect::Windows)) == "-n count");
    CHECK(std::string(flag(AdvOptionId::Count, PingDialect::Linux)) == "-c count");
    CHECK(std::string(flag(AdvOptionId::Count, PingDialect::MacOS)) == "-c count");
    CHECK(std::string(flag(AdvOptionId::Deadline, PingDialect::Linux)) == "-w sec");
    CHECK(std::string(flag(AdvOptionId::Deadline, PingDialect::MacOS)) == "-t sec");
    CHECK(flag(AdvOptionId::Deadline, PingDialect::Windows) == nullptr);   // no native flag; engine still applies it
    CHECK(std::string(flag(AdvOptionId::StopAfterReply, PingDialect::MacOS)) == "-o");
    CHECK(std::string(flag(AdvOptionId::DontFragment, PingDialect::Windows)) == "-f");
    CHECK(std::string(flag(AdvOptionId::DontFragment, PingDialect::MacOS)) == "-D");
    CHECK(flag(AdvOptionId::DontFragment, PingDialect::Linux) == nullptr);
    CHECK(std::string(flag(AdvOptionId::Ttl, PingDialect::Windows)) == "-i TTL");
    CHECK(std::string(flag(AdvOptionId::Ttl, PingDialect::Linux)) == "-t TTL");
    CHECK(std::string(flag(AdvOptionId::Ttl, PingDialect::MacOS)) == "-m TTL");
    CHECK(std::string(flag(AdvOptionId::Tos, PingDialect::Windows)) == "-v TOS");
    CHECK(std::string(flag(AdvOptionId::ResolveNames, PingDialect::Windows)) == "-a");
    CHECK(std::string(flag(AdvOptionId::Numeric, PingDialect::Linux)) == "-n");
    CHECK(std::string(flag(AdvOptionId::Numeric, PingDialect::MacOS)) == "-n");
    CHECK(std::string(flag(AdvOptionId::SourceAddress, PingDialect::Windows)) == "-S");
    CHECK(std::string(flag(AdvOptionId::SourceAddress, PingDialect::MacOS)) == "-S");
    CHECK(std::string(flag(AdvOptionId::Interface, PingDialect::Linux)) == "-I");
    CHECK(std::string(flag(AdvOptionId::Timestamps, PingDialect::Linux)) == "-D");
    CHECK(std::string(flag(AdvOptionId::Outstanding, PingDialect::Linux)) == "-O");
    CHECK(std::string(flag(AdvOptionId::Ipv6, PingDialect::Windows)) == "-6");
    CHECK(std::string(flag(AdvOptionId::Ipv6, PingDialect::Linux)) == "-6");
    CHECK(std::string(flag(AdvOptionId::Ipv6, PingDialect::MacOS)) == "-6");
}

TEST_CASE("greyed options stay greyed on every OS, with a reason") {
    const AdvOptionId grey[] = {AdvOptionId::SourceAddress, AdvOptionId::Interface, AdvOptionId::Ipv6,
                                AdvOptionId::Ipv4,          AdvOptionId::Outstanding, AdvOptionId::Verbose,
                                AdvOptionId::Quiet};
    for (PingDialect d : {PingDialect::Windows, PingDialect::Linux, PingDialect::MacOS}) {
        for (AdvOptionId id : grey) {
            AdvAvailability a = option_availability(id, d);
            CHECK_FALSE(a.enabled);
            REQUIRE(a.reason);
            CHECK(std::string(a.reason).size() > 8);
        }
        // Cross-OS engine options stay enabled even when this OS's native ping has no flag.
        for (AdvOptionId id : {AdvOptionId::Deadline, AdvOptionId::StopAfterReply, AdvOptionId::DontFragment,
                               AdvOptionId::Tos, AdvOptionId::ResolveNames, AdvOptionId::Timestamps, AdvOptionId::Ttl,
                               AdvOptionId::Count, AdvOptionId::UntilStopped}) {
            CHECK(option_availability(id, d).enabled);
        }
    }
    CHECK(std::string(option_availability(AdvOptionId::Ipv6).reason).find("IPv4") != std::string::npos);
    CHECK(std::string(option_availability(AdvOptionId::SourceAddress).reason).find("source") != std::string::npos);
    CHECK(std::string(option_availability(AdvOptionId::Interface).reason).find("interface") != std::string::npos);
}

TEST_CASE("apply_advanced maps onto PingConfig the way the CLI parsers do") {
    PingConfig cfg;
    cfg.host = "example.com";
    cfg.interval_s = 0.25;
    cfg.size = 56;
    cfg.timeout_ms = 1000;
    cfg.first_seq = 9;
    AdvancedPingOptions a;
    a.until_stopped = false;
    a.count = 8;
    a.deadline_s = 12.5;
    a.stop_after_reply = true;
    a.dont_fragment = true;
    a.ttl = 32;
    a.tos = 16;
    a.source_address = "10.0.0.1";     // greyed: must not appear on cfg
    a.interface_name = "eth0";
    a.force_ipv6 = true;
    a.quiet = true;
    std::string err;
    REQUIRE(apply_advanced(a, cfg, err));
    CHECK(cfg.host == "example.com");
    CHECK(cfg.interval_s == 0.25);
    CHECK(cfg.timeout_ms == 1000);
    CHECK(cfg.first_seq == 9);
    CHECK(cfg.size == 56);             // no payload override
    CHECK(cfg.count == 8);
    CHECK(cfg.deadline_s == doctest::Approx(12.5));
    CHECK(cfg.stop_after_reply);
    CHECK(cfg.dont_fragment);
    CHECK(cfg.ttl == 32);
    CHECK(cfg.tos == 16);

    a.until_stopped = true;
    a.payload_override = 128;
    REQUIRE(apply_advanced(a, cfg, err));
    CHECK(cfg.count == 0);
    CHECK(cfg.size == 128);
}

TEST_CASE("apply_advanced rejects bad values and leaves cfg unchanged") {
    PingConfig cfg;
    cfg.count = 0;
    cfg.ttl = 0;
    AdvancedPingOptions a;
    a.until_stopped = false;
    a.count = 0;
    std::string err;
    PingConfig before = cfg;
    CHECK_FALSE(apply_advanced(a, cfg, err));
    CHECK(err.find("count") != std::string::npos);
    CHECK(cfg.count == before.count);

    a.until_stopped = true;
    a.ttl = 300;
    CHECK_FALSE(apply_advanced(a, cfg, err));
    CHECK(cfg.ttl == 0);

    a.ttl = 0;
    a.tos = 256;
    CHECK_FALSE(apply_advanced(a, cfg, err));
    a.tos = -1;
    a.deadline_s = -1;
    CHECK_FALSE(apply_advanced(a, cfg, err));
}

TEST_CASE("apply_advanced matches CLI parse of the same flags") {
    std::string err;
    auto check = [&](PingDialect d, const std::vector<std::string>& args, const AdvancedPingOptions& a) {
        CliOptions o;
        REQUIRE(parse_cli(args, o, err, d));
        PingConfig from_gui;
        from_gui.host = o.ping.host;
        from_gui.interval_s = o.ping.interval_s;
        from_gui.size = o.ping.size;
        from_gui.timeout_ms = o.ping.timeout_ms;
        REQUIRE(apply_advanced(a, from_gui, err));
        CHECK(from_gui.count == o.ping.count);
        CHECK(from_gui.deadline_s == doctest::Approx(o.ping.deadline_s));
        CHECK(from_gui.stop_after_reply == o.ping.stop_after_reply);
        CHECK(from_gui.dont_fragment == o.ping.dont_fragment);
        CHECK(from_gui.ttl == o.ping.ttl);
        CHECK(from_gui.tos == o.ping.tos);
        CHECK(from_gui.size == o.ping.size);
    };

    AdvancedPingOptions win;
    win.until_stopped = true;
    win.dont_fragment = true;
    win.ttl = 40;
    win.tos = 8;
    check(PingDialect::Windows, {"-t", "-l", "32", "-i", "40", "-f", "-v", "8", "8.8.8.8"}, win);

    AdvancedPingOptions lin;
    lin.until_stopped = false;
    lin.count = 5;
    lin.deadline_s = 10;
    lin.ttl = 64;
    check(PingDialect::Linux, {"-c", "5", "-w", "10", "-t", "64", "example.com"}, lin);

    AdvancedPingOptions mac;
    mac.until_stopped = false;
    mac.count = 3;
    mac.deadline_s = 7;
    mac.stop_after_reply = true;
    mac.dont_fragment = true;
    mac.ttl = 20;
    mac.payload_override = 56;
    check(PingDialect::MacOS, {"-c", "3", "-t", "7", "-o", "-D", "-m", "20", "1.1.1.1"}, mac);
}

TEST_CASE("display options: numeric wins over resolve names") {
    AdvancedPingOptions a;
    a.resolve_names = true;
    CHECK(display_options(a).resolve_names);
    CHECK_FALSE(display_options(a).numeric);
    a.numeric = true;
    CHECK_FALSE(display_options(a).resolve_names);
    CHECK(display_options(a).numeric);
    a.timestamps = true;
    CHECK(display_options(a).timestamps);
}

TEST_CASE("serialize and parse round-trip") {
    AdvancedPingOptions a;
    a.until_stopped = false;
    a.count = 11;
    a.deadline_s = 3.5;
    a.stop_after_reply = true;
    a.payload_override = 64;
    a.dont_fragment = true;
    a.ttl = 7;
    a.tos = 4;
    a.resolve_names = true;
    a.numeric = false;
    a.source_address = "192.0.2.1";
    a.interface_name = "en0";
    a.timestamps = true;
    AdvancedPingOptions b;
    for (const auto& kv : serialize_advanced(a)) REQUIRE(parse_advanced_field(b, kv.first, kv.second));
    CHECK(b.until_stopped == a.until_stopped);
    CHECK(b.count == a.count);
    CHECK(b.deadline_s == doctest::Approx(a.deadline_s));
    CHECK(b.stop_after_reply == a.stop_after_reply);
    CHECK(b.payload_override == a.payload_override);
    CHECK(b.dont_fragment == a.dont_fragment);
    CHECK(b.ttl == a.ttl);
    CHECK(b.tos == a.tos);
    CHECK(b.resolve_names == a.resolve_names);
    CHECK(b.source_address == "192.0.2.1");
    CHECK(b.interface_name == "en0");
    CHECK(b.timestamps);
    CHECK_FALSE(parse_advanced_field(b, "not_a_key", "1"));
}

TEST_CASE("Open CSV is ready only when the path exists") {
    CHECK_FALSE(csv_ready_to_open("", false));
    CHECK(std::string(csv_not_ready_reason("", false)) == "Choose a log file first.");
    CHECK_FALSE(csv_ready_to_open("/tmp/ping.csv", false));
    CHECK(std::string(csv_not_ready_reason("/tmp/ping.csv", false)).find("written") != std::string::npos);
    CHECK(csv_ready_to_open("/tmp/ping.csv", true));
    CHECK(std::string(csv_not_ready_reason("/tmp/ping.csv", true)).empty());
}
