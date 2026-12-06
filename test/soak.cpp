// Run the engine at the MPC's audio cadence and measure CPU, note onset and audio delivery.
extern "C" {
#include "engine.h"
}

void osirus_flush_performance_trace(void* instance);

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>
#include <thread>
#include <vector>
#include <unistd.h>

namespace {

using Clock = std::chrono::steady_clock;
constexpr int sampleRate = 44100;
constexpr int frames = 128;
constexpr std::array<int, 6> chord{48, 55, 60, 64, 67, 72};

std::string get(const mpc_engine_t& engine, void* instance, const char* key)
{
    char buf[512]{};
    return engine.get_param(instance, key, buf, sizeof buf) > 0 ? buf : "";
}

double cpuTime(clockid_t clock)
{
    timespec t{};
    clock_gettime(clock, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

struct Instance {
    void* handle = nullptr;
    int presets = 0;
    long firstAudio = -1;
    double sumSquares = 0;
    long clipped = 0;
    long loud = 0;
    int dsp = 0;
    int emu = 0;
    int cpuReadings = 0;
};

void notes(const mpc_engine_t& engine, void* instance, uint8_t status, uint8_t velocity)
{
    for (uint8_t note : chord) {
        const uint8_t message[]{status, note, velocity};
        engine.midi(instance, message, sizeof message);
    }
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: %s <data dir> [minutes] [seconds per patch] [CC7] [velocity] [instances] [patches|held|idle|paused] [block period multiplier]\n", argv[0]);
        return 2;
    }
    const double minutes = argc > 2 ? atof(argv[2]) : 5.0;
    const double patchInterval = argc > 3 ? atof(argv[3]) : 1.0;
    const int cc7 = argc > 4 ? atoi(argv[4]) : -1;
    const int velocity = argc > 5 ? atoi(argv[5]) : 120;
    const int count = argc > 6 ? atoi(argv[6]) : 1;
    const std::string scenario = argc > 7 ? argv[7] : "patches";
    const double blockPace = argc > 8 ? std::strtod(argv[8], nullptr) : 1.0;
    const bool paused = scenario == "paused";
    if (!std::isfinite(minutes) || !std::isfinite(patchInterval) || minutes <= 0 || patchInterval <= 0 ||
        !std::isfinite(blockPace) || blockPace < 1.0 || blockPace > 60.0 ||
        count < 1 || count > 4 || cc7 < -1 || cc7 > 127 || velocity < 1 || velocity > 127 ||
        (scenario != "patches" && scenario != "held" && scenario != "idle" && !paused)) {
        fprintf(stderr, "invalid benchmark arguments\n");
        return 2;
    }

    const auto& engine = *mpc_engine();
    std::vector<Instance> instances(count);
    for (auto& instance : instances) {
        instance.handle = engine.create(argv[1]);
        if (instance.handle) {
            for (int attempt = 0; attempt < 600 && get(engine, instance.handle, "is_loading") == "1"; ++attempt)
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            instance.presets = atoi(get(engine, instance.handle, "preset_count").c_str());
        }
        if (instance.presets <= 0) {
            fprintf(stderr, "engine could not start: %s\n", instance.handle ? get(engine, instance.handle, "loading_status").c_str() : "create failed");
            for (auto& created : instances)
                if (created.handle) engine.destroy(created.handle);
            return 1;
        }
        if (cc7 >= 0) {
            const uint8_t message[]{0xB0, 7, static_cast<uint8_t>(cc7)};
            engine.midi(instance.handle, message, sizeof message);
        }
    }

    printf("READY pid=%ld model=%s scenario=%s instances=%d minutes=%.2f\n",
           static_cast<long>(getpid()), get(engine, instances[0].handle, "rom_name").c_str(), scenario.c_str(), count, minutes);
    fflush(stdout);
    const auto period = std::chrono::duration<double>(blockPace * frames / sampleRate);
    const long warmup = static_cast<long>(2.0 * sampleRate / frames);
    const long total = std::max(1L, static_cast<long>(minutes * 60 * sampleRate / frames));
    const long perPatch = std::max(1L, static_cast<long>(patchInterval * sampleRate / frames));
    const long reportInterval = static_cast<long>(2.0 * sampleRate / frames);
    const long traceInterval = static_cast<long>(0.1 * sampleRate / frames);
    const bool tracing = std::getenv("OSIRUS_PERF_TRACE_DIR") != nullptr ||
        access((std::string(argv[1]) + "/osirus-perf-trace").c_str(), F_OK) == 0;
    const auto start = Clock::now();
    double processStart = 0;
    double hostStart = 0;
    double measuredSeconds = 0;
    int patch = 0;
    int16_t samples[frames * 2];
    std::vector<double> renderTimes;
    renderTimes.reserve(total);

    for (long block = -warmup; block < total; ++block) {
        if (block == 0) {
            for (const auto& instance : instances) get(engine, instance.handle, "prof_reset");
            processStart = cpuTime(CLOCK_PROCESS_CPUTIME_ID);
            hostStart = cpuTime(CLOCK_THREAD_CPUTIME_ID);
            if (paused) {
                const auto pauseStart = Clock::now();
                std::this_thread::sleep_for(period * total);
                measuredSeconds = std::chrono::duration<double>(Clock::now() - pauseStart).count();
                break;
            }
        }
        if (block >= 0 && (scenario == "patches" ? block % perPatch == 0 : scenario == "held" && block == 0)) {
            for (const auto& instance : instances) {
                if (patch != 0) {
                    notes(engine, instance.handle, 0x80, 0);
                    engine.set_param(instance.handle, "preset", std::to_string(patch * 7 % instance.presets).c_str());
                }
                notes(engine, instance.handle, 0x90, velocity);
            }
            ++patch;
        }
        double elapsed = 0;
        for (auto& instance : instances) {
            const auto before = Clock::now();
            engine.render(instance.handle, samples, frames);
            elapsed += std::chrono::duration<double, std::micro>(Clock::now() - before).count();
            if (block < 0) continue;
            for (int f = 0; f < frames; ++f) {
                const int level = std::max(abs(samples[2 * f]), abs(samples[2 * f + 1]));
                if (level > 128 && instance.firstAudio < 0) instance.firstAudio = block * frames + f;
                instance.sumSquares += double(level) * level;
                if (level >= 22900) ++instance.clipped;
                if (level >= 16000) ++instance.loud;
            }
        }
        if (block >= 0) renderTimes.push_back(elapsed);

        if (tracing && block % traceInterval == 0)
            for (const auto& instance : instances) osirus_flush_performance_trace(instance.handle);

        std::this_thread::sleep_until(start + period * (block + warmup + 1));
        if (block >= reportInterval && block % reportInterval == 0) {
            for (auto& instance : instances) {
                int dsp = 0, emu = 0;
                const auto cpu = get(engine, instance.handle, "cpu_profile");
                if (sscanf(cpu.c_str(), "dsp_cpu=%d emu_cpu=%d", &dsp, &emu) == 2) {
                    instance.dsp += dsp;
                    instance.emu += emu;
                    ++instance.cpuReadings;
                }
            }
        }
        if (block == total - 1) measuredSeconds = std::chrono::duration<double>(Clock::now() - start).count() - warmup * period.count();
    }

    const auto hostCpu = 100 * (cpuTime(CLOCK_THREAD_CPUTIME_ID) - hostStart) / measuredSeconds;
    const auto processCpu = 100 * (cpuTime(CLOCK_PROCESS_CPUTIME_ID) - processStart) / measuredSeconds;
    std::sort(renderTimes.begin(), renderTimes.end());
    printf("RESULT process_cpu=%.2f driver_cpu=%.2f", processCpu, hostCpu);
    if (!renderTimes.empty()) {
        printf(" render_p99_us=%.2f render_max_us=%.2f", renderTimes[(renderTimes.size() - 1) * 99 / 100], renderTimes.back());
        const auto deadlineUs = std::chrono::duration<double, std::micro>(period).count();
        const auto missed = renderTimes.end() - std::upper_bound(renderTimes.begin(), renderTimes.end(), deadlineUs);
        printf(" render_deadline_us=%.2f render_deadline_misses=%zu render_blocks=%zu",
               deadlineUs, static_cast<size_t>(missed), renderTimes.size());
    }
    putchar('\n');
    for (size_t index = 0; index < instances.size(); ++index) {
        const auto& instance = instances[index];
        const auto debug = get(engine, instance.handle, "debug_info");
        const auto ui = get(engine, instance.handle, "engine_stats");
        printf("INSTANCE %zu onset_ms=%.2f rms=%.1f clipped_samples=%ld loud_samples=%ld %s | %s",
               index + 1, instance.firstAudio < 0 ? -1.0 : 1000.0 * instance.firstAudio / sampleRate,
               sqrt(instance.sumSquares / (total * frames)), instance.clipped, instance.loud,
               debug.c_str(), ui.c_str());
        if (instance.cpuReadings) {
            printf(" | dsp_cpu=%.1f emu_cpu=%.1f", double(instance.dsp) / instance.cpuReadings,
                   double(instance.emu) / instance.cpuReadings);
        }
        putchar('\n');
    }
    for (const auto& instance : instances) engine.destroy(instance.handle);
    return 0;
}
