# Osirus upstream contribution verification

The source build used commit `5a5ac8b2bb26ee64e2de3d03f4a711af5aef5637` on top of upstream `e6549ececf8286609ffc82f88bb08f296042b0f1`, with the bundled MPC Plugin SDK 1.1. The source before the test integration and changelog edits matched the complete fork snapshot, including the then-untracked source and reports. The contribution includes neither proprietary ROMs nor user banks, project state, raw audio, or release archives.

## Checks run on the PR source

| Case | Environment | Result |
| --- | --- | --- |
| AUD-04 | Windows x64, MinGW G++ 11.2.0, CMake Release | Pass. MIDI clock, transport and offline MIDI scheduling test passed on all five repeated CTest runs. |
| Boot-file cache | Same native build | Pass. Concurrent reads, changed file identity and cancellation passed on all five repeated CTest runs. |
| Pad-favourite logic | Same native build | Pass for pad mapping and guards in the unit test. The test covered all 64 slots and passed on all five repeated CTest runs with assertions active. |
| Parameter manifest | Windows parameter generator | Pass. The generated header reported 353 parameters and matched the tracked header. |
| UI-01 | Windows with Pillow 13.0.0 | Pass for generation. The output contained 13 tabs, 332 files and 22 pick-lists. Compared with the archived 1.1.1 package, 329 shared PNGs had identical decoded pixels and the Q-Link map matched. A 1280 × 88 surface differed at one pixel at (62, 60), yielding a new image name. The parsed TUI matched after substituting that image name. |
| ARM64 Release build | Windows, Zig 0.17.1 / Clang 22.1.8, Ninja, `aarch64-linux-gnu.2.36`, Cortex-A55 | Pass. Compiled the DSP engine, engine test, soak test and three ROM-free test binaries with the default ARM64 settings. The dependency checkout supplying `wrapper/engine.h` was `ae79864450f820d5af8d365cce976b0a6c7fdfb6`. |
| SDK package / OpenMPC catalog | Windows cross-build and the `mpc-vst-plugins` packaging tools | Pass. Strict SDK validation of the extracted candidate returned zero errors and zero warnings. The ELF is AArch64, exports `VSTPluginMain`, and requires glibc up to 2.34. OpenMPC catalog validation passed. ZIP integrity and the exclusion of ROM, favourites and project files passed for both archives. |
| STA-01 / STA-02 | Linux SDK host and sanitizer suite | Blocked in this workspace. The Windows host has no WSL Linux distribution and the standard suite requires a Linux runtime and a local ROM. |
| AUD-01 / AUD-05 / STA-04 / PERF-01 | Physical MPC with the new cross-build | Not run. The available hardware evidence is tied to the archived fork package below. |

Use the [test commands](README.md#reproduce-the-local-checks) to rerun the native checks. `ctest --test-dir build/checks --output-on-failure --repeat until-fail:5` repeats the three ROM-free cases.

| Local review artifact | SHA-256 |
| --- | --- |
| ARM64 module | `d0efc4f62b450435343540e2e8b22d207a27e25a09a9ec7add3331cbec8a088c` |
| SDK ZIP | `4bae0e46caeebc2bc5a4688e69d7aeae78868790e24cdcfa6587e811bc8d9f51` |
| OpenMPC ZIP | `8aff812cbe73cd03b7b1f521c6ab9ad336c95a9a684bf4abc0000a740bc4644b` |

## Archived MPC One Gen 2 qualification

The archived fork 1.1.1 ZIP and its module matched the SHA-256 values recorded in the [qualification report](2026-12-06-release-1.1.1.md). A fresh strict SDK validation of this archived ZIP gave zero errors and zero warnings. On MPC One Gen 2 with firmware 3.10.1.12 and Virus C, the historical application run verified bounce playback after reopening with the source muted, edited cutoff restore, and rollback. The ARM64 hardware harness recorded zero underruns and zero missed render deadlines over 103,359 blocks at four instances. These results identify the archived module, whose SDK simulator also reported an unresolved byte difference when re-saving the restored state.
