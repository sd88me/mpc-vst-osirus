#include "boot_file_cache.h"

#include <atomic>
#include <future>
#include <iostream>
#include <optional>
#include <stdexcept>

namespace
{
void check(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}
}

int main()
{
    osirus::BootFileCache<int, int> cache;
    std::atomic<int> reads{0};
    int identity = 1;
    const auto identify = [&]() -> std::optional<int> { return identity; };
    const auto cancelled = [] { return false; };
    const auto read = [&]() -> std::optional<int> { ++reads; return identity * 10; };

    std::promise<void> reading, release;
    auto ready = reading.get_future();
    auto gate = release.get_future();
    auto first = std::async(std::launch::async, [&] {
        return cache.load("patch", identify, [&] {
            reading.set_value();
            gate.wait();
            return read();
        }, cancelled);
    });
    ready.wait();
    auto second = std::async(std::launch::async, [&] {
        return cache.load("patch", identify, read, cancelled);
    });
    const auto stopped = cache.load("patch", identify, read, [] { return true; });
    release.set_value();
    auto a = first.get();
    auto b = second.get();
    check(!stopped && a && a == b && *a == 10 && reads == 1, "concurrent or cancelled lookup");

    identity = 2;
    const auto bad = cache.load("patch", identify, [] { return std::optional<int>{}; }, cancelled);
    check(!bad && *a == 10, "failed reload reused or changed the old data");
    const auto changed = cache.load("patch", identify, [&] {
        if (identity == 2) { ++identity; return std::optional<int>(20); }
        return read();
    }, cancelled);
    check(changed && *changed == 30 && *a == 10 && reads == 2, "file changed during decoding");

    a.reset();
    b.reset();
    auto transient = cache.load("other", identify, read, cancelled);
    std::weak_ptr<const int> weak = transient;
    transient.reset();
    check(weak.expired(), "cache retained decoded data after last user");
    transient = cache.load("other", identify, read, cancelled);
    check(transient && reads == 4, "unused entry should be reloaded");

    identity = 4;
    int observations = 0;
    const auto cancelledDuringValidation = cache.load("patch", [&] {
        ++observations;
        return identify();
    }, read, [&] { return observations == 2; });
    check(!cancelledDuringValidation, "cancelled validation returned decoded data");
    const auto retry = cache.load("patch", identify, read, cancelled);
    check(retry && *retry == 40 && reads == 6, "cancelled validation published decoded data");
    std::cout << "OSIRUS_BOOT_FILE_CACHE_TEST_OK\n";
}
