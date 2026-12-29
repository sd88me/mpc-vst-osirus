// Offline host test for the native front end (src/OsirusPlugin.cpp) with the real engine and your ROM, under ASan/UBSan (tests/run.sh).
// A fake VST2 host drives it in real time (the emulator thread fills its ring at its own pace): identity and frozen order, sound, value /
// option / momentary params, the parameter-0 nudge, the bank pager, favourites as programs with the naming keyboard, RANDOM, INIT, a state
// round trip into a second instance, a 0.2.11 project chunk (tests/data/legacy-0.2.11.chunk, made by the released build itself) handed over
// before the boot, a bad chunk, and a 48 kHz host. Prints OK at the end, or the failed checks and exits 1.
#include "mpc_vst2_abi.h"
#include "params_gen.h"
#include "MpcBounce.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <pthread.h>
#include <sys/stat.h>
#include <string>
#include <thread>
#include <vector>

extern "C" AEffect* VSTPluginMain(audioMasterCallback);
extern "C" void os_dbg_tick(AEffect*);
extern "C" int os_dbg_ready(AEffect*);
extern "C" void os_dbg_bounce_time(AEffect*, int64_t);
extern "C" bool os_dbg_offline(AEffect*);
extern "C" int os_dbg_engine(AEffect*, const char*, char*, int);
extern "C" void os_dbg_engine_set(AEffect*, const char*, const char*);

static std::atomic<int> g_automate[kNumParams];
static std::atomic<int> g_updateDisplay{0};
static int g_fail = 0;
static double g_blockPace = 1.0;

static double g_bpm = 0, g_samples = 0, g_rate = 44100;   // fake transport, playing when g_bpm > 0
static VstIntPtr g_process_level = 2;     // realtime unless the host is rendering offline
static VstTimeInfo g_ti;
static VstIntPtr host(AEffect*, VstInt32 op, VstInt32 idx, VstIntPtr, void*, float)
{
    if (op == audioMasterGetCurrentProcessLevel) return g_process_level;
    if (op == audioMasterGetTime && g_bpm > 0)
    {
        g_ti = VstTimeInfo();
        g_ti.sampleRate = g_rate; g_ti.samplePos = g_samples; g_ti.tempo = g_bpm; g_ti.ppqPos = g_samples / g_rate * g_bpm / 60.0;
        g_ti.flags = kVstTransportPlaying | kVstTempoValid | kVstPpqPosValid;
        return (VstIntPtr)&g_ti;
    }
    if (op == audioMasterAutomate && idx >= 0 && idx < kNumParams) g_automate[idx]++;
    if (op == audioMasterVersion) return 2400;
    if (op == audioMasterUpdateDisplay) g_updateDisplay++;
    return 0;
}

#define CHECK(c, ...) do { if (c) { std::printf("  ok   "); } else { std::printf("  FAIL "); g_fail++; } std::printf(__VA_ARGS__); std::printf("\n"); } while (0)

static int idx(const char* key)
{
    for (int i = 0; i < kNumParams; i++) if (!std::strcmp(g_pspecs[i].key, key)) return i;
    std::printf("no param %s\n", key); std::exit(2);
}
static float norm(int i, float plain) { const PSpec& s = g_pspecs[i]; return s.max > s.min ? (plain - s.min) / (s.max - s.min) : 0.f; }
static float plainOf(AEffect* e, int i) { const PSpec& s = g_pspecs[i]; return s.min + e->getParameter(e, i) * (s.max - s.min); }
static std::string eng(AEffect* e, const char* k) { char b[4096]; os_dbg_engine(e, k, b, sizeof b); return b; }
static int engi(AEffect* e, const char* k) { return std::atoi(eng(e, k).c_str()); }
static std::string disp(AEffect* e, int i) { char b[128] = {0}; e->dispatcher(e, effGetParamDisplay, i, 0, b, 0); return b; }

static double g_rms;
static void run(AEffect* e, int blocks, const std::vector<std::vector<uint8_t>>& midi = {}, int frames = 128,
                bool paced = true, int* onset = nullptr, int midiOffset = 0)
{
    std::vector<float> L((size_t)frames), R((size_t)frames);
    float* out[2] = {L.data(), R.data()};
    double acc = 0; long n = 0;
    if (onset) *onset = -1;
    for (int b = 0; b < blocks; b++, g_samples += frames)
    {
        if (b == 0 && !midi.empty())
        {
            std::vector<VstMidiEvent> ev(midi.size());
            std::vector<char> buf(sizeof(VstEvents) + sizeof(VstEvent*) * midi.size());
            VstEvents* evs = reinterpret_cast<VstEvents*>(buf.data());
            evs->numEvents = (VstInt32)midi.size();
            for (size_t k = 0; k < midi.size(); k++)
            {
                std::memset(&ev[k], 0, sizeof ev[k]);
                ev[k].type = kVstMidiType; ev[k].byteSize = sizeof(VstMidiEvent);
                ev[k].deltaFrames = midiOffset;
                for (size_t j = 0; j < 3 && j < midi[k].size(); j++) ev[k].midiData[j] = (char)midi[k][j];
                evs->events[k] = reinterpret_cast<VstEvent*>(&ev[k]);
            }
            e->dispatcher(e, effProcessEvents, 0, 0, evs, 0);
        }
        e->processReplacing(e, nullptr, out, frames);
        for (int i = 0; i < frames; i++) {
            acc += (double)L[i] * L[i] + (double)R[i] * R[i]; n += 2;
            if (onset && *onset == -1 && std::max(std::abs(L[i]), std::abs(R[i])) >= 33.f / 32768.f)
                *onset = b * frames + i;
        }
        if (paced)
            std::this_thread::sleep_for(std::chrono::microseconds(
                static_cast<long>(2900.0 * frames / 128 * g_blockPace)));
    }
    g_rms = n ? std::sqrt(acc / n) : 0;
}
static void settle(AEffect* e, int blocks = 40) { run(e, blocks); os_dbg_tick(e); }

static AEffect* open(const char* what, float rate = 44100.f)
{
    AEffect* e = VSTPluginMain(host);
    e->dispatcher(e, effSetSampleRate, 0, 0, nullptr, rate);
    e->dispatcher(e, effSetBlockSize, 0, 128, nullptr, 0);
    e->dispatcher(e, effMainsChanged, 0, 1, nullptr, 0);
    std::printf("%s: opened\n", what);
    return e;
}
static bool waitReady(AEffect* e)
{
    for (int t = 0; t < 300 && !os_dbg_ready(e); t++) run(e, 34);   // up to ~30 s
    run(e, 300);                                                       // the first sound and the temp performance arrive
    os_dbg_tick(e);
    return os_dbg_ready(e);
}

static void checkOfflineRender(AEffect* e, int rate, VstIntPtr level = 4)
{
    int before = -1, after = -1;
    std::sscanf(eng(e, "engine_stats").c_str(), "DROPOUTS %d", &before);
    g_process_level = level;
    run(e, 400, {{0x90, 60, 100}}, 128, false);
    const double rms = g_rms;
    run(e, 80, {{0x80, 60, 0}}, 128, false);
    g_process_level = 2;
    std::sscanf(eng(e, "engine_stats").c_str(), "DROPOUTS %d", &after);
    CHECK(rms > 1e-3 && before >= 0 && after == before,
          "offline rendering at %d Hz with host level %ld is audible without underruns (rms %.4f, dropouts %d -> %d)",
          rate, static_cast<long>(level), rms, before, after);
}

static void checkLiveCallbackBurst(AEffect* e, int rate)
{
    run(e, 40, {{0x90, 60, 100}});
    run(e, 40, {{0x80, 60, 0}});
    run(e, 40, {{0x90, 64, 100}});
    const double heldRms = g_rms;

    int before = -1, after = -1;
    std::sscanf(eng(e, "engine_stats").c_str(), "DROPOUTS %d", &before);
    double burstRms = 0;
    // Let the producer refill between bursts, as when a paced host catches up
    // by delivering five consecutive blocks after an interruption.
    for (int i = 0; i < 12; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
        run(e, 5, {}, 128, false);
        burstRms = std::max(burstRms, g_rms);
    }
    std::sscanf(eng(e, "engine_stats").c_str(), "DROPOUTS %d", &after);
    CHECK(heldRms > 1e-3 && burstRms > 1e-3 && before >= 0 && after == before,
          "live callback bursts at %d Hz are audible without underruns (rms %.4f, dropouts %d -> %d)",
          rate, burstRms, before, after);
}

static int processEntries(const char* path)
{
    DIR* dir = opendir(path);
    if (!dir) return -1;
    int count = 0;
    while (const dirent* entry = readdir(dir))
        if (entry->d_name[0] != '.') ++count;
    closedir(dir);
    return count;
}

static bool hasOpenFile(const char* path)
{
    struct stat wanted{};
    if (stat(path, &wanted) != 0) return false;
    DIR* dir = opendir("/proc/self/fd");
    if (!dir) return false;
    bool found = false;
    while (const dirent* entry = readdir(dir)) {
        struct stat fd{};
        if (fstatat(dirfd(dir), entry->d_name, &fd, 0) == 0 &&
            fd.st_dev == wanted.st_dev && fd.st_ino == wanted.st_ino) {
            found = true;
            break;
        }
    }
    closedir(dir);
    return found;
}

static void closeEffect(AEffect* e)
{
    e->dispatcher(e, effMainsChanged, 0, 0, nullptr, 0);
    e->dispatcher(e, effClose, 0, 0, nullptr, 0);
}

static void checkBounceTiming(int rate)
{
    AEffect* e = open("bounce timing", static_cast<float>(rate));
    const bool ready = waitReady(e);
    CHECK(ready, "bounce timing fixture ready at %d Hz", rate);
    if (!ready) { closeEffect(e); return; }
    os_dbg_engine_set(e, "init_patch", "1");
    settle(e, 230);

    constexpr int frames = 128;
    const int blocksPerSecond = rate / frames;
    int before = -1, after = -1;
    std::sscanf(eng(e, "engine_stats").c_str(), "DROPOUTS %d", &before);
    const auto liveInfo = eng(e, "debug_info");
    const auto reserveOffset = liveInfo.find("reserve=");
    const auto liveReserve = reserveOffset == std::string::npos ? std::string{} : liveInfo.substr(reserveOffset);
    g_process_level = 0;
    g_rate = rate;
    int firstTake[3] = {};
    for (int take = 0; take < 2; ++take) {
        e->dispatcher(e, effStopProcess, 0, 0, nullptr, 0);
        e->dispatcher(e, effSetBlockSize, 0, frames, nullptr, 0);
        e->dispatcher(e, effStartProcess, 0, 0, nullptr, 0);
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        // Feed the accelerated preroll with no MIDI or valid transport.
        int64_t now = 1000000000;
        for (int i = 0; i < 32; ++i, now += 300000) {
            os_dbg_bounce_time(e, now);
            run(e, 1, {}, frames, false);
        }
        // The One G2 pauses after preroll and delivers the first note at tick 0.
        now += 280000000;
        os_dbg_bounce_time(e, now);
        std::this_thread::sleep_for(std::chrono::milliseconds(280));
        g_samples = 0;
        g_bpm = 120;
        const int offsets[] = {0, 31, 127};
        int delays[3];
        for (int i = 0; i < 3; ++i) {
            int onset = -1;
            run(e, 40, {{0x90, 48, 100}}, frames, false, &onset, offsets[i]);
            delays[i] = onset - offsets[i];
            run(e, blocksPerSecond, {{0x80, 48, 0}}, frames, false, nullptr, offsets[i]);
        }
        const auto bounds = std::minmax_element(std::begin(delays), std::end(delays));
        CHECK(*bounds.first > 0 && *bounds.second - *bounds.first <= frames,
              "bounce %d at %d Hz, tick-0 pause and onsets within one block (%d, %d, %d frames)",
              take + 1, rate, delays[0], delays[1], delays[2]);
        if (take == 0) std::copy(std::begin(delays), std::end(delays), firstTake);
        else CHECK(std::abs(delays[0] - firstTake[0]) <= frames,
                   "two automatic bounces have repeatable first-note timing at %d Hz", rate);
        g_bpm = 0;
        if (take == 0) {
            e->dispatcher(e, effStopProcess, 0, 0, nullptr, 0);
        } else {
            CHECK(os_dbg_offline(e), "automatic bounce is active before host suspension");
            e->dispatcher(e, effMainsChanged, 0, 0, nullptr, 0);
            CHECK(!os_dbg_offline(e), "host suspension ends a bounce without effStopProcess");
            e->dispatcher(e, effMainsChanged, 0, 1, nullptr, 0);
        }
    }

    unsigned late = 1, dropped = 1;
    CHECK(std::sscanf(eng(e, "offline_midi_stats").c_str(), "%u %u", &late, &dropped) == 2 &&
          late == 0 && dropped == 0, "offline MIDI hits its DSP sample targets (%u late, %u dropped)", late, dropped);
    std::sscanf(eng(e, "engine_stats").c_str(), "DROPOUTS %d", &after);
    CHECK(before >= 0 && before == after, "automatic bounce adds no underruns at %d Hz (%d -> %d)", rate, before, after);
    g_rate = 44100;
    os_dbg_bounce_time(e, 0);
    run(e, 20);
    CHECK(!os_dbg_offline(e), "level-0 playback resumes in real time after suspension");
    int liveOnset = -1;
    run(e, 40, {{0x90, 48, 100}}, frames, true, &liveOnset);
    run(e, 40, {{0x80, 48, 0}});
    CHECK(liveOnset >= 0 && liveOnset < rate / 20, "live after bounce at %d Hz (%d frames)", rate, liveOnset);
    const auto resumedInfo = eng(e, "debug_info");
    const auto resumedReserve = resumedInfo.find("reserve=");
    CHECK(!liveReserve.empty() && resumedReserve != std::string::npos && resumedInfo.substr(resumedReserve) == liveReserve,
          "live releases preserve the configured reserve after bounce (%s)", liveReserve.c_str());
    closeEffect(e);
    g_process_level = 2;
}

static long long dspMappingBytes()
{
    FILE* maps = std::fopen("/proc/self/maps", "r");
    if (!maps) return -1;
    long long total = 0;
    char line[512];
    while (std::fgets(line, sizeof line, maps)) {
        unsigned long long start, end;
        if ((std::strstr(line, "/dev/zero") || std::strstr(line, "/dev/shm/dsp56300_")) &&
            std::sscanf(line, "%llx-%llx", &start, &end) == 2)
            total += static_cast<long long>(end - start);
    }
    std::fclose(maps);
    return total;
}

static void checkClosedResources(int threads, int descriptors, long long mapping_bytes)
{
    int now = processEntries("/proc/self/task");
    for (int i = 0; i < 50 && now != threads; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        now = processEntries("/proc/self/task");
    }
    CHECK(threads > 0 && now == threads, "thread count returns to baseline (%d -> %d)", threads, now);
    now = processEntries("/proc/self/fd");
    CHECK(descriptors > 0 && now == descriptors, "file descriptors return to baseline (%d -> %d)", descriptors, now);
    const long long mapped = dspMappingBytes();
    CHECK(mapping_bytes >= 0 && mapped == mapping_bytes,
          "DSP mappings return to baseline (%lld -> %lld bytes)", mapping_bytes, mapped);
}

static void checkShutdown(int threads, int descriptors, long long mapping_bytes)
{
    std::printf("== instance shutdown\n");
    const char* log = std::getenv("OSIRUS_TEST_LOG");
    if (log) CHECK(setenv("OSIRUS_LOG", log, 1) == 0, "enable the diagnostic log");
    for (int i = 0; i < 6; ++i) {
        AEffect* early = open("Close during startup");
        std::this_thread::sleep_for(std::chrono::milliseconds(i * 5));
        closeEffect(early);
        checkClosedResources(threads, descriptors, mapping_bytes);
    }

    AEffect* keeper = open("Keep active");
    AEffect* peer = open("Close while playing");
    CHECK(waitReady(keeper) && waitReady(peer), "both instances are ready");
    peer->dispatcher(peer, effEditOpen, 0, 0, nullptr, 0);
    peer->dispatcher(peer, effEditClose, 0, 0, nullptr, 0);
    run(peer, 120, {{0x90, 60, 100}});
    CHECK(g_rms > 1e-3, "closing the editor preserves sound (rms %.4f)", g_rms);
    closeEffect(peer);
    run(keeper, 120, {{0x90, 64, 100}});
    CHECK(g_rms > 1e-3, "closing one instance preserves sound in the other (rms %.4f)", g_rms);
    if (log)
        CHECK(hasOpenFile(log), "diagnostic log remains open for the live instance");

    if (os_dbg_ready(keeper) && engi(keeper, "rom_count") > 1) {
        os_dbg_engine_set(keeper, "rom_index", engi(keeper, "rom_index") == 0 ? "1" : "0");
        for (int i = 0; i < 400 && engi(keeper, "is_loading") == 0; ++i)
            run(keeper, 1);
        CHECK(engi(keeper, "is_loading") == 1, "reached an active ROM switch before closing");
    } else {
        std::printf("  SKIP ROM switch requires two ROMs\n");
    }
    closeEffect(keeper);
    checkClosedResources(threads, descriptors, mapping_bytes);
    if (log) unsetenv("OSIRUS_LOG");
}
static std::vector<uint8_t> chunk(AEffect* e)
{
    void* p = nullptr;
    const VstIntPtr n = e->dispatcher(e, effGetChunk, 0, 0, &p, 0);
    return n > 0 && p ? std::vector<uint8_t>((uint8_t*)p, (uint8_t*)p + n) : std::vector<uint8_t>();
}


static void tap(AEffect* e, int i, int blocks = 300) { e->setParameter(e, i, 1.0f); settle(e, blocks); e->setParameter(e, i, 0.0f); settle(e, 20); }
extern "C" int os_dbg_kb_open(AEffect* e);
extern "C" int os_dbg_kb_name(AEffect* e, char* out, int n);
static void key(AEffect* e, const char* k) { std::this_thread::sleep_for(std::chrono::milliseconds(260)); tap(e, idx(k), 20); os_dbg_tick(e); }
static std::string kbName(AEffect* e) { char b[64] = {}; os_dbg_kb_name(e, b, sizeof b); return b; }

int main(int argc, char** argv)
{
    if (const char* pace = std::getenv("OSIRUS_TEST_BLOCK_PACE")) {
        g_blockPace = std::strtod(pace, nullptr);
        if (!std::isfinite(g_blockPace) || g_blockPace < 1.0 || g_blockPace > 60.0)
            return 2;
    }

    const bool liveBurstOnly = argc > 1 && std::strcmp(argv[1], "--live-burst-only") == 0;
    if (liveBurstOnly || (argc > 1 && std::strcmp(argv[1], "--explicit-bounce-only") == 0)) {
        for (const int rate : {44100, 48000}) {
            AEffect* e = open(liveBurstOnly ? "live callback bursts" : "offline rendering", static_cast<float>(rate));
            const bool ready = waitReady(e);
            CHECK(ready, "fixture ready at %d Hz", rate);
            if (ready && liveBurstOnly) {
                checkLiveCallbackBurst(e, rate);
            } else if (ready) {
                // Compile the fixture's note path before checking the offline
                // contract under a slow ARM emulator.
                run(e, 80, {{0x90, 60, 100}});
                run(e, 80, {{0x80, 60, 0}});
                checkOfflineRender(e, rate);
            }
            closeEffect(e);
        }
        return g_fail ? 1 : 0;
    }

    // A live graph restart can have long callbacks with almost no idle gap.
    // Two short catch-up blocks are also possible before pacing recovers.
    MpcBounce live;
    live.start();
    CHECK(!live.observing(), "initial host start keeps ordinary playback");
    live.stop();
    live.start();
    CHECK(!live.observing(), "a transport restart alone keeps ordinary playback");
    live.stop();
    live.setBlockSize();
    live.start();
    int64_t startNs = 1;
    constexpr int64_t period = 2902494;
    bool misclassified = false;
    for (int i = 0; i < 16 && live.observing(); ++i) {
        misclassified |= live.begin(startNs, period);
        const bool catchUp = i == 2 || i == 3;
        live.end(startNs + (catchUp ? 3000 : period - 5000));
        startNs += catchUp ? 10000 : period;
    }
    CHECK(!misclassified && !live.observing(), "paced callback starts and two catch-up blocks leave the live path nonblocking");
    // Sample before starting any instance. A just-joined worker can still
    // briefly appear in /proc while the kernel removes the task.
    const int threads = processEntries("/proc/self/task");
    const int descriptors = processEntries("/proc/self/fd");
    const long long mappingBytes = dspMappingBytes();
    checkBounceTiming(44100);
    checkBounceTiming(48000);
    if (argc > 1 && std::strcmp(argv[1], "--bounce-only") == 0)
        return g_fail ? 1 : 0;
    checkShutdown(threads, descriptors, mappingBytes);
    const char* legacyPath = argc > 1 ? argv[1] : "tests/data/legacy-0.2.11.chunk";
    const int BANK = idx("bank_index"), PRESET = idx("preset"), NEXT = idx("preset_next"), PNAME = idx("preset_name"), CUT = idx("cutoff"),
              KEY = idx("key_mode"), FMODE = idx("filter1_mode"), OCT = idx("octave_transpose"), PANIC = idx("all_notes_off"), GAIN = idx("gain"),
              FSAVE = idx("fav_save"), FDEL = idx("fav_delete"), BPNEXT = idx("bank_page_next"), BPTEXT = idx("bank_page_text");

    std::printf("== identity\n");
    AEffect* a = open("A");
    char name[64] = {0};
    a->dispatcher(a, effGetEffectName, 0, 0, name, 0);
    CHECK(a->uniqueID == (VstInt32)0x4f737253, "uid OsrS (%08x)", (unsigned)a->uniqueID);
    CHECK(!std::strcmp(name, OSIRUS_EXPECT_NAME), "name \"%s\"", name);
    CHECK(a->numParams == kNumParams && kNumParams == 353 && idx("reload_patch") == 351, "353 parameters: reload_patch, then Pad Favourites appended (%d)", a->numParams);
    CHECK(a->numPrograms == 64, "64 programs = the favourite slots (%d)", a->numPrograms);
    {
        int bad = 0, i = 0;
        FILE* f = std::fopen("params.lock", "r");
        char line[128];
        while (f && std::fgets(line, sizeof line, f))   // 257..299: the 1.x popup flags' slots (ui_open + reserved), "<key>__open" in the lock
        {
            line[std::strcspn(line, "\r\n")] = 0;
            if (!line[0]) continue;
            const bool slot = i >= kNumReleasedKeys && i < kNumReleasedKeys + kNumPopups;
            if (slot ? !std::strstr(line, "__open") : (std::strcmp(line, g_pspecs[i].key) != 0 && std::string(line) + "_2" != g_pspecs[i].key)) bad++;
            i++;
        }
        if (f) std::fclose(f);
        CHECK(f && bad == 0 && i == kNumParams, "order = params.lock (%d keys, %d differ)", i, bad);
        CHECK(!std::strcmp(g_pspecs[0].key, "bank_index") && !std::strcmp(g_pspecs[257].key, "ui_open") && !std::strcmp(g_pspecs[300].key, "bank_page_text"),
              "0 = bank_index, 257 = ui_open, 300 = bank_page_text");
    }
    CHECK(waitReady(a), "booted (%s)", eng(a, "loading_status").c_str());

    std::printf("== sound\n");
    run(a, 200, {{0x90, 60, 100}});
    const double on = g_rms;
    run(a, 600, {{0x80, 60, 0}});
    run(a, 400);
    const double off = g_rms;
    if (on <= 1e-3) std::printf("    (silent: %s; %s; %s)\n", eng(a, "loading_status").c_str(), eng(a, "engine_stats").c_str(), eng(a, "preset_name").c_str());
    CHECK(on > 1e-3, "note on is audible (rms %.4f)", on);
    CHECK(off < on, "note off decays (rms %.4f)", off);
    checkOfflineRender(a, 44100);
    a->setParameter(a, kArmBounce, 1.f);
    a->dispatcher(a, effStopProcess, 0, 0, nullptr, 0);
    a->dispatcher(a, effStartProcess, 0, 0, nullptr, 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    checkOfflineRender(a, 44100, 0);
    a->dispatcher(a, effStopProcess, 0, 0, nullptr, 0);
    os_dbg_tick(a);
    CHECK(a->getParameter(a, kArmBounce) == 0.f, "the completed MPC bounce disarms");
    for (int take = 0; take < 2; ++take) {
        a->dispatcher(a, effStopProcess, 0, 0, nullptr, 0);
        a->dispatcher(a, effSetBlockSize, 0, 128, nullptr, 0);
        a->dispatcher(a, effStartProcess, 0, 0, nullptr, 0);
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        checkOfflineRender(a, 44100, 0);
    }
    a->dispatcher(a, effStopProcess, 0, 0, nullptr, 0);

    std::printf("== initial patch without an embedded single\n");
    a->setParameter(a, CUT, norm(CUT, 51));
    settle(a, 300);
    const auto initial_chunk = chunk(a);
    const std::string initial_state(initial_chunk.begin(), initial_chunk.end());
    const std::string single_key = "\"single\":\"";
    CHECK(initial_state.find("\"cutoff\":51") != std::string::npos &&
          initial_state.find(single_key) == std::string::npos, "initial patch saves cutoff 51 as a preset override");
    AEffect* initial_restore = open("Restore initial patch");
    CHECK(initial_restore->dispatcher(initial_restore, effSetChunk, 0, (VstIntPtr)initial_chunk.size(),
                                      (void*)initial_chunk.data(), 0) == 1, "restore the initial patch before ROM boot");
    CHECK(waitReady(initial_restore), "restored initial patch is ready");
    settle(initial_restore, 300);
    CHECK(engi(initial_restore, "cutoff") == 51 && std::lround(plainOf(initial_restore, CUT)) == 51,
          "initial patch cutoff in engine and host (%d / %.0f)", engi(initial_restore, "cutoff"), plainOf(initial_restore, CUT));
    const auto restored_chunk = chunk(initial_restore);
    const std::string restored_state(restored_chunk.begin(), restored_chunk.end());
    const auto single = restored_state.find(single_key);
    const size_t cutoff_hex_offset = single_key.size() + 2 * 40;   // cutoff is byte 40 of the Virus single
    CHECK(single != std::string::npos && single + cutoff_hex_offset + 2 <= restored_state.size() &&
          restored_state.compare(single + cutoff_hex_offset, 2, "33") == 0, "the restored single contains cutoff 51");
    closeEffect(initial_restore);

    std::printf("== value and option params\n");
    a->setParameter(a, CUT, norm(CUT, 64));
    settle(a, 200);
    CHECK(engi(a, "cutoff") == 64, "CUTOFF 64 -> engine %d", engi(a, "cutoff"));
    a->setParameter(a, FMODE, norm(FMODE, 1));
    settle(a, 200);
    CHECK(engi(a, "filter1_mode") == 1 && disp(a, FMODE) == "HighPass", "FILT1 MODE option 1 -> engine %d, \"%s\"", engi(a, "filter1_mode"), disp(a, FMODE).c_str());
    a->setParameter(a, OCT, norm(OCT, -2));
    settle(a, 100);
    CHECK(engi(a, "octave_transpose") == -2, "OCTAVE -2 (a negative range) -> engine %d", engi(a, "octave_transpose"));
    a->setParameter(a, OCT, norm(OCT, 0)); settle(a, 50);
    {
        const float cur = plainOf(a, CUT);
        a->setParameter(a, CUT, norm(CUT, cur) + 0.3f / 127.f);
        settle(a, 200);
        CHECK(engi(a, "cutoff") == (int)cur + 1, "a sub-step nudge up moves one step (%d -> engine %d)", (int)cur, engi(a, "cutoff"));
    }

    std::printf("== preset step, readback, text\n");
    const int p0 = engi(a, "preset");
    const std::string n0 = disp(a, PNAME);
    for (int i = 0; i < kNumParams; i++) g_automate[i] = 0;
    const int ud0 = g_updateDisplay;
    a->setParameter(a, NEXT, 1.0f);
    settle(a, 400);
    for (int i = 0; i < 50 && engi(a, "cutoff") == 65; i++) settle(a, 20);   // the new patch's values arrive from the firmware
    settle(a, 100);
    os_dbg_tick(a);
    CHECK(engi(a, "preset") == p0 + 1, "PRESET + : engine preset %d -> %d", p0, engi(a, "preset"));
    CHECK(std::lround(plainOf(a, PRESET)) == p0 + 1, "host PRESET follows (%.0f)", plainOf(a, PRESET));
    CHECK(a->getParameter(a, NEXT) == 0.f, "PRESET + dropped back to 0");
    CHECK(disp(a, PNAME) != n0, "preset name \"%s\" -> \"%s\"", n0.c_str(), disp(a, PNAME).c_str());
    int told = 0;
    for (int i = 0; i < kNumParams; i++) told += g_automate[i] > 0;
    CHECK(told > 20 && g_updateDisplay > ud0, "the host heard about the new sound (%d params, %d display updates)", told, g_updateDisplay - ud0);
    {
        int bad = 0;
        for (int i = 1; i < kNumParams; i++)
        {
            const PSpec& s = g_pspecs[i];
            if (!(s.flags & kPolled)) continue;
            int ev = std::min(std::max(engi(a, s.key), (int)s.min), (int)s.max);
            if (s.flags & kChoice)   // an option the engine answers by its label (rom_bc)
                for (int k = 0; k < s.nchoices; ++k) if (eng(a, s.key) == s.choices[k]) ev = k;
            if (std::lround(plainOf(a, i)) != ev) { if (bad < 5) std::printf("    %s host %.0f engine %d\n", s.key, plainOf(a, i), engi(a, s.key)); bad++; }
        }
        CHECK(bad == 0, "every value param matches the engine after the load (%d differ)", bad);
    }

    std::printf("== parameter 0 (BANK)\n");
    const int b0 = engi(a, "bank_index");
    a->setParameter(a, 0, 1.0f); a->setParameter(a, 0, norm(0, (float)b0));
    settle(a);
    CHECK(engi(a, "bank_index") == b0, "a nudge to the end and back changes nothing (%d)", engi(a, "bank_index"));
    a->setParameter(a, BANK, norm(BANK, 2));   // bank C
    run(a, 30);
    os_dbg_tick(a);
    settle(a, 400);
    CHECK(engi(a, "bank_index") == 2, "a held change applies (bank %d, \"%s\")", engi(a, "bank_index"), eng(a, "bank_name").c_str());

    std::printf("== the bank pager (12 banks a page)\n");
    {
        const int bc = engi(a, "bank_count"), pages = (bc + 11) / 12;
        const std::string t0 = disp(a, BPTEXT);
        CHECK(t0 == "1 / " + std::to_string(pages), "\"%s\" with %d banks", t0.c_str(), bc);
        tap(a, BPNEXT, 40);
        CHECK(pages < 2 ? disp(a, BPTEXT) == t0 : disp(a, BPTEXT) == "2 / " + std::to_string(pages), "BANK PAGE + -> \"%s\"", disp(a, BPTEXT).c_str());
        a->setParameter(a, BANK, norm(BANK, 0)); run(a, 30); os_dbg_tick(a); settle(a, 400);
        CHECK(disp(a, BPTEXT).rfind("1 /", 0) == 0, "picking bank A shows page 1 (\"%s\")", disp(a, BPTEXT).c_str());
    }

    std::printf("== PANIC\n");
    run(a, 50, {{0x90, 48, 100}});
    tap(a, PANIC, 300);
    run(a, 400);
    CHECK(g_rms < 1e-3, "PANIC ends a held note (rms %.5f)", g_rms);
    CHECK(a->getParameter(a, PANIC) == 0.f, "PANIC dropped back to 0");

    std::printf("== commands wake an idle UI worker\n");
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    const int previousPreset = engi(a, "preset");
    a->setParameter(a, NEXT, 1.0f);
    for (int i = 0; i < 40 && (engi(a, "preset") == previousPreset || a->getParameter(a, NEXT) > 0.f); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    CHECK(engi(a, "preset") != previousPreset && a->getParameter(a, NEXT) == 0.f,
          "NEXT applies and releases during idle without a forced worker tick");

    std::printf("== favourites (engine slots = programs) and the naming keyboard\n");
    {
        a->setParameter(a, KEY, norm(KEY, 1));   // Mono 1: something to see come back
        a->setParameter(a, CUT, norm(CUT, 33));
        settle(a, 300);
        const int fc0 = engi(a, "fav_count");
        tap(a, FSAVE, 300);
        os_dbg_tick(a);
        CHECK(os_dbg_kb_open(a) == 1 && !kbName(a).empty() && a->getParameter(a, kKbOpen) > 0.5f, "+FAV opens the keyboard on the sound's name \"%s\"", kbName(a).c_str());
        CHECK(engi(a, "fav_count") == fc0, "nothing stored until SAVE");
        a->setParameter(a, CUT, norm(CUT, 90)); settle(a, 200);   // an edit while typing is not what +FAV took
        for (int i = 0; i < 24 && !kbName(a).empty(); i++) key(a, "kb_bksp");
        key(a, "kb_m"); key(a, "kb_y"); key(a, "kb_space"); key(a, "kb_p"); key(a, "kb_shift"); key(a, "kb_a"); key(a, "kb_1");
        CHECK(kbName(a) == "My PA1", "typing: capital at the start and after a space, SHIFT flips one (\"%s\")", kbName(a).c_str());
        key(a, "kb_save");
        settle(a, 60); os_dbg_tick(a);
        CHECK(os_dbg_kb_open(a) == 0 && a->getParameter(a, kKbOpen) < 0.5f, "SAVE closes the keyboard");
        char pn[64] = {};
        a->dispatcher(a, effGetProgramNameIndexed, fc0, 0, pn, 0);
        const std::string want = std::to_string(fc0 + 1) + " My PA1";
        CHECK(engi(a, "fav_count") == fc0 + 1 && std::string(pn).rfind(want, 0) == 0, "SAVE stores it under the typed name (count %d; program %d \"%s\")", engi(a, "fav_count"), fc0 + 1, pn);
        a->setParameter(a, NEXT, 1.0f); settle(a, 400);   // another sound
        a->setParameter(a, NEXT, 0.0f); settle(a, 20);
        for (int i = 0; i < 50 && engi(a, "favourite") == fc0; i++) settle(a, 20);   // the load lands (the favourite is no longer current)
        os_dbg_tick(a);
        a->dispatcher(a, effSetProgram, 0, fc0, nullptr, 0);   // the MPC's PRESET menu
        settle(a, 400);
        for (int i = 0; i < 100 && !(engi(a, "key_mode") == 1 && engi(a, "cutoff") == 33); i++) settle(a, 20);   // slow under ASan
        os_dbg_tick(a);
        CHECK(engi(a, "key_mode") == 1 && engi(a, "cutoff") == 33, "picking it brings back the sound as +FAV took it (key mode %d, cutoff %d)", engi(a, "key_mode"), engi(a, "cutoff"));
        a->setParameter(a, CUT, norm(CUT, 77));
        settle(a, 100);
        CHECK(engi(a, "cutoff") == 77, "editing the recalled favourite changes the cutoff");
        tap(a, idx("reload_patch"), 200);
        CHECK(engi(a, "cutoff") == 33, "RELOAD restores the saved favourite's cutoff");
        tap(a, FDEL, 300);
        settle(a, 60);
        CHECK(engi(a, "fav_count") == fc0, "-FAV removes it (count %d)", engi(a, "fav_count"));
        tap(a, FSAVE, 300); os_dbg_tick(a);
        key(a, "kb_cancel");
        settle(a, 60);
        CHECK(os_dbg_kb_open(a) == 0 && engi(a, "fav_count") == fc0, "CANCEL closes without storing (count %d)", engi(a, "fav_count"));
    }

    std::printf("== INIT\n");
    {
        a->setParameter(a, CUT, norm(CUT, 20)); settle(a, 200);
        tap(a, idx("init_patch"), 300);
        for (int i = 0; i < 50 && engi(a, "preset") != 126; i++) settle(a, 20);
        settle(a, 200); os_dbg_tick(a);
        CHECK(engi(a, "bank_index") == 0 && engi(a, "preset") == 126 && eng(a, "preset_name").find("Init") != std::string::npos && std::lround(plainOf(a, PRESET)) == 126,
              "INIT: the ROM's init single (bank %d preset %d \"%s\", host %.0f)", engi(a, "bank_index"), engi(a, "preset"), eng(a, "preset_name").c_str(), plainOf(a, PRESET));
    }

    std::printf("== RANDOM\n");
    {
        const int b0 = engi(a, "bank_index"), p0 = engi(a, "preset");
        tap(a, kRandom, 400); os_dbg_tick(a);
        const int b1 = engi(a, "bank_index"), p1 = engi(a, "preset");
        CHECK(b1 != b0 || p1 != p0, "RANDOM loads another sound (%d/%d -> %d/%d \"%s\")", b0, p0, b1, p1, disp(a, PNAME).c_str());
        CHECK(a->getParameter(a, kRandom) == 0.f, "RANDOM dropped back to 0");
        settle(a, 400); os_dbg_tick(a);   // let the load land before the next section edits the sound
    }

    std::printf("== state round trip\n");
    a->setParameter(a, CUT, norm(CUT, 51));
    a->setParameter(a, GAIN, norm(GAIN, 42));
    a->setParameter(a, KEY, norm(KEY, 2));   // Mono 2
    settle(a, 300);
    os_dbg_tick(a);
    const std::vector<uint8_t> ca = chunk(a);
    const int ab = engi(a, "bank_index"), ap = engi(a, "preset");
    CHECK(ca.size() > 1000 && !std::memcmp(ca.data(), "MPCP", 4), "A saves an MPC chunk (%zu bytes)", ca.size());
    {
        AEffect* b = open("B");
        CHECK(b->dispatcher(b, effSetChunk, 0, (VstIntPtr)ca.size(), (void*)ca.data(), 0) == 1, "B takes A's chunk before its boot");
        const std::vector<uint8_t> early = chunk(b);
        CHECK(early.size() > 1000, "a save before the boot still holds the project's sound (%zu bytes)", early.size());
        CHECK(waitReady(b), "B booted");
        settle(b, 300); os_dbg_tick(b);
        CHECK(engi(b, "bank_index") == ab && engi(b, "preset") == ap && engi(b, "cutoff") == 51 && engi(b, "gain") == 42 && engi(b, "key_mode") == 2,
              "B has A's sound: bank %d preset %d cutoff %d gain %d key mode %d", engi(b, "bank_index"), engi(b, "preset"), engi(b, "cutoff"), engi(b, "gain"), engi(b, "key_mode"));
        CHECK(std::lround(plainOf(b, CUT)) == 51 && std::lround(plainOf(b, KEY)) == 2, "B's host values follow (cutoff %.0f, key mode %.0f)", plainOf(b, CUT), plainOf(b, KEY));
        b->dispatcher(b, effMainsChanged, 0, 0, nullptr, 0);
        b->dispatcher(b, effClose, 0, 0, nullptr, 0);
    }

    std::printf("== B/C ROM is the engine's (a host write is undone, a state load keeps the saved value)\n");
    {
        const int RBC = kRomBc;
        settle(a, 50);
        const float e0 = a->getParameter(a, RBC);
        a->setParameter(a, RBC, 0.3f);
        settle(a, 50);
        CHECK(a->getParameter(a, RBC) == e0, "a host write is undone (%.5f -> %.5f)", e0, a->getParameter(a, RBC));
        const std::vector<uint8_t> c = chunk(a);
        a->setParameter(a, RBC, 0.7f);
        a->dispatcher(a, effSetChunk, 0, (VstIntPtr)c.size(), (void*)c.data(), 0);
        const float r0 = a->getParameter(a, RBC);
        settle(a, 50);
        CHECK(r0 == e0 && a->getParameter(a, RBC) == e0, "after a load: %.5f at once, %.5f later (saved %.5f)", r0, a->getParameter(a, RBC), e0);
    }

    std::printf("== a project saved by 0.2.11\n");
    {
        std::vector<uint8_t> lc;
        if (FILE* f = std::fopen(legacyPath, "rb")) { int c; while ((c = std::fgetc(f)) != EOF) lc.push_back((uint8_t)c); std::fclose(f); }
        CHECK(lc.size() > 1000 && lc[0] == '{', "the 0.2.11 chunk (%zu bytes, %s)", lc.size(), legacyPath);
        AEffect* u = open("U");
        CHECK(u->dispatcher(u, effSetChunk, 0, (VstIntPtr)lc.size(), (void*)lc.data(), 0) == 1, "U takes it before its boot");
        CHECK(waitReady(u), "U booted");
        settle(u, 300); os_dbg_tick(u);
        CHECK(engi(u, "bank_index") == 1 && engi(u, "preset") == 17 && engi(u, "gain") == 55 && engi(u, "octave_transpose") == 1,
              "bank B preset 18 gain 55 octave +1 (%d, %d, %d, %d; \"%s\")", engi(u, "bank_index"), engi(u, "preset"), engi(u, "gain"),
              engi(u, "octave_transpose"), eng(u, "preset_name").c_str());
        CHECK(engi(u, "cutoff") == 40, "its edit: cutoff %d (40)", engi(u, "cutoff"));
        CHECK(std::lround(plainOf(u, CUT)) == 40 && std::lround(plainOf(u, GAIN)) == 55, "host values follow (cutoff %.0f, gain %.0f)", plainOf(u, CUT), plainOf(u, GAIN));
        const char junk[] = "not a chunk";
        CHECK(u->dispatcher(u, effSetChunk, 0, sizeof junk, (void*)junk, 0) == 0, "a bad chunk is refused");
        settle(u, 60);
        CHECK(engi(u, "cutoff") == 40, "and changes nothing (%d)", engi(u, "cutoff"));
        u->dispatcher(u, effMainsChanged, 0, 0, nullptr, 0);
        u->dispatcher(u, effClose, 0, 0, nullptr, 0);
    }

    std::printf("== inserted with favourites stored: the PRESET field shows the sound, not favourite 1\n");
    {
        AEffect* f = open("F");
        f->dispatcher(f, effSetProgram, 0, 0, nullptr, 0);   // the MPC picks program 0 on insert, before the boot
        CHECK(waitReady(f), "F booted");
        for (int i = 0; i < 20; i++) settle(f, 20);
        char pn[64] = {};
        f->dispatcher(f, effGetProgramName, 0, 0, pn, 0);
        CHECK(engi(f, "fav_count") == 0 || (int)f->dispatcher(f, effGetProgram, 0, 0, nullptr, 0) == engi(f, "fav_count"),
              "program %d \"%s\" (favourites %d, engine favourite %d)", (int)f->dispatcher(f, effGetProgram, 0, 0, nullptr, 0), pn,
              engi(f, "fav_count"), engi(f, "favourite"));
        f->dispatcher(f, effClose, 0, 0, nullptr, 0);
    }
    std::printf("== a 48 kHz host\n");
    {
        AEffect* h = open("H", 48000.f);
        CHECK(waitReady(h), "H booted at 48 kHz");
        run(h, 200, {{0x90, 64, 100}});
        CHECK(g_rms > 1e-3, "audible at 48 kHz (rms %.4f)", g_rms);
        run(h, 50, {{0x80, 64, 0}});
        checkOfflineRender(h, 48000);
        h->dispatcher(h, effMainsChanged, 0, 0, nullptr, 0);
        h->dispatcher(h, effClose, 0, 0, nullptr, 0);
    }

    a->dispatcher(a, effMainsChanged, 0, 0, nullptr, 0);
    a->dispatcher(a, effClose, 0, 0, nullptr, 0);
    std::printf(g_fail ? "FAILED (%d)\n" : "OK\n", g_fail);
    return g_fail ? 1 : 0;
}
