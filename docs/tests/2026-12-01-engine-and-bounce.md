# Osirus engine and bounce validation

The December 1, 2026 ARM64 performance audit used MPC Plugin SDK 1.1 and a Gearmulator 2.2.28 work in progress. The current series starts at `0f8bba9`. The archived Release binary SHA-256 is `8bf2fa2123f8161c817aa94c9a1f7b3a25671eedb43d43fd934bcd1c06d66bd7`. The harness and Release package were built separately. The audit still exercised a 512-frame reserve after note release. The current code keeps a 768-frame live reserve, so these results describe the archived build.

| Case | Environment | Status | Observed |
| --- | --- | --- | --- |
| AUD-04 | ARM64 clock harness | Pass | `osirus_midi_clock_test` reported `OSIRUS_MIDI_CLOCK_TEST_OK`. |
| AUD-03 / AUD-04 | VST harness on MPC, 44.1 and 48 kHz | Pass for tested timing | Two accelerated takes per rate with a pause before tick zero had onsets within one block. The repeated-take log reports zero late or dropped MIDI events. |
| AUD-03 / LIF-01 | Repeated VST harness on MPC | Fail, intermittent | Some runs failed to exit bounce on suspension or resume level-zero live processing. Later runs passed at both rates. The same repeats also include checks of the older 512-frame reserve. |
| STA-01 | Generic ARM64 SDK host | Pass with warning | All 351 parameters restored and the saved chunk was byte-identical. The generic MIDI pass produced silence. Dedicated Release audio was evaluated separately. |
| BLD-02 | SDK 1.1 package validator | Pass | Zero errors and zero warnings. |
| AUD-01 / AUD-03 | Release audio probe on MPC | Pass for audibility | At 44.1 kHz, live and explicit offline runs produced 132,224 frames with RMS 0.079333. The 48 kHz offline probe produced 144,000 frames with RMS 0.079859. The 48 kHz dropout counter started and ended at 1. |
| PERF-01 | Two-instance patch sweep on MPC | Fail for zero dropouts | One candidate pass reported 77.91% of one core, 15.46 µs p99 and 39.67 µs maximum driver render time. Instance dropout counts were 0 and 1. This is a diagnostic result for that pass. |
| AUD-05 | MPC application | Non exécuté for this candidate | The audit ran harnesses. The Arranger clip must be checked with the source muted, including after reopening. |

The audit logs were `suite.log`, `bounce-repeat.log`, `release-audio.log`, `bench.log` and `package-validation.log` under the local `build/performance-audit/` directory. For a repeat, use the same ROM fixture privately, run the clock, engine and VST harnesses at the indicated rates, and record suspension, recovery, dropouts and the reserve reported by the exact build. The current JIT and memory changes still need a matched ARM64 A/B and final candidate audio validation.

## Current sources, December 2

The Windows x64 MinGW G++ 11.2.0 build of `test/midi_clock_test.cpp` returned `OSIRUS_MIDI_CLOCK_TEST_OK` (AUD-04). The build of `src/gearmulator/synthLib/midiInputQueue_test.cpp` with `conditionvariable.cpp` and `win8sync.cpp` exited zero. The queue test verifies FIFO delivery across refills with more events than the fixed ring holds. Both were compiled directly from the current worktree with `-std=c++17 -O2`. These checks require no ROM.
