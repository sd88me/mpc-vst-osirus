# Osirus live output reserve at four instances

The MPC One Gen 2 ran firmware 3.10.1.12 with kernel 6.18.44-imb-2026-08-10-rt6. Its four efficiency cores have a 1.8 GHz rated maximum and its four performance cores have a 2.4 GHz rated maximum. The harness used Virus C, 44.1 kHz, 128-frame callbacks, a two-second warm-up, and simultaneous preset changes every 0.5 seconds. CPU is expressed as a percentage of one core. The block deadline was 2.90 ms.

## Reproduction and isolation

The 64 KiB dispatch candidate with a 768-frame live reserve recorded 5 dropouts in 15 seconds of held notes and 19 and 28 dropouts in two 15-second preset sweeps. The first and fourth DSP threads normally shared core 4. In a separate pair of 15-second sweeps per placement, the original placement recorded 28 and 12 dropouts. Allowing all DSP threads to migrate within cores 4–6 recorded 25 and 30. Moving the fourth DSP onto core 3 recorded 3,793 and 3,869. Putting it on core 7 recorded 3 and 19. Core 7 is reserved for the host, so that comparison ran in the isolated harness only.

## 1,536-frame option

The candidate increases the host-facing stereo PCM ring from 1,024 to 2,048 frames, adding 4 KiB per instance. The internal 1,024-frame DSP rings and the 64 KiB JIT dispatch blocks stay the same. The initial prototype preserved the requested offline block size and added 768 frames of live headroom, equivalent to 17.41 ms at 44.1 kHz.

| Workload | Reserve | Duration | Dropouts | Process CPU | Callback p99 / maximum |
| --- | ---: | ---: | ---: | ---: | ---: |
| Four instances, preset recalls | 768 frames | 15 s | 16 | 161.54% | 61.25 / 1,081.22 µs |
| Four instances, preset recalls | 1,536 frames | 15 s | 0 | 161.03% | 60.96 / 1,106.89 µs |
| Four instances, preset recalls | 1,536 frames | 30 s | 0 | 174.87% | 60.67 / 1,190.58 µs |
| Four instances, held chord | 1,536 frames | 15 s | 0 | 160.84% | 53.38 / 1,050.58 µs |
| Two instances, preset recalls | 1,536 frames | 9 s | 0 | 84.90% | 45.21 / 51.33 µs |

The first note appeared at 43.51 ms on all instances in these candidate runs. The reference measured 26.10–33.24 ms in the matching preset run. The same candidate and reference produced identical RMS for the held chord in these runs.

The experimental build option is `OSIRUS_LIVE_RESERVE_FRAMES=1536` in the shell build, or `-DOSIRUS_LIVE_RESERVE_FRAMES=1536` for direct CMake builds. The reference build for this comparison used 768 frames. The ARM64 QA package was linked with Zig for AArch64 glibc 2.36 and MPC Plugin SDK 1.1 at `6e75a65` plus the current local source changes.

| Artifact | SHA-256 |
| --- | --- |
| QA ZIP | `a50d047d65d183c9488ef3f96e8e785123755d494176c9537682b38da01e5edf` |
| QA module | `fa1b5abca3ac6f2b787266c0408d613791a055bea095ccc3af7018798aad1f6f` |
| Final 1,536-frame soak executable | `06607420750a202b3326aab1526f0c909e5dde311ae65cfb7305b7b94db39e1e` |

## Exact QA build and endurance

| Case | Status | Result |
| --- | --- | --- |
| BLD-01 | Pass | The module loaded in the SDK host. VST identity, I/O, 64 program definitions and all 352 existing parameter definitions match the 768-frame reference. The local Pad Favourites work adds parameter 352. |
| BLD-02 | Pass for ARM64 | The extracted archive passed the ARM64-specific validator against the exact module's parameter dump with zero errors and warnings. The generic validator reports that `file32` is missing. |
| AUD-03 | Pass in the harness | Explicit offline rendering and live callback bursts delivered audio without additional dropouts at 44.1 and 48 kHz. |
| PERF-01 | Fail | Over 60 seconds of preset recalls, the candidate recorded 37, 0, 0 and 39 dropouts across the four instances. CPU was 160.95%. Render p99 and maximum were 45.79 µs and 1,662.54 µs. First onset was 43.51 ms. |
| PERF-02 | Fail | The short trials passed, then the 60-second run missed audio. Paused four-instance PSS was 39,263 KiB with the reference and 39,715 KiB with the candidate. With no shared or private hugetlb pages in either run, locked memory was 18,303 and 18,431 KiB respectively. |
| AUD-05 | Not run | The 1,536-frame package did not qualify for promotion. Its Arranger bounce and audio replay after reopening still require a test in the MPC application. |

Shared queue ticket 29 records the hardware checks. The application PID stayed unchanged and the temporary test directory was removed.

## Scheduling diagnostics

The four complete instrumented traces recorded 12 PCM shortfalls while the callback intervals stayed close to 2.90 ms. Near those shortfalls, several chunks spent 16.9–21.2 ms in the engine's production call and 0–1 µs in the preceding semaphore wait. Nearby preset recalls completed in 7–11 µs. Several shortfalls preceded the first preset recall. The observations place the stalls inside production, including the first chord.

An ARM64 helper applied round-robin scheduling at priority 1 to selected harness threads for a 30-second test. The stock run recorded 23 dropouts. The run with four DSP threads changed to round-robin recorded 328. Changing the four emulator threads as well recorded 52. This intervention was confined to the harness. Osirus retains the existing scheduling policy, and four-instance endurance remains open.

The same session ran the automatic bounce and return-to-live host regression on the 768- and 1,536-frame configurations at 44.1 and 48 kHz. Both passed: each rate produced repeatable first-note placement, no late or dropped MIDI events, and no new underruns. Ending a bounce through suspension restored live processing with the configured reserve.

Ticket 37 tested a source-copy experiment with a 3,072-frame live reserve and a 4,096-frame host-facing PCM ring. In matched 60-second preset sweeps, the 768-frame reference recorded 91 dropouts and the experiment recorded 19. The two instances sharing one performance core accounted for all 19. CPU was 164.87% for the reference and 164.36% for the experiment. The first note arrived after 78.34 ms with the larger reserve. The experiment was confined to the soak executable and is unqualified for a plugin build.

Tickets 38 and 46 repeated the 768-frame workload for 30 seconds. The PCM-only run recorded 14 dropouts and the JIT-instrumented run recorded 13. In both, traced shortages clustered around the first chord and first preset recall. The traced producer spent up to 22 ms inside a call near a shortage. The JIT probe recorded 119 emissions taking at least 400 µs in elapsed time, including nested emissions. Across those emissions the maximum elapsed time was 3,997 µs and the maximum thread CPU time was 842 µs. The 3,997 µs emission consumed 149 µs of thread CPU. The observed gaps therefore include waiting off CPU during JIT work. Kernel scheduler counters yielded no usable samples, so these captures do not attribute the remaining time to a particular scheduler event. Evidence is in the shared hardware session `2026-12-05-perf-qualification-01`.

Ticket 51 added a 64-instruction JIT block limit to a standalone test build at the same 768-frame reserve. The four-instance harness ran two 60-second preset sweeps per version, in reference/candidate/candidate/reference order. The reference recorded 145 and 26 dropouts. The candidate recorded 132 and 162, with measured first onsets of 26.10–37.53 ms. The candidate failed the two-take, zero-dropout threshold. The experiment is confined to the harness. Application bounce for a corrected module remains pending.

## Dedicated DSP core follow-up

Ticket 63 compared the 768-frame reference on three fast cores with a 1,024-frame build on four fast cores. The reference recorded 43 dropouts in the matched 60-second sweep. The candidate completed two 60-second sweeps with four instances and zero dropouts. All eight first-note measurements were 31.90 ms. The scheduler masks confirmed one DSP on each of cores 4, 5, 6 and 7. CPU was 154.30% of one core on the reference, and 172.67% and 168.58% on the candidate.

Ticket 65 loaded the corresponding VST module in the MPC application and confirmed stereo live playback. Its 96-bar bounce ended with an application restart and the internal-error recovery dialog. The test module was unmounted after recovery. The installed module and protected source project matched their recorded SHA-256 values.

Ticket 67 used the fourth core only when a fourth DSP was assigned, preserving the original emulator placement for smaller instance counts. With 1,024 frames it produced zero and one dropouts across two 60-second runs, all first attacks at 31.90 ms. Evidence is in hardware session `2026-12-05-perf-closure-01`.

Ticket 68 kept that placement and increased the reserve to 1,152 frames. Both four-instance, 60-second preset sweeps completed with zero dropouts. The eight first onsets were 34.81 ms. Total CPU was 164.84% and 166.02% of one core. The associated ARM64 VST passed package validation with zero errors and zero warnings. Ticket 69 uses a 96-bar fixture with the same two Osirus tracks and note events, with prior audio renders removed.

Ticket 69 passed REL-01 and AUD-05 on MPC firmware `3.10.1.12`. The loaded VST SHA-256 was `c7c1b1ba590a7abf12fcbcf6e64ebc8768a0bfd1929ecbd56c9e885dcc1d76dc`. The bounce produced 8,467,200 stereo PCM24 frames at 44.1 kHz and began at pulse zero. After reopening, the 192-second audio clip played in stereo with both Osirus tracks muted. The MPC reported Low Memory at 80% after bounce and 83% on reopen. The source project and original module passed hash checks on restoration.

Ticket 70 passed REL-01 and AUD-05 with the same VST on a full copy of the ticket 65 project, including its project data. The bounce was started during live playback. The resulting 192-second file had signal above −60 dBFS in every one-second window, began at pulse zero and replayed in stereo after reopening with both Osirus sources muted. Both the ring reserve and core placement differ from ticket 65. The candidate remains a QA build.

## Release build default

The shell and fresh CMake ARM64 builds now select a 1,152-frame live reserve. The spare fast core is used only when a fourth DSP would otherwise share a core and the inherited affinity includes the spare. The x86 host build still defaults to 768 frames. The 768- and 1,536-frame comparison configurations remain selectable.

A fresh Release configuration selected the standard 1,024-frame DSP ring and 16,384-entry JIT dispatch blocks with the 1,152-frame live reserve. It built the ARM64 engine, soak and unit-test executables from the repository sources. The resulting ARM64 VST SHA-256 is `f9f75bf148ee9ac402dc0d01327d1bd002a5fb5049e1e94e20e96be9ba88d8a6`. The extracted package passed validation with zero errors and zero warnings.

Ticket 73 recorded one dropout on the third DSP in its first 60-second run and zero in its second. All eight first attacks were 34.81 ms. The MIDI clock, boot-cache, live-burst and explicit offline checks passed in the same reservation. The follow-up changes emulator placement during DSP overflow. It prefers cores with fewer DSPs, then cores with fewer emulator threads, keeping each emulator off its own DSP core. The spare fast core remains reserved until a DSP needs it.

Ticket 75 passed two 60-second preset sweeps with four instances and zero dropouts. The four DSP threads occupied cores 4–7, with one emulator thread on each fast core as well. All eight first attacks were 34.81 ms. Process CPU was 155.67% and 170.46% of one core. Host render maxima were 2.101 ms and 2.029 ms against a 2.902 ms callback interval at 44.1 kHz and 128 frames. The MIDI clock and boot-cache tests passed. The host simulator passed the live-burst and explicit offline checks at 44.1 and 48 kHz. The revised VST archive passed with zero validation errors and zero warnings. Evidence is in hardware session `2026-12-05-release-followup-01`.

Ticket 76 loaded the revised VST, SHA-256 `25a908600971b823e1a7377002867ae0013f9e6eddd58ed47ad5743d8bee2dea`, in the MPC application. The full copy of the 96-bar project completed the Arranger bounce after live playback. The clip started at pulse zero and held 8,467,200 stereo PCM24 frames at 44.1 kHz. Each one-second window had a peak above −60 dBFS. The saved project muted both Osirus tracks. After reopening, the soloed bounce track played in stereo. The temporary package was removed and the original module and source project passed their hash checks.
