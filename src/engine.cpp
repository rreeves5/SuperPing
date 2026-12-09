#include "engine.hpp"

#include <chrono>
#include <cmath>

#include "timeutil.hpp"

namespace sp {

bool validate_config(PingConfig& c, std::string& err) {
    if (c.host.empty()) {
        err = "enter a host name or IP address";
        return false;
    }
    if (!(c.interval_s > 0) || c.interval_s > 3600) {
        err = "interval must be between 0.01 and 3600 seconds";
        return false;
    }
    if (c.size < 0 || c.size > 65500) {
        err = "packet size must be 0-65500 bytes";
        return false;
    }
    if (c.timeout_ms < 1 || c.timeout_ms > 3600000) {
        err = "timeout must be 1-3600000 ms";
        return false;
    }
    if (c.ttl < 0 || c.ttl > 255) {
        err = "TTL must be 1-255";
        return false;
    }
    if (c.tos < -1 || c.tos > 255) {
        err = "TOS must be 0-255";
        return false;
    }
    if (c.deadline_s < 0) {
        err = "deadline must be >= 0";
        return false;
    }
    if (c.count < 0) c.count = 0;
    return true;
}

PingEngine::~PingEngine() { stop(); }

bool PingEngine::start(const PingConfig& cfg, SampleFn on_sample, DoneFn on_done, std::string& err) {
    stop();
    cfg_ = cfg;
    if (!validate_config(cfg_, err)) return false;
    if (!resolve_target(cfg_.host, target_, err)) return false;
    // Soft safety limit, after DNS resolution: public targets never faster than 1 ping/s. No option bypasses this.
    // The run keeps going at 1 s; callers print rate_limit_notice() as a warning (no error, no refusal to start).
    // Private / loopback / link-local / CGNAT targets keep their interval, sub-second included (floor 0.01 s, with a notice).
    requested_interval_s_ = cfg_.interval_s;
    RateLimitResult rl = apply_rate_limit(cfg_.interval_s, classify_address(target_.ip));
    cfg_.interval_s = rl.interval_s;
    rate_clamped_ = rl.clamped;
    floor_clamped_ = rl.floor_clamped;
    on_sample_ = std::move(on_sample);
    on_done_ = std::move(on_done);
    stop_ = false;
    running_ = true;
    {
        std::lock_guard<std::mutex> lk(mu_);
        done_.clear();
        in_flight_ = 0;
        fatal_.clear();
    }
    thread_ = std::thread([this] { run(); });
    return true;
}

void PingEngine::stop() {
    request_stop();
    if (thread_.joinable()) thread_.join();
    running_ = false;
}

void PingEngine::run() {
    using clk = std::chrono::steady_clock;
    const auto period = std::chrono::duration_cast<clk::duration>(std::chrono::duration<double>(cfg_.interval_s));
    const auto t0 = clk::now();
    const long first = cfg_.first_seq < 1 ? 1 : cfg_.first_seq;
    long next_seq = first;    // next probe to send
    long emit_seq = first;    // next result to hand out
    std::string fatal;

    auto launch = [this](long seq) {
        Sample s;
        s.seq = seq;
        s.t_ms = now_ms();
        s.host = cfg_.host;
        s.ip = target_.ip;
        {
            std::lock_guard<std::mutex> lk(mu_);
            ++in_flight_;
        }
        Target t = target_;
        EchoOptions eo;
        eo.payload = cfg_.size;
        eo.timeout_ms = cfg_.timeout_ms;
        eo.seq = static_cast<std::uint16_t>(s.seq & 0xFFFF);
        eo.ttl = cfg_.ttl;
        eo.tos = cfg_.tos;
        eo.dont_fragment = cfg_.dont_fragment;
        std::thread([this, s, t, eo]() mutable {
            EchoResult r = icmp_echo(t, eo);
            s.status = r.status;
            s.rtt_ms = r.rtt_ms;
            s.ttl = r.ttl;
            s.bytes = r.status == Status::Reply ? r.bytes : 0;
            s.detail = r.detail;
            std::lock_guard<std::mutex> lk(mu_);
            if (r.fatal && fatal_.empty()) fatal_ = r.detail;
            done_[s.seq] = std::move(s);
            --in_flight_;
            cv_.notify_all();
        }).detach();
    };

    for (;;) {
        bool more = !stop_ && (cfg_.count == 0 || next_seq - first < cfg_.count);
        if (more && cfg_.deadline_s > 0 && clk::now() >= t0 + std::chrono::duration_cast<clk::duration>(std::chrono::duration<double>(cfg_.deadline_s)))
            more = false;
        const auto due = t0 + period * (next_seq - first);
        if (more && clk::now() >= due) {
            launch(next_seq++);
            continue;
        }
        // Emit whatever is ready, in order.
        std::unique_lock<std::mutex> lk(mu_);
        while (!done_.empty() && done_.begin()->first == emit_seq) {
            Sample s = std::move(done_.begin()->second);
            done_.erase(done_.begin());
            ++emit_seq;
            lk.unlock();
            if (on_sample_) on_sample_(s);
            if (cfg_.stop_after_reply && s.status == Status::Reply) stop_ = true;
            lk.lock();
        }
        if (fatal.empty() && !fatal_.empty()) fatal = fatal_;   // no ICMP access at all: report once and stop
        if (!fatal.empty()) stop_ = true;
        if (!more && in_flight_ == 0 && done_.empty()) break;
        if (more)
            cv_.wait_until(lk, due);
        else
            cv_.wait_for(lk, std::chrono::milliseconds(50));
    }
    running_ = false;
    if (on_done_) on_done_(fatal);
}

}  // namespace sp
