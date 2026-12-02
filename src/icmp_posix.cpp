// Linux / macOS / BSD ICMP echo.
#ifndef _WIN32
#include "icmp.hpp"

#include <arpa/inet.h>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <mutex>
#include <netinet/in.h>
#include <netinet/ip.h>
#include <poll.h>
#include <random>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>

namespace sp {

void net_init() {}

namespace {
std::mutex g_mu;
std::string g_backend = "ICMP datagram socket";

std::uint16_t random_id() {
    static std::mt19937 rng{std::random_device{}()};
    std::lock_guard<std::mutex> lk(g_mu);
    return static_cast<std::uint16_t>(rng() & 0xFFFF);
}

struct Fd {
    int fd = -1;
    ~Fd() {
        if (fd >= 0) close(fd);
    }
};
}  // namespace

std::string icmp_backend() {
    std::lock_guard<std::mutex> lk(g_mu);
    return g_backend;
}

EchoResult icmp_echo(const Target& t, const EchoOptions& opt) {
    EchoResult r;
    int payload = opt.payload;
    int timeout_ms = opt.timeout_ms;
    std::uint16_t seq = opt.seq;
    if (payload < 0) payload = 0;
    if (payload > 65500) payload = 65500;

    Fd s;
    bool raw = false;
    s.fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_ICMP);
    if (s.fd < 0) {
        int e1 = errno;
        s.fd = socket(AF_INET, SOCK_RAW, IPPROTO_ICMP);
        if (s.fd < 0) {
            r.status = Status::Error;
            r.fatal = true;
            r.detail = std::string("cannot open ICMP socket (") + std::strerror(e1) +
#ifdef __linux__
                       "); allow unprivileged ping with: sudo sysctl -w net.ipv4.ping_group_range=\"0 2147483647\" "
                       "or run: sudo setcap cap_net_raw+ep superping";
#else
                       "); run with sudo";
#endif
            return r;
        }
        raw = true;
    }
    {
        std::lock_guard<std::mutex> lk(g_mu);
        g_backend = raw ? "raw ICMP socket" : "ICMP datagram socket";
    }
#ifdef IP_RECVTTL
    int on = 1;
    if (!raw) setsockopt(s.fd, IPPROTO_IP, IP_RECVTTL, &on, sizeof on);
#endif
    if (opt.ttl > 0) {
        int ttl = opt.ttl;
        setsockopt(s.fd, IPPROTO_IP, IP_TTL, &ttl, sizeof ttl);
    }
    if (opt.tos >= 0) {
        int tos = opt.tos;
        setsockopt(s.fd, IPPROTO_IP, IP_TOS, &tos, sizeof tos);
    }
    if (opt.dont_fragment) {
#if defined(IP_DONTFRAG)
        int df = 1;
        setsockopt(s.fd, IPPROTO_IP, IP_DONTFRAG, &df, sizeof df);
#elif defined(IP_MTU_DISCOVER) && defined(IP_PMTUDISC_DO)
        int v = IP_PMTUDISC_DO;
        setsockopt(s.fd, IPPROTO_IP, IP_MTU_DISCOVER, &v, sizeof v);
#endif
    }

    const std::uint16_t id = random_id();
#ifdef __linux__
    // Linux datagram ICMP sockets replace the id with the socket's "port" and route replies to us.
    const bool check_id = raw;
#else
    // macOS/BSD datagram ICMP sockets keep our id and may see other processes' replies.
    const bool check_id = true;
#endif
    std::vector<std::uint8_t> pkt(8 + static_cast<size_t>(payload));
    pkt[0] = 8;  // echo request
    pkt[1] = 0;
    pkt[4] = static_cast<std::uint8_t>(id >> 8);
    pkt[5] = static_cast<std::uint8_t>(id & 0xFF);
    pkt[6] = static_cast<std::uint8_t>(seq >> 8);
    pkt[7] = static_cast<std::uint8_t>(seq & 0xFF);
    for (int i = 0; i < payload; ++i) pkt[8 + i] = static_cast<std::uint8_t>('a' + i % 23);
    std::uint16_t ck = inet_checksum(pkt.data(), pkt.size());
    pkt[2] = static_cast<std::uint8_t>(ck >> 8);
    pkt[3] = static_cast<std::uint8_t>(ck & 0xFF);

    sockaddr_in dst{};
    dst.sin_family = AF_INET;
    dst.sin_addr.s_addr = t.addr;

    using clk = std::chrono::steady_clock;
    auto t0 = clk::now();
    auto deadline = t0 + std::chrono::milliseconds(timeout_ms);
    if (sendto(s.fd, pkt.data(), pkt.size(), 0, reinterpret_cast<sockaddr*>(&dst), sizeof dst) < 0) {
        r.status = Status::Error;
        r.detail = std::string("send failed: ") + std::strerror(errno);
        return r;
    }

    std::vector<std::uint8_t> buf(65536);
    for (;;) {
        auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - clk::now()).count();
        if (left <= 0) break;
        pollfd pfd{s.fd, POLLIN, 0};
        int pr = poll(&pfd, 1, static_cast<int>(left));
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (pr == 0) break;

        sockaddr_in from{};
        iovec iov{buf.data(), buf.size()};
        alignas(cmsghdr) char ctrl[256];
        msghdr msg{};
        msg.msg_name = &from;
        msg.msg_namelen = sizeof from;
        msg.msg_iov = &iov;
        msg.msg_iovlen = 1;
        msg.msg_control = ctrl;
        msg.msg_controllen = sizeof ctrl;
        ssize_t n = recvmsg(s.fd, &msg, 0);
        if (n <= 0) continue;
        auto t1 = clk::now();

        const std::uint8_t* icmp = buf.data();
        size_t len = static_cast<size_t>(n);
        int ttl = 0;
        // Raw sockets (and macOS datagram sockets) deliver the IP header too.
        if (len >= 20 && (icmp[0] >> 4) == 4) {
            size_t ihl = static_cast<size_t>(icmp[0] & 0x0F) * 4;
            if (ihl < 20 || len < ihl + 8) continue;
            ttl = icmp[8];
            icmp += ihl;
            len -= ihl;
        }
        if (len < 8) continue;
        for (cmsghdr* c = CMSG_FIRSTHDR(&msg); c; c = CMSG_NXTHDR(&msg, c)) {
#ifdef IP_TTL
            if (c->cmsg_level == IPPROTO_IP && (c->cmsg_type == IP_TTL
#ifdef IP_RECVTTL
                                                || c->cmsg_type == IP_RECVTTL
#endif
                                                )) {
                if (c->cmsg_len >= CMSG_LEN(sizeof(int))) {
                    int v;
                    std::memcpy(&v, CMSG_DATA(c), sizeof v);
                    ttl = v;
                } else if (c->cmsg_len >= CMSG_LEN(1)) {
                    ttl = *CMSG_DATA(c);
                }
            }
#endif
        }
        const int type = icmp[0];
        const std::uint16_t rid = static_cast<std::uint16_t>((icmp[4] << 8) | icmp[5]);
        const std::uint16_t rseq = static_cast<std::uint16_t>((icmp[6] << 8) | icmp[7]);
        if (type == 0) {
            if (rseq != seq || (check_id && rid != id)) continue;
            if (from.sin_addr.s_addr != t.addr) continue;
            r.status = Status::Reply;
            r.rtt_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
            r.ttl = ttl;
            r.bytes = static_cast<int>(len) - 8;
            return r;
        }
        if (type == 3 || type == 11) {
            // Error carries the original IP header + 8 bytes of our echo request.
            if (len < 8 + 20 + 8) continue;
            const std::uint8_t* inner = icmp + 8;
            size_t ihl = static_cast<size_t>(inner[0] & 0x0F) * 4;
            if (len < 8 + ihl + 8) continue;
            const std::uint8_t* orig = inner + ihl;
            std::uint16_t oseq = static_cast<std::uint16_t>((orig[6] << 8) | orig[7]);
            std::uint16_t oid = static_cast<std::uint16_t>((orig[4] << 8) | orig[5]);
            if (oseq != seq || (check_id && oid != id)) continue;
            r.status = Status::Unreachable;
            char a[INET_ADDRSTRLEN] = {};
            inet_ntop(AF_INET, &from.sin_addr, a, sizeof a);
            r.detail = std::string(type == 3 ? "destination unreachable" : "TTL expired") + " (from " + a + ")";
            return r;
        }
    }
    r.status = Status::Timeout;
    return r;
}

}  // namespace sp
#endif  // !_WIN32
