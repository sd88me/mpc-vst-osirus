#include "pad_favourites.h"

#include <cassert>

namespace {
using Result = PadFavourites::MidiResult;

Result send(PadFavourites& pads, uint8_t status, uint8_t note, uint8_t velocity, bool canRecall = true)
{
    const uint8_t event[] = {status, note, velocity};
    return pads.midi(event, 3, canRecall);
}
}

int main()
{
    PadFavourites pads;
    assert(send(pads, 0x90, 24, 100) == Result::Pass);
    pads.setBank(1);
    assert(send(pads, 0x80, 24, 0) == Result::Pass);
    for (int bank = 1; bank <= 4; ++bank)
    {
        pads.setBank(bank);
        for (int pad = 0; pad < 16; ++pad)
        {
            assert(send(pads, 0x91, 24 + pad, 100) == Result::Recall);
            assert(pads.pending());
            assert(pads.take() == (bank - 1) * 16 + pad);
            assert(!pads.pending());
            assert(send(pads, 0x91, 24 + pad, 0) == Result::Consume);
        }
    }

    assert(send(pads, 0x90, 23, 100) == Result::Pass);
    assert(send(pads, 0x90, 40, 100) == Result::Pass);
    assert(send(pads, 0xb0, 24, 1) == Result::Pass);
    assert(send(pads, 0x90, 24, 100, false) == Result::Pass);
    assert(send(pads, 0x80, 24, 0) == Result::Pass);
    assert(!pads.pending());

    assert(send(pads, 0x90, 24, 100) == Result::Recall);
    assert(send(pads, 0x90, 25, 100) == Result::Recall);
    assert(pads.take() == 49);
    assert(send(pads, 0x80, 24, 0) == Result::Consume);
    assert(send(pads, 0x90, 24, 100) == Result::Recall);
    pads.setBank(0);
    assert(pads.take() == -1);
    assert(send(pads, 0x90, 24, 100) == Result::Consume);
    assert(send(pads, 0x80, 24, 0) == Result::Consume);
    assert(send(pads, 0x90, 24, 100) == Result::Pass);
    assert(send(pads, 0x80, 24, 0) == Result::Pass);
    pads.setBank(-1);
    assert(send(pads, 0x90, 24, 100) == Result::Pass);
    assert(send(pads, 0x80, 24, 0) == Result::Pass);
    pads.setBank(5);
    assert(send(pads, 0x90, 24, 100) == Result::Pass);
    assert(!pads.pending());
}
