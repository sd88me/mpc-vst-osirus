# Pad Favourites

## Operation

In the MPC plugin track, stop the transport. In Pad Perform, select Chromatic and set the lowest row so pad 1 shows C0 and pad 2 shows C#0. Select bank A or use the octave controls to reach those notes. On the plugin's BANKS page, select a range under PAD FAVOURITES. The sixteen pads select the sixteen favourite slots in that range. Empty slots leave the current sound in place. Select OFF to play those notes again. The control opens on OFF when a project is loaded. It shares the same slots as the track's PRESET selector.

The control appends a non-automatable parameter. The VST identity and previous parameter indices stay stable, and the plugin still reads previous project states and version 1 favourite files. The first successful favourite edit writes the sparse version 2 format.

## Verification

- **PAR-02 · Pass, isolated MIDI routing test on Windows.** All 64 slots, channel handling, note-on and note-off pairs, empty request state, normal notes, and playback bypass were checked for this implementation.
- **BLD-01 · Pass, ARM64 QA artifact.** The SDK validator accepted the packaged binary and skin. Hardware evidence is tracked in the shared MPC One Gen 2 queue.
- **CNT-02 and UI-02 · Pass, MPC One Gen 2 firmware 3.10.1.12, queue ticket 13.** The two legacy favourites recalled through PRESET and through the touchscreen Pad Perform grid. The displayed cutoff was 27 for slot 1 and 63 for slot 2.
- **STA-03 · Pass for the legacy project fixture.** The reopened project showed DirectbsSV with cutoff 11 and output 70. The fixture is a copy of `A Release Bounce.xpj` and reopened with PAD FAVOURITES on OFF.
- **Physical pad confirmation and STA-04 · Pending.** The original installation and project hashes were verified after the temporary test. Saving a new project and checking playback, automation and Q-Links were outside this run.

See the [1.1.0 follow-up](2026-12-05-release-1.1.0-follow-up.md#pads-q-links-and-automation) for the later physical pad confirmation, Q-Link check and recorded automation playback.
