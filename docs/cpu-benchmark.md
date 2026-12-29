# MPC CPU benchmark

Build the reference and candidate in Release mode with the same ARM64 toolchain and the same DSP ring size. Run both with the same ROM, DSP clock, buffer size and preset sequence. Record the device model, firmware, ROM hash and build hashes. Keep the benchmark separate from tests of the installed plugin.

`osirus_soak` drives the engine at 44.1 kHz in blocks of 128 frames. It warms up for two seconds, then reports the total process CPU as a percentage of one core, the driver thread CPU, the 99th percentile and maximum time spent in the engine render calls, and the dropouts for each instance. Note onset is the first stereo frame above 128 PCM units after note-on. It includes the preset's attack.

```sh
osirus_soak /path/to/osirus 0.25 0.5 -1 120 1 idle
osirus_soak /path/to/osirus 0.25 0.5 -1 120 1 paused
osirus_soak /path/to/osirus 0.25 0.5 -1 120 1 held
osirus_soak /path/to/osirus 0.25 0.5 -1 120 1 patches
osirus_soak /path/to/osirus 0.25 0.5 -1 120 2 patches
osirus_engine_test /path/to/osirus 1 --single-rom
```

The final optional arguments to the soak test select the number of instances and the workload. The paused mode stops calling the engine after warmup. The positional arguments before them set the duration in minutes, preset interval in seconds, MIDI CC 7 and note velocity. A CC 7 value of `-1` uses the default. Omit `--single-rom` when the ROM set supports the engine test's ROM-switch checks.

On Linux, `OSIRUS_PERF_JIT=1` emits JIT symbols in `/tmp/perf-<pid>.map`. Set `OSIRUS_JIT_SOURCE_DIR` to control where the corresponding disassembly listings are written. Sample the `DSP` thread while the benchmark runs. Run headline CPU measurements separately with the symbol writer disabled.

```sh
perf record -t <dsp-tid> -e cpu-clock:u -F 499 -- sleep 7
perf report --stdio
```

The initial One G2 profile attributed 1,073 of 1,376 DSP thread samples to generated code. A single block containing a 12-step `REP DIV` accounted for 532 samples. After the first divide step, the carry equals one whenever the accumulator is nonnegative. The ARM64 JIT folds that carry into the subtracted divisor, which reduces each later step in short unrolled loops to a conditional select and a shifted add.

## Trace preset changes in the MPC application

Create an `osirus-perf-trace` directory next to `roms` and reopen the project to start a diagnostic take. For a test host, set `OSIRUS_PERF_TRACE_DIR` to an existing writable directory. Reproduce the six preset recalls in the two-instance Virus C project through `CommerseSV`, then close the project so each instance finishes its trace. Move the CSVs out of the trigger directory and remove that directory before collecting headline measurements.

```sh
python3 tools/performance_trace.py /path/to/osirus-perf-trace/osirus-perf-*
```

Each instance has its own CSV. Sort its rows by monotonic `time_us` to correlate the two producers. `callback` records host frames, event count, offline flag and sample rate. `render` records requested PCM frames, available frames and offline flag. `produce` records published frames, ring fill, semaphore wait and DSP production time in microseconds. `preset` records the bank, zero-based program, recall duration and load result. `omitted` reports dropped audio events, dropped emulator events and events beyond the one-million-row limit. The performance trace uses fixed queues on the render and producer threads. The control worker writes the CSV.

Collect `perf` separately with the event trace disabled. Profile a held chord and a patch sweep with the current Release build and the same ROM. Compare the hot generated blocks against the historical `REP DIV` result. `osirus_soak` accepts up to four instances for the scaling runs.

## MPC One G2 results

The November 30, 2026 comparison used a standalone ARM64 test process on an MPC One G2 with kernel `6.18.44-imb-2026-08-10-rt6`, Virus C at 100% clock, a 1,024-frame DSP ring and a 128-frame host block at 44.1 kHz. Each run measured 7.2 seconds after two seconds of warmup. The reference used the engine from `47bff3a` with the same benchmark driver. Profiling was disabled for the table.

| Workload | Reference CPU | Optimized CPU | Dropouts, reference → optimized |
| --- | ---: | ---: | ---: |
| One instance rendering silence | 34.34% | 32.82% | 0 → 0 |
| One instance with no host callbacks | 0.38% | <0.01% | No callbacks |
| One instance with a held chord | 45.79% | 44.27% | 2 → 0 |
| One instance changing presets | 44.03% | 44.33% | 1 → 0 |
| Two instances changing presets, two runs | 74.01–74.13% | 87.10–87.42% | 1,369–1,452 → 1 per run |

CPU is expressed in units of one core. With two instances, the optimized DSP threads ran on cores 4 and 5 and delivered more audio. First note onset changed from 46.8–49.7 ms to 25.3–26.1 ms. The render time at the 99th percentile rose from 3.5–3.8 µs to 14.9–15.8 µs. The largest measured render time was 2.43 ms in one optimized run, compared with a 2.90 ms audio block.

Four held-chord runs isolated the JIT change while keeping the candidate's affinity and audio code in both binaries. Process CPU was 46.77% and 46.85% with the original JIT, then 44.64% and 44.55% with the optimized JIT, a 4.7% relative reduction in the mean. Each run recorded one dropout.

The engine test passed with Virus C, including preset changes, MIDI queued before rendering, and saving a filter edit while the host was paused. A standalone VST host loaded the optimized build at 44.1 and 48 kHz, rendered sound, reopened the selected patch and verified the cutoff in the host and the DSP. After unloading, the DSP mappings returned to zero. The ARM64 JIT unit tests passed, including repetitions of 2, 12 and 24 divide steps.

| Binary | SHA-256 |
| --- | --- |
| Reference benchmark | `c7fb1e65530a87fb4d7f75aa2aff897077c2e42a2d7494bc123e10407b88b87e` |
| Optimized benchmark | `14aaadb4dba900ea4e668554aac3eb66e546c8489dcf764fa6ce2cdf9e75d118` |
| Optimized benchmark with original JIT | `a799de88478ae77c96959d1964ffcef6022a6b734fc3a9a4ac50827645e0e6a9` |
| Optimized SDK plugin | `526a133134b2ad1b803530bd75c7f52f6e22fac61b9b912ab30ce99d0cccced0` |
| Virus C ROM | `b8c284bb14d7059698618133dba0c06c0392db68a8e4c3d30f991653e536d384` |

## Follow-up on the One G2

The same bench compared one change at a time against the optimized build above. The engine runs again used the Virus C at 100%, 44.1 kHz and 128 host frames. The UI runs loaded two complete VST instances without opening an editor. After warmup, the host stopped requesting audio and measured the whole process for five seconds. Each isolated comparison was repeated twice per variant.

| Change | Before | After |
| --- | --- | --- |
| Affinity, two instances changing presets | DSP on 4/5, emulator threads on 6/4. Worst render 1.09–3.01 ms. | DSP on 4/5, both emulator threads on 6. Worst render 43–50 µs. |
| JIT, one instance holding a chord | 44.25–44.49% of one core | 42.47–42.99% of one core, a 3.7% reduction in the mean |
| UI worker, two idle VST instances | 1.38–1.49% of one core, about 197 voluntary context switches/s | 0.32–0.33% of one core, about 40 voluntary context switches/s |

The affinity-only runs recorded 1–2 dropouts with the prior placement and 0–1 with both emulator threads on core 6. The 99th percentile varied between runs. In one run with all engine changes, two instances changing presets used 78.65% of one core and recorded zero dropouts.

The new JIT route applies to 12–24 repeated steps with divisor magnitude `0x400` and a bounded accumulator after the first step. The middle steps become a single 35-bit rotation. The first and last steps retain the carry and status updates. The generated-code tests covered positive and negative divisors, both incoming carry values, the guard boundaries, zero and an overflow case.

The UI worker waits 50 ms between idle checks and wakes on host commands. It resumes the 10 ms cadence while controls settle. In the two optimized runs, the debounced bank change took 42–45 ms and the preset step applied and released in about 2 ms. The standalone VST round trips passed at 44.1 and 48 kHz, including the saved cutoff and release of the DSP mappings.

The ARM64 host regression suite passed for the current project format, including presets, favourites, the naming keyboard, wake from idle and instance shutdown. The test setup used one Virus C ROM and covered current VST chunks. ROM switching and the archived 0.2.11 chunk were outside that run.

## Playing latency on the One G2

The standalone ARM64 engine bench loaded DirectbsSV, sent MIDI note 12 at velocity 100 at a block boundary, and measured the first sample on either channel reaching 33/32768. The host used 128-frame blocks at 44.1 kHz. This interval includes the preset attack. Both builds used the same source, with different output reserve settings.

| Output reserve | First note | Median after first release |
| --- | ---: | ---: |
| Fixed at 768 frames | 25.19 ms | 28.84 ms |
| 768 frames until the first played key is released, then 512 | 25.19 ms | 22.06 ms |

Of the 15 subsequent notes, 13 had an identifiable onset and a preceding signal below threshold in both runs. The median improved by 6.78 ms over those matched trials. Both runs recorded zero buffer underruns. Two further 12-second runs with two instances playing chords and changing presets also recorded zero underruns. The hardware capture in the MPC application with the updated plugin is still pending.
