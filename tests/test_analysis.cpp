#include <cmath>
#include "analysis.hpp"
#include "csvlog.hpp"
#include "doctest.h"
#include "sample_data.hpp"
#include "stats.hpp"
#include "timeutil.hpp"

using namespace sp;

namespace {
// Builds samples from a pattern string: '.' reply, 'x' lost, ' ' (space) = 10-minute logging pause.
std::vector<Sample> pattern(const std::string& p, std::int64_t t0, double interval_s = 1.0) {
    std::vector<Sample> v;
    std::int64_t t = t0;
    long seq = 0;
    for (char c : p) {
        if (c == ' ') {
            t += 600000;
            continue;
        }
        Sample s;
        s.seq = ++seq;
        s.t_ms = t;
        s.status = c == 'x' ? Status::Timeout : Status::Reply;
        s.rtt_ms = c == 'x' ? 0 : 10;
        v.push_back(s);
        t += static_cast<std::int64_t>(interval_s * 1000);
    }
    return v;
}
const std::int64_t T0 = from_local(2026, 11, 24, 10, 0, 0);   // Tue 10:00
}  // namespace

TEST_CASE("single drops are not outages; runs of two or more are") {
    auto a = analyze(pattern("....x....xx......xxxxx...", T0));
    REQUIRE(a.outages.size() == 2);
    CHECK(a.isolated_losses == 1);
    CHECK(a.lost_packets == 8);
    CHECK(a.outages[0].packets_lost == 2);
    CHECK(a.outages[0].start_ms == T0 + 9000);
    CHECK(a.outages[0].end_ms == T0 + 11000);          // first reply after the run
    CHECK(a.outages[0].duration_s == doctest::Approx(2.0));
    CHECK(a.outages[1].packets_lost == 5);
    CHECK(a.outages[1].duration_s == doctest::Approx(5.0));
    CHECK(a.total_down_s == doctest::Approx(7.0));
    CHECK(a.median_s == doctest::Approx(3.5));
    CHECK(a.longest_index == 1);
    CHECK(a.interval_s == doctest::Approx(1.0));
}

TEST_CASE("min_consecutive changes what counts as an outage") {
    AnalysisOptions o;
    o.min_consecutive = 1;
    CHECK(analyze(pattern("..x..xx..", T0), o).outages.size() == 2);
    o.min_consecutive = 3;
    auto a = analyze(pattern("..x..xx..xxx.", T0), o);
    CHECK(a.outages.size() == 1);
    CHECK(a.isolated_losses == 3);
}

TEST_CASE("outage still going at the end of the log") {
    auto a = analyze(pattern("......xxxx", T0));
    REQUIRE(a.outages.size() == 1);
    CHECK(a.outages[0].ongoing);
    CHECK(a.outages[0].duration_s == doctest::Approx(4.0));   // last lost + one interval
    bool found = false;
    for (auto& f : a.findings) found |= f.title == "Down at end of log";
    CHECK(found);
    CHECK(a.outages[0].note.find("ongoing") != std::string::npos);
}

TEST_CASE("a logging pause is not an outage and breaks a run") {
    auto a = analyze(pattern("....x x....", T0));
    CHECK(a.outages.empty());
    CHECK(a.isolated_losses == 2);
    auto b = analyze(pattern(".....  .....", T0));
    CHECK(b.outages.empty());
    CHECK(b.availability_pct == doctest::Approx(100.0));
}

TEST_CASE("range filter") {
    auto v = pattern("..xx....xx..", T0);
    AnalysisOptions o;
    o.from_ms = T0 + 5000;
    auto a = analyze(v, o);
    CHECK(a.outages.size() == 1);
    CHECK(a.samples == 7);
    o.from_ms = 0;
    o.to_ms = T0 + 5000;
    CHECK(analyze(v, o).outages.size() == 1);
}

TEST_CASE("no data / no outages findings") {
    auto a = analyze({});
    REQUIRE(a.findings.size() == 1);
    CHECK(a.findings[0].title == "No data");
    auto b = analyze(pattern("....x.....", T0));
    REQUIRE(b.findings.size() == 1);
    CHECK(b.findings[0].title == "No outages detected");
    CHECK(b.findings[0].detail.find("1 isolated drop") != std::string::npos);
}

TEST_CASE("sample week: clustering, cadence, durations, heatmap, notes") {
    auto s = testdata::sample_week();
    auto a = analyze(s);
    const auto plan = testdata::planned_week();
    REQUIRE(a.outages.size() == plan.size());
    for (size_t i = 0; i < plan.size(); ++i) {
        LocalTime l = to_local(a.outages[i].start_ms);
        CHECK(l.weekday == plan[i].day);
        CHECK(l.hour == plan[i].hour);
        CHECK(l.minute == plan[i].minute);
        // 2 s probe grid: the measured duration is within one interval of the planned one.
        CHECK(std::fabs(a.outages[i].duration_s - plan[i].duration_s) <= 2.01);
    }
    // weekday evening cluster 18:00-20:00 (5 weekdays + Sunday 19:02 = 6 of 15)
    CHECK(a.cluster_start_hour == 18);
    CHECK(a.cluster_hours == 2);
    CHECK(a.cluster_count == 6);
    CHECK(a.cluster_days == "weekdays");
    CHECK(a.findings[0].title == "Outages cluster weekdays 6\xE2\x80\x93" "8 PM");
    // ~4 h cadence between the 18:xx and 22:xx outages
    CHECK(a.cadence_s == doctest::Approx(4 * 3600).epsilon(0.1));
    CHECK(a.cadence_matches == 6);   // incl. Mon 22:03 -> Tue 02:05
    bool cadence = false, median = false, total = false;
    for (auto& f : a.findings) {
        cadence |= f.title == "Recurring ~every 4 h";
        median |= f.title.rfind("Median outage ", 0) == 0;
        total |= f.title.rfind("Total downtime ", 0) == 0;
    }
    CHECK(cadence);
    CHECK(median);
    CHECK(total);
    CHECK(a.daily_minute >= 18 * 60);
    CHECK(a.daily_minute <= 18 * 60 + 40);
    // heatmap
    CHECK(a.heat[0][18] == 1);
    CHECK(a.heat[4][6] == 1);
    CHECK(a.heat[5][14] == 1);
    CHECK(a.heat[6][19] == 1);
    CHECK(a.by_hour[18] == 5);
    CHECK(a.by_hour[22] == 5);
    int total_heat = 0;
    for (auto& row : a.heat)
        for (int v : row) total_heat += v;
    CHECK(total_heat == 15);
    // notes
    CHECK(a.outages[0].note == "Early-morning blip");
    CHECK(a.outages[1].note == "Weekday evening");
    CHECK(a.outages[2].note == "~4 h after 18:14");
    CHECK(a.outages[13].note == "Weekend, isolated");
    CHECK(a.outages[3].note == "~4 h after 22:03");
    CHECK(a.outages[14].note == "Weekend, isolated");
    CHECK(a.outages[11].note.find("longest") != std::string::npos);   // Fri 18:07, 24.1 s
    CHECK(a.availability_pct > 99.9);
    CHECK(a.availability_pct < 100.0);
    CHECK(a.isolated_losses > 0);
    std::string rep = format_report(a);
    CHECK(rep.find("Outages cluster weekdays") != std::string::npos);
    CHECK(rep.find("Recurring ~every 4 h") != std::string::npos);
}

TEST_CASE("period and hour-range formatting") {
    CHECK(fmt_period(45) == "45 s");
    CHECK(fmt_period(30 * 60) == "30 min");
    CHECK(fmt_period(4 * 3600 + 60) == "4 h");
    CHECK(fmt_period(3 * 3600 + 58 * 60) == "4 h");
    CHECK(fmt_period(90 * 60) == "1 h 30 min");
    CHECK(fmt_hour_range(18, 2) == "6\xE2\x80\x93" "8 PM");
    CHECK(fmt_hour_range(23, 2) == "11 PM\xE2\x80\x93" "1 AM");
    CHECK(fmt_hour_range(11, 2) == "11 AM\xE2\x80\x93" "1 PM");
    CHECK(fmt_duration(8.5) == "8.5 s");
    CHECK(fmt_duration(202) == "3 m 22 s");
}

TEST_CASE("session stats") {
    Stats st;
    auto v = pattern("....x", T0);
    double rtts[] = {10, 14, 12, 20};
    for (size_t i = 0; i < 4; ++i) v[i].rtt_ms = rtts[i];
    for (auto& s : v) st.add(s);
    CHECK(st.sent == 5);
    CHECK(st.received == 4);
    CHECK(st.lost() == 1);
    CHECK(st.loss_pct() == doctest::Approx(20.0));
    CHECK(st.min_ms == doctest::Approx(10));
    CHECK(st.max_ms == doctest::Approx(20));
    CHECK(st.avg_ms() == doctest::Approx(14));
    CHECK(st.jitter_ms == doctest::Approx((4 + 2 + 8) / 3.0));
}

TEST_CASE("fixture log: one outage, one isolated drop") {
    auto r = read_csv_file(std::string(SUPERPING_SOURCE_DIR) + "/tests/fixtures/short_session.csv");
    auto a = analyze(r.samples);
    REQUIRE(a.outages.size() == 1);
    CHECK(a.outages[0].packets_lost == 5);
    CHECK(a.outages[0].duration_s == doctest::Approx(5.0));
    CHECK(a.isolated_losses == 1);
    CHECK(a.outages[0].note == "Weekday afternoon");
}
