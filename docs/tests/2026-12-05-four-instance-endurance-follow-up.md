# Four-instance Osirus endurance follow-up

The [1.1.0 endurance run](2026-12-05-release-1.1.0-follow-up.md#four-instance-endurance) recorded 7 live PCM underruns on instance 4 with no render deadline misses. The follow-up used the same MPC One Gen 2, firmware 3.10.1.12, Virus C, 44.1 kHz, 128-frame callbacks, a two-second warm-up, and simultaneous recalls every 0.5 seconds.

## Scheduling and reserve

On this MPC, the standard placement assigns the four Osirus DSP threads to cores 4–7. The fourth DSP shares core 7 with the MPC audio threads and the first Osirus emulator worker. The stock diagnostic run recorded no new underrun in five minutes. Its fourth worker still took up to 16.86 ms inside a production call. The minimum reported PCM reserve for that instance was 406 frames before a read. Earlier [scheduling captures](2026-12-05-four-instance-reserve.md#scheduling-diagnostics) recorded long stretches off CPU during DSP JIT work. Those captures were made at a different reserve depth.

The separate three-minute 1.1.0 trace from ticket 94 shows a near miss at the first simultaneous recall, about 2.50 s after rendering began, including warm-up. All four PCM producers went 20.16–23.36 ms between writes. The next production calls took 18.22–20.80 ms, with 0–1 µs in the preceding semaphore wait. Around the lowest reserves, rendering still called back every 2.85–2.96 ms. Two instances reached 143 frames just before a 128-frame read. The capture therefore shows a short supply of new PCM during a recall at normal callback pace. The trace recorded no omitted events and no underruns.

The change distributes the four emulator workers across allowed efficiency cores when an Osirus DSP takes the spare performance core. The four DSPs stay on performance cores. This removes the plugin's extra worker from core 7 and keeps the 1,152-frame reserve. The ring minimum now preserves a measured zero until the next profiling reset. The old minimum could discard a zero and therefore could not rule out a completely empty buffer.

The follow-up separates the observed PCM starvation from its exact trigger. The original seven events had no per-incident trace, so the scheduling interval that led to each of those shortages is unknown.

## Placement comparison

Ticket 95 ran two instrumented five-minute sweeps. Both placed the four DSPs on cores 4–7. The reference placed the emulator workers on the same cores. The split build placed one emulator worker on each of cores 0–3. Each run rendered 103,359 measured blocks with a 2.902 ms deadline.

| Placement | Underruns by instance | Instance 4 minimum PCM reserve | Render p99 / maximum | Process CPU |
| --- | --- | ---: | ---: | ---: |
| Stock | 0 / 0 / 0 / 0 | 406 frames | 48.71 / 2,171.78 µs | 153.63% |
| DSP and emulator split | 0 / 0 / 0 / 0 | 520 frames | 23.33 / 1,078.02 µs | 181.84% |

Neither run exceeded the render deadline. The first note arrived after 34.81 ms on all eight instances measured. Process CPU is a percentage of one core. The slower emulator cores took a larger fraction of a core to do their part, and the stock run also measured lower DSP CPU and different output RMS on two instances. These are two observations under the same test instructions, with variable synthesis and CPU load.

## Uninstrumented endurance

The split placement completed two five-minute sweeps with build 1 of the correction (ticket 96). The two sweeps measured a combined 206,718 callback blocks. All four instances were free of underruns in each sweep. The combined render maxima were 0.855 ms and 2.367 ms, versus the 2.902 ms deadline. Instance 4's lowest reserves were 210 and 466 frames. The first note arrived at 34.81 ms in both runs. Process CPU was 182.19% and 182.36% of one core.

Build 2 also initializes the profiling minimum when the engine object is first created and reports the QA archive's version through the VST interface. The endurance harness resets profiling after its warm-up, so this initialization change affects ordinary startup diagnostics.

Ticket 97 tested build 2 on 6 December 2026. **PERF-01 and PERF-02 passed in the ARM64 harness on the MPC.** The five-minute run recorded 0 / 0 / 0 / 0 underruns and zero render deadline misses across 103,359 measured blocks. The combined render took 23.92 µs at p99 and at most 1,516.98 µs, on a 2,902.49 µs deadline. First-note onset was 34.81 ms on all instances. Process CPU was 176.37% of one core, compared with 170.05% on the historical 1.1.0 run. Instance 4's minimum available PCM was 331 frames before a read.

| QA build 2 artifact | SHA-256 |
| --- | --- |
| `Osirus-1.1.1-mpc-sdk-qa-r2.zip` | `f8f4853c764e71ab5bf903cd23c0d88723a92c86bb6d8e986efd44cfc17e9519` |
| SDK module | `7568122175a5170f56a6b3f12c619199a198de5f07a377fc555d7e4484f00ca0` |
| Native soak executable | `667b361fce8c33b818b31623c4578fa9566e0e047fac1aa7650ae0a99cffa44f` |

The exact VST module passed paced note playback and cutoff automation replay after reopening its state. The generic SDK host reported two warnings. Its initial note probe produced silence and its re-saved state chunk differed byte for byte. It reported no failures and verified that all 353 parameter values were restored. The paced VST test produced audio before and after restoring state. The linked engine also passed the two-instance preset test with stdout locked, and the linked host tests passed live callback bursts and explicit offline rendering at 44.1 kHz and 48 kHz. A fresh single-instance engine run reported a 772-frame minimum before any profiling reset.

The extracted archive passed strict ARM64 SDK validation with its exact module's parameter dump, with zero errors and zero warnings. VST identity, I/O, program definitions and parameter fields matched 1.1.0, apart from the new version and three display strings captured at different stages of asynchronous ROM startup. On cleanup, the test directory was removed, the existing installed module matched its original hash, and the MPC application service was active.
