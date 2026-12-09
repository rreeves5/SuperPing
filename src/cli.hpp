// The `superping` command line. Short flags match the host OS's native ping(8)/ping.exe;
// SuperPing extras (--log, --analyze, --interval, ...) are long options on every platform.
#pragma once
#include <string>
#include <vector>

#include "engine.hpp"

namespace sp {

enum class PingDialect { Windows, Linux, MacOS };

#if defined(_WIN32)
inline constexpr PingDialect kNativeDialect = PingDialect::Windows;
#elif defined(__APPLE__)
inline constexpr PingDialect kNativeDialect = PingDialect::MacOS;
#else
inline constexpr PingDialect kNativeDialect = PingDialect::Linux;
#endif

const char* dialect_name(PingDialect d);

struct CliOptions {
    PingConfig ping;
    PingDialect dialect = kNativeDialect;
    bool interval_given = false;
    bool interval_from_i = false; // Windows: a fractional -i value (not a valid TTL) was taken as the interval in seconds
    bool burst_requested = false; // Linux/macOS -f flood or -l preload: fastest rate (0.01 s), subject to the safety limit
    bool size_given = false;
    bool timeout_given = false;
    bool count_given = false;
    bool until_stopped = false;   // Windows -t
    std::string log_path;
    bool log_auto = false;        // bare --log: timestamped superping-cli-*.csv in the current directory
    std::string analyze_path;
    int min_outage = 2;
    std::string color = "auto";   // auto | always | never
    bool show_help = false;
    bool show_version = false;
    bool quiet = false;
    bool numeric = false;         // Linux/macOS -n
    bool resolve_names = false;   // Windows -a
    bool timestamps = false;      // Linux -D
    bool outstanding = false;     // Linux -O
    bool verbose = false;
    bool no_dashboard = false;    // --no-dashboard: plain ping lines even on a terminal
    bool force_dashboard = false; // --dashboard: draw the dashboard even when stdout is not a terminal
    bool ascii = false;           // --ascii: dashboard without Unicode block/box characters
};

// Parses argv (without argv[0]). The 3-argument form uses kNativeDialect.
// Tests pass an explicit dialect so all three flag sets are checked on every OS.
bool parse_cli(const std::vector<std::string>& args, CliOptions& o, std::string& err);
bool parse_cli(const std::vector<std::string>& args, CliOptions& o, std::string& err, PingDialect dialect);
// True when the run pings until the user stops it (Ctrl+C): Windows -t; Linux/macOS with no -c count.
// Call after parse_cli(), which applies the dialect defaults (Windows default = 4 echoes -> count 4).
// macOS -o (stop after the first reply) and a Linux -w / macOS -t deadline end the run by themselves, so they are
// not continuous either.
bool ping_is_continuous(const CliOptions& o);

// Live-graph policy for a parsed command line: the dashboard appears only on continuous runs, and only when
// dashboard_wanted() allows it for this terminal. --no-dashboard suppresses it on continuous runs too; on a counted
// or one-shot run --dashboard is ignored (plain ping lines + summary).
bool cli_dashboard_wanted(const CliOptions& o, bool is_tty, bool vt_ok, const char* term);

std::string cli_usage();
std::string cli_usage(PingDialect dialect);
int run_cli(int argc, char** argv);
void console_init();

}  // namespace sp
