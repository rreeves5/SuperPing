#include "ping_options.hpp"

#include <cstdio>
#include <cstdlib>

namespace sp {

namespace {

const AdvOptionDesc kDesc[] = {
    {AdvOptionId::UntilStopped, AdvGroup::CountTiming, "Count / timing", "Until stopped",
     "Keep pinging until you press Stop (Windows -t; the default on Linux and macOS).", "-t", "(default)", "(default)"},
    {AdvOptionId::Count, AdvGroup::CountTiming, "Count / timing", "Count",
     "Stop after this many echo requests (Windows -n, Linux/macOS -c).", "-n count", "-c count", "-c count"},
    {AdvOptionId::Deadline, AdvGroup::CountTiming, "Count / timing", "Deadline (seconds)",
     "Stop after this many seconds, even with no replies (Linux -w, macOS -t). 0 means no deadline.", nullptr, "-w sec",
     "-t sec"},
    {AdvOptionId::StopAfterReply, AdvGroup::CountTiming, "Count / timing", "Stop after first reply",
     "Stop as soon as one echo is answered (macOS -o).", nullptr, nullptr, "-o"},
    {AdvOptionId::PayloadOverride, AdvGroup::Packet, "Packet", "Custom payload size (bytes)",
     "Override the Packet size control on the main window. Leave unset to use that control (Windows -l, Linux/macOS -s).",
     "-l size", "-s size", "-s size"},
    {AdvOptionId::DontFragment, AdvGroup::TtlTosDf, "TTL / TOS / DF", "Don't fragment",
     "Set the IPv4 Don't Fragment flag (Windows -f, macOS -D). The engine can also set this on Linux.", "-f", nullptr, "-D"},
    {AdvOptionId::Ttl, AdvGroup::TtlTosDf, "TTL / TOS / DF", "TTL",
     "IP Time To Live, 1-255. 0 means the OS default (Windows -i, Linux -t, macOS -m).", "-i TTL", "-t TTL", "-m TTL"},
    {AdvOptionId::Tos, AdvGroup::TtlTosDf, "TTL / TOS / DF", "TOS / traffic class",
     "IPv4 Type of Service, 0-255. Unset means the OS default (Windows -v). May have no effect on modern Windows.",
     "-v TOS", nullptr, nullptr},
    {AdvOptionId::ResolveNames, AdvGroup::Addressing, "Addressing / source / interface", "Resolve addresses to hostnames",
     "Reverse-DNS the target address and show the name (Windows -a).", "-a", nullptr, nullptr},
    {AdvOptionId::Numeric, AdvGroup::Addressing, "Addressing / source / interface", "Numeric output only",
     "Do not reverse-DNS addresses (Linux/macOS -n). Wins over Resolve names if both are set.", nullptr, "-n", "-n"},
    {AdvOptionId::SourceAddress, AdvGroup::Addressing, "Addressing / source / interface", "Source address",
     "Bind a source address (Windows -S, macOS -S).", "-S", nullptr, "-S"},
    {AdvOptionId::Interface, AdvGroup::Addressing, "Addressing / source / interface", "Interface",
     "Send through a named network interface (Linux/macOS -I).", nullptr, "-I", "-I"},
    {AdvOptionId::Timestamps, AdvGroup::Output, "Output / timestamps", "Unix timestamps in the ping log",
     "Show a Unix epoch timestamp for each result (Linux -D).", nullptr, "-D", nullptr},
    {AdvOptionId::Outstanding, AdvGroup::Output, "Output / timestamps", "Report outstanding echoes",
     "Print a line for echoes that have not been answered yet (Linux -O).", nullptr, "-O", nullptr},
    {AdvOptionId::Verbose, AdvGroup::Output, "Output / timestamps", "Verbose",
     "Extra per-packet detail (Linux/macOS -v).", nullptr, "-v", "-v"},
    {AdvOptionId::Quiet, AdvGroup::Output, "Output / timestamps", "Quiet",
     "Summary only, no per-packet lines (Linux/macOS -q).", nullptr, "-q", "-q"},
    {AdvOptionId::Ipv4, AdvGroup::IpVersion, "IPv4 / IPv6", "Force IPv4",
     "IPv4 is already the default (Windows/Linux/macOS -4).", "-4", "-4", "-4"},
    {AdvOptionId::Ipv6, AdvGroup::IpVersion, "IPv4 / IPv6", "Force IPv6",
     "Force IPv6 (Windows/Linux/macOS -6). SuperPing is IPv4-only in this version.", "-6", "-6", "-6"},
};

const AdvOptionDesc kUnknown = {AdvOptionId::Count, AdvGroup::CountTiming, "?", "?", "", nullptr, nullptr, nullptr};

bool valid_key(const std::string& k, const char* want) { return k == want; }

}  // namespace

const char* adv_group_name(AdvGroup g) {
    switch (g) {
        case AdvGroup::CountTiming: return "Count / timing";
        case AdvGroup::Packet: return "Packet";
        case AdvGroup::TtlTosDf: return "TTL / TOS / DF";
        case AdvGroup::Addressing: return "Addressing / source / interface";
        case AdvGroup::Output: return "Output / timestamps";
        case AdvGroup::IpVersion: return "IPv4 / IPv6";
    }
    return "?";
}

const AdvOptionDesc& describe_option(AdvOptionId id) {
    for (const AdvOptionDesc& d : kDesc)
        if (d.id == id) return d;
    return kUnknown;
}

AdvAvailability option_availability(AdvOptionId id, PingDialect) {
    // Capability follows the engine, not the current OS's native ping flags: a Linux build still offers
    // Windows TOS / DF / reverse-DNS, and a Windows build still offers a deadline and stop-after-reply.
    switch (id) {
        case AdvOptionId::SourceAddress:
            return {false, "The SuperPing engine cannot bind a source address yet."};
        case AdvOptionId::Interface:
            return {false, "The SuperPing engine cannot bind a network interface yet."};
        case AdvOptionId::Ipv6:
            return {false, "IPv6 is not supported in this version of SuperPing (IPv4 only)."};
        case AdvOptionId::Ipv4:
            return {false, "IPv4 is already the default and cannot be turned off until IPv6 is added."};
        case AdvOptionId::Outstanding:
            return {false, "Outstanding-echo reports are a CLI live-output option. The ping log already records each timeout when the wait ends."};
        case AdvOptionId::Verbose:
            return {false, "Verbose is a CLI output option. The GUI already shows every result in the ping log."};
        case AdvOptionId::Quiet:
            return {false, "Quiet is a CLI option (summary only). The GUI always shows the live graph, stats and ping log."};
        default:
            return {true, nullptr};
    }
}

bool apply_advanced(const AdvancedPingOptions& a, PingConfig& cfg, std::string& err) {
    PingConfig next = cfg;
    if (a.until_stopped) {
        next.count = 0;
    } else {
        if (a.count < 1) {
            err = "count must be at least 1, or turn on Until stopped";
            return false;
        }
        next.count = a.count;
    }
    if (a.deadline_s < 0) {
        err = "deadline must be >= 0";
        return false;
    }
    next.deadline_s = a.deadline_s;
    next.stop_after_reply = a.stop_after_reply;
    next.dont_fragment = a.dont_fragment;
    if (a.ttl < 0 || a.ttl > 255) {
        err = "TTL must be 0-255 (0 = OS default)";
        return false;
    }
    next.ttl = a.ttl;
    if (a.tos < -1 || a.tos > 255) {
        err = "TOS must be 0-255, or unset";
        return false;
    }
    next.tos = a.tos;
    if (a.payload_override >= 0) {
        next.size = a.payload_override;
    }
    // source_address, interface_name, force_ipv6, quiet, verbose, outstanding: not applied.
    if (!validate_config(next, err)) return false;
    cfg.count = next.count;
    cfg.deadline_s = next.deadline_s;
    cfg.stop_after_reply = next.stop_after_reply;
    cfg.dont_fragment = next.dont_fragment;
    cfg.ttl = next.ttl;
    cfg.tos = next.tos;
    cfg.size = next.size;
    return true;
}

DisplayOptions display_options(const AdvancedPingOptions& a) {
    DisplayOptions d;
    d.numeric = a.numeric;
    d.resolve_names = a.resolve_names && !a.numeric;
    d.timestamps = a.timestamps;
    return d;
}

std::vector<std::pair<std::string, std::string>> serialize_advanced(const AdvancedPingOptions& a) {
    auto b = [](bool v) -> std::string { return v ? "1" : "0"; };
    char deadline[32];
    std::snprintf(deadline, sizeof deadline, "%.6g", a.deadline_s);
    return {
        {"until_stopped", b(a.until_stopped)},
        {"count", std::to_string(a.count)},
        {"deadline_s", deadline},
        {"stop_after_reply", b(a.stop_after_reply)},
        {"payload_override", std::to_string(a.payload_override)},
        {"dont_fragment", b(a.dont_fragment)},
        {"ttl", std::to_string(a.ttl)},
        {"tos", std::to_string(a.tos)},
        {"resolve_names", b(a.resolve_names)},
        {"numeric", b(a.numeric)},
        {"source_address", a.source_address},
        {"interface", a.interface_name},
        {"timestamps", b(a.timestamps)},
        {"outstanding", b(a.outstanding)},
        {"verbose", b(a.verbose)},
        {"quiet", b(a.quiet)},
        {"force_ipv4", b(a.force_ipv4)},
        {"force_ipv6", b(a.force_ipv6)},
    };
}

bool parse_advanced_field(AdvancedPingOptions& a, const std::string& key, const std::string& value) {
    auto as_bool = [&](bool& dest) {
        dest = (value == "1" || value == "true" || value == "yes");
        return true;
    };
    auto as_long = [&](long& dest) {
        char* e = nullptr;
        long n = std::strtol(value.c_str(), &e, 10);
        if (!e || *e != '\0') return false;
        dest = n;
        return true;
    };
    auto as_int = [&](int& dest) {
        long n;
        if (!as_long(n)) return false;
        dest = static_cast<int>(n);
        return true;
    };
    auto as_double = [&](double& dest) {
        char* e = nullptr;
        dest = std::strtod(value.c_str(), &e);
        return e && *e == '\0';
    };
    if (valid_key(key, "until_stopped")) return as_bool(a.until_stopped);
    if (valid_key(key, "count")) return as_long(a.count);
    if (valid_key(key, "deadline_s")) return as_double(a.deadline_s);
    if (valid_key(key, "stop_after_reply")) return as_bool(a.stop_after_reply);
    if (valid_key(key, "payload_override")) return as_int(a.payload_override);
    if (valid_key(key, "dont_fragment")) return as_bool(a.dont_fragment);
    if (valid_key(key, "ttl")) return as_int(a.ttl);
    if (valid_key(key, "tos")) return as_int(a.tos);
    if (valid_key(key, "resolve_names")) return as_bool(a.resolve_names);
    if (valid_key(key, "numeric")) return as_bool(a.numeric);
    if (valid_key(key, "source_address")) {
        a.source_address = value;
        return true;
    }
    if (valid_key(key, "interface")) {
        a.interface_name = value;
        return true;
    }
    if (valid_key(key, "timestamps")) return as_bool(a.timestamps);
    if (valid_key(key, "outstanding")) return as_bool(a.outstanding);
    if (valid_key(key, "verbose")) return as_bool(a.verbose);
    if (valid_key(key, "quiet")) return as_bool(a.quiet);
    if (valid_key(key, "force_ipv4")) return as_bool(a.force_ipv4);
    if (valid_key(key, "force_ipv6")) return as_bool(a.force_ipv6);
    return false;
}

bool csv_ready_to_open(const std::string& path, bool file_exists) { return !path.empty() && file_exists; }

const char* csv_not_ready_reason(const std::string& path, bool file_exists) {
    if (path.empty()) return "Choose a log file first.";
    if (!file_exists) return "No CSV log has been written at this path yet.";
    return "";
}

}  // namespace sp
