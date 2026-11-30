#pragma once

#include <algorithm>
#include <array>
#include <cstdio>
#include <mutex>
#include <pthread.h>
#include <sched.h>
#include <vector>

namespace fastcores {

// On a heterogeneous MPC, leave the last fast core to MPC's audio thread.
// Respect the affinity inherited from the host. On a homogeneous CPU, let Linux schedule the threads.
inline std::vector<int> usable()
{
    cpu_set_t allowed;
    if (sched_getaffinity(0, sizeof allowed, &allowed) != 0) return {};

    std::vector<int> fast;
    long best = 0;
    bool mixed = false;
    for (int core = 0; core < CPU_SETSIZE; ++core) {
        char path[96];
        std::snprintf(path, sizeof path, "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", core);
        std::FILE* file = std::fopen(path, "r");
        if (!file) break;
        long freq = 0;
        const bool valid = std::fscanf(file, "%ld", &freq) == 1 && freq > 0;
        std::fclose(file);
        if (!valid) return {};
        if (best && freq != best) mixed = true;
        if (freq > best) {
            best = freq;
            fast.clear();
        }
        if (freq == best) fast.push_back(core);
    }
    if (!mixed) return {};
    if (fast.size() >= 3) fast.pop_back();
    for (auto it = fast.begin(); it != fast.end();) {
        if (CPU_ISSET(*it, &allowed)) ++it;
        else it = fast.erase(it);
    }
    return fast;
}

inline bool pin(pthread_t thread, int core)
{
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(core, &set);
    return pthread_setaffinity_np(thread, sizeof set, &set) == 0;
}

class Placement {
public:
    Placement()
    {
        if (cores.empty()) return;
        cpu_set_t set;
        CPU_ZERO(&set);
        for (int core : cores) CPU_SET(core, &set);
        if (sched_setaffinity(0, sizeof set, &set) != 0) cores.clear();
    }

    Placement(const Placement&) = delete;
    Placement& operator=(const Placement&) = delete;

    ~Placement()
    {
        if (dspCore == -1) return;
        const std::lock_guard<std::mutex> lock(mutex);
        --users[dspCore];
        active.erase(std::find(active.begin(), active.end(), this));
        placeEmulators();
    }

    bool assign(pthread_t dsp)
    {
        if (cores.empty()) return false;
        const std::lock_guard<std::mutex> lock(mutex);
        size_t slot = 0;
        for (size_t index = 1; index < cores.size(); ++index)
            if (users[cores[index]] < users[cores[slot]]) slot = index;
        if (!pin(dsp, cores[slot])) return false;
        active.push_back(this);
        dspCore = cores[slot];
        ++users[dspCore];
        placeEmulators();
        return true;
    }

private:
    static void placeEmulators()
    {
        for (auto* instance : active) {
            int best = -1;
            // Use a spare core when there is one, and prefer the highest allowed
            // core on a tie, since DSP assignments start at the other end.
            for (auto it = instance->cores.rbegin(); it != instance->cores.rend(); ++it) {
                const int core = *it;
                if (core != instance->dspCore && (best < 0 || users[core] < users[best]))
                    best = core;
            }
            if (best >= 0 && best != instance->emulatorCore && pin(instance->emulator, best))
                instance->emulatorCore = best;
        }
    }

    inline static std::mutex mutex;
    inline static std::array<unsigned, CPU_SETSIZE> users{};
    inline static std::vector<Placement*> active;
    std::vector<int> cores = usable();
    const pthread_t emulator = pthread_self();
    int dspCore = -1;
    int emulatorCore = -1;
};

}  // namespace fastcores
