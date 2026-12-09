#include <filesystem>
#include "cli.hpp"
#include "csvlog.hpp"
#include "doctest.h"
#include "timeutil.hpp"

using namespace sp;

TEST_CASE("csv row round-trips through the parser") {
    Sample a;
    a.seq = 1201;
    a.t_ms = from_local(2026, 12, 1, 14, 22, 6) + 120;
    a.host = "8.8.8.8";
    a.ip = "8.8.8.8";
    a.status = Status::Reply;
    a.bytes = 32;
    a.ttl = 117;
    a.rtt_ms = 15.834;
    Sample b = a;
    b.seq = 1202;
    b.t_ms += 1000;
    b.status = Status::Timeout;
    std::string text = csv_header() + "\n" + csv_row(a) + "\n" + csv_row(b) + "\n";
    CHECK(csv_row(a).rfind("2026-12-01 14:22:06.120,", 0) == 0);
    CHECK(csv_row(b).find(",timeout,0,0,") != std::string::npos);
    auto r = parse_csv(text);
    REQUIRE(r.error.empty());
    REQUIRE(r.samples.size() == 2);
    CHECK(r.samples[0].t_ms == a.t_ms);
    CHECK(r.samples[0].seq == 1201);
    CHECK(r.samples[0].status == Status::Reply);
    CHECK(r.samples[0].rtt_ms == doctest::Approx(15.834));
    CHECK(r.samples[0].ttl == 117);
    CHECK(r.samples[0].bytes == 32);
    CHECK(r.samples[1].status == Status::Timeout);
    CHECK(r.samples[1].rtt_ms == 0);
}

TEST_CASE("csv quoting and splitting") {
    CHECK(split_csv_line("a,\"b,c\",\"d\"\"e\",") == std::vector<std::string>{"a", "b,c", "d\"e", ""});
    Sample s;
    s.t_ms = 1;
    s.host = "my,host";
    s.status = Status::Timeout;
    auto r = parse_csv(csv_header() + "\n" + csv_row(s) + "\n");
    REQUIRE(r.samples.size() == 1);
    CHECK(r.samples[0].host == "my,host");
}

TEST_CASE("csv reader is header-driven and tolerant") {
    SUBCASE("columns in any order, timestamp only, CRLF, BOM, comments") {
        std::string text = "\xEF\xBB\xBF" "status,latency_ms,timestamp\r\n# comment\r\nreply,12.5,2026-11-24 06:02:11\r\n"
                           "TIMEOUT,,2026-11-24 06:02:12\r\n\r\n";
        auto r = parse_csv(text);
        REQUIRE(r.error.empty());
        REQUIRE(r.samples.size() == 2);
        CHECK(r.samples[0].t_ms == from_local(2026, 11, 24, 6, 2, 11));
        CHECK(r.samples[0].rtt_ms == doctest::Approx(12.5));
        CHECK(r.samples[1].status == Status::Timeout);
        CHECK(r.samples[0].seq == 1);
        CHECK(r.samples[1].seq == 2);
    }
    SUBCASE("no status column: an empty latency means lost") {
        auto r = parse_csv("epoch_ms,latency_ms\n1000,10\n2000,\n");
        REQUIRE(r.samples.size() == 2);
        CHECK(r.samples[0].status == Status::Reply);
        CHECK(r.samples[1].status == Status::Timeout);
    }
    SUBCASE("bad lines are skipped and counted") {
        auto r = parse_csv("epoch_ms,status\n1000,reply\nnot-a-time,reply\n3000,banana\n4000,timeout\n");
        CHECK(r.samples.size() == 2);
        CHECK(r.skipped_lines == 2);
    }
    SUBCASE("rows are returned in time order") {
        auto r = parse_csv("epoch_ms,status\n3000,reply\n1000,timeout\n2000,reply\n");
        REQUIRE(r.samples.size() == 3);
        CHECK(r.samples[0].t_ms == 1000);
        CHECK(r.samples[2].t_ms == 3000);
    }
    SUBCASE("not a ping log") {
        CHECK_FALSE(parse_csv("name,price\nfoo,1\n").error.empty());
        CHECK_FALSE(parse_csv("").error.empty());
    }
}

TEST_CASE("status names") {
    Status s;
    CHECK(parse_status("Reply", s));
    CHECK(s == Status::Reply);
    CHECK(parse_status("timeout", s));
    CHECK(s == Status::Timeout);
    CHECK(parse_status("unreachable", s));
    CHECK_FALSE(parse_status("maybe", s));
    CHECK(std::string(status_name(Status::Error)) == "error");
}

TEST_CASE("local datetime parsing") {
    CHECK(parse_local_datetime("2026-11-24 06:02:11") == from_local(2026, 11, 24, 6, 2, 11));
    CHECK(parse_local_datetime("2026-11-24T06:02:11.5") == from_local(2026, 11, 24, 6, 2, 11) + 500);
    CHECK(parse_local_datetime("2026-11-24 06:02:11.123") == from_local(2026, 11, 24, 6, 2, 11) + 123);
    CHECK(parse_local_datetime("yesterday") == -1);
    CHECK(parse_local_datetime("2026-13-01 00:00:00") == -1);
}

TEST_CASE("fixture: short Windows-style log (CRLF, no epoch column values)") {
    auto r = read_csv_file(std::string(SUPERPING_SOURCE_DIR) + "/tests/fixtures/short_session.csv");
    REQUIRE(r.error.empty());
    REQUIRE(r.samples.size() == 30);
    CHECK(r.skipped_lines == 0);
    CHECK(r.samples[0].t_ms == from_local(2026, 12, 1, 14, 22, 0));
    CHECK(r.samples[10].status == Status::Timeout);
    CHECK(r.samples[9].rtt_ms == doctest::Approx(17.8));
    CHECK_FALSE(read_csv_file("/nonexistent/dir/x.csv").error.empty());
}

TEST_CASE("default log file names carry local timestamp and source") {
    // 2026-12-09 04:30:00 local time
    std::int64_t t = from_local(2026, 12, 9, 4, 30, 0);
    REQUIRE(t > 0);
    CHECK(default_log_filename(LogSource::Cli, t) == "superping-cli-20261209-043000.csv");
    CHECK(default_log_filename(LogSource::Gui, t) == "superping-gui-20261209-043000.csv");
    CHECK(std::string(log_source_name(LogSource::Cli)) == "cli");
    CHECK(std::string(log_source_name(LogSource::Gui)) == "gui");

    CHECK(is_default_log_filename("superping-cli-20261209-043000.csv"));
    CHECK(is_default_log_filename("superping-gui-20261209-043000.csv"));
    CHECK_FALSE(is_default_log_filename("ping.csv"));
    CHECK_FALSE(is_default_log_filename("superping-cli-2026120-043000.csv"));
    CHECK_FALSE(is_default_log_filename("superping-gui-20261209-043000.csv.bak"));
    CHECK_FALSE(is_default_log_filename("my-superping-gui-20261209-043000.csv"));
}

TEST_CASE("resolve_log_path: explicit file kept, folder or empty gets an auto name") {
    std::int64_t t = from_local(2026, 12, 9, 4, 30, 0);
    CHECK(resolve_log_path("run7.csv", LogSource::Cli, ".", t) == "run7.csv");
    CHECK(resolve_log_path("logs/ping.csv", LogSource::Cli, ".", t) == "logs/ping.csv");   // explicit even if named ping.csv
#ifdef _WIN32
    CHECK(resolve_log_path("", LogSource::Cli, ".", t) == ".\\superping-cli-20261209-043000.csv");
#else
    CHECK(resolve_log_path("", LogSource::Cli, ".", t) == "./superping-cli-20261209-043000.csv");
#endif
    CHECK(resolve_log_path("some/folder/", LogSource::Cli, ".", t) == "some/folder/superping-cli-20261209-043000.csv");
    std::filesystem::path dir = std::filesystem::temp_directory_path() / "superping_logname_test";
    std::filesystem::create_directories(dir);
    std::string d = dir.string();
#ifdef _WIN32
    CHECK(resolve_log_path(d, LogSource::Gui, ".", t) == d + "\\superping-gui-20261209-043000.csv");
#else
    CHECK(resolve_log_path(d, LogSource::Gui, ".", t) == d + "/superping-gui-20261209-043000.csv");
#endif
    std::filesystem::remove_all(dir);
}

TEST_CASE("GUI log box: folder, old ping.csv default and earlier auto names mean auto-name") {
    CHECK(gui_log_is_auto(""));
    CHECK(gui_log_is_auto("/home/rich/Documents/superping"));            // folder that does not exist yet
    CHECK(gui_log_is_auto("/home/rich/Documents/superping/"));
    CHECK(gui_log_is_auto("/home/rich/Documents/superping/ping.csv"));   // old default
    CHECK(gui_log_is_auto("C:\\Users\\Rich\\Documents\\superping\\PING.CSV"));
    CHECK(gui_log_is_auto("/home/rich/Documents/superping/superping-gui-20261209-043000.csv"));
    CHECK_FALSE(gui_log_is_auto("/home/rich/Documents/router-test.csv"));
    CHECK_FALSE(gui_log_is_auto("night.csv"));

    CHECK(gui_log_folder("", "/docs/superping") == "/docs/superping");
    CHECK(gui_log_folder("/home/rich/Documents/superping/superping-gui-20261209-043000.csv", "/docs/superping") ==
          "/home/rich/Documents/superping");
    CHECK(gui_log_folder("/logs/", "/docs/superping") == "/logs/");
    CHECK(gui_log_folder("night.csv", "/docs/superping") == "/docs/superping");
    CHECK(log_path_dir("a/b/c.csv") == "a/b");
    CHECK(log_path_name("a\\b\\c.csv") == "c.csv");
}

TEST_CASE("CLI --log: bare flag means auto name, --log PATH keeps the path") {
    std::string err;
    CliOptions a;
    REQUIRE(parse_cli({"8.8.8.8", "--log"}, a, err));
    CHECK(a.log_auto);
    CHECK(a.log_path.empty());
    CHECK(a.ping.host == "8.8.8.8");

    CliOptions b;
    REQUIRE(parse_cli({"--log", "run7.csv", "8.8.8.8"}, b, err));
    CHECK_FALSE(b.log_auto);
    CHECK(b.log_path == "run7.csv");

    CliOptions c;
    REQUIRE(parse_cli({"--log=out.csv", "8.8.8.8"}, c, err));
    CHECK_FALSE(c.log_auto);
    CHECK(c.log_path == "out.csv");

    CliOptions d;
    REQUIRE(parse_cli({"8.8.8.8"}, d, err));
    CHECK_FALSE(d.log_auto);
    CHECK(d.log_path.empty());
}
