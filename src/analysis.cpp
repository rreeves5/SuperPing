#include "analysis.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>

#include "timeutil.hpp"

namespace sp {

namespace {

double median_of(std::vector<double> v) {
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end());
    size_t n = v.size();
    return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2.0;
}

std::string pct(double v, int decimals) {
    char b[32];
    std::snprintf(b, sizeof b, "%.*f%%", decimals, v);
    return b;
}

int hour12(int h) {
    h %= 12;
    return h == 0 ? 12 : h;
}

const char* part_of_day(int hour) {
    if (hour < 5) return "overnight";
    if (hour < 9) return "early-morning";
    if (hour < 12) return "morning";
    if (hour < 17) return "afternoon";
    if (hour < 22) return "evening";
    return "night";
}

bool is_weekend(int wd) { return wd >= 5; }

bool in_window(int hour, int start, int len) {
    int d = ((hour - start) % 24 + 24) % 24;
    return d < len;
}

bool near_period(double gap, double period) {
    double tol = std::max(period * 0.10, 120.0);
    return std::fabs(gap - period) <= tol;
}

}  // namespace

std::string fmt_period(double s) {
    char b[48];
    if (s < 90) {
        std::snprintf(b, sizeof b, "%.0f s", s);
        return b;
    }
    long m = std::lround(s / 60.0);
    if (m < 60) {
        std::snprintf(b, sizeof b, "%ld min", m);
        return b;
    }
    // Round to 5 minutes above an hour, whole hours when close.
    long h = m / 60, rem = m % 60;
    rem = (rem + 2) / 5 * 5;
    if (rem == 60) {
        ++h;
        rem = 0;
    }
    if (rem <= 5 || rem >= 55) {
        if (rem >= 55) ++h;
        std::snprintf(b, sizeof b, "%ld h", h);
    } else {
        std::snprintf(b, sizeof b, "%ld h %ld min", h, rem);
    }
    return b;
}

std::string fmt_hour_range(int start, int hours) {
    int end = (start + hours) % 24;
    start %= 24;
    const char* sa = start < 12 ? "AM" : "PM";
    const char* ea = end < 12 ? "AM" : "PM";
    char b[48];
    if (std::string(sa) == ea)
        std::snprintf(b, sizeof b, "%d\xE2\x80\x93%d %s", hour12(start), hour12(end), ea);
    else
        std::snprintf(b, sizeof b, "%d %s\xE2\x80\x93%d %s", hour12(start), sa, hour12(end), ea);
    return b;
}

Analysis analyze(const std::vector<Sample>& in, const AnalysisOptions& opt) {
    Analysis a;
    std::vector<const Sample*> s;
    s.reserve(in.size());
    for (const auto& x : in) {
        if (opt.from_ms && x.t_ms < opt.from_ms) continue;
        if (opt.to_ms && x.t_ms >= opt.to_ms) continue;
        s.push_back(&x);
    }
    std::stable_sort(s.begin(), s.end(), [](const Sample* p, const Sample* q) { return p->t_ms < q->t_ms; });
    a.samples = static_cast<long>(s.size());
    if (s.empty()) {
        a.findings.push_back({"No data", "The log has no ping samples in the selected range.", Severity::Info});
        return a;
    }
    a.first_ms = s.front()->t_ms;
    a.last_ms = s.back()->t_ms;

    // Probe spacing: median of the gaps (robust against logging pauses).
    std::vector<double> gaps;
    for (size_t i = 1; i < s.size(); ++i) {
        double g = static_cast<double>(s[i]->t_ms - s[i - 1]->t_ms) / 1000.0;
        if (g > 0) gaps.push_back(g);
    }
    a.interval_s = gaps.empty() ? 1.0 : median_of(gaps);
    if (a.interval_s <= 0) a.interval_s = 1.0;
    a.span_s = static_cast<double>(a.last_ms - a.first_ms) / 1000.0 + a.interval_s;
    // A gap much longer than the interval means logging was off, not that the line was down.
    const double pause_s = std::max(10.0 * a.interval_s, 60.0);
    double logged_s = 0;   // time actually covered by samples
    for (size_t i = 1; i < s.size(); ++i) {
        double g = static_cast<double>(s[i]->t_ms - s[i - 1]->t_ms) / 1000.0;
        logged_s += g > pause_s ? a.interval_s : g;
    }
    logged_s += a.interval_s;

    // ---- detect outages
    const int need = std::max(1, opt.min_consecutive);
    size_t i = 0;
    while (i < s.size()) {
        if (!is_loss(s[i]->status)) {
            ++i;
            continue;
        }
        size_t j = i;
        while (j + 1 < s.size() && is_loss(s[j + 1]->status) &&
               static_cast<double>(s[j + 1]->t_ms - s[j]->t_ms) / 1000.0 <= pause_s)
            ++j;
        int run = static_cast<int>(j - i + 1);
        a.lost_packets += run;
        if (run >= need) {
            Outage o;
            o.start_ms = s[i]->t_ms;
            o.packets_lost = run;
            bool next_ok = j + 1 < s.size() && static_cast<double>(s[j + 1]->t_ms - s[j]->t_ms) / 1000.0 <= pause_s;
            if (next_ok) {
                o.end_ms = s[j + 1]->t_ms;
            } else {
                o.end_ms = s[j]->t_ms + static_cast<std::int64_t>(std::llround(a.interval_s * 1000));
                o.ongoing = (j + 1 == s.size());
            }
            o.duration_s = static_cast<double>(o.end_ms - o.start_ms) / 1000.0;
            a.outages.push_back(o);
        } else {
            a.isolated_losses += run;
        }
        i = j + 1;
    }

    const int n = static_cast<int>(a.outages.size());
    std::vector<double> durs;
    std::vector<LocalTime> lt;
    for (int k = 0; k < n; ++k) {
        const auto& o = a.outages[static_cast<size_t>(k)];
        LocalTime l = to_local(o.start_ms);
        lt.push_back(l);
        a.heat[static_cast<size_t>(l.weekday)][static_cast<size_t>(l.hour)]++;
        a.by_hour[static_cast<size_t>(l.hour)]++;
        a.by_weekday[static_cast<size_t>(l.weekday)]++;
        a.total_down_s += o.duration_s;
        durs.push_back(o.duration_s);
        if (o.duration_s > a.longest_s) {
            a.longest_s = o.duration_s;
            a.longest_index = k;
        }
    }
    a.median_s = median_of(durs);
    a.mean_s = n ? a.total_down_s / n : 0;
    a.availability_pct = logged_s > 0 ? std::max(0.0, 100.0 * (1.0 - a.total_down_s / logged_s)) : 100.0;

    const std::string span_txt = fmt_short_day(a.first_ms) + " " + fmt_time(a.first_ms).substr(0, 5) + " \xE2\x80\x93 " +
                                 fmt_short_day(a.last_ms) + " " + fmt_time(a.last_ms).substr(0, 5);

    if (n == 0) {
        std::string d = "No run of " + std::to_string(need) + "+ lost packets in " + std::to_string(a.samples) +
                        " samples (" + span_txt + ").";
        if (a.isolated_losses)
            d += " " + std::to_string(a.isolated_losses) + " isolated drop" + (a.isolated_losses == 1 ? "" : "s") +
                 " (" + pct(100.0 * static_cast<double>(a.isolated_losses) / static_cast<double>(a.samples), 2) + " loss).";
        a.findings.push_back({"No outages detected", d, Severity::Info});
        return a;
    }

    // ---- days observed (for per-day rates)
    std::set<std::int64_t> wk_days, we_days;
    {
        std::set<std::string> seen;
        for (const Sample* p : s) {
            LocalTime l = to_local(p->t_ms);
            char key[16];
            std::snprintf(key, sizeof key, "%04d%02d%02d", l.year, l.month, l.day);
            if (seen.insert(key).second) (is_weekend(l.weekday) ? we_days : wk_days).insert(std::atoll(key));
        }
    }

    // ---- time-of-day clustering: smallest window (1..3 h) holding >= 40% of outages (and >= 3)
    if (n >= 3) {
        for (int w = 1; w <= 3 && !a.cluster_count; ++w) {
            int best = 0, best_h = 0;
            for (int h = 0; h < 24; ++h) {
                int c = 0;
                for (int x = 0; x < w; ++x) c += a.by_hour[static_cast<size_t>((h + x) % 24)];
                if (c > best) {
                    best = c;
                    best_h = h;
                }
            }
            if (best >= 3 && best * 10 >= n * 4) {
                a.cluster_start_hour = best_h;
                a.cluster_hours = w;
                a.cluster_count = best;
            }
        }
    }
    int cluster_wk = 0, cluster_we = 0;
    std::vector<double> in_cluster, out_cluster;
    for (int k = 0; k < n; ++k) {
        bool inside = a.cluster_count && in_window(lt[static_cast<size_t>(k)].hour, a.cluster_start_hour, a.cluster_hours);
        (inside ? in_cluster : out_cluster).push_back(a.outages[static_cast<size_t>(k)].duration_s);
        if (inside) (is_weekend(lt[static_cast<size_t>(k)].weekday) ? cluster_we : cluster_wk)++;
    }
    if (a.cluster_count) {
        if (cluster_wk * 10 >= a.cluster_count * 8 && !wk_days.empty()) a.cluster_days = "weekdays";
        else if (cluster_we * 10 >= a.cluster_count * 8 && !we_days.empty()) a.cluster_days = "weekends";
        std::string title = "Outages cluster " + (a.cluster_days.empty() ? std::string("daily") : a.cluster_days) + " " +
                            fmt_hour_range(a.cluster_start_hour, a.cluster_hours);
        int busiest = a.cluster_start_hour;
        for (int x = 0; x < a.cluster_hours; ++x) {
            int h = (a.cluster_start_hour + x) % 24;
            if (a.by_hour[static_cast<size_t>(h)] > a.by_hour[static_cast<size_t>(busiest)]) busiest = h;
        }
        char b[320];
        std::snprintf(b, sizeof b, "%d of %d outages (%.0f%%) started between %s and %s; %d on weekdays, %d on weekends. "
                      "Busiest hour: %02d:00 (%d).",
                      a.cluster_count, n, 100.0 * a.cluster_count / n, fmt_hhmm(a.cluster_start_hour * 60).c_str(),
                      fmt_hhmm(((a.cluster_start_hour + a.cluster_hours) % 24) * 60).c_str(), cluster_wk, cluster_we,
                      busiest, a.by_hour[static_cast<size_t>(busiest)]);
        a.findings.push_back({title, b, Severity::Warning});
    } else if (n >= 3) {
        a.findings.push_back({"No time-of-day pattern",
                              "Outages are spread across the day; no 1\xE2\x80\x93" "3 hour window holds 40% of them.",
                              Severity::Info});
    }

    // ---- median / longest duration
    {
        double lo = *std::min_element(durs.begin(), durs.end());
        const Outage& L = a.outages[static_cast<size_t>(a.longest_index)];
        std::string d = "Durations range from " + fmt_duration(lo) + " to " + fmt_duration(a.longest_s) + ". Longest: " +
                        fmt_short_day(L.start_ms) + " " + fmt_time(L.start_ms) + " (" + std::to_string(L.packets_lost) +
                        " packets).";
        if (!in_cluster.empty() && !out_cluster.empty()) {
            double mi = median_of(in_cluster), mo = median_of(out_cluster);
            if (mi >= 1.5 * mo)
                d += " Outages inside the " + fmt_hour_range(a.cluster_start_hour, a.cluster_hours) + " window run longer (median " +
                     fmt_duration(mi) + " vs " + fmt_duration(mo) + ").";
            else if (mo >= 1.5 * mi)
                d += " Outages outside the " + fmt_hour_range(a.cluster_start_hour, a.cluster_hours) + " window run longer (median " +
                     fmt_duration(mo) + " vs " + fmt_duration(mi) + ").";
        }
        a.findings.push_back({"Median outage " + fmt_duration(a.median_s), d,
                              a.longest_s >= 60 ? Severity::Warning : Severity::Notice});
    }

    // ---- recurring cadence between consecutive outage starts
    std::vector<double> start_gaps;
    for (int k = 1; k < n; ++k)
        start_gaps.push_back(static_cast<double>(a.outages[static_cast<size_t>(k)].start_ms -
                                                 a.outages[static_cast<size_t>(k - 1)].start_ms) / 1000.0);
    if (start_gaps.size() >= 3) {
        int best = 0;
        double best_p = 0;
        for (double cand : start_gaps) {
            if (cand < 120) continue;          // back-to-back flaps are not a schedule
            std::vector<double> m;
            for (double g : start_gaps)
                if (near_period(g, cand)) m.push_back(g);
            double p = median_of(m);
            if (static_cast<int>(m.size()) > best || (static_cast<int>(m.size()) == best && p < best_p)) {
                best = static_cast<int>(m.size());
                best_p = p;
            }
        }
        if (best >= 3 && best * 10 >= static_cast<int>(start_gaps.size()) * 3) {
            a.cadence_s = best_p;
            a.cadence_matches = best;
        }
    }
    // ---- same time of day on different days (within +/- 15 min)
    if (n >= 3) {
        int best_days = 0, best_min = -1;
        for (int k = 0; k < n; ++k) {
            int m0 = lt[static_cast<size_t>(k)].hour * 60 + lt[static_cast<size_t>(k)].minute;
            std::set<int> days;
            std::vector<int> mins;
            for (int q = 0; q < n; ++q) {
                int m1 = lt[static_cast<size_t>(q)].hour * 60 + lt[static_cast<size_t>(q)].minute;
                int d = std::abs(m1 - m0);
                d = std::min(d, 1440 - d);
                if (d <= 15) {
                    int key = lt[static_cast<size_t>(q)].year * 400 + lt[static_cast<size_t>(q)].month * 32 + lt[static_cast<size_t>(q)].day;
                    if (days.insert(key).second) mins.push_back(m0 + ((m1 - m0 + 720 + 1440) % 1440 - 720));
                }
            }
            if (static_cast<int>(days.size()) > best_days) {
                best_days = static_cast<int>(days.size());
                double avg = 0;
                for (int v : mins) avg += v;
                best_min = static_cast<int>(std::lround(avg / static_cast<double>(mins.size())));
            }
        }
        if (best_days >= 3) {
            a.daily_minute = ((best_min % 1440) + 1440) % 1440;
            a.daily_days = best_days;
        }
    }
    if (a.cadence_s > 0 && !(a.cadence_s >= 20 * 3600 && a.daily_minute >= 0)) {
        char b[256];
        std::snprintf(b, sizeof b, "%d of %d gaps between outages are about %s apart, which looks like a schedule "
                      "(router/modem reboot, lease renewal, or a backup job).",
                      a.cadence_matches, static_cast<int>(start_gaps.size()), fmt_period(a.cadence_s).c_str());
        a.findings.push_back({"Recurring ~every " + fmt_period(a.cadence_s), b, Severity::Notice});
    }
    if (a.daily_minute >= 0) {
        a.findings.push_back({"Repeats daily near " + fmt_hhmm(a.daily_minute),
                              "Outages started within 15 minutes of " + fmt_hhmm(a.daily_minute) + " on " +
                                  std::to_string(a.daily_days) + " different days.",
                              Severity::Notice});
    }

    // ---- weekday vs weekend rate, worst weekday
    {
        int wk = 0, we = 0;
        for (int d = 0; d < 7; ++d) (is_weekend(d) ? we : wk) += a.by_weekday[static_cast<size_t>(d)];
        if (!wk_days.empty() && !we_days.empty() && n >= 4) {
            double rw = static_cast<double>(wk) / static_cast<double>(wk_days.size());
            double re = static_cast<double>(we) / static_cast<double>(we_days.size());
            char b[200];
            if (rw >= 2 * re && wk >= 3) {
                std::snprintf(b, sizeof b, "%.1f outages per weekday vs %.1f per weekend day. Look at weekday-only "
                              "load: work-from-home traffic, scheduled jobs.", rw, re);
                a.findings.push_back({"Weekdays are worse", b, Severity::Notice});
            } else if (re >= 2 * rw && we >= 3) {
                std::snprintf(b, sizeof b, "%.1f outages per weekend day vs %.1f per weekday.", re, rw);
                a.findings.push_back({"Weekends are worse", b, Severity::Notice});
            }
        }
    }

    // ---- blips vs long outages
    {
        int shortc = 0, longc = 0;
        for (double d : durs) {
            if (d < 5) ++shortc;
            if (d >= 60) ++longc;
        }
        if (n >= 3 && shortc * 2 >= n)
            a.findings.push_back({"Mostly short blips", std::to_string(shortc) + " of " + std::to_string(n) +
                                  " outages lasted under 5 s, typical of Wi-Fi or radio drops rather than the ISP.",
                                  Severity::Info});
        if (longc)
            a.findings.push_back({std::to_string(longc) + " outage" + (longc == 1 ? "" : "s") + " over a minute",
                                  "Outages this long usually mean the modem or ISP link went down, not just Wi-Fi.",
                                  Severity::Warning});
    }

    if (a.outages.back().ongoing)
        a.findings.push_back({"Down at end of log", "The last " + std::to_string(a.outages.back().packets_lost) +
                              " probes were all lost; the outage was still going when the log ends.", Severity::Warning});

    // ---- total downtime
    {
        char b[320];
        std::snprintf(b, sizeof b, "%d outage%s, %ld packets lost in outages over %s (%s logged). Availability %s.%s",
                      n, n == 1 ? "" : "s", a.lost_packets - a.isolated_losses, span_txt.c_str(),
                      fmt_duration(logged_s).c_str(), pct(a.availability_pct, 3).c_str(),
                      a.isolated_losses ? (" Plus " + std::to_string(a.isolated_losses) + " isolated drop" +
                                           (a.isolated_losses == 1 ? "" : "s") + " not counted as outages.").c_str()
                                        : "");
        a.findings.push_back({"Total downtime " + fmt_duration(a.total_down_s), b,
                              a.availability_pct < 99.9 ? Severity::Warning : Severity::Info});
    }

    // ---- per-outage notes
    for (int k = 0; k < n; ++k) {
        Outage& o = a.outages[static_cast<size_t>(k)];
        const LocalTime& l = lt[static_cast<size_t>(k)];
        std::string note;
        if (a.cadence_s > 0 && k > 0 &&
            near_period(static_cast<double>(o.start_ms - a.outages[static_cast<size_t>(k - 1)].start_ms) / 1000.0, a.cadence_s)) {
            note = "~" + fmt_period(a.cadence_s) + " after " + fmt_time(a.outages[static_cast<size_t>(k - 1)].start_ms).substr(0, 5);
        } else if (is_weekend(l.weekday)) {
            bool isolated = true;
            for (int q = 0; q < n; ++q)
                if (q != k && std::llabs(a.outages[static_cast<size_t>(q)].start_ms - o.start_ms) <= 3 * 3600 * 1000LL) isolated = false;
            note = isolated ? "Weekend, isolated" : std::string("Weekend ") + part_of_day(l.hour);
        } else if (std::string(part_of_day(l.hour)) == "early-morning") {
            note = o.duration_s < 10 ? "Early-morning blip" : "Early-morning outage";
        } else {
            note = std::string("Weekday ") + part_of_day(l.hour);
        }
        if (k == a.longest_index && n > 1) note += ", longest";
        if (o.ongoing) note += ", ongoing";
        o.note = note;
    }
    return a;
}

std::string format_report(const Analysis& a, bool color) {
    auto c = [&](const char* code) { return color ? std::string("\x1b[") + code + "m" : std::string(); };
    std::string o;
    char b[256];
    o += c("1") + "--- outage analysis ---" + c("0") + "\n";
    if (a.samples == 0) return o + "no samples\n";
    std::snprintf(b, sizeof b, "%ld samples, %s \xE2\x80\x93 %s, interval %.2f s\n", a.samples, fmt_datetime(a.first_ms).c_str(),
                  fmt_datetime(a.last_ms).c_str(), a.interval_s);
    o += b;
    std::snprintf(b, sizeof b, "%d outages, total downtime %s, median %s, longest %s, availability %.3f%%\n\n",
                  static_cast<int>(a.outages.size()), fmt_duration(a.total_down_s).c_str(), fmt_duration(a.median_s).c_str(),
                  fmt_duration(a.longest_s).c_str(), a.availability_pct);
    o += b;
    o += c("1") + "Findings" + c("0") + "\n";
    for (const auto& f : a.findings) {
        const char* col = f.severity == Severity::Warning ? "31" : f.severity == Severity::Notice ? "33" : "36";
        o += "  " + c(col) + "* " + f.title + c("0") + "\n    " + f.detail + "\n";
    }
    if (!a.outages.empty()) {
        o += "\n" + c("1") + "Outages" + c("0") + "\n";
        std::snprintf(b, sizeof b, "  %-20s %10s %8s  %s\n", "START", "DURATION", "LOST", "NOTES");
        o += b;
        for (const auto& x : a.outages) {
            std::snprintf(b, sizeof b, "  %-20s %10s %8d  %s\n", (fmt_short_day(x.start_ms) + " " + fmt_time(x.start_ms)).c_str(),
                          fmt_duration(x.duration_s).c_str(), x.packets_lost, x.note.c_str());
            o += b;
        }
        o += "\n" + c("1") + "Hour of day x weekday (outage starts)" + c("0") + "\n     ";
        for (int h = 0; h < 24; ++h) {
            std::snprintf(b, sizeof b, "%2d ", h);
            o += b;
        }
        o += "\n";
        for (int d = 0; d < 7; ++d) {
            o += std::string("  ") + weekday_name(d) + " ";
            for (int h = 0; h < 24; ++h) {
                int v = a.heat[static_cast<size_t>(d)][static_cast<size_t>(h)];
                std::snprintf(b, sizeof b, "%2s ", v ? std::to_string(v).c_str() : ".");
                o += b;
            }
            o += "\n";
        }
    }
    return o;
}

}  // namespace sp
