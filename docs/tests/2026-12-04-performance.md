# Osirus performance diagnostics and JIT dispatch comparison

The ARM64 Release builds use Zig 0.17.1, the AArch64 glibc 2.36 target and MPC Plugin SDK 1.1. Both were built from `6e75a65` with the local source changes in progress. The second build recompiles `jitblockchain.cpp` with 8,192 entries per dispatch block. The reference uses 16,384 entries.

| Dispatch block | ARM64 plugin SHA-256 |
| --- | --- |
| 128 KiB | `fabcc6c3b9251fa19c6f4508cca16d1f5bbcf1a8a2de696e5cbaa9390bf75328` |
| 64 KiB | `d0e69ff6601aaa6c57128813e8049ab272a996597f7b5d9c471c2b2d247816bc` |

## Local checks

| Case | Environment | Status | Observation |
| --- | --- | --- | --- |
| AUD-04 | Windows x64 | Pass | The MIDI clock test printed `OSIRUS_MIDI_CLOCK_TEST_OK`. |
| LIF-01 | Windows x64 | Pass for the boot file cache test | The cache test printed `OSIRUS_BOOT_FILE_CACHE_TEST_OK`. |
| PERF-01 | Windows x64, trace fixture | Pass for capture and analysis | The bounded queue recorded 1,025 render events, reported one intentional omission and detected one PCM shortfall. A separate trace fixture verified the callback interval, DSP duration and latest preset associated with a shortfall. |
| BLD-02 | Windows ARM64 cross-build | Pass for compilation and link | Both Release modules linked. The incremental build changed the dispatch translation unit and relinked the dependent targets. |
| UI-01 | Windows skin generator | Pass for generation and asset inventory | The candidate has 13 tabs and 320 PNGs. The Galaxpel filmstrip has 101 frames and matches the archived fork filmstrip by SHA-256. One RGBA surface per PNG totals 24.32 MiB for the candidate and 76.27 MiB for the 875-PNG reference. |
| BLD-01 | ARM64 QEMU SDK simulator | Pass | Both modules reported the SDK contract and exited cleanly. The clock and boot file cache tests also exited zero. |
| PERF-01 | ARM64 QEMU, 64 KiB JIT unit tests | Pass for generated code | The JIT instruction suite completed with `OSIRUS_ARM64_JIT_UNIT_TESTS_OK`, including the repeated division cases. |
| AUD-03 / PERF-01 | ARM64 QEMU, both variants | Fail for zero underruns | The locked-output preset test, explicit offline test and live-burst test reported underruns. The 128 KiB four-instance soak exceeded the emulator run timeout. Its memory sampler completed before the timeout. |
| BLD-02 / UI-01 | ARM64 package validation | Pass for the advertised ARM64 target | The target validator reported zero errors and zero warnings. The generic SDK validator requires a `file32` entry. Both ZIPs exclude private fixtures and carry the checked ARM64 binaries and 101-frame Galaxpel skin. |

## QEMU memory samples

With four Virus C instances ready, the dispatch mappings accounted for 19,456 KiB of PSS at 128 KiB and 10,752–10,816 KiB at 64 KiB. Each variant contributed two samples during the paced soak. The DSP X/Y/P mappings accounted for 8,200 KiB in both variants. The 64 KiB run produced all six requested trace files with zero omitted events. Both variants recorded audio underruns under QEMU. The measurements characterize the mappings in this harness.

## Physical MPC comparison

Shared queue ticket 10 covers the two Release variants on the MPC One Gen 2. The fixture uses Virus C, two tracks and six preset changes ending at `CommerseSV`. Use the same Galaxpel skin for the dispatch comparison, then hold the plugin binary fixed for the skin comparison. See the [CPU benchmark](../cpu-benchmark.md#trace-preset-changes-in-the-mpc-application) and [memory benchmark](../memory-benchmark.md#dispatch-pages-and-galaxpel) for the capture commands.

At the last check, ticket 10 was queued and Vavra ticket 8 still held the shared reservation. The lock remained held after the operator reported restarting the MPC out of update mode. The physical comparison awaits access to the device.
