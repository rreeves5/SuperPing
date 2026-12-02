#include "icmp.hpp"

#include <cstring>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

namespace sp {

std::uint16_t inet_checksum(const void* data, std::size_t len) {
    const auto* p = static_cast<const std::uint8_t*>(data);
    std::uint32_t sum = 0;
    while (len > 1) {
        sum += static_cast<std::uint32_t>((p[0] << 8) | p[1]);
        p += 2;
        len -= 2;
    }
    if (len) sum += static_cast<std::uint32_t>(p[0] << 8);
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    std::uint16_t r = static_cast<std::uint16_t>(~sum & 0xFFFF);
    // return in network byte order layout (big-endian value written high byte first by caller)
    return r;
}

bool resolve_target(const std::string& host, Target& out, std::string& err) {
    net_init();
    out = Target{};
    out.host = host;
    if (host.empty()) {
        err = "no host given";
        return false;
    }
    in_addr a{};
    if (inet_pton(AF_INET, host.c_str(), &a) == 1) {
        out.addr = a.s_addr;
        out.ip = host;
        return true;
    }
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    addrinfo* res = nullptr;
    int rc = getaddrinfo(host.c_str(), nullptr, &hints, &res);
    if (rc != 0 || !res) {
        err = "cannot resolve '" + host + "'";
        return false;
    }
    auto* sin = reinterpret_cast<sockaddr_in*>(res->ai_addr);
    out.addr = sin->sin_addr.s_addr;
    char buf[INET_ADDRSTRLEN] = {};
    inet_ntop(AF_INET, &sin->sin_addr, buf, sizeof buf);
    out.ip = buf;
    freeaddrinfo(res);
    return true;
}

std::string reverse_dns_ipv4(const std::string& ip) {
    net_init();
    sockaddr_in a{};
    a.sin_family = AF_INET;
    if (inet_pton(AF_INET, ip.c_str(), &a.sin_addr) != 1) return {};
    char host[NI_MAXHOST] = {};
    if (getnameinfo(reinterpret_cast<sockaddr*>(&a), sizeof a, host, sizeof host, nullptr, 0, 0) != 0) return {};
    if (!host[0] || host == ip) return {};
    return host;
}

}  // namespace sp
