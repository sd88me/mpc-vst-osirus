# MPC memory measurements

The DSP mapping fix reduced the virtual address range from **768 MiB to 192 MiB per instance**. The measurements below document
the mapping fix on an Akai MPC One G2. The total RAM impact of the complete fork still needs a controlled hardware comparison.
[Upstream memory issue #3](https://github.com/sd88me/mpc-vst-osirus/issues/3)

## DSP mapping size

The original code computed the 192 MiB range in bytes, then multiplied by the DSP word size again. The fix passes the byte count
directly and unmaps the entire range when the instance closes.
[Mapping change](https://github.com/CharlesBT/mpc-vst-osirus/commit/3e60911897fdf9398e407d0e36b4f7eb1eab23af)

| Metric | Original source `e6549ec` | Mapping fix |
| --- | ---: | ---: |
| Virtual DSP address range requested per instance | 768 MiB | 192 MiB |

The **576 MiB** difference is a change in virtual address range. On the earlier One G2 configuration, the excess range was also
observed resident and locked. For the corrected build, the table below reports resident memory using proportional set size (PSS).

## Archived One G2 test

On November 30, 2026, the native MPC application was measured before loading Osirus, with one instance loaded, and after removing it
from the same project. The corrected ARM64 build had `osirus.so` SHA-256
`1ff594630021c4bd0be87e7f69fbeb997502703366628b0dba44e75f6dd3a891`. The captures did not record the firmware version.

| MPC One G2 metric | Before loading | One instance loaded | After removal |
| --- | ---: | ---: | ---: |
| Mapped DSP views, virtual size | 0 MiB | 192 MiB | 0 MiB |
| DSP views, PSS | 0 MiB | 6.0 MiB | 0 MiB |
| MPC application, PSS | 366.8 MiB | 378.8 MiB | 369.3 MiB |
| Osirus library mappings | 0 | 7 | 0 |

PSS apportions shared resident pages across processes. Private huge pages used by the MPC host are tracked separately. A separate
repeated-load test showed those pages could remain allocated after the Osirus library was unloaded.

A separate test host on the same One G2 used the same binary. The DSP mappings returned to zero after each of four unloads.
Project reload restored the edited filter cutoff for both the default sound and a selected preset, in the host and in the DSP.

## Full-fork comparison pending

The 1.1.0 qualification measured the 1.0.0 distribution and 1.1.0 candidate under the same VST harness on MPC One Gen 2. It also recorded application memory during a project and bounce test. The complete application comparison below still needs equivalent cold starts. [1.1.0 qualification](tests/2026-12-05-release-1.1.0.md#arm64-harness-on-the-mpc-one-gen-2)

The full source snapshot `3e60911` also includes later JIT, DSP scratch memory and skin changes. An integrated ARM64 development
build passed the project reload checks in QEMU. In the QEMU stress comparison between two development builds, each recorded
10,303 audio dropouts and final RSS went from 59,596 KiB to 61,116 KiB. Hardware RAM savings and real-time audio performance
across the complete fork remain to be measured.

For the hardware comparison, build `e6549ec` and `3e60911` in Release mode with the same SDK and record both binary and skin
hashes. Use the same MPC, firmware, project and ROM. From equivalent cold starts, record peak and settled memory with one and
then two instances, with the skin open and closed, and after removing both instances. Track system `MemAvailable`, host PSS and
`Private_Hugetlb`, image-cache size and audio dropouts separately.

## Dispatch pages and Galaxpel

Compare Release builds with `OSIRUS_JIT_DISPATCH_BLOCK_ENTRIES=16384` and `8192` (128 and 64 KiB on ARM64). Use the same skin in both runs. Repeat from an equivalent start with zero, one, two and four instances and capture loading, steady playback, then removal. Use both cold presets and repeated recalls to check whether the smaller pages affect boot or sustained audio. Preserve the existing default until hardware shows a repeatable saving with comparable audio and recall timing.

```sh
ssh DEVICE sh -s -- PID 10 1 < tools/mpc_memory.sh
python3 tools/skin_memory.py /path/to/reference/Plugin\ Skins /path/to/candidate/Plugin\ Skins
```

Pass the actual test-process or MPC application PID to the memory sampler. It reports DSP mappings and JIT dispatch mappings independently, along with ordinary PSS, locked memory, private huge pages and the system-wide filmstrip cache. Dispatch PSS includes the default shared block and any private blocks that are resident. Executable JIT code needs separate attribution. Record the sampling phases and the two binary hashes alongside the logs.

For the Galaxpel comparison, use one binary across both skins. Start from equivalent cache states, visit the same pages and menus, and capture the change in filmstrip cache and ordinary PSS. The skin inventory reports compressed PNG size and the calculated footprint of one RGBA surface per PNG. Check that the knob has 101 frames in both generated skins. The MPC measurements establish RAM use.
