#pragma once

#include <array>
#include <atomic>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace osirus {

class PerformanceTrace {
public:
    enum EventType { Callback, Render, Produce, Preset };
    struct Event {
        int64_t timeUs;
        EventType type;
        int a;
        int b;
        int c;
        int d = 0;
    };

    static std::unique_ptr<PerformanceTrace> open(const char* dataDir)
    {
        const char* configured = std::getenv("OSIRUS_PERF_TRACE_DIR");
        const auto dir = configured && *configured ? std::string(configured) : std::string(dataDir) + "/osirus-perf-trace";
        struct stat info{};
        if (stat(dir.c_str(), &info) != 0 || !S_ISDIR(info.st_mode)) return {};

        auto trace = std::make_unique<PerformanceTrace>();
        auto path = dir + "/osirus-perf-" + std::to_string(getpid()) + "-XXXXXX";
        const int fd = mkstemp(path.data());
        if (fd < 0) return {};
        trace->file_ = fdopen(fd, "w");
        if (!trace->file_) {
            close(fd);
            unlink(path.c_str());
            return {};
        }
        std::fputs("time_us,event,a,b,c,d\n", trace->file_);
        return trace;
    }

    ~PerformanceTrace()
    {
        if (!file_) return;
        flush();
        std::fprintf(file_, "0,omitted,%u,%u,%u,0\n", audio_.dropped(), emulator_.dropped(), capped_);
        std::fclose(file_);
    }

    void audio(Event e) { audio_.push(e); }
    void emulator(Event e) { emulator_.push(e); }

    // Called by the control worker and, after both producers have stopped, at teardown.
    void flush()
    {
        const bool audio = audio_.drain([this](const Event& e) { write(e); });
        const bool emulator = emulator_.drain([this](const Event& e) { write(e); });
        if (audio || emulator) std::fflush(file_);
    }

private:
    // A single producer owns each write index. The consumer publishes its read
    // index only after consuming the batch, so a full queue drops new records.
    class Queue {
    public:
        void push(Event e)
        {
            const auto next = write_.load(std::memory_order_relaxed);
            if (next - read_.load(std::memory_order_acquire) == capacity) {
                dropped_.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            events_[next % capacity] = e;
            write_.store(next + 1, std::memory_order_release);
        }

        template<class Consumer> bool drain(Consumer consume)
        {
            const auto first = read_.load(std::memory_order_relaxed);
            const auto end = write_.load(std::memory_order_acquire);
            for (auto index = first; index != end; ++index)
                consume(events_[index % capacity]);
            read_.store(end, std::memory_order_release);
            return first != end;
        }

        unsigned dropped() const { return dropped_.load(std::memory_order_relaxed); }

    private:
        static constexpr unsigned capacity = 1024;
        std::array<Event, capacity> events_;
        std::atomic<unsigned> write_{0};
        std::atomic<unsigned> read_{0};
        std::atomic<unsigned> dropped_{0};
    };

    void write(const Event& e)
    {
        if (rows_ == 1000000) {
            ++capped_;
            return;
        }
        constexpr const char* names[]{"callback", "render", "produce", "preset"};
        std::fprintf(file_, "%" PRId64 ",%s,%d,%d,%d,%d\n", e.timeUs, names[e.type], e.a, e.b, e.c, e.d);
        ++rows_;
    }

    Queue audio_;
    Queue emulator_;
    FILE* file_ = nullptr;
    unsigned rows_ = 0;
    unsigned capped_ = 0;
};

} // namespace osirus
