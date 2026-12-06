# Osirus test records

## Reproduce the local checks

Run the ROM-free checks in a native Release build with CMake, Ninja and a C++17 compiler:

```sh
cmake -S . -B build/checks -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/checks --target osirus_midi_clock_test osirus_boot_file_cache_test osirus_pad_favourites_test
ctest --test-dir build/checks --output-on-failure
```

- `osirus_midi_clock` checks clock generation, position changes, MIDI event order and offline scheduling.
- `osirus_boot_file_cache` checks concurrent loads, file changes and cancellation.
- `osirus_pad_favourites` checks the 64 pad-to-slot mappings, note-off consumption and recall guards.

For the Linux SDK host and engine checks, set `MPC_VST` to a compatible checkout of `mpc-vst-plugins` and `OSIRUS_ROMS` to your own ROM directory, then run `./build-sdk.sh test`. The legacy-state fixture can be generated locally from the `v0.2.11` tag. The host test instruments the SDK front end and harness with ASan and UBSan and links the Release engine. See the [Gen 2 build and package instructions](../deployment-gen2.md) for staging the ARM64 package and running the strict SDK validator.

## Physical MPC and archived builds

| Report | Coverage |
| --- | --- |
| [Fork 1.1.1 qualification](2026-12-06-release-1.1.1.md) | Exact SDK archive and module hashes, temporary install and rollback, project restore and Arranger bounce after reopening |
| [Four-instance endurance follow-up](2026-12-05-four-instance-endurance-follow-up.md) | Scheduling, PCM reserve and underruns measured in the native ARM64 harness on MPC One Gen 2 |
| [Fork 1.1.0 qualification](2026-12-05-release-1.1.0.md) and [follow-up](2026-12-05-release-1.1.0-follow-up.md) | Earlier candidate results, including the four-instance underruns and application checks |
| [Reserve comparison](2026-12-05-four-instance-reserve.md) and [performance traces](2026-12-04-performance.md) | Alternative reserve settings, latency and recall traces |
| [Pad favourites](2026-12-04-pad-favourites.md) and [preset compatibility](2026-12-04-preset-compatibility.md) | Pad mapping, favourites, bank selection and project state |
| [Engine and bounce](2026-12-01-engine-and-bounce.md) and [Galaxpel](2026-12-02-galaxpel.md) | Engine and rendering regressions, skin generation and knob animation |

Keep ROMs, user banks, project fixtures containing ROM data, and raw captures local. The dated reports identify the environment and artifact for each observation.

See the [upstream contribution verification](2026-12-06-upstream-pr.md) for checks run while preparing the PR.
