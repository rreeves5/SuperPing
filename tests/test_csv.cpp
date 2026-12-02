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
