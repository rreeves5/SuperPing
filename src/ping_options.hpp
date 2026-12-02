// Union of SuperPing CLI ping options (Windows ping.exe, Linux iputils, macOS ping) for the GUI Advanced dialog.
// Maps onto PingConfig the same way the CLI parsers do. Options the engine cannot honour stay in the catalog
// but are marked disabled, with a reason for the tooltip — nothing is silently dropped.
#pragma once
#include <string>
#include <utility>
#include <vector>

#include "cli.hpp"
#include "engine.hpp"

namespace sp {

enum class AdvOptionId {
    UntilStopped,
    Count,
    Deadline,
    StopAfterReply,
    PayloadOverride,   // -1 = use the main window's Packet size control
    DontFragment,
    Ttl,
    Tos,
    ResolveNames,
    Numeric,
    SourceAddress,
    Interface,
    Timestamps,
    Outstanding,
    Verbose,
    Quiet,
    Ipv4,
    Ipv6,
};

inline constexpr AdvOptionId kAdvOptionIds[] = {
    AdvOptionId::UntilStopped, AdvOptionId::Count,       AdvOptionId::Deadline,     AdvOptionId::StopAfterReply,
    AdvOptionId::PayloadOverride, AdvOptionId::DontFragment, AdvOptionId::Ttl,      AdvOptionId::Tos,
    AdvOptionId::ResolveNames, AdvOptionId::Numeric,     AdvOptionId::SourceAddress, AdvOptionId::Interface,
    AdvOptionId::Timestamps,   AdvOptionId::Outstanding, AdvOptionId::Verbose,      AdvOptionId::Quiet,
    AdvOptionId::Ipv4,         AdvOptionId::Ipv6,
};

enum class AdvGroup { CountTiming, Packet, TtlTosDf, Addressing, Output, IpVersion };

struct AdvOptionDesc {
    AdvOptionId id;
    AdvGroup group;
    const char* group_name;     // "Count / timing", ...
    const char* label;
    const char* help;           // longer description
    const char* win_flag;       // native SuperPing CLI flag, or nullptr if this OS's CLI has no equivalent
    const char* linux_flag;
    const char* mac_flag;
};

struct AdvAvailability {
    bool enabled = true;
    const char* reason = nullptr;   // tooltip when disabled
};

// Settings the Advanced dialog edits. Defaults match a GUI session (ping until stopped).
struct AdvancedPingOptions {
    bool until_stopped = true;
    long count = 4;                 // used when until_stopped is false (Windows ping.exe default)
    double deadline_s = 0;          // 0 = none (Linux -w / macOS -t)
    bool stop_after_reply = false;  // macOS -o
    int payload_override = -1;      // -1 = keep the size already on PingConfig / the main window
    bool dont_fragment = false;     // Windows -f / macOS -D
    int ttl = 0;                    // 0 = OS default (Windows -i, Linux -t, macOS -m)
    int tos = -1;                   // -1 = unset (Windows -v)
    bool resolve_names = false;     // Windows -a
    bool numeric = false;           // Linux/macOS -n
    std::string source_address;     // Windows/macOS -S — stored, not applied
    std::string interface_name;     // Linux/macOS -I — stored, not applied
    bool timestamps = false;        // Linux -D
    bool outstanding = false;       // Linux -O — CLI output only
    bool verbose = false;           // Linux/macOS -v — CLI output only
    bool quiet = false;             // Linux/macOS -q — CLI output only
    bool force_ipv4 = true;
    bool force_ipv6 = false;
};

struct DisplayOptions {
    bool resolve_names = false;
    bool numeric = false;
    bool timestamps = false;
};

const AdvOptionDesc& describe_option(AdvOptionId id);
AdvAvailability option_availability(AdvOptionId id, PingDialect engine_os = kNativeDialect);
const char* adv_group_name(AdvGroup g);

// Maps Advanced settings onto cfg the same way the CLI parsers fill PingConfig.
// Leaves host, interval_s, timeout_ms and first_seq alone. Sets size only when payload_override >= 0.
// Disabled options (source, interface, IPv6, quiet, verbose, outstanding) are not applied.
// Returns false with a message when a value is out of range.
bool apply_advanced(const AdvancedPingOptions& a, PingConfig& cfg, std::string& err);

DisplayOptions display_options(const AdvancedPingOptions& a);

// Persistence as plain key/value pairs (the GUI writes them under /advanced/ in wxConfig).
std::vector<std::pair<std::string, std::string>> serialize_advanced(const AdvancedPingOptions& a);
bool parse_advanced_field(AdvancedPingOptions& a, const std::string& key, const std::string& value);

// Whether File > Open CSV / the Open CSV button can launch the log in the system's default program.
bool csv_ready_to_open(const std::string& path, bool file_exists);
const char* csv_not_ready_reason(const std::string& path, bool file_exists);

}  // namespace sp
