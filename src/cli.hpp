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
    bool size_given = false;
    bool timeout_given = false;
    bool count_given = false;
    bool until_stopped = false;   // Windows -t
    std::string log_path;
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
std::string cli_usage();
std::string cli_usage(PingDialect dialect);
int run_cli(int argc, char** argv);
void console_init();

}  // namespace sp
