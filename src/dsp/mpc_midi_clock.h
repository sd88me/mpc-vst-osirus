#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

#include "synthLib/midiTypes.h"

namespace osirus {

// Host audio thread to the DSP audio callback. Timestamps are in native DSP samples.
class MpcMidiClock {
public:
    struct Event {
        int64_t frame;
        uint32_t generation;
        uint8_t status;
        uint16_t songPosition;
    };

    void schedule(uint32_t generation, double frame, double frames, double sampleRate,
                  double ppq, double bpm, bool playing)
    {
        using namespace synthLib;
        if (generation != hostGeneration_) {
            hostGeneration_ = generation;
            playing_ = false;
        }

        const bool active = playing && ppq >= 0.0 && ppq < 1.0e9 && bpm >= 1.0 && bpm <= 1000.0;
        if (!active && !playing_) return;

        const unsigned start = write_.load(std::memory_order_relaxed);
        unsigned write = start;
        const unsigned read = read_.load(std::memory_order_acquire);
        auto enqueue = [&](double offset, uint8_t status, uint16_t songPosition = 0) {
            if (write - read == events_.size()) return false;
            events_[write++ % events_.size()] = {std::llround(frame + offset), generation, status, songPosition};
            return true;
        };

        if (!active) {
            if (!enqueue(0, M_STOP)) return;
        } else {
            constexpr double ticksPerQuarter = 24.0;
            constexpr double ticksPerSongPosition = 6.0;
            const double ticksPerSample = bpm * ticksPerQuarter / (60.0 * sampleRate);
            const double blockStart = ppq * ticksPerQuarter;
            const double blockEnd = blockStart + frames * ticksPerSample;
            const double tolerance = std::max(ticksPerSample, lastTicksPerSample_) * 4;
            const bool restart = !playing_ || std::abs(blockStart - expectedTick_) > tolerance;
            double tick = nextTick_;
            if (restart) {
                if (playing_ && !enqueue(0, M_STOP)) return;
                tick = std::ceil(blockStart - 1.0e-7);
                // MIDI Song Position measures six clocks. Start at the beginning,
                // or send the coarse position followed by Continue on a seek.
                const auto position = static_cast<uint64_t>(std::floor((blockStart + 1.0e-7) / ticksPerSongPosition));
                if (position == 0 || position > 0x3fff) {
                    if (!enqueue(0, M_START)) return;
                } else {
                    if (!enqueue(0, M_SONGPOSITION, static_cast<uint16_t>(position)) || !enqueue(0, M_CONTINUE)) return;
                }
            }
            // Exclude the block's right edge. The next call owns that tick.
            for (; tick < blockEnd - 1.0e-7; ++tick) {
                const double offset = std::max(0.0, (tick - blockStart) / ticksPerSample);
                if (!enqueue(offset, M_TIMINGCLOCK)) return;
            }
            nextTick_ = tick;
            expectedTick_ = blockEnd;
            lastTicksPerSample_ = ticksPerSample;
        }

        playing_ = active;
        if (write != start) write_.store(write, std::memory_order_release);
    }

    bool followsHost(uint32_t generation) const { return playing_ && hostGeneration_ == generation; }

    template<class Send>
    void dispatch(uint32_t generation, int64_t frame, Send send)
    {
        unsigned read = read_.load(std::memory_order_relaxed);
        const unsigned write = write_.load(std::memory_order_acquire);
        const unsigned start = read;
        while (read != write) {
            const auto& event = events_[read % events_.size()];
            if (event.generation == generation) {
                if (event.frame > frame) break;
                send(event);
            } else if (static_cast<int32_t>(event.generation - generation) > 0) {
                // The consumer may have sampled the transport generation just
                // before the host published the first events of a new take.
                break;
            }
            ++read;
        }
        if (read != start) read_.store(read, std::memory_order_release);
    }

private:
    std::array<Event, 256> events_;
    std::atomic<unsigned> read_{0};
    std::atomic<unsigned> write_{0};
    uint32_t hostGeneration_ = 0;
    bool playing_ = false;
    double expectedTick_ = 0.0;
    double nextTick_ = 0.0;
    double lastTicksPerSample_ = 0.0;
};

} // namespace osirus
