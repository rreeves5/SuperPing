// Windows ICMP echo through IcmpSendEcho (iphlpapi.dll): works for normal users, no admin rights.
#ifdef _WIN32
#include "icmp.hpp"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <icmpapi.h>

#include <chrono>
#include <mutex>
#include <vector>

namespace sp {

void net_init() {
    static std::once_flag once;
    std::call_once(once, [] {
        WSADATA w;
        WSAStartup(MAKEWORD(2, 2), &w);
    });
}

std::string icmp_backend() { return "IcmpSendEcho"; }

EchoResult icmp_echo(const Target& t, const EchoOptions& opt) {
    EchoResult r;
    int payload = opt.payload;
    int timeout_ms = opt.timeout_ms;
    if (payload < 0) payload = 0;
    if (payload > 65500) payload = 65500;
    HANDLE h = IcmpCreateFile();
    if (h == INVALID_HANDLE_VALUE) {
        r.status = Status::Error;
        r.fatal = true;
        r.detail = "IcmpCreateFile failed (" + std::to_string(GetLastError()) + ")";
        return r;
    }
    std::vector<char> data(static_cast<size_t>(payload));
    for (int i = 0; i < payload; ++i) data[static_cast<size_t>(i)] = static_cast<char>('a' + i % 23);
    std::vector<unsigned char> reply(sizeof(ICMP_ECHO_REPLY) + static_cast<size_t>(payload) + 8 + 64);
    IP_OPTION_INFORMATION ipopt{};
    ipopt.Ttl = opt.ttl > 0 ? static_cast<UCHAR>(opt.ttl) : 128;
    if (opt.tos >= 0) ipopt.Tos = static_cast<UCHAR>(opt.tos);
    if (opt.dont_fragment) ipopt.Flags = IP_FLAG_DF;

    auto t0 = std::chrono::steady_clock::now();
    DWORD n = IcmpSendEcho(h, static_cast<IPAddr>(t.addr), payload ? data.data() : nullptr,
                           static_cast<WORD>(payload), &ipopt, reply.data(), static_cast<DWORD>(reply.size()),
                           static_cast<DWORD>(timeout_ms));
    auto t1 = std::chrono::steady_clock::now();
    DWORD err = n ? 0 : GetLastError();
    if (n == 0) {
        auto* e = reinterpret_cast<ICMP_ECHO_REPLY*>(reply.data());
        // On failure the reply status (if filled) is more specific than GetLastError.
        DWORD st = e->Status ? e->Status : err;
        if (st == IP_REQ_TIMED_OUT || err == IP_REQ_TIMED_OUT || err == WAIT_TIMEOUT) {
            r.status = Status::Timeout;
        } else if (st == IP_DEST_NET_UNREACHABLE || st == IP_DEST_HOST_UNREACHABLE ||
                   st == IP_DEST_PROT_UNREACHABLE || st == IP_DEST_PORT_UNREACHABLE ||
                   st == IP_TTL_EXPIRED_TRANSIT) {
            r.status = Status::Unreachable;
            r.detail = st == IP_TTL_EXPIRED_TRANSIT ? "TTL expired" : "destination unreachable";
        } else {
            r.status = Status::Error;
            r.detail = "IcmpSendEcho error " + std::to_string(st);
            if (st == ERROR_ACCESS_DENIED) {
                r.fatal = true;
                r.detail = "no ICMP access (IcmpSendEcho: access denied)";
            }
        }
        IcmpCloseHandle(h);
        return r;
    }
    auto* e = reinterpret_cast<ICMP_ECHO_REPLY*>(reply.data());
    if (e->Status == IP_SUCCESS) {
        r.status = Status::Reply;
        double measured = std::chrono::duration<double, std::milli>(t1 - t0).count();
        // IcmpSendEcho only reports whole milliseconds; our own clock has sub-ms resolution but includes the
        // API overhead. Use the measured value, but never below the kernel's integer figure.
        r.rtt_ms = measured < static_cast<double>(e->RoundTripTime) ? static_cast<double>(e->RoundTripTime) : measured;
        r.ttl = e->Options.Ttl;
        r.bytes = e->DataSize;
    } else if (e->Status == IP_REQ_TIMED_OUT) {
        r.status = Status::Timeout;
    } else {
        r.status = Status::Unreachable;
        r.detail = "ICMP status " + std::to_string(e->Status);
    }
    IcmpCloseHandle(h);
    return r;
}

}  // namespace sp
#endif  // _WIN32
