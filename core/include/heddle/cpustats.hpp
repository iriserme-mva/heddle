#pragma once
// 0.1.26: embedded CPU work-interval stats.
//
// User ask (2026-12-10): "embed logging of CPU usage for each module and
// tool" -- after the "pointless heavy loops?" audit, the honest answer is
// data, not opinion.
//
// WHY INTERVALS AND NOT THREAD/PROCESS TOTALS: HeddleControl and
// HeddleRack run inside the DAW's process and SHARE its message thread --
// a thread/process total would attribute Ableton's own CPU to us. A named
// work section measures only the time OUR code spends inside it. The host
// is standalone, so it additionally reports process totals
// (GetProcessTimes / CLOCK_PROCESS_CPUTIME_ID family).
//
// Cost per measured section: two steady_clock reads + two relaxed atomic
// RMWs (~50 ns) -- negligible at any cadence we run (200 Hz OSC pump,
// per-audio-block DSP, 1-4 Hz UI ticks). Counters are monotone sums;
// take() exchanges to zero, so the periodic logger gets exact deltas
// since the last flush with no lock and no lost updates across threads
// (the audio thread adds, the message thread logs).
//
// Usage:
//   { heddle::CpScope _cp(slot); ...work...; }
// Env knobs (read by each module's flush): HEDDLE_CPULOG=0 disables;
// HEDDLE_CPULOG_SEC=<1..3600> sets the flush interval (default 10).
#include <atomic>
#include <chrono>
#include <cstdint>

namespace heddle {

using CpClock = std::chrono::steady_clock;

struct CpSlot {
    std::atomic<std::int64_t> ns{0};
    std::atomic<std::uint32_t> n{0};

    void addNs(std::int64_t d) noexcept {
        ns.fetch_add(d, std::memory_order_relaxed);
        n.fetch_add(1, std::memory_order_relaxed);
    }
    // Take the accumulated delta since the last call (swap in zero).
    void take(std::int64_t& outNs, std::uint32_t& outN) noexcept {
        outNs = ns.exchange(0, std::memory_order_relaxed);
        outN = n.exchange(0, std::memory_order_relaxed);
    }
};

class CpScope {
public:
    explicit CpScope(CpSlot& s) noexcept : s_(s), t0_(CpClock::now()) {}
    ~CpScope() {
        s_.addNs(std::chrono::duration_cast<std::chrono::nanoseconds>(
                         CpClock::now() - t0_)
                     .count());
    }
    CpScope(const CpScope&) = delete;
    CpScope& operator=(const CpScope&) = delete;

private:
    CpSlot& s_;
    CpClock::time_point t0_;
};

// ms of work per wall-second; pct = fraction of one core (ms/s / 10).
inline double cpMsPerSec(std::int64_t ns, double wallSec) noexcept {
    return wallSec > 0.0 ? (static_cast<double>(ns) / 1e6) / wallSec : 0.0;
}

}  // namespace heddle
