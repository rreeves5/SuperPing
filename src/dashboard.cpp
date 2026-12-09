#include "dashboard.hpp"
#include "status_color.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace sp {

namespace {

// UTF-8 glyphs as byte escapes so the source builds the same under GCC, Clang and MSVC.
const char* const kBlocks[9] = {" ",
                                "\xE2\x96\x81", "\xE2\x96\x82", "\xE2\x96\x83", "\xE2\x96\x84",
                                "\xE2\x96\x85", "\xE2\x96\x86", "\xE2\x96\x87", "\xE2\x96\x88"};
const char* const kAsciiBlocks[9] = {" ", "_", ".", ":", "-", "=", "+", "*", "#"};
const char* const kShade = "\xE2\x96\x91";      // light shade: timeout/outage band
const char* const kDash = "\xE2\x94\x84";       // dashed horizontal: average line

const char* const RED = "31";
const char* const YELLOW = "33";
const char* const GREEN = "32";
const char* const DIM = "90";
const char* const BOLD = "1";

std::string paint(const DashStyle& st, const char* code, const std::string& s) {
    if (!st.color || s.empty()) return s;
    return std::string("\x1b[") + code + "m" + s + "\x1b[0m";
}

std::string repeat(const std::string& unit, int n) {
    std::string o;
    for (int i = 0; i < n; ++i) o += unit;
    return o;
}

std::string pad_right(const std::string& s, int w) {
    int vw = static_cast<int>(visible_width(s));
    return vw >= w ? s : s + std::string(static_cast<size_t>(w - vw), ' ');
}

std::string pad_left(const std::string& s, int w) {
    int vw = static_cast<int>(visible_width(s));
    return vw >= w ? s : std::string(static_cast<size_t>(w - vw), ' ') + s;
}

std::string fmt_g(double v) {
    char b[32];
    std::snprintf(b, sizeof b, "%g", v);
    return b;
}

}  // namespace

// ---------------------------------------------------------------- window

void LatencyWindow::add(std::int64_t t_ms, double rtt_ms, bool lost) {
    DashPoint p;
    p.t_ms = t_ms;
    p.rtt_ms = rtt_ms;
    p.lost = lost;
    pts_.push_back(p);
    const std::int64_t keep = static_cast<std::int64_t>((window_s_ + 10.0) * 1000.0);
    while (!pts_.empty() && pts_.front().t_ms < pts_.back().t_ms - keep) pts_.pop_front();
}

void LatencyWindow::add(const Sample& s) { add(s.t_ms, s.rtt_ms, s.status != Status::Reply); }

std::vector<ChartColumn> bucket_window(const LatencyWindow& w, std::int64_t now_ms, int columns) {
    std::vector<ChartColumn> out(static_cast<size_t>(std::max(columns, 0)));
    if (columns <= 0) return out;
    std::vector<double> sum(out.size(), 0.0);
    std::vector<int> cnt(out.size(), 0);
    const double span_ms = w.window_s() * 1000.0;
    const double start = static_cast<double>(now_ms) - span_ms;
    int last_col = -1;
    for (const DashPoint& p : w.points()) {
        double rel = static_cast<double>(p.t_ms) - start;
        if (rel < 0) continue;
        int c = static_cast<int>(rel / span_ms * columns);
        if (c >= columns) c = columns - 1;
        if (c < 0) c = 0;
        if (p.lost) {
            out[static_cast<size_t>(c)].lost = true;
        } else {
            sum[static_cast<size_t>(c)] += p.rtt_ms;
            ++cnt[static_cast<size_t>(c)];
        }
        last_col = std::max(last_col, c);
    }
    // Replies arrive about once per second but a column is narrower than that: carry the last value over empty
    // columns between samples so the chart is a continuous area instead of isolated bars.
    double carry = -1;
    for (int c = 0; c <= last_col; ++c) {
        ChartColumn& col = out[static_cast<size_t>(c)];
        if (cnt[static_cast<size_t>(c)] > 0) {
            col.has_value = true;
            col.value = sum[static_cast<size_t>(c)] / cnt[static_cast<size_t>(c)];
            carry = col.value;
        } else if (col.lost) {
            carry = -1;
        } else if (carry >= 0) {
            col.has_value = true;
            col.value = carry;
        }
    }
    return out;
}

// ---------------------------------------------------------------- formatting

std::string fmt_stat_ms(double ms) {
    char b[32];
    if (ms < 10.0) std::snprintf(b, sizeof b, "%.2f", ms);
    else if (ms < 100.0) std::snprintf(b, sizeof b, "%.1f", ms);
    else std::snprintf(b, sizeof b, "%.0f", ms);
    return b;
}

std::string fmt_loss_pct(double pct) {
    char b[32];
    std::snprintf(b, sizeof b, "%.1f", pct);
    return b;
}

std::string fmt_elapsed(double seconds) {
    long t = seconds > 0 ? static_cast<long>(seconds) : 0;
    char b[32];
    std::snprintf(b, sizeof b, "%02ld:%02ld:%02ld", t / 3600, (t / 60) % 60, t % 60);
    return b;
}

LossSeverity loss_severity(double pct) {
    if (pct <= 0.0) return LossSeverity::Good;
    if (pct < 5.0) return LossSeverity::Warn;
    return LossSeverity::Bad;
}

double nice_ceil(double v) {
    if (!(v > 0)) return 1.0;
    double e = std::pow(10.0, std::floor(std::log10(v)));
    double m = v / e;
    double n = m <= 1.0 ? 1.0 : m <= 2.0 ? 2.0 : m <= 5.0 ? 5.0 : 10.0;
    return n * e;
}

// ---------------------------------------------------------------- text helpers

std::size_t visible_width(const std::string& s) {
    std::size_t n = 0;
    for (std::size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == 0x1b && i + 1 < s.size() && s[i + 1] == '[') {
            std::size_t j = i + 2;
            while (j < s.size() && !(s[j] >= '@' && s[j] <= '~')) ++j;
            i = j < s.size() ? j + 1 : j;
            continue;
        }
        if ((c & 0xC0) != 0x80) ++n;
        ++i;
    }
    return n;
}

std::string truncate_visible(const std::string& s, std::size_t w) {
    std::string out;
    std::size_t n = 0;
    bool cut = false;
    for (std::size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == 0x1b && i + 1 < s.size() && s[i + 1] == '[') {
            std::size_t j = i + 2;
            while (j < s.size() && !(s[j] >= '@' && s[j] <= '~')) ++j;
            if (j < s.size()) ++j;
            out.append(s, i, j - i);
            i = j;
            continue;
        }
        std::size_t len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
        if (n >= w) {
            cut = true;
            break;
        }
        out.append(s, i, len);
        i += len;
        ++n;
    }
    if (cut && out.find('\x1b') != std::string::npos) out += "\x1b[0m";
    return out;
}

// ---------------------------------------------------------------- chart

std::vector<std::string> render_chart(const LatencyWindow& w, double avg_ms, std::int64_t now_ms, int width, int plot_h,
                                      const DashStyle& st) {
    const int label_w = 6;                       // right-aligned y label, then one axis character
    const int plot_w = std::max(width - label_w - 1, 10);
    const int H = std::max(plot_h, 2);
    std::vector<ChartColumn> cols = bucket_window(w, now_ms, plot_w);

    double maxv = 0;
    for (const ChartColumn& c : cols)
        if (c.has_value) maxv = std::max(maxv, c.value);
    const double ymax = std::max(1.0, nice_ceil(std::max(maxv, avg_ms)));

    auto eighths_of = [&](double v) {
        long e = std::lround(v / ymax * H * 8.0);
        if (v > 0 && e < 1) e = 1;
        return static_cast<int>(std::min<long>(e, static_cast<long>(H) * 8));
    };
    int avg_row_from_bottom = -1;
    if (avg_ms > 0) avg_row_from_bottom = std::min(H - 1, (eighths_of(avg_ms) - 1) / 8);

    const char* const* blocks = st.unicode ? kBlocks : kAsciiBlocks;
    const std::string shade = st.unicode ? kShade : "!";
    const std::string dash = st.unicode ? kDash : "~";
    const std::string vbar = st.unicode ? "\xE2\x94\xA4" : "|";   // right tee: axis with ticks
    const std::string corner = st.unicode ? "\xE2\x94\x94" : "+";
    const std::string hbar = st.unicode ? "\xE2\x94\x80" : "-";

    std::vector<std::string> lines;
    for (int r = 0; r < H; ++r) {
        const int from_bottom = H - 1 - r;
        std::string label;
        if (r == 0) label = fmt_g(ymax);
        else if (r == H - 1) label = "0";
        else if (H >= 5 && r == H / 2) label = fmt_g(ymax / 2.0);
        std::string row = paint(st, DIM, pad_left(label, label_w) + vbar);

        const char* cur = nullptr;   // current SGR code, so runs of equal cells share one escape sequence
        std::string run;
        auto flush = [&]() {
            if (!run.empty()) row += cur ? paint(st, cur, run) : run;
            run.clear();
        };
        for (int c = 0; c < plot_w; ++c) {
            const ChartColumn& col = cols[static_cast<size_t>(c)];
            const char* code = nullptr;
            std::string glyph = " ";
            int fill = 0;
            if (col.has_value) fill = std::max(0, std::min(8, eighths_of(col.value) - from_bottom * 8));
            if (fill > 0) {
                code = ANSI_GOOD;   // good replies: green (shared status colour rule)
                glyph = blocks[fill];
            } else if (avg_row_from_bottom == from_bottom) {
                code = YELLOW;
                glyph = dash;
            } else if (col.lost) {
                code = RED;
                glyph = shade;
            }
            if (code != cur) {
                flush();
                cur = code;
            }
            run += glyph;
        }
        flush();
        lines.push_back(row);
    }
    lines.push_back(paint(st, DIM, std::string(static_cast<size_t>(label_w), ' ') + corner + repeat(hbar, plot_w)));

    // x labels: -90 s, -60 s, -30 s, now
    std::string xl(static_cast<size_t>(label_w + 1 + plot_w), ' ');
    auto put = [&](const std::string& text, int start) {
        start = std::max(label_w + 1, std::min(start, static_cast<int>(xl.size()) - static_cast<int>(text.size())));
        xl.replace(static_cast<size_t>(start), text.size(), text);
    };
    for (int k = 0; k < 3; ++k) {
        double secs = w.window_s() * (3 - k) / 3.0;
        char b[32];
        std::snprintf(b, sizeof b, "-%.0f s", secs);
        std::string t = b;
        int centre = label_w + 1 + (plot_w * k) / 3;
        put(t, k == 0 ? label_w + 1 : centre - static_cast<int>(t.size()) / 2);
    }
    put("now", static_cast<int>(xl.size()) - 3);
    lines.push_back(paint(st, DIM, xl));
    return lines;
}

// ---------------------------------------------------------------- stats

namespace {

struct Tile {
    std::string label;
    std::string value;
    const char* code;   // value color; nullptr = plain bold
};

std::vector<Tile> make_tiles(const Stats& s, double elapsed_s) {
    const bool have = s.received > 0;
    const char* loss_code = GREEN;
    switch (loss_severity(s.loss_pct())) {
        case LossSeverity::Good: loss_code = GREEN; break;
        case LossSeverity::Warn: loss_code = YELLOW; break;
        case LossSeverity::Bad: loss_code = "1;31"; break;
    }
    return {
        {"SENT", std::to_string(s.sent), nullptr},
        {"RECEIVED", std::to_string(s.received), GREEN},
        {"LOSS %", fmt_loss_pct(s.loss_pct()), loss_code},
        {"MIN ms", have ? fmt_stat_ms(s.min_ms) : "-", nullptr},
        {"AVG ms", have ? fmt_stat_ms(s.avg_ms()) : "-", nullptr},
        {"MAX ms", have ? fmt_stat_ms(s.max_ms) : "-", nullptr},
        {"JITTER ms", s.jitter_n > 0 ? fmt_stat_ms(s.jitter_ms) : "-", nullptr},
        {"ELAPSED", fmt_elapsed(elapsed_s), nullptr},
    };
}

}  // namespace

std::vector<std::string> render_stats(const Stats& s, double elapsed_s, int width, bool grid, const DashStyle& st) {
    const std::vector<Tile> tiles = make_tiles(s, elapsed_s);
    std::vector<std::string> lines;
    if (!grid) {
        auto item = [&](const Tile& t, const char* name) {
            return paint(st, DIM, name) + " " + paint(st, t.code ? t.code : BOLD, t.value);
        };
        const std::string sep = width >= 60 ? "  " : " ";
        lines.push_back(item(tiles[0], "SENT") + sep + item(tiles[1], "RECV") + sep + item(tiles[2], "LOSS%") + sep +
                        item(tiles[7], "TIME"));
        lines.push_back(item(tiles[3], "MIN") + sep + item(tiles[4], "AVG") + sep + item(tiles[5], "MAX") + sep +
                        item(tiles[6], "JITTER") + " ms");
        for (std::string& l : lines) l = truncate_visible(l, static_cast<size_t>(std::max(width, 1)));
        return lines;
    }

    const int iw = std::max((width - 5) / 4, 8);   // inner width of one tile
    const bool u = st.unicode;
    const std::string H = u ? "\xE2\x94\x80" : "-";
    const std::string V = paint(st, DIM, u ? "\xE2\x94\x82" : "|");
    auto border = [&](const char* l, const char* m, const char* r, const char* la, const char* ma, const char* ra) {
        std::string o = u ? l : la;
        for (int i = 0; i < 4; ++i) {
            o += repeat(H, iw);
            o += (i < 3) ? (u ? m : ma) : (u ? r : ra);
        }
        return paint(st, DIM, o);
    };
    const std::string top = border("\xE2\x94\x8C", "\xE2\x94\xAC", "\xE2\x94\x90", "+", "+", "+");
    const std::string mid = border("\xE2\x94\x9C", "\xE2\x94\xBC", "\xE2\x94\xA4", "+", "+", "+");
    const std::string bot = border("\xE2\x94\x94", "\xE2\x94\xB4", "\xE2\x94\x98", "+", "+", "+");

    auto tile_row = [&](int first) {
        std::string lab = V, val = V;
        for (int i = 0; i < 4; ++i) {
            const Tile& t = tiles[static_cast<size_t>(first + i)];
            lab += pad_right(" " + paint(st, DIM, t.label), iw) + V;
            val += pad_right(" " + paint(st, t.code ? t.code : BOLD, t.value), iw) + V;
        }
        lines.push_back(lab);
        lines.push_back(val);
    };
    lines.push_back(top);
    tile_row(0);
    lines.push_back(mid);
    tile_row(4);
    lines.push_back(bot);
    return lines;
}

// ---------------------------------------------------------------- whole screen

std::vector<std::string> render_dashboard(const std::string& title, const Stats& s, const LatencyWindow& w,
                                          double elapsed_s, std::int64_t now_ms, int cols, int rows, const DashStyle& st) {
    if (cols < 40 || rows < 11) return {truncate_visible("SuperPing: terminal too small for the dashboard (need 40x11)", static_cast<size_t>(std::max(cols - 1, 1)))};

    const int W = std::min(cols - 1, 118);       // never write the last column: some terminals wrap there
    const bool grid = W >= 48 && rows - 1 - 12 >= 4;
    const int avail = rows - 1 - (grid ? 12 : 7);
    const int plot_h = std::max(3, std::min(avail, 14));

    std::vector<std::string> out;
    out.push_back(truncate_visible(paint(st, "1;36", title), static_cast<size_t>(W)));

    std::string left = paint(st, BOLD, "Live latency (ms)");
    std::string legend = paint(st, ANSI_GOOD, st.unicode ? kBlocks[8] : "#") + " Latency  " +
                         paint(st, RED, st.unicode ? kShade : "!") + " Timeout/outage  " +
                         paint(st, YELLOW, st.unicode ? kDash : "~") + " avg";
    int gap = W - static_cast<int>(visible_width(left)) - static_cast<int>(visible_width(legend));
    out.push_back(gap >= 2 ? left + std::string(static_cast<size_t>(gap), ' ') + legend : left);

    for (std::string& l : render_chart(w, s.avg_ms(), now_ms, W, plot_h, st)) out.push_back(l);
    out.push_back(paint(st, BOLD, "Session stats"));
    for (std::string& l : render_stats(s, elapsed_s, W, grid, st)) out.push_back(l);
    for (std::string& l : out) l = truncate_visible(l, static_cast<size_t>(W));
    return out;
}

std::string frame_update(const std::vector<std::string>& lines, std::size_t prev_lines, bool full_clear) {
    std::string o;
    if (full_clear) o += "\x1b[2J\x1b[H";
    else if (prev_lines > 0) o += "\x1b[" + std::to_string(prev_lines) + "A\r";
    for (const std::string& l : lines) {
        o += l;
        o += "\x1b[K\n";
    }
    if (!full_clear && prev_lines > lines.size()) o += "\x1b[J";
    return o;
}

// ---------------------------------------------------------------- policy

bool dashboard_wanted(bool no_dashboard, bool force, bool quiet, bool is_tty, bool vt_ok, const char* term) {
    if (no_dashboard || quiet || !vt_ok) return false;
    if (term && std::strcmp(term, "dumb") == 0) return false;
    return force || is_tty;
}

bool locale_is_utf8(const char* lc_all, const char* lc_ctype, const char* lang) {
    const char* v = nullptr;
    for (const char* c : {lc_all, lc_ctype, lang})
        if (c && *c) {
            v = c;
            break;
        }
    if (!v) return true;
    std::string s;
    for (const char* p = v; *p; ++p) s += static_cast<char>(*p >= 'A' && *p <= 'Z' ? *p - 'A' + 'a' : *p);
    return s.find("utf-8") != std::string::npos || s.find("utf8") != std::string::npos;
}

}  // namespace sp
