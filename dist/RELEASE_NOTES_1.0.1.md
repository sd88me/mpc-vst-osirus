**Osirus 1.0.1: fixes the memory that grew every time you switched ROM.**

**Fix**
- **Switching ROM no longer eats memory.** Each ROM switch restarts the emulator, and every restart left about 576 MB of address space reserved and never released. Switch ROM a few times and MPC ran out of memory and crashed. The reservation is now the right size and is released when the emulator stops. Checked on an MPC Live III: six switches between Virus A and C left MPC's memory flat (before, it grew about 576 MB per switch).

Nothing else changed. Same name and identity: install over 1.0.0 (or 0.2.x) and your ROMs, banks and favourites are kept.

**Install:** `Osirus-1.0.1-mpc-aarch64.zip` is the installer (OpenMPC Plugin Manager or `install.sh`).

64-bit MPCs only (MPC Live III and others). No ROM included: you need your own Virus A, B or C ROM.
