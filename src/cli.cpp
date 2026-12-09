#include "cli.hpp"

#include <atomic>
#include <chrono>
#include <cctype>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>

#include "analysis.hpp"
#include "csvlog.hpp"
#include "dashboard.hpp"
#include "stats.hpp"
#include "status_color.hpp"
#include "timeutil.hpp"
#include "version.hpp"

#ifdef _WIN32
#include <io.h>
#include <windows.h>
#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#endif
#define isatty _isatty
#define fileno _fileno
#else
#include <sys/ioctl.h>
#include <unistd.h>
#endif

#ifndef _WIN32
#include <arpa/inet.h>
#include <netdb.h>
#else
#include <ws2tcpip.h>
#endif

namespace sp {

namespace {
bool g_vt_ok = false;   // stdout understands ANSI escape codes (always on POSIX; needs VT processing on Windows)

// Terminal size in character cells; falls back to $COLUMNS/$LINES, then 80x24.
void terminal_size(int& cols, int& rows) {
    cols = 80;
    rows = 24;
#ifdef _WIN32
    CONSOLE_SCREEN_BUFFER_INFO ci;
    if (GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &ci)) {
        cols = ci.srWindow.Right - ci.srWindow.Left + 1;
        rows = ci.srWindow.Bottom - ci.srWindow.Top + 1;
        return;
    }
#else
    struct winsize ws;
    std::memset(&ws, 0, sizeof ws);
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0 && ws.ws_row > 0) {
        cols = ws.ws_col;
        rows = ws.ws_row;
        return;
    }
#endif
    if (const char* c = std::getenv("COLUMNS")) {
        int v = std::atoi(c);
        if (v > 0) cols = v;
    }
    if (const char* l = std::getenv("LINES")) {
        int v = std::atoi(l);
        if (v > 0) rows = v;
    }
}

// Shows the cursor again and resets colors however run_cli() is left.
struct CursorGuard {
    bool active = false;
    ~CursorGuard() {
        if (!active) return;
        std::fputs(ANSI_RESET, stdout);
        std::fputs(ANSI_SHOW_CURSOR, stdout);
        std::fflush(stdout);
    }
};
}  // namespace

void console_init() {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    g_vt_ok = false;
    if (h != INVALID_HANDLE_VALUE && GetConsoleMode(h, &mode)) {
        // Windows 10+ consoles accept ANSI codes once VT processing is on; older ones refuse and we fall back to plain text.
        g_vt_ok = ((mode & ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0) ||
                  (SetConsoleMode(h, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0);
    }
#else
    g_vt_ok = true;
#endif
}

const char* dialect_name(PingDialect d) {
    switch (d) {
        case PingDialect::Windows: return "Windows";
        case PingDialect::Linux: return "Linux";
        case PingDialect::MacOS: return "macOS";
    }
    return "?";
}

static std::string extras_help() {
    return "SuperPing options (all platforms):\n"
           "      --interval SEC   seconds between pings (default 1; 0.5, 0.25, 0.1, 0.05 for sub-second).\n"
           "                       On Linux and macOS this is also -i.\n"
           "      --log [PATH]     append every result to a CSV log. PATH may be a file (used as given) or a folder.\n"
           "                       Bare --log, or a folder, writes superping-cli-YYYYMMDD-HHMMSS.csv\n"
           "                       (local time) in that folder or the current folder.\n"
           "      --analyze FILE   heuristic outage analysis of a CSV log (no pinging)\n"
           "      --min-outage N   lost packets in a row that count as an outage (default 2)\n"
           "      --color WHEN     auto | always | never (NO_COLOR is honored)\n"
           "      --no-color       same as --color never\n"
           "      --no-dashboard   plain ping lines, also on continuous pings (the live graph is the default there)\n"
           "      --dashboard      draw the live graph even when output is not a terminal (continuous pings\n"
           "                       only; ignored on counted runs)\n"
           "      --ascii          dashboard without Unicode block and box characters\n"
           "      --version        print the version\n"
           "      --help           this help\n";
}

std::string cli_usage(PingDialect d) {
    std::string o = std::string("SuperPing ") + VERSION_LABEL + " - " + COPYRIGHT + "\n";
    o += "CLI flags follow " + std::string(dialect_name(d)) + " ping. SuperPing extras are long options.\n\n";
    if (d == PingDialect::Windows) {
        o += "usage: superping <host> [-t] [-n count] [-l size] [-w timeout] [-i TTL] [-a] [-f] [-v TOS] [-4]\n"
             "       superping --analyze file.csv [--min-outage N]\n\n"
             "Windows ping.exe options:\n"
             "  -t             ping until stopped (default is 4 echoes)\n"
             "  -n count       number of echo requests to send\n"
             "  -l size        send buffer size (default 32)\n"
             "  -w timeout     wait timeout in milliseconds (default 4000)\n"
             "  -i TTL         Time To Live\n"
             "  -a             resolve addresses to hostnames\n"
             "  -f             set Don't Fragment flag (IPv4)\n"
             "  -v TOS         Type Of Service (may have no effect on modern Windows)\n"
             "  -4             force IPv4 (already the default)\n"
             "  -6             force IPv6 (not supported in this version)\n"
             "  -?, --help     this help\n"
             "\n"
             "Not supported (clear error): -r -s (record/timestamp route), -j -k (source route),\n"
             "  -R, -S (source address), -p (Hyper-V), -c (compartment).\n"
             "Use --interval for a sub-second interval; Windows ping.exe has no interval flag.\n"
             "  (-i stays TTL, but a fractional -i such as -i 0.2 is read as the interval in seconds.)\n"
             "Use --log, not -l, for CSV logging (-l is packet size).\n\n";
    } else if (d == PingDialect::Linux) {
        o += "usage: superping <host> [-c count] [-i interval] [-s size] [-W timeout] [-w deadline] [-t TTL]\n"
             "       superping --analyze file.csv [--min-outage N]\n\n"
             "iputils ping options:\n"
             "  -c count       stop after count replies/attempts (default: until Ctrl+C)\n"
             "  -i interval    seconds between pings (default 1; sub-second allowed)\n"
             "  -s size        payload bytes (default 56)\n"
             "  -W timeout     time to wait for a reply, in seconds (default 1; fractions allowed)\n"
             "  -w deadline    stop after this many seconds, even with no replies\n"
             "  -t TTL         IP Time To Live\n"
             "  -q             quiet (summary only)\n"
             "  -D             print a Unix timestamp before each line\n"
             "  -O             report outstanding echoes that have not been answered\n"
             "  -n             numeric output only (no reverse DNS)\n"
             "  -v             verbose\n"
             "  -4             force IPv4 (already the default)\n"
             "  -6             force IPv6 (not supported in this version)\n"
             "  -V, --version  print the version\n"
             "  -h, --help     this help\n"
             "\n"
             "Flood / preload accepted as the fastest interval (0.01 s) before the safety limit. Not supported (clear error): -p (pattern), -I (interface),\n"
             "  -S (sndbuf), -Q (TOS), -R/-T (record/timestamp route), -A -B -b -M -U -r.\n\n";
    } else {
        o += "usage: superping <host> [-c count] [-i interval] [-s size] [-t timeout] [-m TTL] [-W wait]\n"
             "       superping --analyze file.csv [--min-outage N]\n\n"
             "macOS/BSD ping options:\n"
             "  -c count       stop after count packets (default: until Ctrl+C)\n"
             "  -i interval    seconds between pings (default 1; sub-second allowed)\n"
             "  -s size        payload bytes (default 56)\n"
             "  -t timeout     exit after this many seconds, regardless of replies\n"
             "  -m TTL         IP Time To Live\n"
             "  -W wait        milliseconds to wait for each reply (default 1000)\n"
             "  -q             quiet (summary only)\n"
             "  -n             numeric output only\n"
             "  -o             exit after receiving one reply\n"
             "  -v             verbose\n"
             "  -D             set Don't Fragment\n"
             "  -4             force IPv4 (already the default)\n"
             "  -6             force IPv6 (not supported in this version)\n"
             "  --version      print the version\n"
             "  -h, --help     this help\n"
             "\n"
             "Flood / preload accepted as the fastest interval (0.01 s) before the safety limit. Not supported (clear error): -p (pattern), -S (source),\n"
             "  -g/-G (source route), -R/-r, -a (audible), -k/-K (traffic class), -I (interface).\n\n";
    }
    o += extras_help();
    o += std::string("\n") + SUPPORT_TEXT;
    return o;
}

std::string cli_usage() { return cli_usage(kNativeDialect); }

static bool to_double(const std::string& s, double& v) {
    if (s.empty()) return false;
    char* e = nullptr;
    v = std::strtod(s.c_str(), &e);
    return e && *e == '\0';
}
static bool to_long(const std::string& s, long& v) {
    if (s.empty()) return false;
    char* e = nullptr;
    v = std::strtol(s.c_str(), &e, 10);
    return e && *e == '\0' && !(s[0] == '-' && s.size() > 1 && v == 0 && s != "-0");
}

static std::string lower_copy(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

static bool set_count(CliOptions& o, const std::string& v, std::string& err) {
    long n;
    if (!to_long(v, n) || n < 1) {
        err = "bad count '" + v + "'";
        return false;
    }
    o.ping.count = n;
    o.count_given = true;
    return true;
}
static bool set_size(CliOptions& o, const std::string& v, std::string& err) {
    long n;
    if (!to_long(v, n) || n < 0 || n > 65500) {
        err = "bad size '" + v + "' (0-65500)";
        return false;
    }
    o.ping.size = static_cast<int>(n);
    o.size_given = true;
    return true;
}
static bool set_interval(CliOptions& o, const std::string& v, std::string& err) {
    double d;
    if (!to_double(v, d) || d <= 0 || d > 3600) {
        err = "bad interval '" + v + "'";
        return false;
    }
    o.ping.interval_s = d;
    o.interval_given = true;
    return true;
}
static bool set_timeout_ms(CliOptions& o, const std::string& v, std::string& err) {
    long n;
    if (!to_long(v, n) || n < 1 || n > 3600000) {
        err = "bad timeout '" + v + "' (milliseconds)";
        return false;
    }
    o.ping.timeout_ms = static_cast<int>(n);
    o.timeout_given = true;
    return true;
}
static bool set_timeout_sec(CliOptions& o, const std::string& v, std::string& err) {
    double d;
    if (!to_double(v, d) || d <= 0 || d > 3600) {
        err = "bad timeout '" + v + "' (seconds)";
        return false;
    }
    long ms = static_cast<long>(d * 1000.0 + 0.5);
    if (ms < 1) ms = 1;
    o.ping.timeout_ms = static_cast<int>(ms);
    o.timeout_given = true;
    return true;
}
static bool set_ttl(CliOptions& o, const std::string& v, std::string& err) {
    long n;
    if (!to_long(v, n) || n < 1 || n > 255) {
        err = "bad TTL '" + v + "' (1-255)";
        return false;
    }
    o.ping.ttl = static_cast<int>(n);
    return true;
}
static bool set_tos(CliOptions& o, const std::string& v, std::string& err) {
    long n;
    if (!to_long(v, n) || n < 0 || n > 255) {
        err = "bad TOS '" + v + "' (0-255)";
        return false;
    }
    o.ping.tos = static_cast<int>(n);
    return true;
}
static bool set_deadline(CliOptions& o, const std::string& v, std::string& err) {
    double d;
    if (!to_double(v, d) || d <= 0) {
        err = "bad deadline/timeout '" + v + "'";
        return false;
    }
    o.ping.deadline_s = d;
    return true;
}

static std::string unsupported(PingDialect d, const std::string& flag, const char* what) {
    return "option " + flag + " (" + what + ") is not supported by SuperPing on " + dialect_name(d);
}

static std::string ipv6_error() { return "IPv6 is not supported in SuperPing " + std::string(VERSION_LABEL) + " (IPv4 only)"; }

bool parse_cli(const std::vector<std::string>& args, CliOptions& o, std::string& err) {
    return parse_cli(args, o, err, kNativeDialect);
}

bool parse_cli(const std::vector<std::string>& args, CliOptions& o, std::string& err, PingDialect dialect) {
    o = CliOptions{};
    o.dialect = dialect;
    std::string host;
    const bool win = dialect == PingDialect::Windows;
    const bool lin = dialect == PingDialect::Linux;
    const bool mac = dialect == PingDialect::MacOS;

    auto normalize_win = [&](std::string a) {
        if (!win) return a;
        if (a.size() >= 2 && a[0] == '/') a[0] = '-';
        if (a.rfind("--", 0) == 0) return a;  // long options stay case-sensitive
        return lower_copy(a);
    };

    // Returns the value for a flag that needs one. `rest` is leftover characters after a
    // clustered Unix short option (e.g. "4" in -c4). Consumes the next argv when rest is empty.
    auto take = [&](size_t& i, const std::string& flag, const std::string& rest, std::string& out) -> bool {
        if (!rest.empty()) {
            out = rest;
            return true;
        }
        if (i + 1 >= args.size()) {
            err = "missing value for " + flag;
            return false;
        }
        out = args[++i];
        return true;
    };

    auto long_eq = [](const std::string& a, const char* name) {
        std::string p = std::string("--") + name;
        return a == p || a.rfind(p + "=", 0) == 0;
    };
    auto long_val = [](const std::string& a, std::string& out) {
        auto eq = a.find('=');
        if (eq != std::string::npos) {
            out = a.substr(eq + 1);
            return true;
        }
        return false;
    };

    for (size_t i = 0; i < args.size(); ++i) {
        const std::string raw = args[i];
        if (raw == "--") {
            for (++i; i < args.size(); ++i) {
                if (host.empty()) host = args[i];
                else {
                    err = "unexpected argument '" + args[i] + "'";
                    return false;
                }
            }
            break;
        }
        std::string a = normalize_win(raw);

        // ---- long options (all platforms)
        if (a.rfind("--", 0) == 0) {
            std::string v, stored;
            auto need = [&](const char* name) -> bool {
                if (long_val(a, stored)) {
                    v = stored;
                    return true;
                }
                return take(i, std::string("--") + name, "", v);
            };
            if (a == "--help") {
                o.show_help = true;
            } else if (a == "--version") {
                o.show_version = true;
            } else if (long_eq(a, "interval")) {
                if (!need("interval") || !set_interval(o, v, err)) return false;
            } else if (a == "--log" && (i + 1 >= args.size() || args[i + 1].rfind("--", 0) == 0)) {
                // Bare --log: automatic name superping-cli-YYYYMMDD-HHMMSS.csv in the current directory.
                o.log_auto = true;
            } else if (long_eq(a, "log")) {
                if (!need("log")) return false;
                o.log_path = v;   // a file (as given) or a directory (automatic name inside it)
            } else if (long_eq(a, "analyze")) {
                if (!need("analyze")) return false;
                o.analyze_path = v;
            } else if (long_eq(a, "min-outage")) {
                if (!need("min-outage")) return false;
                long n;
                if (!to_long(v, n) || n < 1) {
                    err = "bad --min-outage '" + v + "'";
                    return false;
                }
                o.min_outage = static_cast<int>(n);
            } else if (long_eq(a, "color")) {
                if (!need("color")) return false;
                o.color = v;
                if (o.color != "auto" && o.color != "always" && o.color != "never") {
                    err = "--color must be auto, always or never";
                    return false;
                }
            } else if (a == "--no-color") {
                o.color = "never";
            } else if (a == "--no-dashboard") {
                o.no_dashboard = true;
                o.force_dashboard = false;
            } else if (a == "--dashboard") {
                o.force_dashboard = true;
                o.no_dashboard = false;
            } else if (a == "--ascii") {
                o.ascii = true;
            } else {
                err = "unknown option " + raw;
                return false;
            }
            continue;
        }

        if (a == "-h" || (win && (a == "-?" || raw == "/?"))) {
            o.show_help = true;
            continue;
        }

        if (!a.empty() && a[0] == '-' && a != "-" && a.size() > 1) {
            // Windows: one flag per argv, value in the next argv (or attached after a space only).
            // Unix: clustered shorts, value may be attached (-c4 or -nc4).
            std::string flags = a.substr(1);
            if (win) {
                // allow -n4 as well as -n 4 (ping.exe usually wants a space; we accept both)
                char f = flags[0];
                std::string rest = flags.size() > 1 ? flags.substr(1) : "";
                std::string v;
                switch (f) {
                    case 't':
                        if (!rest.empty()) {
                            err = "option -t does not take a value";
                            return false;
                        }
                        o.until_stopped = true;
                        break;
                    case 'n':
                        if (!take(i, "-n", rest, v) || !set_count(o, v, err)) return false;
                        break;
                    case 'l':
                        if (!take(i, "-l", rest, v) || !set_size(o, v, err)) return false;
                        break;
                    case 'w':
                        if (!take(i, "-w", rest, v) || !set_timeout_ms(o, v, err)) return false;
                        break;
                    case 'i':
                        if (!take(i, "-i", rest, v)) return false;
                        {
                            // -i is TTL in Windows ping.exe (a whole number). A fractional value such as 0.2 can only
                            // mean an interval, so take it as seconds instead of failing; --interval is the documented way.
                            double dv;
                            long lv;
                            if (!to_long(v, lv) && to_double(v, dv) && dv > 0) {
                                if (!set_interval(o, v, err)) return false;
                                o.interval_from_i = true;
                            } else if (!set_ttl(o, v, err)) {
                                return false;
                            }
                        }
                        break;
                    case 'a':
                        if (!rest.empty()) {
                            err = "option -a does not take a value";
                            return false;
                        }
                        o.resolve_names = true;
                        break;
                    case 'f':
                        if (!rest.empty()) {
                            err = "option -f does not take a value";
                            return false;
                        }
                        o.ping.dont_fragment = true;
                        break;
                    case 'v':
                        if (!take(i, "-v", rest, v) || !set_tos(o, v, err)) return false;
                        break;
                    case '4':
                        if (!rest.empty()) {
                            err = "option -4 does not take a value";
                            return false;
                        }
                        break;
                    case '6':
                        err = ipv6_error();
                        return false;
                    case 'r':
                        err = unsupported(dialect, "-r", "record route");
                        return false;
                    case 's':
                        err = unsupported(dialect, "-s", "timestamp route");
                        return false;
                    case 'j':
                    case 'k':
                        err = unsupported(dialect, std::string("-") + f, "source route");
                        return false;
                    case 'R':
                        err = unsupported(dialect, "-R", "IPv6 reverse route");
                        return false;
                    case 'S':
                        err = unsupported(dialect, "-S", "source address");
                        return false;
                    case 'p':
                        err = unsupported(dialect, "-p", "Hyper-V provider address");
                        return false;
                    case 'c':
                        err = unsupported(dialect, "-c", "compartment") + "; use -n for count";
                        return false;
                    default:
                        err = "unknown option -" + std::string(1, f);
                        return false;
                }
                continue;
            }

            // Unix clustered shorts
            for (size_t k = 0; k < flags.size(); ++k) {
                char f = flags[k];
                std::string rest = flags.substr(k + 1);
                std::string v;
                auto need_val = [&](const char* flag) -> bool {
                    bool ok = take(i, flag, rest, v);
                    rest.clear();
                    k = flags.size();  // rest consumed
                    return ok;
                };
                if (f == 'c' && (lin || mac)) {
                    if (!need_val("-c") || !set_count(o, v, err)) return false;
                } else if (f == 'i' && (lin || mac)) {
                    if (!need_val("-i") || !set_interval(o, v, err)) return false;
                } else if (f == 's' && (lin || mac)) {
                    if (!need_val("-s") || !set_size(o, v, err)) return false;
                } else if (f == 'W' && lin) {
                    if (!need_val("-W") || !set_timeout_sec(o, v, err)) return false;
                } else if (f == 'W' && mac) {
                    if (!need_val("-W") || !set_timeout_ms(o, v, err)) return false;
                } else if (f == 'w' && lin) {
                    if (!need_val("-w") || !set_deadline(o, v, err)) return false;
                } else if (f == 't' && lin) {
                    if (!need_val("-t") || !set_ttl(o, v, err)) return false;
                } else if (f == 't' && mac) {
                    if (!need_val("-t") || !set_deadline(o, v, err)) return false;
                } else if (f == 'm' && mac) {
                    if (!need_val("-m") || !set_ttl(o, v, err)) return false;
                } else if (f == 'q' && (lin || mac)) {
                    o.quiet = true;
                } else if (f == 'D' && lin) {
                    o.timestamps = true;
                } else if (f == 'D' && mac) {
                    o.ping.dont_fragment = true;
                } else if (f == 'O' && lin) {
                    o.outstanding = true;
                } else if (f == 'n' && (lin || mac)) {
                    o.numeric = true;
                } else if (f == 'v' && (lin || mac)) {
                    o.verbose = true;
                } else if (f == 'o' && mac) {
                    o.ping.stop_after_reply = true;
                } else if (f == '4') {
                    // IPv4 is already the default
                } else if (f == '6') {
                    err = ipv6_error();
                    return false;
                } else if (f == 'V' && lin) {
                    o.show_version = true;
                } else if (f == 'h') {
                    o.show_help = true;
                } else if (f == 'f' || f == 'l') {
                    // Flood / preload ask for the fastest possible rate. Treat that as the smallest interval
                    // (0.01 s); the engine's safety limit then raises it to 1 s for public targets (soft, with a notice).
                    o.burst_requested = true;
                    o.ping.interval_s = 0.01;   // flood wins over any slower -i
                } else if (f == 'p') {
                    err = unsupported(dialect, "-p", "pattern");
                    return false;
                } else if (f == 'I') {
                    err = unsupported(dialect, "-I", "interface/source");
                    return false;
                } else if (f == 'S') {
                    err = unsupported(dialect, "-S", lin ? "sndbuf" : "source address");
                    return false;
                } else if (f == 'Q' && lin) {
                    err = unsupported(dialect, "-Q", "TOS");
                    return false;
                } else if (f == 'R' || (f == 'r' && !lin)) {
                    err = unsupported(dialect, std::string("-") + f, "record route / bypass routing");
                    return false;
                } else if (f == 'r' && lin) {
                    err = unsupported(dialect, "-r", "bypass routing");
                    return false;
                } else if (f == 'g' || f == 'G') {
                    err = unsupported(dialect, std::string("-") + f, "source route");
                    return false;
                } else if (f == 'a') {
                    err = unsupported(dialect, "-a", mac ? "audible" : "audible/adaptive");
                    return false;
                } else if (f == 'A' || f == 'b' || f == 'B' || f == 'M' || f == 'U' || f == 'T' || f == 'k' ||
                           f == 'K') {
                    err = unsupported(dialect, std::string("-") + f, "this ping option");
                    return false;
                } else {
                    err = "unknown option -" + std::string(1, f);
                    return false;
                }
                if (rest.empty()) {
                    // ok
                }
            }
            continue;
        }

        if (host.empty()) {
            host = raw;
        } else {
            err = "unexpected argument '" + raw + "'";
            return false;
        }
    }

    if (!host.empty()) o.ping.host = host;

    // Dialect defaults when the user didn't pass the corresponding flag.
    if (!o.size_given) o.ping.size = win ? 32 : 56;
    if (!o.timeout_given) o.ping.timeout_ms = win ? 4000 : 1000;
    if (win) {
        if (o.until_stopped) {
            o.ping.count = 0;
        } else if (!o.count_given) {
            o.ping.count = 4;
        }
    }

    if (o.show_help || o.show_version) return true;
    if (host.empty() && o.analyze_path.empty()) {
        err = "no host given";
        return false;
    }
    return true;
}

namespace {
std::atomic<bool> g_interrupted{false};
PingEngine* g_engine = nullptr;
extern "C" void on_sigint(int) {
    g_interrupted = true;
    if (g_engine) g_engine->request_stop();
}

std::string reverse_name(const std::string& ip) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    if (inet_pton(AF_INET, ip.c_str(), &a.sin_addr) != 1) return {};
    char host[NI_MAXHOST] = {};
    if (getnameinfo(reinterpret_cast<sockaddr*>(&a), sizeof a, host, sizeof host, nullptr, 0, 0) != 0) return {};
    if (!host[0] || host == ip) return {};
    return host;
}

std::string win_time(double ms) {
    if (ms < 1.0) return "time<1ms";
    return "time=" + std::to_string(static_cast<long>(ms + 0.5)) + "ms";
}
}  // namespace

bool ping_is_continuous(const CliOptions& o) {
    if (o.ping.count != 0) return false;          // Windows default 4 / -n N, Linux/macOS -c N
    if (o.ping.stop_after_reply) return false;    // macOS -o: one reply, then stop
    if (o.ping.deadline_s > 0) return false;      // Linux -w / macOS -t: stops after the deadline
    return true;                                  // Windows -t, Linux/macOS with no limit
}

bool cli_dashboard_wanted(const CliOptions& o, bool is_tty, bool vt_ok, const char* term) {
    if (!ping_is_continuous(o)) return false;
    return dashboard_wanted(o.no_dashboard, o.force_dashboard, o.quiet, is_tty, vt_ok, term);
}

int run_cli(int argc, char** argv) {
    console_init();
    std::vector<std::string> args(argv + 1, argv + argc);
    CliOptions o;
    std::string err;
    if (!parse_cli(args, o, err)) {
        std::fprintf(stderr, "superping: %s\n\n%s", err.c_str(), cli_usage().c_str());
        return 2;
    }
    if (o.show_help) {
        std::fputs(cli_usage().c_str(), stdout);
        return 0;
    }
    if (o.show_version) {
        std::printf("SuperPing %s\n%s\n\n%s", VERSION_LABEL, COPYRIGHT, SUPPORT_TEXT);
        return 0;
    }
    const bool tty = isatty(fileno(stdout)) != 0;
    const bool color = o.color == "always" || (o.color == "auto" && tty && g_vt_ok && !std::getenv("NO_COLOR"));
    auto C = [&](const char* code) { return color ? std::string("\x1b[") + code + "m" : std::string(); };
    const PingDialect d = o.dialect;

    if (!o.analyze_path.empty()) {
        CsvReadResult r = read_csv_file(o.analyze_path);
        if (!r.error.empty()) {
            std::fprintf(stderr, "superping: %s\n", r.error.c_str());
            return 1;
        }
        AnalysisOptions ao;
        ao.min_consecutive = o.min_outage;
        Analysis a = analyze(r.samples, ao);
        std::printf("%sSuperPing %s%s\n%s%s%s\n\nAnalyzing %s (%zu samples%s)\n\n", C("1;36").c_str(), VERSION_LABEL,
                    C("0").c_str(), C("90").c_str(), COPYRIGHT, C("0").c_str(), o.analyze_path.c_str(), r.samples.size(),
                    r.skipped_lines ? (", " + std::to_string(r.skipped_lines) + " bad lines skipped").c_str() : "");
        std::fputs(format_report(a, color).c_str(), stdout);
        return 0;
    }

    PingEngine engine;
    CsvWriter log;
    if (o.log_auto || !o.log_path.empty()) {
        o.log_path = resolve_log_path(o.log_auto ? std::string() : o.log_path, LogSource::Cli, ".", now_ms());
    }
    if (!o.log_path.empty() && !log.open(o.log_path, err)) {
        std::fprintf(stderr, "superping: %s\n", err.c_str());
        return 1;
    }
    Stats st;
    LatencyWindow win(90.0);
    const bool dash = cli_dashboard_wanted(o, tty, g_vt_ok, std::getenv("TERM"));
    DashStyle dstyle;
    dstyle.color = color;
#ifdef _WIN32
    dstyle.unicode = !o.ascii;
#else
    dstyle.unicode = !o.ascii && locale_is_utf8(std::getenv("LC_ALL"), std::getenv("LC_CTYPE"), std::getenv("LANG"));
#endif
    std::mutex out_mu;
    std::string fatal;
    const auto t_start = std::chrono::steady_clock::now();

    g_engine = &engine;
    std::signal(SIGINT, on_sigint);
#ifdef SIGTERM
    std::signal(SIGTERM, on_sigint);
#endif
    bool ok = engine.start(
        o.ping,
        [&](const Sample& s) {
            std::lock_guard<std::mutex> lk(out_mu);
            st.add(s);
            log.write(s);
            if (dash) {
                win.add(s);
                return;
            }
            if (o.quiet) return;
            std::string prefix;
            if (o.timestamps) {
                char b[48];
                std::snprintf(b, sizeof b, "[%.6f] ", static_cast<double>(s.t_ms) / 1000.0);
                prefix = b;
            }
            if (s.status == Status::Reply) {
                if (d == PingDialect::Windows) {
                    std::printf("%s%sReply from %s: bytes=%d %s TTL=%d%s\n", prefix.c_str(), C(ansi_status_code(s.status)).c_str(), s.ip.c_str(),
                                s.bytes, win_time(s.rtt_ms).c_str(), s.ttl, C("0").c_str());
                } else {
                    // Linux / macOS: "64 bytes from 8.8.8.8: icmp_seq=1 ttl=117 time=16.2 ms"
                    int wire = s.bytes > 0 ? s.bytes + 8 : o.ping.size + 8;
                    std::printf("%s%s%d bytes from %s: icmp_seq=%ld ttl=%d time=%s ms%s\n", prefix.c_str(), C(ansi_status_code(s.status)).c_str(),
                                wire, s.ip.c_str(), s.seq, s.ttl, fmt_ms(s.rtt_ms).c_str(), C("0").c_str());
                }
            } else if (s.status == Status::Timeout) {
                if (d == PingDialect::Windows) {
                    std::printf("%s%sRequest timed out.%s\n", prefix.c_str(), C(ANSI_BAD).c_str(), C("0").c_str());
                } else if (d == PingDialect::MacOS) {
                    std::printf("%s%sRequest timeout for icmp_seq %ld%s\n", prefix.c_str(), C(ANSI_BAD).c_str(), s.seq,
                                C("0").c_str());
                } else if (o.outstanding || o.verbose) {
                    std::printf("%s%sno answer yet for icmp_seq=%ld%s\n", prefix.c_str(), C(ANSI_BAD).c_str(), s.seq, C("0").c_str());
                }
            } else {
                if (d == PingDialect::Windows) {
                    std::printf("%s%sReply from %s: %s%s\n", prefix.c_str(), C(ANSI_BAD).c_str(), s.ip.empty() ? o.ping.host.c_str() : s.ip.c_str(),
                                s.detail.empty() ? status_name(s.status) : s.detail.c_str(), C("0").c_str());
                } else {
                    std::printf("%s%sFrom %s: icmp_seq=%ld %s%s\n", prefix.c_str(), C(ANSI_BAD).c_str(),
                                s.ip.empty() ? o.ping.host.c_str() : s.ip.c_str(), s.seq,
                                s.detail.empty() ? status_name(s.status) : s.detail.c_str(), C("0").c_str());
                }
            }
            std::fflush(stdout);
        },
        [&](const std::string& e) {
            std::lock_guard<std::mutex> lk(out_mu);
            fatal = e;
        },
        err);
    if (!ok) {
        std::fprintf(stderr, "superping: %s\n", err.c_str());
        return 1;
    }

    {
        std::lock_guard<std::mutex> lk(out_mu);
        const std::string ip = engine.target().ip;
        const std::string& h = o.ping.host;
        std::string shown = h;
        if (o.resolve_names && !o.numeric) {
            std::string rn = reverse_name(ip);
            if (!rn.empty()) shown = rn;
        }
        if (d == PingDialect::Windows) {
            if (shown != ip)
                std::printf("Pinging %s [%s] with %d bytes of data:\n", shown.c_str(), ip.c_str(), o.ping.size);
            else
                std::printf("Pinging %s with %d bytes of data:\n", ip.c_str(), o.ping.size);
        } else if (d == PingDialect::Linux) {
            int wire = o.ping.size + 8 + 20;
            std::printf("PING %s (%s) %d(%d) bytes of data.\n", h.c_str(), ip.c_str(), o.ping.size, wire);
        } else {
            std::printf("PING %s (%s): %d data bytes\n", h.c_str(), ip.c_str(), o.ping.size);
        }
        if (!o.log_path.empty()) std::printf("superping: logging to %s\n", o.log_path.c_str());
        if (o.interval_given && d == PingDialect::Windows)
            std::printf("superping: interval %g s\n", engine.effective_interval_s());
        if (o.interval_from_i)
            std::fprintf(stderr,
                         "superping: -i is TTL in Windows ping; %g is not a whole number, so it is used as the interval in seconds "
                         "(--interval is the documented flag).\n",
                         engine.requested_interval_s());
        if (engine.floor_clamped())
            std::fprintf(stderr, "%s\n", interval_floor_notice(engine.requested_interval_s()).c_str());
        if (engine.rate_clamped())
            std::fprintf(stderr, "%s\n", rate_limit_notice(engine.target().ip, engine.requested_interval_s()).c_str());
        std::printf("\n");
        std::fflush(stdout);
    }
    CursorGuard cursor;
    std::string dash_title;
    std::size_t prev_lines = 0;
    int prev_cols = -1, prev_rows = -1;
    auto redraw = [&]() {
        int cols = 80, rows = 24;
        terminal_size(cols, rows);
        const double elapsed_s =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - t_start).count();
        std::vector<std::string> lines;
        {
            std::lock_guard<std::mutex> lk(out_mu);
            lines = render_dashboard(dash_title, st, win, elapsed_s, now_ms(), cols, rows, dstyle);
        }
        const bool resized = prev_lines > 0 && (cols != prev_cols || rows != prev_rows);
        std::fputs(frame_update(lines, prev_lines, resized).c_str(), stdout);
        std::fflush(stdout);
        prev_lines = lines.size();
        prev_cols = cols;
        prev_rows = rows;
    };
    if (dash) {
        char ivl[32];
        std::snprintf(ivl, sizeof ivl, "%g", engine.effective_interval_s());
        dash_title = std::string("SuperPing ") + VERSION_LABEL + " - " + o.ping.host +
                     (engine.target().ip == o.ping.host ? "" : " (" + engine.target().ip + ")") + " - every " + ivl +
                     " s - Ctrl+C to stop";
        std::fputs(ANSI_HIDE_CURSOR, stdout);
        std::fflush(stdout);
        cursor.active = true;
    }
    auto last_draw = std::chrono::steady_clock::now() - std::chrono::seconds(1);
    while (engine.running()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        if (dash && std::chrono::steady_clock::now() - last_draw >= std::chrono::milliseconds(200)) {
            redraw();
            last_draw = std::chrono::steady_clock::now();
        }
    }
    engine.stop();
    g_engine = nullptr;
    if (dash) {
        redraw();   // final frame stays on screen above the summary
        std::fputs(ANSI_RESET, stdout);
        std::fputs(ANSI_SHOW_CURSOR, stdout);
        std::fflush(stdout);
        cursor.active = false;
    }
    log.close();
    const auto elapsed_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t_start).count();

    if (!fatal.empty()) std::fprintf(stderr, "superping: %s\n", fatal.c_str());
    const std::string& h = o.ping.host;
    if (d == PingDialect::Windows) {
        std::printf("\nPing statistics for %s:\n", h.c_str());
        std::printf("    Packets: Sent = %ld, Received = %ld, Lost = %ld (%.0f%% loss),\n", st.sent, st.received, st.lost(),
                    st.loss_pct());
        if (st.received) {
            auto r = [](double v) { return static_cast<long>(v + 0.5); };
            std::printf("Approximate round trip times in milli-seconds:\n");
            std::printf("    Minimum = %ldms, Maximum = %ldms, Average = %ldms\n", r(st.min_ms), r(st.max_ms), r(st.avg_ms()));
        }
    } else if (d == PingDialect::Linux) {
        std::printf("\n--- %s ping statistics ---\n", h.c_str());
        std::printf("%ld packets transmitted, %ld received, %.0f%% packet loss, time %ldms\n", st.sent, st.received,
                    st.loss_pct(), static_cast<long>(elapsed_ms));
        if (st.received)
            std::printf("rtt min/avg/max/jitter = %s/%s/%s/%s ms\n", fmt_ms(st.min_ms).c_str(), fmt_ms(st.avg_ms()).c_str(),
                        fmt_ms(st.max_ms).c_str(), fmt_ms(st.jitter_ms).c_str());
    } else {
        std::printf("\n--- %s ping statistics ---\n", h.c_str());
        std::printf("%ld packets transmitted, %ld packets received, %.1f%% packet loss\n", st.sent, st.received, st.loss_pct());
        if (st.received)
            std::printf("round-trip min/avg/max/jitter = %s/%s/%s/%s ms\n", fmt_ms(st.min_ms).c_str(), fmt_ms(st.avg_ms()).c_str(),
                        fmt_ms(st.max_ms).c_str(), fmt_ms(st.jitter_ms).c_str());
    }
    if (!o.log_path.empty()) std::printf("superping: log written to %s\n", o.log_path.c_str());
    return st.received ? 0 : 1;
}

}  // namespace sp
