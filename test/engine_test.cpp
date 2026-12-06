// Engine-level test through the same interface the wrapper uses (mpc_engine): boots a ROM from <dir>/roms, plays
// notes, changes bank and preset, checks the state chunk fits the wrapper's 8192-byte buffer and restores.
// usage: osirus_engine_test <data dir with roms/> [seconds of audio per phase | --preset-output-stall]
//        osirus_engine_test --rom-validation
extern "C" {
#include "engine.h"
}
#include "virusLib/romfile.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

static int fails = 0;
static double blockPace = 1.0;

#ifndef OSIRUS_LIVE_RESERVE_FRAMES
#define OSIRUS_LIVE_RESERVE_FRAMES 768
#endif
#define CHECK(c, ...) do { if (c) printf("ok   " __VA_ARGS__); else { printf("FAIL " __VA_ARGS__); fails++; } printf("\n"); } while (0)

static std::string get(const mpc_engine_t *e, void *i, const char *k) {
    char b[8192] = {0};
    if (e->get_param(i, k, b, sizeof b) <= 0) return "";
    return b;
}

static int saved_cutoff(const std::string& state)
{
    const std::string prefix = "\"single\":\"";
    const auto single = state.find(prefix);
    if (single == std::string::npos)
        return -1;
    constexpr size_t cutoffOffset = 40 * 2;
    const auto value = single + prefix.size() + cutoffOffset;
    if (state.size() < value + 2)
        return -1;
    return std::stoi(state.substr(value, 2), nullptr, 16);
}

static double render_rms(const mpc_engine_t *e, void *i, double secs, double *peak = nullptr)
{
    int16_t buf[256];
    double sq = 0, pk = 0; long n = 0;
    const int blocks = (int)(secs * 44100 / 128);
    auto t0 = std::chrono::steady_clock::now();
    for (int b = 0; b < blocks; b++) {
        e->render(i, buf, 128);
        for (int k = 0; k < 256; k++) { double v = buf[k] / 32768.0; sq += v * v; if (fabs(v) > pk) pk = fabs(v); n++; }
        // pace like a host would, or the emulator thread never gets ahead of the ring
        std::this_thread::sleep_until(t0 + std::chrono::microseconds(
            static_cast<long>((b + 1) * 128 * 1e6 / 44100 * blockPace)));
    }
    if (peak) *peak = pk;
    return sqrt(sq / n);
}

static int check_rom_validation()
{
    using virusLib::DeviceModel;
    using virusLib::ROMFile;
    const std::string marker = "(C)ACCESS [";
    CHECK(ROMFile::readOsVersion({marker.begin(), marker.end()}).empty(),
          "an incomplete OS version marker is ignored");
    const std::string version = marker + "build date][VC_650B]";
    CHECK(ROMFile::readOsVersion({version.begin(), version.end()}) == "vc_650b",
          "a complete OS version is recognized");

    constexpr size_t firstChunk = 0x18000;
    const auto makeImage = [](uint8_t sizeHigh, uint8_t sizeLow) {
        std::vector<uint8_t> image(ROMFile::getRomSizeModelABC() / 2);
        image[firstChunk + 1] = sizeHigh;
        image[firstChunk + 2] = sizeLow;
        return image;
    };
    CHECK(!ROMFile(makeImage(1, 1), "short.bin", DeviceModel::C).isValid(),
          "a boot chunk with an incomplete header is rejected");
    CHECK(!ROMFile(makeImage(0, 0), "invalid.bin", DeviceModel::C).isValid(),
          "an invalid chunk length is rejected");
    CHECK(!ROMFile(makeImage(255, 255), "truncated.bin", DeviceModel::C).isValid(),
          "a chunk whose payload exceeds the file is rejected");
    auto valid = makeImage(1, 3);
    valid[firstChunk + 5] = 1;
    CHECK(ROMFile(std::move(valid), "valid.bin", DeviceModel::C).isValid(),
          "a complete boot chunk is accepted");
    return fails ? 1 : 0;
}

static int check_preset_output_stall(const mpc_engine_t& engine, const char* data)
{
    using Instance = std::unique_ptr<void, void (*)(void*)>;
    std::array<Instance, 2> instances{{{engine.create(data), engine.destroy}, {engine.create(data), engine.destroy}}};
    for (const auto& instance : instances) {
        if (!instance) return 1;
        for (int wait = 0; wait < 600 && get(&engine, instance.get(), "is_loading") == "1"; ++wait)
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        if (std::atoi(get(&engine, instance.get(), "preset_count").c_str()) <= 21) return 1;
    }

    constexpr uint8_t on[]{0x90, 60, 100}, off[]{0x80, 60, 0};
    const auto period = std::chrono::microseconds(static_cast<long>(128 * 1e6 / 44100 * blockPace));
    const auto play = [&](int blocks) {
        std::array<int, 2> peaks{};
        for (int block = 0; block < blocks; ++block) {
            for (size_t i = 0; i < instances.size(); ++i) {
                int16_t output[256];
                engine.render(instances[i].get(), output, 128);
                if (block >= blocks - 12) {
                    for (int sample : output)
                        peaks[i] = std::max(peaks[i], std::abs(sample));
                }
            }
            std::this_thread::sleep_for(period);
        }
        return peaks;
    };
    const auto underruns = [&](const Instance& instance) {
        int count = -1;
        std::sscanf(get(&engine, instance.get(), "debug_info").c_str(), "buf=%*d min=%*d ur=%d", &count);
        return count;
    };

    constexpr std::array presets{"7", "14", "21"};
    const auto select = [&](const char* preset) {
        for (const auto& instance : instances) {
            engine.midi(instance.get(), off, sizeof off);
            engine.set_param(instance.get(), "preset", preset);
            engine.midi(instance.get(), on, sizeof on);
        }
    };
    // Warm up the same firmware paths with an available console before
    // measuring the effect of contention separately from first-use JIT work.
    for (const char* preset : presets) {
        select(preset);
        play(64);
    }
    for (const char* preset : presets) {
        const std::array<int, 2> before{underruns(instances[0]), underruns(instances[1])};
        // The audio workers cannot write to the console until the host releases this lock.
        flockfile(stdout);
        select(preset);
        const auto peaks = play(48);
        funlockfile(stdout);
        for (size_t i = 0; i < instances.size(); ++i) {
            const auto after = underruns(instances[i]);
            CHECK(before[i] >= 0 && after == before[i] && peaks[i] > 128,
                  "preset %s instance %zu with stdout locked: peak %d, underruns %d -> %d",
                  preset, i + 1, peaks[i], before[i], after);
        }
        play(40);
    }
    return fails ? 1 : 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && std::strcmp(argv[1], "--rom-validation") == 0)
        return check_rom_validation();
    if (argc < 2) { fprintf(stderr, "usage: %s <data dir> [seconds] [--single-rom]\n", argv[0]); return 2; }
    const double secs = argc > 2 ? atof(argv[2]) : 1.5;
    const bool singleRom = argc > 3 && strcmp(argv[3], "--single-rom") == 0;
    if (const char* pace = std::getenv("OSIRUS_TEST_BLOCK_PACE")) {
        blockPace = std::strtod(pace, nullptr);
        if (!std::isfinite(blockPace) || blockPace < 1.0 || blockPace > 60.0)
            return 2;
    }
    const mpc_engine_t *e = mpc_engine();
    CHECK(e != nullptr, "mpc_engine()");
    if (!e) return 1;
    if (argc > 2 && std::strcmp(argv[2], "--preset-output-stall") == 0)
        return check_preset_output_stall(*e, argv[1]);
    void *i = e->create(argv[1]);
    CHECK(i != nullptr, "create");

    int waited = 0;
    while (get(e, i, "is_loading") == "1" && waited < 600) { std::this_thread::sleep_for(std::chrono::milliseconds(100)); waited++; }
    printf("boot took %.1f s: %s, model %s, status \"%s\"\n", waited / 10.0, get(e, i, "rom_name").c_str(),
           get(e, i, "rom_model").c_str(), get(e, i, "loading_status").c_str());
    CHECK(get(e, i, "is_loading") == "0", "boot finished");
    CHECK(atoi(get(e, i, "bank_count").c_str()) >= 1, "bank_count %s", get(e, i, "bank_count").c_str());
    printf("preset %s \"%s\" bank \"%s\"\n", get(e, i, "preset").c_str(), get(e, i, "preset_name").c_str(), get(e, i, "bank_name").c_str());

    // The output queue is full and the host has not called render yet.
    const auto initialCutoff = std::atoi(get(e, i, "cutoff").c_str());
    const uint8_t expression[]{0xB0, 11, 127};
    for (int event = 0; event < 8; ++event) e->midi(i, expression, sizeof expression);
    e->set_param(i, "preset", "1");
    CHECK(get(e, i, "state").find("\"single\":") != std::string::npos,
          "MIDI burst and preset processed before audio starts");
    const int presetCutoff = std::atoi(get(e, i, "cutoff").c_str());
    int pausedCutoff = 20;
    while (pausedCutoff == presetCutoff || pausedCutoff == initialCutoff)
        ++pausedCutoff;
    e->set_param(i, "cutoff", std::to_string(pausedCutoff - 1).c_str());
    e->set_param(i, "cutoff", std::to_string(pausedCutoff).c_str());
    std::string pausedState;
    for (int attempt = 0; attempt < 40; ++attempt) {
        pausedState = get(e, i, "state");
        if (saved_cutoff(pausedState) == pausedCutoff)
            break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    CHECK(saved_cutoff(pausedState) == pausedCutoff, "latest cutoff edit embedded in the saved patch while audio is paused");
    e->set_param(i, "preset", "0");
    CHECK(saved_cutoff(get(e, i, "state")) == initialCutoff,
          "switching presets while paused discards the previous cutoff edit");

    double pk = 0;
    render_rms(e, i, 0.5);                       // let the ring settle
    CHECK(saved_cutoff(get(e, i, "state")) == initialCutoff,
          "resuming audio does not reapply edits to the new preset");
    const uint8_t unmatchedRelease[]{0x80, 60, 0};
    const auto expectedReserve = "reserve=" + std::to_string(OSIRUS_LIVE_RESERVE_FRAMES);
    e->midi(i, unmatchedRelease, 3);
    render_rms(e, i, 0.05);
    CHECK(get(e, i, "debug_info").find(expectedReserve) != std::string::npos,
          "an unmatched release preserves the startup reserve");
    uint8_t on[3] = {0x90, 60, 100}, off[3] = {0x80, 60, 0};
    e->midi(i, on, 3);
    double rms = render_rms(e, i, secs, &pk);
    CHECK(rms > 0.001, "note 60 -> rms %.4f peak %.3f", rms, pk);
    e->midi(i, off, 3);
    render_rms(e, i, 1.0);
    CHECK(get(e, i, "debug_info").find(expectedReserve) != std::string::npos,
          "the first played key's release preserves the live reserve");
    printf("%s\n", get(e, i, "debug_info").c_str());
    printf("stats: %s\n", get(e, i, "engine_stats").c_str());

    // another preset sounds and changes the name
    std::string n0 = get(e, i, "preset_name");
    e->set_param(i, "preset", "17");
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    render_rms(e, i, 0.3);
    std::string n1 = get(e, i, "preset_name");
    CHECK(get(e, i, "preset") == "17" && n1 != n0, "preset 17 -> \"%s\" (was \"%s\")", n1.c_str(), n0.c_str());
    e->midi(i, on, 3);
    rms = render_rms(e, i, secs, &pk);
    e->midi(i, off, 3);
    CHECK(rms > 0.001, "preset 17 note -> rms %.4f peak %.3f", rms, pk);

    // bank change
    if (atoi(get(e, i, "bank_count").c_str()) > 1) {
        e->set_param(i, "bank_index", "1");
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        render_rms(e, i, 0.3);
        CHECK(get(e, i, "bank_index") == "1", "bank_index 1 -> \"%s\" / \"%s\"", get(e, i, "bank_name").c_str(), get(e, i, "preset_name").c_str());
    }

    // a parameter moves the engine's value
    e->set_param(i, "cutoff", "20");
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    render_rms(e, i, 0.2);
    CHECK(get(e, i, "cutoff") == "20", "cutoff -> %s", get(e, i, "cutoff").c_str());

    // BANKS page tiles
    CHECK(get(e, i, "bank_slot_1") == "BANK A" && get(e, i, "bank_slot_2_on") == "1" && get(e, i, "bank_slot_1_on") == "0", "bank tiles %s/%s",
          get(e, i, "bank_slot_1").c_str(), get(e, i, "bank_slot_2").c_str());
    e->set_param(i, "patch_slot_3", "1");
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    CHECK(get(e, i, "preset") == "2" && get(e, i, "patch_slot_3_on") == "1", "patch tile 3 -> preset %s \"%s\"", get(e, i, "preset").c_str(), get(e, i, "patch_slot_3").c_str());
    e->set_param(i, "patch_page_next", "1");
    CHECK(get(e, i, "patch_page_text") == "PAGE 2 / 4" && get(e, i, "patch_slot_1") .rfind("033", 0) == 0, "page 2: %s, first tile \"%s\"", get(e, i, "patch_page_text").c_str(), get(e, i, "patch_slot_1").c_str());
    e->set_param(i, "patch_slot_1", "1");
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    CHECK(get(e, i, "preset") == "32", "tile on page 2 -> preset %s", get(e, i, "preset").c_str());
    e->set_param(i, "bank_slot_1", "1");
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    CHECK(get(e, i, "bank_index") == "0", "bank tile 1 -> bank %s", get(e, i, "bank_index").c_str());
    e->set_param(i, "patch_page_prev", "1"); e->set_param(i, "patch_page_prev", "1");
    CHECK(get(e, i, "patch_page_text") == "PAGE 1 / 4", "page clamps at 1: %s", get(e, i, "patch_page_text").c_str());
    const int bankCount = atoi(get(e, i, "bank_count").c_str());
    if (bankCount <= 63) {
        const auto page = get(e, i, "bank_page_text");
        e->set_param(i, "bank_index", "63");
        CHECK(get(e, i, "bank_index") == "0" && get(e, i, "bank_page_text") == page,
              "an unavailable bank leaves the current page unchanged");
    }

    // More banks than one page (OSIRUS_TEST_USER_BANKS includes files in sub-folders).
    if (const char *ub = getenv("OSIRUS_TEST_USER_BANKS")) {
        constexpr int bankSlots = 12;
        const int bc = atoi(get(e, i, "bank_count").c_str()), pages = (bc + bankSlots - 1) / bankSlots;
        printf("bank_count %d, %s\n", bc, get(e, i, "bank_page_text").c_str());
        CHECK(bc > bankSlots && bc >= 6 + atoi(ub), "user banks loaded across multiple pages: %d (files %s)", bc, ub);
        char want[32]; snprintf(want, sizeof want, "1 / %d", pages);
        CHECK(get(e, i, "bank_page_text") == want, "bank page text %s", get(e, i, "bank_page_text").c_str());
        e->set_param(i, "bank_page_next", "1");
        snprintf(want, sizeof want, "2 / %d", pages);
        CHECK(get(e, i, "bank_page_text") == want && !get(e, i, "bank_slot_1").empty(), "page 2: %s, first tile \"%s\"", get(e, i, "bank_page_text").c_str(), get(e, i, "bank_slot_1").c_str());
        e->set_param(i, "bank_page_prev", "1");
        bool sub = false;
        for (int pg = 0; pg < pages; ++pg) {
            for (int k = 1; k <= bankSlots; ++k) {
                const auto key = "bank_slot_" + std::to_string(k);
                if (get(e, i, key.c_str()).find('/') != std::string::npos) sub = true;
            }
            if (pg + 1 < pages) e->set_param(i, "bank_page_next", "1");
        }
        for (int pg = pages; pg > 2; --pg) e->set_param(i, "bank_page_prev", "1");
        CHECK(sub, "a sub-folder bank is listed as <folder>/<file>");
        for (int page = 1; page < 4; ++page) e->set_param(i, "patch_page_next", "1");
        e->set_param(i, "bank_slot_1", "1");
        const int userPresetCount = atoi(get(e, i, "preset_count").c_str());
        const int userPatchPages = (userPresetCount + 31) / 32;
        const auto pageText = "PAGE " + std::to_string(userPatchPages) + " / " + std::to_string(userPatchPages);
        CHECK(userPresetCount > 0 && get(e, i, "patch_page_text") == pageText && !get(e, i, "patch_slot_1").empty(),
              "the selected user bank has %d presets and shows %s", userPresetCount, get(e, i, "patch_page_text").c_str());
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
        CHECK(get(e, i, "bank_index") == std::to_string(bankSlots) && get(e, i, "bank_slot_1_on") == "1", "page 2 tile 1 -> bank %s \"%s\"", get(e, i, "bank_index").c_str(), get(e, i, "bank_name").c_str());
        e->set_param(i, "bank_index", "0");
        CHECK(get(e, i, "preset_count") == "128", "ROM bank preset count is available immediately");
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
        CHECK(get(e, i, "bank_page_text").rfind("1 /", 0) == 0, "picking bank A follows to page 1: %s", get(e, i, "bank_page_text").c_str());
    }

    // INIT button: the ROM's own init single
    e->set_param(i, "init_patch", "1");
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    CHECK(get(e, i, "bank_index") == "0" && get(e, i, "preset") == "126" && get(e, i, "preset_name").find("Init") != std::string::npos, "INIT -> bank %s preset %s \"%s\"",
          get(e, i, "bank_index").c_str(), get(e, i, "preset").c_str(), get(e, i, "preset_name").c_str());

    // state
    const std::string cut0 = get(e, i, "cutoff"), bank0 = get(e, i, "bank_index"), pre0 = get(e, i, "preset");
    std::string st = get(e, i, "state");
    CHECK(!st.empty() && st.size() < 8000, "state %zu bytes (wrapper buffer 8192)", st.size());
    e->destroy(i);
    i = e->create(argv[1]);
    e->set_param(i, "state", st.c_str());      // while booting: replayed once the emulator is up
    CHECK(get(e, i, "state") == st, "state is saved while waiting for boot");
    waited = 0;
    while (get(e, i, "is_loading") == "1" && waited < 600) { std::this_thread::sleep_for(std::chrono::milliseconds(100)); waited++; }
    CHECK(get(e, i, "state") == st, "state is saved after boot, before the first render");
    std::this_thread::sleep_for(std::chrono::milliseconds(800));
    render_rms(e, i, 0.5);
    CHECK(get(e, i, "cutoff") == cut0 && get(e, i, "bank_index") == bank0 && get(e, i, "preset") == pre0, "state restored cutoff %s bank %s preset %s",
          get(e, i, "cutoff").c_str(), get(e, i, "bank_index").c_str(), get(e, i, "preset").c_str());

    if (singleRom) {
        e->set_param(i, "state", pausedState.c_str());
        render_rms(e, i, 0.5);
        CHECK(saved_cutoff(get(e, i, "state")) == pausedCutoff &&
              get(e, i, "cutoff") == std::to_string(pausedCutoff), "the edit saved while paused restores in a new instance");
        e->destroy(i);
        printf(fails ? "FAILED\n" : "PASSED (one ROM)\n");
        return fails ? 1 : 0;
    }

    // ROM switch: stepping the knob must not restart the emulator once per step (that crashed Ableton Live); the emulator
    // restarts once, after the value has stayed put for a moment
    {
        const std::string model0 = get(e, i, "rom_model");
        const int nroms = atoi(get(e, i, "rom_count").c_str());
        CHECK(nroms >= 2, "rom_count %d (needs two ROMs in roms/ for this phase)", nroms);
        for (int k = 0; k < 8; k++) { e->set_param(i, "rom_index", std::to_string(k).c_str()); render_rms(e, i, 0.1); }
        e->set_param(i, "rom_index", "1");
        render_rms(e, i, 0.3);
        CHECK(get(e, i, "is_loading") == "0" && get(e, i, "rom_model") == model0, "knob stepped 0..7: still on Virus %s, no restart yet", model0.c_str());
        CHECK(get(e, i, "rom_name").find("switching") != std::string::npos, "status \"%s\"", get(e, i, "rom_name").c_str());
        for (int k = 0; k < 120 && get(e, i, "rom_model") == model0; k++) render_rms(e, i, 0.1);
        for (int k = 0; k < 120 && get(e, i, "is_loading") == "1"; k++) render_rms(e, i, 0.1);
        render_rms(e, i, 0.5);
        CHECK(get(e, i, "rom_model") != model0 && get(e, i, "rom_name") == "Virus C", "switched once, live: Virus %s \"%s\"", get(e, i, "rom_model").c_str(), get(e, i, "rom_name").c_str());
        e->midi(i, on, 3);
        double r2 = render_rms(e, i, 1.0);
        e->midi(i, off, 3);
        CHECK(r2 > 0.001, "new ROM sounds, rms %.4f", r2);
        std::string st2 = get(e, i, "state");
        e->destroy(i);
        i = e->create(argv[1]);
        e->set_param(i, "state", st2.c_str());
        // a host also restores the saved parameter values one by one: rom_index arrives as a plain parameter, after the boot
        for (waited = 0; get(e, i, "is_loading") == "1" && waited < 600; waited++) std::this_thread::sleep_for(std::chrono::milliseconds(100));
        e->set_param(i, "rom_index", "1");
        for (int k = 0; k < 120 && get(e, i, "rom_name") != "Virus C"; k++) render_rms(e, i, 0.1);
        for (int k = 0; k < 120 && get(e, i, "is_loading") == "1"; k++) render_rms(e, i, 0.1);
        render_rms(e, i, 0.5);
        CHECK(get(e, i, "rom_name") == "Virus C", "reload with state + parameter restore -> \"%s\"", get(e, i, "rom_name").c_str());
    }

    // a plugin reload: MPC restores only the saved parameter (rom_index), no state chunk
    {
        e->destroy(i);
        i = e->create(argv[1]);
        for (waited = 0; get(e, i, "is_loading") == "1" && waited < 600; waited++) std::this_thread::sleep_for(std::chrono::milliseconds(100));
        e->set_param(i, "rom_index", "1");
        for (int k = 0; k < 120 && get(e, i, "rom_name") != "Virus C"; k++) render_rms(e, i, 0.1);
        for (int k = 0; k < 120 && get(e, i, "is_loading") == "1"; k++) render_rms(e, i, 0.1);
        render_rms(e, i, 0.5);
        CHECK(get(e, i, "rom_name") == "Virus C", "parameter-only restore switches the ROM: \"%s\"", get(e, i, "rom_name").c_str());
    }

    // the ROM choice alone (no patch ever touched) must survive a save and reload: MPC keeps only the state chunk
    {
        i = e->create(argv[1]);
        for (waited = 0; get(e, i, "is_loading") == "1" && waited < 600; waited++) std::this_thread::sleep_for(std::chrono::milliseconds(100));
        e->set_param(i, "rom_index", "1");
        std::string st3 = get(e, i, "state");
        CHECK(!st3.empty(), "state is not empty after choosing a ROM with no patch touched (%zu bytes)", st3.size());
        e->destroy(i);
        i = e->create(argv[1]);
        e->set_param(i, "state", st3.c_str());
        for (waited = 0; get(e, i, "is_loading") == "1" && waited < 600; waited++) std::this_thread::sleep_for(std::chrono::milliseconds(100));
        for (int k = 0; k < 40 && get(e, i, "rom_name").find("Virus C") == std::string::npos; k++) render_rms(e, i, 0.25);
        render_rms(e, i, 0.5);
        CHECK(get(e, i, "rom_name") == "Virus C", "ROM-only state restored: \"%s\"", get(e, i, "rom_name").c_str());
    }
    e->destroy(i);
    printf(fails ? "FAILED\n" : "PASSED\n");
    return fails ? 1 : 0;
}
