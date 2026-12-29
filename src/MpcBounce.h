#pragma once
#include <atomic>
#include <cstdint>

// MPC can restart a VST for an Arrange bounce without setting the offline level.
// The One G2 brackets Arrange renders with stop / set block size / start.
// This also happens when a live graph is rebuilt, so qualify its initial cadence.
class MpcBounce
{
    enum Phase { idle, armed, qualifying, automaticProbe, rendering };
    std::atomic<Phase> phase_{idle};
    std::atomic<int64_t> expiresMs_{0};
    // VST audio lifecycle and process callbacks are serialized for this instance.
    bool stopped_ = false, reconfigured_ = false;
    int64_t previousStart_ = 0, previousEnd_ = 0, periodNs_ = 0;
    unsigned fast_ = 0, paced_ = 0;
public:
    void arm(int64_t nowMs)
    {
        expiresMs_.store(nowMs + 120000);
        phase_.store(armed);
    }
    void cancel() { phase_.store(idle); }
    bool isArmed() const { const auto p = phase_.load(); return p == armed || p == qualifying || p == rendering; }
    void expire(int64_t nowMs)
    {
        auto phase = phase_.load();
        if ((phase == armed || phase == qualifying) && nowMs >= expiresMs_.load())
            phase_.compare_exchange_strong(phase, idle);
    }
    void setBlockSize() { reconfigured_ = stopped_; }
    void start()
    {
        previousStart_ = previousEnd_ = periodNs_ = 0;
        fast_ = paced_ = 0;
        auto expected = armed;
        if (!phase_.compare_exchange_strong(expected, qualifying) && reconfigured_) {
            expected = idle;
            phase_.compare_exchange_strong(expected, automaticProbe);
        }
        stopped_ = reconfigured_ = false;
    }
    void stop()
    {
        stopped_ = true;
        reconfigured_ = false;
        auto phase = phase_.load();
        if (phase >= qualifying)
            phase_.compare_exchange_strong(phase, phase == qualifying ? armed : idle);
    }
    bool observing() const { return phase_.load(std::memory_order_relaxed) >= qualifying; }
    bool begin(int64_t nowNs, int64_t nextPeriodNs)
    {
        auto phase = phase_.load();
        // The MPC can pause between preroll and the first musical block. A
        // confirmed render ends with the host's processing lifecycle, not a gap.
        if (phase == rendering) return true;
        const bool checkStarts = phase == automaticProbe;
        const int64_t gap = nowNs - (checkStarts ? previousStart_ : previousEnd_);
        const bool fast = previousEnd_ && gap >= 0 && gap < periodNs_ / 2;
        previousStart_ = nowNs;
        periodNs_ = nextPeriodNs;
        if (!fast) {
            fast_ = 0;
            if (++paced_ >= 8 && phase == automaticProbe)
                phase_.compare_exchange_strong(phase, idle);
            return false;
        }
        paced_ = 0;
        if (fast_ < 3) ++fast_;
        if (fast_ < 3) return false;
        if (phase == qualifying || phase == automaticProbe)
            phase_.compare_exchange_strong(phase, rendering);
        return phase_.load() == rendering;
    }
    void end(int64_t nowNs) { previousEnd_ = nowNs; }
};
