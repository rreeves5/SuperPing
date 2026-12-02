// Live terminal dashboard for the CLI: a rolling latency chart (about 90 s) and a "Session stats" grid, the same
// two panels as the GUI. Everything here is pure string rendering (no terminal I/O), so it is unit-tested on every OS.
#pragma once
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "sample.hpp"
#include "stats.hpp"

namespace sp {

struct DashStyle {
    bool color = true;     // ANSI SGR colors
    bool unicode = true;   // block / box-drawing characters; false = plain ASCII
};

struct DashPoint {
    std::int64_t t_ms = 0;   // wall-clock send time
    double rtt_ms = 0;
    bool lost = false;       // timeout / unreachable / error
};

// The last `window_s` seconds of results (a little more is kept so the left edge never looks empty).
class LatencyWindow {
public:
    explicit LatencyWindow(double window_s = 90.0) : window_s_(window_s) {}
    void add(const Sample& s);
    void add(std::int64_t t_ms, double rtt_ms, bool lost);
    const std::deque<DashPoint>& points() const { return pts_; }
    double window_s() const { return window_s_; }

private:
    double window_s_;
    std::deque<DashPoint> pts_;
};

// One chart column = window_s / columns seconds.
struct ChartColumn {
    bool has_value = false;   // mean RTT of the replies in this slice (or carried across a gap between replies)
    double value = 0;
    bool lost = false;        // at least one timeout/outage probe in this slice
};
std::vector<ChartColumn> bucket_window(const LatencyWindow& w, std::int64_t now_ms, int columns);

// ---- formatting (used by the stats grid; exposed for tests)
std::string fmt_stat_ms(double ms);          // "0.06", "16.2", "123"
std::string fmt_loss_pct(double pct);        // "0.0", "12.3"
std::string fmt_elapsed(double seconds);     // "00:01:23", "01:02:05"
enum class LossSeverity { Good, Warn, Bad };
LossSeverity loss_severity(double pct);          // 0 = Good, below 5 = Warn, else Bad
double nice_ceil(double v);                  // 1, 2, 5 x 10^n at or above v (chart y-axis top)

// ---- text helpers (ANSI-aware)
std::size_t visible_width(const std::string& s);                    // columns, ignoring ESC[..m codes
std::string truncate_visible(const std::string& s, std::size_t w);  // cut to w columns, keeps codes balanced

// ---- panels. Every returned line is at most `width` visible columns and has no trailing newline.
// Chart: plot_h plot rows + axis line + x labels line.
std::vector<std::string> render_chart(const LatencyWindow& w, double avg_ms, std::int64_t now_ms, int width, int plot_h,
                                      const DashStyle& st);
// Stats: 7 lines (4 x 2 tiles with borders) when `grid`, else 2 compact lines.
std::vector<std::string> render_stats(const Stats& s, double elapsed_s, int width, bool grid, const DashStyle& st);

// The whole screen for a terminal of cols x rows (never more than rows-1 lines). Too small a terminal gives one
// short message line.
std::vector<std::string> render_dashboard(const std::string& title, const Stats& s, const LatencyWindow& w,
                                          double elapsed_s, std::int64_t now_ms, int cols, int rows, const DashStyle& st);

// The bytes that redraw the frame in place: moves up over the previous frame (or clears the screen after a resize),
// rewrites each line, and erases leftovers.
std::string frame_update(const std::vector<std::string>& lines, std::size_t prev_lines, bool full_clear);

// Dashboard policy: on by default for an interactive terminal that understands ANSI codes.
bool dashboard_wanted(bool no_dashboard, bool force, bool quiet, bool is_tty, bool vt_ok, const char* term);
// POSIX locale check: true when LC_ALL / LC_CTYPE / LANG (first non-empty) names UTF-8, or none is set.
bool locale_is_utf8(const char* lc_all, const char* lc_ctype, const char* lang);

inline constexpr const char* ANSI_HIDE_CURSOR = "\x1b[?25l";
inline constexpr const char* ANSI_SHOW_CURSOR = "\x1b[?25h";
inline constexpr const char* ANSI_RESET = "\x1b[0m";

}  // namespace sp
