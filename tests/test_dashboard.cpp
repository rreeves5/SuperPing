#include <string>
#include <vector>

#include "cli.hpp"
#include "dashboard.hpp"
#include "status_color.hpp"
#include "doctest.h"

using namespace sp;

namespace {

const std::string BLOCK_FULL = "\xE2\x96\x88";   // full block
const std::string BLOCK_2 = "\xE2\x96\x82";      // lower quarter block
const std::string SHADE = "\xE2\x96\x91";        // timeout/outage band
const std::string DASH = "\xE2\x94\x84";         // average line

DashStyle mono() {
    DashStyle s;
    s.color = false;
    return s;
}

std::string join(const std::vector<std::string>& v) {
    std::string o;
    for (const std::string& l : v) o += l + "\n";
    return o;
}

Sample reply(long seq, double rtt) {
    Sample s;
    s.seq = seq;
    s.t_ms = 1000 * seq;
    s.status = Status::Reply;
    s.rtt_ms = rtt;
    return s;
}

Sample lost(long seq) {
    Sample s;
    s.seq = seq;
    s.t_ms = 1000 * seq;
    s.status = Status::Timeout;
    return s;
}

// 10, 20, 30 ms replies then a timeout: sent 4, received 3, loss 25%, avg 20, jitter 10.
Stats sample_stats() {
    Stats st;
    st.add(reply(1, 10));
    st.add(reply(2, 20));
    st.add(reply(3, 30));
    st.add(lost(4));
    return st;
}

}  // namespace

TEST_CASE("stat formatting") {
    CHECK(fmt_stat_ms(0.06) == "0.06");
    CHECK(fmt_stat_ms(5.0) == "5.00");
    CHECK(fmt_stat_ms(16.2) == "16.2");
    CHECK(fmt_stat_ms(123.4) == "123");
    CHECK(fmt_loss_pct(0) == "0.0");
    CHECK(fmt_loss_pct(12.34) == "12.3");
    CHECK(fmt_loss_pct(100) == "100.0");
    CHECK(fmt_elapsed(83) == "00:01:23");
    CHECK(fmt_elapsed(3725) == "01:02:05");
    CHECK(fmt_elapsed(-5) == "00:00:00");
}

TEST_CASE("loss severity picks the color") {
    CHECK(loss_severity(0) == LossSeverity::Good);
    CHECK(loss_severity(0.5) == LossSeverity::Warn);
    CHECK(loss_severity(4.9) == LossSeverity::Warn);
    CHECK(loss_severity(5) == LossSeverity::Bad);
    CHECK(loss_severity(100) == LossSeverity::Bad);
}

TEST_CASE("y axis top is 1, 2 or 5 times a power of ten") {
    CHECK(nice_ceil(0) == doctest::Approx(1));
    CHECK(nice_ceil(0.3) == doctest::Approx(0.5));
    CHECK(nice_ceil(1.5) == doctest::Approx(2));
    CHECK(nice_ceil(23) == doctest::Approx(50));
    CHECK(nice_ceil(40) == doctest::Approx(50));
    CHECK(nice_ceil(100) == doctest::Approx(100));
    CHECK(nice_ceil(101) == doctest::Approx(200));
}

TEST_CASE("visible width and truncation ignore color codes") {
    CHECK(visible_width("abc") == 3);
    CHECK(visible_width("\x1b[31m" "red" "\x1b[0m") == 3);
    CHECK(visible_width("\xE2\x96\x88" "\xE2\x96\x88") == 2);
    CHECK(truncate_visible("abcdef", 3) == "abc");
    CHECK(truncate_visible("abc", 10) == "abc");
    CHECK(truncate_visible("\x1b[31m" "abcdef" "\x1b[0m", 3) == "\x1b[31m" "abc" "\x1b[0m");
    CHECK(truncate_visible("\xE2\x96\x88" "\xE2\x96\x88" "\xE2\x96\x88", 2) == "\xE2\x96\x88" "\xE2\x96\x88");
}

TEST_CASE("latency window keeps about window + 10 seconds") {
    LatencyWindow w(90.0);
    w.add(0, 10, false);
    w.add(50000, 12, false);
    CHECK(w.points().size() == 2);
    w.add(200000, 14, false);
    CHECK(w.points().size() == 1);
    CHECK(w.points().front().rtt_ms == 14);
}

TEST_CASE("buckets: replies fill the window, gaps carry, a timeout breaks the line") {
    const std::int64_t now = 100000;   // window starts at 10000 ms, 90 columns of 1 s
    LatencyWindow w(90.0);
    w.add(5000, 99, false);            // older than the window: ignored
    w.add(10000, 10, false);
    w.add(99999, 30, false);
    std::vector<ChartColumn> c = bucket_window(w, now, 90);
    REQUIRE(c.size() == 90);
    CHECK(c[0].has_value);
    CHECK(c[0].value == doctest::Approx(10));
    CHECK(c[50].has_value);
    CHECK(c[50].value == doctest::Approx(10));
    CHECK(c[89].value == doctest::Approx(30));
    CHECK_FALSE(c[50].lost);

    LatencyWindow w2(90.0);
    w2.add(10000, 10, false);
    w2.add(50500, 0, true);            // column 40
    w2.add(99999, 30, false);
    std::vector<ChartColumn> d = bucket_window(w2, now, 90);
    CHECK(d[39].value == doctest::Approx(10));
    CHECK(d[40].lost);
    CHECK_FALSE(d[40].has_value);
    CHECK_FALSE(d[41].has_value);
    CHECK_FALSE(d[41].lost);
    CHECK(d[89].value == doctest::Approx(30));
}

TEST_CASE("chart: size, axis labels and bars") {
    LatencyWindow w(90.0);
    const std::int64_t now = 100000;
    for (int k = 0; k < 90; ++k) w.add(10000 + k * 1000, 40, false);
    std::vector<std::string> l = render_chart(w, 20.0, now, 40, 4, mono());
    REQUIRE(l.size() == 6);                      // 4 plot rows + axis + x labels
    for (const std::string& line : l) CHECK(visible_width(line) == 40);
    CHECK(l[0].substr(0, 6) == "    50");        // y axis top: 40 ms rounds up to 50
    CHECK(l[3].substr(0, 6) == "     0");
    CHECK(l[3].find(BLOCK_FULL) != std::string::npos);
    CHECK(l[0].find(BLOCK_2) != std::string::npos);   // 40/50 of 4 rows: top row is a quarter block
    const std::string& x = l[5];
    CHECK(x.find("-90 s") != std::string::npos);
    CHECK(x.find("-60 s") != std::string::npos);
    CHECK(x.find("-30 s") != std::string::npos);
    CHECK(x.find("now") != std::string::npos);
}

TEST_CASE("chart: average line and timeout bands") {
    const std::int64_t now = 100000;
    LatencyWindow empty(90.0);
    std::vector<std::string> a = render_chart(empty, 20.0, now, 40, 4, mono());
    CHECK(a[0].find(DASH) != std::string::npos);      // avg 20 ms = the top of a 20 ms axis

    LatencyWindow w(90.0);
    w.add(90000, 0, true);
    std::vector<std::string> b = render_chart(w, 0.0, now, 40, 4, mono());
    for (int r = 0; r < 4; ++r) CHECK(b[static_cast<size_t>(r)].find(SHADE) != std::string::npos);
    CHECK(b[0].find(DASH) == std::string::npos);

    DashStyle color;
    std::vector<std::string> c = render_chart(w, 0.0, now, 40, 4, color);
    CHECK(c[0].find("\x1b[31m") != std::string::npos);   // red band
    LatencyWindow ok(90.0);
    ok.add(95000, 10, false);
    std::vector<std::string> d = render_chart(ok, 10.0, now, 40, 4, color);
    CHECK(join(d).find("\x1b[32m") != std::string::npos);  // green latency (good pings)
}

TEST_CASE("stats grid shows the eight tiles") {
    Stats st = sample_stats();
    std::vector<std::string> g = render_stats(st, 65, 60, true, mono());
    REQUIRE(g.size() == 7);
    for (const std::string& line : g) CHECK(visible_width(line) <= 60);
    const std::string all = join(g);
    for (const char* label : {"SENT", "RECEIVED", "LOSS %", "MIN ms", "AVG ms", "MAX ms", "JITTER ms", "ELAPSED"})
        CHECK(all.find(label) != std::string::npos);
    CHECK(all.find("25.0") != std::string::npos);
    CHECK(all.find("00:01:05") != std::string::npos);
    CHECK(all.find("10.0") != std::string::npos);
    CHECK(all.find("20.0") != std::string::npos);
    CHECK(all.find("30.0") != std::string::npos);
}

TEST_CASE("stats colors: received green, loss by severity") {
    DashStyle color;
    const std::string bad = join(render_stats(sample_stats(), 65, 60, true, color));
    CHECK(bad.find("\x1b[32m" "3" "\x1b[0m") != std::string::npos);       // RECEIVED
    CHECK(bad.find("\x1b[1;31m" "25.0" "\x1b[0m") != std::string::npos);  // 25% loss is red

    Stats clean;
    clean.add(reply(1, 12));
    const std::string good = join(render_stats(clean, 1, 60, true, color));
    CHECK(good.find("\x1b[32m" "0.0" "\x1b[0m") != std::string::npos);    // no loss is green

    const std::string none = join(render_stats(Stats{}, 0, 60, true, mono()));
    CHECK(none.find("0.0") != std::string::npos);
    CHECK(none.find("-") != std::string::npos);                           // no replies yet: min/avg/max show "-"
}

TEST_CASE("compact stats are two short lines") {
    std::vector<std::string> g = render_stats(sample_stats(), 65, 60, false, mono());
    REQUIRE(g.size() == 2);
    CHECK(g[0].find("SENT 4") != std::string::npos);
    CHECK(g[0].find("RECV 3") != std::string::npos);
    CHECK(g[0].find("LOSS% 25.0") != std::string::npos);
    CHECK(g[0].find("TIME 00:01:05") != std::string::npos);
    CHECK(g[1].find("AVG 20.0") != std::string::npos);
}

TEST_CASE("dashboard fits every terminal size from 40x11 up") {
    LatencyWindow w(90.0);
    for (int k = 0; k < 90; ++k) w.add(10000 + k * 1000, 10.0 + (k % 7), false);
    w.add(60500, 0, true);
    Stats st = sample_stats();
    for (int cols : {40, 48, 60, 80, 120, 200}) {
        for (int rows = 11; rows <= 50; ++rows) {
            std::vector<std::string> l = render_dashboard("title", st, w, 65, 100000, cols, rows, DashStyle{});
            REQUIRE(l.size() >= 1);
            CHECK(static_cast<int>(l.size()) <= rows - 1);
            for (const std::string& line : l) CHECK(static_cast<int>(visible_width(line)) <= cols - 1);
        }
    }
}

TEST_CASE("dashboard layout") {
    LatencyWindow w(90.0);
    w.add(95000, 20, false);
    Stats st = sample_stats();
    std::vector<std::string> full = render_dashboard("SuperPing test", st, w, 65, 100000, 80, 30, mono());
    CHECK(full.size() == 26);                    // 1 title + 1 legend + 14 plot + 2 axis + 1 heading + 7 grid
    CHECK(full[0].find("SuperPing test") != std::string::npos);
    const std::string all = join(full);
    for (const char* t : {"Live latency (ms)", "Latency", "Timeout/outage", "avg", "Session stats", "RECEIVED"})
        CHECK(all.find(t) != std::string::npos);

    std::vector<std::string> compact = render_dashboard("t", st, w, 65, 100000, 80, 14, mono());
    CHECK(compact.size() == 13);

    std::vector<std::string> tiny = render_dashboard("t", st, w, 65, 100000, 40, 8, mono());
    REQUIRE(tiny.size() == 1);
    CHECK(tiny[0].find("too small") != std::string::npos);
}

TEST_CASE("dashboard without color or Unicode is plain ASCII") {
    LatencyWindow w(90.0);
    for (int k = 0; k < 90; ++k) w.add(10000 + k * 1000, 25, false);
    w.add(50500, 0, true);
    DashStyle plain;
    plain.color = false;
    plain.unicode = false;
    for (const std::string& line : render_dashboard("SuperPing", sample_stats(), w, 65, 100000, 80, 30, plain))
        for (unsigned char ch : line) CHECK((ch >= 0x20 && ch < 0x7f));
}

TEST_CASE("frame update redraws in place") {
    const std::vector<std::string> two = {"a", "b"};
    CHECK(frame_update(two, 0, false) == "a\x1b[K\nb\x1b[K\n");
    CHECK(frame_update(two, 2, false) == "\x1b[2A\r" "a\x1b[K\nb\x1b[K\n");
    const std::string shrunk = frame_update(two, 3, false);
    CHECK(shrunk.substr(shrunk.size() - 3) == "\x1b[J");
    const std::string cleared = frame_update(two, 5, true);
    CHECK(cleared.rfind("\x1b[2J\x1b[H", 0) == 0);
    CHECK(cleared.find("\x1b[5A") == std::string::npos);
}

TEST_CASE("dashboard policy: on for an interactive terminal, off when piped") {
    CHECK(dashboard_wanted(false, false, false, true, true, "xterm-256color"));
    CHECK(dashboard_wanted(false, false, false, true, true, nullptr));
    CHECK_FALSE(dashboard_wanted(false, false, false, false, true, "xterm"));     // piped: plain lines
    CHECK_FALSE(dashboard_wanted(true, false, false, true, true, "xterm"));       // --no-dashboard
    CHECK_FALSE(dashboard_wanted(false, false, true, true, true, "xterm"));       // -q
    CHECK_FALSE(dashboard_wanted(false, false, false, true, false, "xterm"));     // console without ANSI support
    CHECK_FALSE(dashboard_wanted(false, false, false, true, true, "dumb"));
    CHECK(dashboard_wanted(false, true, false, false, true, "xterm"));            // --dashboard forces it
    CHECK_FALSE(dashboard_wanted(false, true, false, false, false, "xterm"));
}

TEST_CASE("locale check for Unicode output") {
    CHECK(locale_is_utf8(nullptr, nullptr, nullptr));
    CHECK(locale_is_utf8("", "", "en_US.UTF-8"));
    CHECK(locale_is_utf8(nullptr, nullptr, "C.utf8"));
    CHECK_FALSE(locale_is_utf8(nullptr, nullptr, "C"));
    CHECK_FALSE(locale_is_utf8("POSIX", nullptr, "en_US.UTF-8"));   // LC_ALL wins
    CHECK(locale_is_utf8("en_US.UTF-8", nullptr, "C"));
}

TEST_CASE("dashboard command line options") {
    std::string err;
    for (PingDialect d : {PingDialect::Windows, PingDialect::Linux, PingDialect::MacOS}) {
        CliOptions o;
        REQUIRE(parse_cli({"8.8.8.8"}, o, err, d));
        CHECK_FALSE(o.no_dashboard);
        CHECK_FALSE(o.force_dashboard);
        CHECK(o.color == "auto");

        CliOptions p;
        REQUIRE(parse_cli({"8.8.8.8", "--no-dashboard", "--no-color", "--ascii"}, p, err, d));
        CHECK(p.no_dashboard);
        CHECK(p.color == "never");
        CHECK(p.ascii);
        CHECK(p.ping.host == "8.8.8.8");

        CliOptions q;
        REQUIRE(parse_cli({"--dashboard", "8.8.8.8"}, q, err, d));
        CHECK(q.force_dashboard);

        CliOptions r;   // last one wins
        REQUIRE(parse_cli({"--dashboard", "--no-dashboard", "8.8.8.8"}, r, err, d));
        CHECK(r.no_dashboard);
        CHECK_FALSE(r.force_dashboard);
    }
    CliOptions n;   // native flags keep working next to the new options
    REQUIRE(parse_cli({"-c", "5", "--no-dashboard", "-i", "0.25", "example.com"}, n, err, PingDialect::Linux));
    CHECK(n.ping.count == 5);
    CHECK(n.ping.interval_s == 0.25);
    CHECK(n.no_dashboard);
}

namespace {
// Parse with an explicit dialect (as if built on that OS) and report whether the live graph would be drawn.
struct Mode {
    bool continuous;
    bool dash_tty;     // stdout is a terminal
    bool dash_piped;   // stdout is not a terminal
};
Mode mode_for(const std::vector<std::string>& args, PingDialect d) {
    CliOptions o;
    std::string err;
    REQUIRE(parse_cli(args, o, err, d));
    return {ping_is_continuous(o), cli_dashboard_wanted(o, true, true, "xterm-256color"),
            cli_dashboard_wanted(o, false, true, "xterm-256color")};
}
}  // namespace

TEST_CASE("live graph only on continuous pings: Windows flag style") {
    const auto W = PingDialect::Windows;
    Mode m = mode_for({"8.8.8.8"}, W);                     // default: 4 echoes, counted
    CHECK_FALSE(m.continuous);
    CHECK_FALSE(m.dash_tty);
    m = mode_for({"8.8.8.8", "-n", "10"}, W);
    CHECK_FALSE(m.continuous);
    CHECK_FALSE(m.dash_tty);
    m = mode_for({"8.8.8.8", "-t"}, W);                     // -t: until stopped
    CHECK(m.continuous);
    CHECK(m.dash_tty);
    CHECK_FALSE(m.dash_piped);                             // piped without --dashboard: plain lines
    m = mode_for({"-t", "8.8.8.8", "-n", "3"}, W);          // -t wins over -n (count becomes 0)
    CHECK(m.continuous);
}

TEST_CASE("live graph only on continuous pings: Linux flag style") {
    const auto L = PingDialect::Linux;
    Mode m = mode_for({"8.8.8.8"}, L);                     // default: until Ctrl+C
    CHECK(m.continuous);
    CHECK(m.dash_tty);
    m = mode_for({"8.8.8.8", "-c", "4"}, L);
    CHECK_FALSE(m.continuous);
    CHECK_FALSE(m.dash_tty);
    m = mode_for({"-c4", "8.8.8.8"}, L);
    CHECK_FALSE(m.continuous);
    m = mode_for({"8.8.8.8", "-w", "10"}, L);              // deadline: ends by itself
    CHECK_FALSE(m.continuous);
    CHECK_FALSE(m.dash_tty);
}

TEST_CASE("live graph only on continuous pings: macOS flag style") {
    const auto M = PingDialect::MacOS;
    Mode m = mode_for({"8.8.8.8"}, M);                     // default: until Ctrl+C
    CHECK(m.continuous);
    CHECK(m.dash_tty);
    m = mode_for({"8.8.8.8", "-c", "3"}, M);
    CHECK_FALSE(m.continuous);
    CHECK_FALSE(m.dash_tty);
    m = mode_for({"8.8.8.8", "-o"}, M);                     // stop after one reply
    CHECK_FALSE(m.continuous);
    m = mode_for({"8.8.8.8", "-t", "10"}, M);              // macOS -t is a deadline
    CHECK_FALSE(m.continuous);
}

TEST_CASE("dashboard switches on continuous and counted runs") {
    for (PingDialect d : {PingDialect::Windows, PingDialect::Linux, PingDialect::MacOS}) {
        std::vector<std::string> run = {"8.8.8.8"};
        if (d == PingDialect::Windows) run.push_back("-t");

        std::vector<std::string> no = run;
        no.push_back("--no-dashboard");                    // suppresses the graph on continuous runs
        CHECK(mode_for(run, d).dash_tty);
        CHECK_FALSE(mode_for(no, d).dash_tty);

        std::vector<std::string> forced = run;
        forced.push_back("--dashboard");                   // forces it when piped, on continuous runs
        CHECK(mode_for(forced, d).dash_piped);
    }
    // Counted runs: --dashboard is ignored, even when piped.
    CHECK_FALSE(mode_for({"8.8.8.8", "--dashboard"}, PingDialect::Windows).dash_tty);
    CHECK_FALSE(mode_for({"8.8.8.8", "--dashboard"}, PingDialect::Windows).dash_piped);
    CHECK_FALSE(mode_for({"8.8.8.8", "-n", "2", "--dashboard"}, PingDialect::Windows).dash_tty);
    CHECK_FALSE(mode_for({"8.8.8.8", "-c", "2", "--dashboard"}, PingDialect::Linux).dash_tty);
    CHECK_FALSE(mode_for({"8.8.8.8", "-c", "2", "--dashboard"}, PingDialect::Linux).dash_piped);
    CHECK_FALSE(mode_for({"8.8.8.8", "-c", "2", "--dashboard"}, PingDialect::MacOS).dash_tty);
}

TEST_CASE("shared status colour rule: good pings are green, losses are red") {
    CHECK(sp::status_tone(Status::Reply) == sp::StatusTone::Good);
    CHECK(sp::is_good_ping(Status::Reply));
    for (Status s : {Status::Timeout, Status::Unreachable, Status::Error}) {
        CHECK(sp::status_tone(s) == sp::StatusTone::Bad);
        CHECK_FALSE(sp::is_good_ping(s));
    }
    CHECK(std::string(sp::ansi_status_code(Status::Reply)) == "32");
    CHECK(std::string(sp::ansi_status_code(Status::Timeout)) == "31");
}

TEST_CASE("dashboard chart: good latency bars are green, timeouts stay red") {
    LatencyWindow w(90.0);
    const std::int64_t now = 1'000'000;
    for (int i = 0; i < 30; ++i) w.add(now - 60000 + i * 2000, 20.0, false);
    DashStyle st;
    st.color = true;
    std::string all;
    for (const std::string& l : render_chart(w, 20.0, now, 80, 8, st)) all += l + "\n";
    CHECK(all.find("\x1b[32m") != std::string::npos);    // green good bars
    CHECK(all.find("\x1b[36m") == std::string::npos);    // no cyan latency bars
    LatencyWindow lost(90.0);
    lost.add(now - 10000, 0, true);                       // timeouts only: red band, no green
    std::string lb;
    for (const std::string& l : render_chart(lost, 0.0, now, 80, 8, st)) lb += l + "\n";
    CHECK(lb.find("\x1b[31m") != std::string::npos);
    CHECK(lb.find("\x1b[32m") == std::string::npos);

    st.color = false;   // --no-color / redirected: no escape codes at all
    all.clear();
    for (const std::string& l : render_chart(w, 20.0, now, 80, 8, st)) all += l + "\n";
    CHECK(all.find("\x1b[") == std::string::npos);
}
