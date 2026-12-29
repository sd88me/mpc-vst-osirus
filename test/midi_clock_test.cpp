#include "mpc_midi_clock.h"
#include "mpc_offline_midi.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

using osirus::MpcMidiClock;
using namespace synthLib;

namespace {

constexpr double dspRate = 46875.0;

void check(bool condition, const char* description)
{
    if (condition) return;
    std::fprintf(stderr, "FAIL %s\n", description);
    std::exit(1);
}

void steadyClock(double bpm, int hostRate)
{
    MpcMidiClock clock;
    std::vector<int64_t> ticks;
    int starts = 0;
    const int length = static_cast<int>(std::lround(hostRate * 60.0 / bpm * 32));
    for (int frame = 0; frame < length;) {
        const int count = std::min(127, length - frame);
        const double dspStart = frame * dspRate / hostRate;
        const double dspFrames = count * dspRate / hostRate;
        clock.schedule(1, dspStart, dspFrames, dspRate, frame * bpm / (60 * hostRate), bpm, true);
        clock.dispatch(1, std::llround(dspStart + dspFrames), [&](const MpcMidiClock::Event& event) {
            if (event.status == M_TIMINGCLOCK) ticks.push_back(event.frame);
            if (event.status == M_START) ++starts;
        });
        frame += count;
    }
    check(starts == 1, "one MIDI Start at the beginning");
    check(ticks.size() == 32 * 24, "24 clocks per quarter note");
    for (std::size_t tick = 0; tick < ticks.size(); ++tick) {
        const auto expected = std::llround(tick * dspRate * 60.0 / (24 * bpm));
        check(std::abs(ticks[tick] - expected) <= 1, "clock remains aligned to the native sample timeline");
    }
}

} // namespace

int main()
{
    steadyClock(80, 44100);
    steadyClock(120, 48000);

    MpcMidiClock clock;
    const double quarter = 24000;
    std::vector<MpcMidiClock::Event> events;
    const auto collect = [&](const MpcMidiClock::Event& event) { events.push_back(event); };

    clock.schedule(1, 0, quarter, 48000, 0, 120, true);
    clock.dispatch(1, 999, collect);
    check(events.size() == 2 && events[0].status == M_START && events[1].status == M_TIMINGCLOCK,
          "transport and first tick delivered at zero, future ticks wait");
    clock.schedule(1, quarter, 2 * quarter, 48000, 1, 60, true);
    clock.dispatch(1, 3 * quarter - 1, collect);
    check(events.size() == 49 && events[25].frame == quarter && events[26].frame == quarter + 2000,
          "tempo change preserves phase at the block edge");

    events.clear();
    clock.schedule(1, 3 * quarter, 500, 48000, 1.25, 120, true);
    clock.dispatch(1, 3 * quarter, collect);
    check(events.size() == 4 && events[0].status == M_STOP && events[1].status == M_SONGPOSITION &&
          events[1].songPosition == 5 && events[2].status == M_CONTINUE && events[3].status == M_TIMINGCLOCK,
          "loop or seek restarts on the new song position");

    events.clear();
    clock.schedule(1, 3 * quarter + 500, 500, 48000, -1, 0, true);
    clock.schedule(1, 3 * quarter + 1000, 500, 48000, 0, 120, false);
    clock.dispatch(1, 3 * quarter + 1500, collect);
    check(events.size() == 1 && events[0].status == M_STOP && !clock.followsHost(1),
          "missing transport data stops host clock once and leaves MIDI clock available");

    events.clear();
    clock.schedule(1, 1000000, 500, 48000, 0, 120, true);
    clock.schedule(2, 0, 500, 48000, 0, 120, true);
    clock.dispatch(1, 0, collect);
    check(events.empty(), "an old callback does not consume events from the next transport");
    clock.dispatch(2, 0, collect);
    check(events.size() == 2 && events[0].status == M_START && events[1].status == M_TIMINGCLOCK,
          "ROM reload starts with a fresh transport and discards pending events from the previous ROM");

    osirus::MpcOfflineMidi midi;
    std::vector<uint8_t> notes;
    const auto note = [&](int64_t frame, uint8_t status, uint8_t key, uint8_t) {
        check(frame == 32 && key == 48, "offline MIDI keeps the new take's exact frame and key");
        notes.push_back(status);
    };
    check(midi.push(1000, M_NOTEON, 12, 100), "queue MIDI for the old take");
    midi.stop();
    check(midi.push(32, M_NOTEON, 48, 100) && midi.push(32, M_NOTEOFF, 48, 0), "queue simultaneous events");
    midi.dispatch(31, note);
    check(notes.empty(), "events wait for their target frame");
    midi.dispatch(32, note);
    check(notes == std::vector<uint8_t>{M_NOTEON, M_NOTEOFF}, "stop invalidates the old take and preserves new MIDI order");
    std::puts("OSIRUS_MIDI_CLOCK_TEST_OK");
}
