#pragma once

#include <array>
#include <atomic>
#include <cstdint>

// Pad Perform's chromatic C0 notes, ordered from physical pad 1 to 16.
class PadFavourites
{
public:
    enum class MidiResult { Pass, Consume, Recall };

    void setBank(int bank) { request_.store(bank >= 1 && bank <= 4 ? bank << 8 : 0); }
    bool pending() const { return (request_.load() & 0xff) != 0; }
    int take() { return (request_.fetch_and(~0xff) & 0xff) - 1; }

    MidiResult midi(const uint8_t* data, int size, bool canRecall)
    {
        if (size != 3 || data[1] < 24 || data[1] >= 40) return MidiResult::Pass;
        const int type = data[0] & 0xf0;
        if (type != 0x80 && type != 0x90) return MidiResult::Pass;

        const int pad = data[1] - 24;
        auto& note = notes_[data[0] & 0x0f][pad];
        if (type == 0x80 || data[2] == 0)
        {
            const bool captured = note == Note::Captured;
            note = Note::Idle;
            return captured ? MidiResult::Consume : MidiResult::Pass;
        }
        // A note already sent to the synth keeps its normal release across mode changes.
        int request = request_.load();
        const int bank = request >> 8;
        if (canRecall && bank && note != Note::Played)
        {
            const int selection = ((bank - 1) * 16 + pad + 1) | (bank << 8);
            while ((request >> 8) == bank)
            {
                if (request_.compare_exchange_weak(request, selection))
                {
                    note = Note::Captured;
                    return MidiResult::Recall;
                }
            }
        }
        if (note == Note::Captured) return MidiResult::Consume;
        note = Note::Played;
        return MidiResult::Pass;
    }

private:
    // The high byte holds the bank; the low byte holds the latest pending slot, plus one.
    std::atomic<int> request_{0};
    enum class Note : uint8_t { Idle, Played, Captured };
    std::array<std::array<Note, 16>, 16> notes_{}; // Audio thread only.
};
