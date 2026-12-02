#include "cli.hpp"

#include <atomic>
#include <chrono>
#include <thread>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include "analysis.hpp"
#include "csvlog.hpp"
#include "stats.hpp"
#include "timeutil.hpp"
#include "version.hpp"

#ifdef _WIN32
#include <io.h>
#include <windows.h>
#define isatty _isatty
#define fileno _fileno
#else
#include <unistd.h>
#endif

namespace sp {

void console_init() {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (h != INVALID_HANDLE_VALUE && GetConsoleMode(h, &mode)) SetConsoleMode(h, mode | 0x0004 /*VT processing*/);
#endif
}

std::string cli_usage() {
    return std::string("SuperPing ") + VERSION_LABEL + " - " + COPYRIGHT + "\n\n"
           "usage: superping <host> [-i interval] [-s size] [-t timeout] [-c count] [--log file.csv]\n"
           "       superping --analyze file.csv [--min-outage N]\n\n"
           "  -i, --interval SEC   seconds between pings (default 1; 0.5, 0.25, 0.1, 0.05 for sub-second)\n"
           "  -s, --size BYTES     payload size (default 32)\n"
           "  -t, --timeout MS     reply timeout in milliseconds (default 1000)\n"
           "  -c, --count N        stop after N pings (default: until Ctrl+C)\n"
           "  -q, --quiet          print only the summary\n"
           "      --log FILE       append every result to a CSV log\n"
           "      --analyze FILE   heuristic outage analysis of a CSV log (no pinging)\n"
           "      --min-outage N   lost packets in a row that count as an outage (default 2)\n"
           "      --color WHEN     auto | always | never\n"
           "  -V, --version        print the version\n"
           "  -h, --help           this help\n";
}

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
    return e && *e == '\0';
}

bool parse_cli(const std::vector<std::string>& args, CliOptions& o, std::string& err) {
    std::string host;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        auto value = [&](std::string& out) -> bool {
            auto eq = a.find('=');
            if (a.rfind("--", 0) == 0 && eq != std::string::npos) {
                out = a.substr(eq + 1);
                return true;
            }
            if (i + 1 >= args.size()) {
                err = "missing value for " + a;
                return false;
            }
            out = args[++i];
            return true;
        };
        auto is = [&](const char* s, const char* l) {
            return a == s || a == l || (a.rfind(std::string(l) + "=", 0) == 0);
        };
        std::string v;
        if (a == "-h" || a == "--help" || a == "/?") {
            o.show_help = true;
        } else if (a == "-V" || a == "--version") {
            o.show_version = true;
        } else if (a == "-q" || a == "--quiet") {
            o.quiet = true;
        } else if (is("-i", "--interval")) {
            double d;
            if (!value(v)) return false;
            if (!to_double(v, d) || d <= 0) {
                err = "bad interval '" + v + "'";
                return false;
            }
            o.ping.interval_s = d;
            o.interval_given = true;
        } else if (is("-s", "--size")) {
            long n;
            if (!value(v)) return false;
            if (!to_long(v, n) || n < 0 || n > 65500) {
                err = "bad size '" + v + "' (0-65500)";
                return false;
            }
            o.ping.size = static_cast<int>(n);
        } else if (is("-t", "--timeout")) {
            long n;
            if (!value(v)) return false;
            if (!to_long(v, n) || n < 10 || n > 60000) {
                err = "bad timeout '" + v + "' (10-60000 ms)";
                return false;
            }
            o.ping.timeout_ms = static_cast<int>(n);
        } else if (is("-c", "--count")) {
            long n;
            if (!value(v)) return false;
            if (!to_long(v, n) || n < 1) {
                err = "bad count '" + v + "'";
                return false;
            }
            o.ping.count = n;
        } else if (is("-l", "--log")) {
            if (!value(o.log_path)) return false;
        } else if (is("-a", "--analyze")) {
            if (!value(o.analyze_path)) return false;
        } else if (is("-m", "--min-outage")) {
            long n;
            if (!value(v)) return false;
            if (!to_long(v, n) || n < 1) {
                err = "bad --min-outage '" + v + "'";
                return false;
            }
            o.min_outage = static_cast<int>(n);
        } else if (is("--color", "--color")) {
            if (!value(o.color)) return false;
            if (o.color != "auto" && o.color != "always" && o.color != "never") {
                err = "--color must be auto, always or never";
                return false;
            }
        } else if (!a.empty() && a[0] == '-' && a != "-") {
            err = "unknown option " + a;
            return false;
        } else if (host.empty()) {
            host = a;
        } else {
            err = "unexpected argument '" + a + "'";
            return false;
        }
    }
    if (!host.empty()) o.ping.host = host;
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
std::string trim_num(double v) {
    char b[32];
    std::snprintf(b, sizeof b, "%g", v);
    return b;
}
}  // namespace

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
        std::printf("SuperPing %s\n%s\n", VERSION_LABEL, COPYRIGHT);
        return 0;
    }
    const bool color = o.color == "always" || (o.color == "auto" && isatty(fileno(stdout)) && !std::getenv("NO_COLOR"));
    auto C = [&](const char* code) { return color ? std::string("\x1b[") + code + "m" : std::string(); };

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
    if (!o.log_path.empty() && !log.open(o.log_path, err)) {
        std::fprintf(stderr, "superping: %s\n", err.c_str());
        return 1;
    }
    Stats st;
    std::mutex out_mu;
    std::string fatal;

    std::printf("%sSuperPing %s%s\n%s%s%s\n\n", C("1;36").c_str(), VERSION_LABEL, C("0").c_str(), C("90").c_str(), COPYRIGHT,
                C("0").c_str());
    std::fflush(stdout);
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
            if (o.quiet) return;
            std::string t = fmt_time(s.t_ms);
            if (s.status == Status::Reply) {
                std::printf("%s%s%s reply from %s: bytes=%d time=%s ms ttl=%d\n", C("32").c_str(), t.c_str(), C("0").c_str(),
                            s.ip.c_str(), s.bytes, fmt_ms(s.rtt_ms).c_str(), s.ttl);
            } else if (s.status == Status::Timeout) {
                std::printf("%s%s request timed out%s\n", C("31").c_str(), t.c_str(), C("0").c_str());
            } else {
                std::printf("%s%s %s: %s%s\n", C("31").c_str(), t.c_str(), status_name(s.status), s.detail.c_str(), C("0").c_str());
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
        std::printf("Pinging %s%s%s", C("1;36").c_str(), o.ping.host.c_str(), C("0").c_str());
        if (engine.target().ip != o.ping.host) std::printf(" [%s]", engine.target().ip.c_str());
        std::printf(" with %d bytes of data\n", o.ping.size);
        std::printf("%sInterval: %s s%s", C("90").c_str(), trim_num(o.ping.interval_s).c_str(), o.interval_given ? "" : " (default)");
        if (log.is_open()) std::printf("  Logging to %s", o.log_path.c_str());
        std::printf("%s\n", C("0").c_str());
        if (!o.interval_given) std::printf("%sUse -i 0.25 (or 0.1, 0.05) for sub-second intervals%s\n", C("90").c_str(), C("0").c_str());
        std::printf("\n");
        std::fflush(stdout);
    }
    while (engine.running()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    engine.stop();
    g_engine = nullptr;
    log.close();

    if (!fatal.empty()) std::fprintf(stderr, "superping: %s\n", fatal.c_str());
    std::printf("\n%s--- %s ping statistics ---%s\n", C("33").c_str(), o.ping.host.c_str(), C("0").c_str());
    std::printf("%ld packets transmitted, %ld received, ", st.sent, st.received);
    std::printf("%s%ld lost (%.1f%% loss)%s\n", st.lost() ? C("31").c_str() : "", st.lost(), st.loss_pct(), st.lost() ? C("0").c_str() : "");
    if (st.received)
        std::printf("rtt min/avg/max/jitter = %s / %s / %s / %s ms\n", fmt_ms(st.min_ms).c_str(), fmt_ms(st.avg_ms()).c_str(),
                    fmt_ms(st.max_ms).c_str(), fmt_ms(st.jitter_ms).c_str());
    if (!o.log_path.empty()) std::printf("log written to %s\n", o.log_path.c_str());
    return st.received ? 0 : 1;
}

}  // namespace sp
