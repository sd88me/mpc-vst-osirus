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

The full source snapshot `3e60911` also includes later JIT, DSP scratch memory and skin changes. An integrated ARM64 development
build passed the project reload checks in QEMU. In the QEMU stress comparison between two development builds, each recorded
10,303 audio dropouts and final RSS went from 59,596 KiB to 61,116 KiB. Hardware RAM savings and real-time audio performance
across the complete fork remain to be measured.

For the hardware comparison, build `e6549ec` and `3e60911` in Release mode with the same SDK and record both binary and skin
hashes. Use the same MPC, firmware, project and ROM. From equivalent cold starts, record peak and settled memory with one and
then two instances, with the skin open and closed, and after removing both instances. Track system `MemAvailable`, host PSS and
`Private_Hugetlb`, image-cache size and audio dropouts separately.
