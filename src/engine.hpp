// The ping loop shared by the CLI and the GUI. Sends one probe every `interval` seconds; several probes may be
// in flight at once (e.g. 0.05 s interval with a 1 s timeout), and results are delivered strictly in sequence
// order from the engine's own thread.
#pragma once
#include "rate_limit.hpp"
#include <atomic>
#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "icmp.hpp"
#include "sample.hpp"

namespace sp {

struct PingConfig {
    std::string host = "8.8.8.8";
    double interval_s = 1.0;   // default 1 s; 0.5 / 0.25 / 0.1 / 0.05 for sub-second
    int size = 32;             // payload bytes
    int timeout_ms = 1000;
    long count = 0;            // 0 = until stopped
    long first_seq = 1;        // continue numbering when a session is resumed
    int ttl = 0;               // 0 = OS default
    int tos = -1;              // -1 = unset
    bool dont_fragment = false;
    double deadline_s = 0;     // 0 = no overall deadline (Linux -w / macOS -t)
    bool stop_after_reply = false;  // macOS -o
};

// Validates and clamps; returns false with a message when the config cannot be used.
bool validate_config(PingConfig& c, std::string& err);

// The interval choices offered in the GUI dropdown and documented for the CLI.
inline constexpr double INTERVAL_CHOICES[] = {1.0, 0.5, 0.25, 0.2, 0.1, 0.05, 0.02, 0.01};

class PingEngine {
public:
    using SampleFn = std::function<void(const Sample&)>;
    using DoneFn = std::function<void(const std::string& error)>;   // error empty = normal end

    PingEngine() = default;
    ~PingEngine();
    PingEngine(const PingEngine&) = delete;
    PingEngine& operator=(const PingEngine&) = delete;

    // Starts pinging on a background thread. on_sample / on_done run on that thread.
    bool start(const PingConfig& cfg, SampleFn on_sample, DoneFn on_done, std::string& err);
    void stop();               // asks to stop and waits for in-flight probes (at most one timeout)
    void request_stop() { stop_ = true; cv_.notify_all(); }
    bool running() const { return running_; }
    const Target& target() const { return target_; }
    // Safety rate limit: true when the resolved target is public and the requested interval was below 1 s.
    bool rate_clamped() const { return rate_clamped_; }
    // True when the requested interval was below the 0.01 s floor and was raised to it (callers print interval_floor_notice()).
    bool floor_clamped() const { return floor_clamped_; }
    double requested_interval_s() const { return requested_interval_s_; }
    double effective_interval_s() const { return cfg_.interval_s; }

private:
    void run();

    PingConfig cfg_;
    Target target_;
    bool rate_clamped_ = false;
    bool floor_clamped_ = false;
    double requested_interval_s_ = 1.0;
    SampleFn on_sample_;
    DoneFn on_done_;
    std::thread thread_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> running_{false};

    std::mutex mu_;
    std::condition_variable cv_;
    std::map<long, Sample> done_;  // finished probes waiting to be emitted in order
    int in_flight_ = 0;
    std::string fatal_;            // set by a probe that found no ICMP access
};

}  // namespace sp
