#pragma once

#include <array>
#include <atomic>
#include <cstdint>

namespace osirus {

// Host audio thread -> DSP sample callback. Each bounce owns its pending events.
class MpcOfflineMidi {
public:
    void stop() { generation_.fetch_add(1, std::memory_order_release); }

    bool push(int64_t frame, uint8_t status, uint8_t data1, uint8_t data2)
    {
        const unsigned write = write_.load(std::memory_order_relaxed);
        const unsigned read = read_.load(std::memory_order_acquire);
        if (write - read == events_.size()) return false;
        events_[write % events_.size()] = {frame, generation_.load(std::memory_order_relaxed), status, data1, data2};
        write_.store(write + 1, std::memory_order_release);
        return true;
    }

    template<class Send>
    void dispatch(int64_t frame, Send send)
    {
        unsigned read = read_.load(std::memory_order_relaxed);
        const unsigned write = write_.load(std::memory_order_acquire);
        if (read == write) return;
        const unsigned generation = generation_.load(std::memory_order_acquire);
        do {
            const auto& event = events_[read % events_.size()];
            if (event.generation == generation) {
                if (event.frame > frame) break;
                send(event.frame, event.status, event.data1, event.data2);
            }
            ++read;
        } while (read != write);
        read_.store(read, std::memory_order_release);
    }

private:
    struct Event {
        int64_t frame;
        unsigned generation;
        uint8_t status, data1, data2;
    };
    std::array<Event, 4096> events_;
    std::atomic<unsigned> generation_{0}, read_{0}, write_{0};
};

} // namespace osirus
