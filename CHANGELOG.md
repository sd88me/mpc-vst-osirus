# Changelog

## 1.1.3

- Removed Pad Favourites (recalling favourites from the pads). The PRESET menu and +FAV are unchanged.

## 1.1.2

### Fixes

- Fix a freeze (MPC stops responding) when several copies or a project load: parameter updates now reach MPC at a steady pace (the JV-880 2.0.6 fix). Knobs can take a few seconds to catch up after a patch change. Check: `tests/flood.sh`.

## Unreleased

### Gearmulator

- Update to Gearmulator 2.2.30 and carry forward the ARM64 JIT, DSP mappings, and sample-timed MIDI bridge. [Local migration checks](docs/tests/2026-12-06-gearmulator-2.2.30.md)

### Fixes

- Keep captured pads from retriggering on repeated note-on events, reject invalid favourite banks, and exclude private ROMs, banks and favourites from catalogue archives. [Regression checks](docs/tests/2026-12-06-preset-and-release-checks.md)

## 1.1.1

- Move emulator workers onto available efficiency cores when a fourth DSP uses the spare performance core. Preserve the 1,152-frame live reserve and report an empty PCM buffer accurately from startup.
- Qualify playback, project state and Arranger bounce on the MPC One Gen 2 with Virus C. Run the five-minute four-instance hardware harness with zero underruns and zero missed render deadlines. [MPC One Gen 2 qualification](docs/tests/2026-12-06-release-1.1.1.md)

## 1.1.0 candidate changes

See the [1.1.0 candidate qualification record](docs/tests/2026-12-05-release-1.1.0.md) for package hashes and test results.

### Presets

- Recall the plugin's favourites from physical pads with the optional Pad Favourites control on BANKS. [Setup and compatibility checks](docs/tests/2026-12-04-pad-favourites.md)

- Add RELOAD and favourite controls to PLAY. Preserve favourite slot numbers and the Virus model marker, allow renaming with a full list, and commit MIDI Bank Select with a valid Program Change for both CC 0 and Virus CC 32. [Preset compatibility checks](docs/tests/2026-12-04-preset-compatibility.md)

### Emulation engine

- Update the Virus engine to Gearmulator 2.2.28 with the bundled MPC Plugin SDK 1.1. Port the MPC audio queues, DSP memory handling, ARM64 division path and sample-timed MIDI bridge to the new engine.

### Transport and audio bounce

- Follow the MPC's tempo and song position for clock-synced patches. Handle playback, stop, loops, seeks and tempo changes, and use incoming MIDI clock when host timing is unavailable.
- Render **Bounce to Audio Track** offline when the host requests it or when Osirus detects the One G2 Arranger's accelerated rendering. Schedule MIDI at its target sample, preserve note timing across takes, and return to the real-time path after each render.
- Append the non-automatable `Arm Bounce` parameter as a manual fallback. Existing parameter IDs and Q-Link assignments keep their positions.

### CPU and real-time audio

- Measure DSP CPU per instance. Distribute DSP threads across available fast cores, move emulator workers to a spare fast core when available, and respect the host's CPU affinity.
- Wake the emulator for audio demand and control events. Copy audio in contiguous blocks, reduce per-frame bookkeeping, and let the emulator wait when the output queue is full.
- Keep the configured reserve for live callbacks, including after note release. Render offline in chunks sized to fit the DSP ring. [Engine and bounce validation](docs/tests/2026-12-01-engine-and-bounce.md)
- Add an experimental 1,536-frame live reserve for four-instance tests. The 60-second preset sweep still recorded dropouts, and the setting adds 17.41 ms of queue latency at 44.1 kHz. [Four-instance verification](docs/tests/2026-12-05-four-instance-reserve.md)
- Default to a 1,152-frame live reserve in the ARM64 build and use the spare fast core when a fourth DSP would otherwise share a core. [Hardware results](docs/tests/2026-12-05-four-instance-reserve.md#release-build-default)
- Emit fewer ARM64 instructions for short DSP56300 `REP DIV` sequences, with a guarded rotation for bounded division by `0x400`.
- Wake the interface worker when controls change, poll less often at idle, and resume the faster refresh while controls settle.
- Add opt-in traces that correlate host callbacks, preset recalls, PCM ring fill and DSP production time. [CPU benchmark](docs/cpu-benchmark.md#trace-preset-changes-in-the-mpc-application) · [Verification](docs/tests/2026-12-04-performance.md)

### Memory improvements

- Share matching ROM images and read-only user-bank patches across instances. Validate ROMs one at a time and cap imported bank files at 128 patches.
- Allocate fallback DSP RAM only if the MMU mapping fails, construct only the active audio peripherals and release temporary boot data after transfer. Keep unused Linux DSP scratch pages nonresident until accessed.
- Allocate JIT metadata and recycled blocks on demand, size the dispatch table to the required address ranges and skip the interpreter opcode cache in JIT builds.
- Allocate JIT cache pages on first use and keep shared default function-table views unlocked on Linux. Disable the optional JIT optimizer on ARM64 to address cold-note compilation stalls. [Engine and bounce validation](docs/tests/2026-12-01-engine-and-bounce.md)
- Use 1,024-frame DSP audio rings by default on MPC. Store two sample slots inline per queue entry and allocate additional storage for wider frames.
- Identify JIT dispatch mappings separately in Linux memory captures and add a smaller dispatch-page build for comparison. Add a Galaxpel asset inventory for the 101-frame skins. [Memory benchmark](docs/memory-benchmark.md#dispatch-pages-and-galaxpel)

### Galaxpel skin

- Use the original 101-frame Galaxpel knob animation. [Animation check](docs/tests/2026-12-02-galaxpel.md)
- Share menu button images by size and display option labels separately. Draw large solid regions of pages and menu panels with native fills while preserving the original artwork pixels. Dense pages use a single background image.
- Adjust knob-value spacing and keep pop-ups and the favourites keyboard in the foreground. Reposition both oscillator Wave menus, MOD Source 4 and Chorus LFO Shape so their borders and Q-Link highlights remain visible.

### Fixes

- Correct the DSP virtual memory reservation size and release the full Linux mapping when an instance closes, including after partial setup.
- Stop and join workers during shutdown, including when an instance is removed during startup or a ROM switch. Release the shared caches when the last instance closes.
- Preserve edited presets when saving or restoring a project during DSP startup or while audio processing is paused.
- Save pending editor changes while the DSP is confirming a preset, discard edits from the previous preset on selection and retain pending host MIDI in order. [Engine and bounce validation](docs/tests/2026-12-01-engine-and-bounce.md)
- Clear buffered samples when the host sample rate changes.

### Build, tests and diagnostics

- Bundle MPC Plugin SDK 1.1 and its MIT licence for reproducible builds and tests. Allow alternate SDK checkouts through `MPC_SDK`.
- Add MIDI clock and offline MIDI tests, extend VST bounce and shutdown coverage at 44.1 and 48 kHz, and test the new ARM64 division paths.
- Extend `osirus_soak` with multiple instances, idle and playing workloads, CPU and render-time measurements, and note onset. Enable Linux JIT symbol output with `OSIRUS_PERF_JIT=1`.

See the [MPC CPU and latency benchmarks](docs/cpu-benchmark.md) and [MPC memory measurements](docs/memory-benchmark.md) for results and test scope.
