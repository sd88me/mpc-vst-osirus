#pragma once

#include <chrono>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>

namespace osirus
{
// The cache holds only weak references. A running engine owns its decoded data,
// along with the entry that coordinates concurrent readers of the same path.
template <typename Data, typename Identity>
class BootFileCache
{
    struct Entry;
    struct Value
    {
        Identity identity;
        Data data;
        std::shared_ptr<Entry> entry;
    };
    struct Entry
    {
        std::timed_mutex mutex;
        std::weak_ptr<const Value> last;
    };

public:
    template <typename Identify, typename Read, typename Cancelled>
    std::shared_ptr<const Data> load(const std::string& path, Identify identify, Read read, Cancelled cancelled)
    {
        std::shared_ptr<Entry> entry;
        {
            const std::lock_guard lock(mutex_);
            for (auto it = entries_.begin(); it != entries_.end();)
            {
                if (it->second.expired()) it = entries_.erase(it);
                else ++it;
            }
            auto& slot = entries_[path];
            entry = slot.lock();
            if (!entry)
            {
                entry = std::make_shared<Entry>();
                slot = entry;
            }
        }

        std::unique_lock lock(entry->mutex, std::defer_lock);
        while (!cancelled() && !lock.owns_lock())
            lock.try_lock_for(std::chrono::milliseconds(20));
        if (cancelled()) return {};

        // A file can be replaced while decoding. Retry once with a fresh
        // identity and publish only data read from a stable set of inputs.
        for (int attempt = 0; attempt < 2; ++attempt)
        {
            auto identity = identify();
            if (!identity || cancelled()) return {};
            if (auto cached = entry->last.lock(); cached && cached->identity == *identity)
                return {cached, &cached->data};

            auto data = read();
            if (cancelled()) return {};
            const auto observed = identify();
            if (cancelled()) return {};
            if (!(observed == identity)) continue;
            if (!data) return {};
            auto loaded = std::make_shared<const Value>(Value{std::move(*identity), std::move(*data), entry});
            entry->last = loaded;
            return {loaded, &loaded->data};
        }
        return {};
    }

    void clear()
    {
        const std::lock_guard lock(mutex_);
        decltype(entries_){}.swap(entries_);
    }

private:
    std::mutex mutex_;
    std::unordered_map<std::string, std::weak_ptr<Entry>> entries_;
};
}
