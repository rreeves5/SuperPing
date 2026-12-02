// The `superping` command line.
#pragma once
#include <string>
#include <vector>

#include "engine.hpp"

namespace sp {

struct CliOptions {
    PingConfig ping;
    bool interval_given = false;
    std::string log_path;
    std::string analyze_path;
    int min_outage = 2;
    std::string color = "auto";   // auto | always | never
    bool show_help = false;
    bool show_version = false;
    bool quiet = false;           // summary only
};

// Parses argv (without argv[0]). Returns false with `err` set on bad usage.
bool parse_cli(const std::vector<std::string>& args, CliOptions& o, std::string& err);
std::string cli_usage();
int run_cli(int argc, char** argv);
void console_init();

}  // namespace sp
