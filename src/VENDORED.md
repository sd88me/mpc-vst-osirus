# Vendored source

- `gearmulator/` comes from [Gearmulator 2.2.30](https://github.com/dsp56300/gearmulator/releases/tag/2.2.30)
  at `451e71abb1bd4c7edb35d7fc7d514456270c7218`. The Virus library comes from `source/axel/virusLib`,
  the two framework libraries from `source/framework`, and libresample from `source/3rdparty/libresample`.
  DSP56300 comes from `source/cpu/dsp56300` at `8b731966f9792789adc39fe180a8cf68508f816a`, with AsmJit
  at `3577608cab0bc509f856ebf6e41b2f9d9f71acc4`. The source layout in this repository follows the MPC build.
  Gearmulator and DSP56300 are GPL-3.0. See the bundled licenses for AsmJit, libresample and VTune.
  The prior Gearmulator and DSP56300 snapshots were `c445e8386c000a13a012b8de45b1ec105b979af7`
  and `f8a4480165a0dba8a4ac9da4c0477ab829d198a6` from the charlesvestal forks.
  The pre-migration MPC reference is `1007362`.
- Local changes to the engine keep two audio slots inline with storage for wider frames,
  and default to 1024 frames per DSP ring. Linux reserves DSP mappings without populating scratch pages
  and releases the whole range on teardown. JIT builds allocate the interpreter opcode cache only on
  explicit interpreter use, use 1024-address blocks for metadata and grow the recycled block pool on demand.
  Metadata pages are allocated when first used. On Linux, initial views of the JIT function table stay
  unlocked until a private block replaces the shared default.
  The ARM64 division uses the 2.2.28 invariant carry and power-of-two paths, plus the MPC bounded-remainder rotation
  for divisor magnitude `0x400` when the initial dividend is outside the upstream fast path.
  Linux JIT symbol output accepts both the upstream and Osirus environment variables.
  The ARM64 MPC Virus worker disables the optional JIT optimizer before boot to reduce compilation stalls on cold notes.
  This leaves native code generation and JIT block linking enabled.
  `DspSingle` constructs only the active peripherals, allocates fallback DSP memory if the MMU is unavailable,
  and releases temporary boot data when the transfer finishes. The boot wait can end on plugin shutdown.
  Factory single banks are read from ROM, with private copies for writable banks.
  The MPC adapter supplies MIDI clock and submits offline MIDI in the DSP audio callback.
  The DSP MIDI input ring holds 1024 events. The emulator worker refills it from the ordered overflow,
  and HDI08 flow control protects the firmware's own input rings. Pending host MIDI stays in place
  while the DSP is confirming a preset. State capture includes the editor's queued changes, and
  selecting a new preset discards queued edits from the previous one.
- `dsp/virus_plugin.cpp`, `dsp/program_selection.*`: from https://github.com/charlesvestal/schwung-virus commit
  `26e1292a5a97314ed7660b493cee1b9782a5df1a` (GPL-3.0). Changes: the forked child process became an in-process emulator thread
  (state struct on the heap, per instance); active ROMs and user bank patches are shared across instances when the path
  and contents match. ROMs are validated one at a time and catalogued by path and model. User banks are streamed with a limit of
  128 patches per file. No signal handlers and no realtime policy for the whole process
  (only a nice value on the emulator thread); log only when `OSIRUS_LOG` names a file; bank/preset set before the boot finishes is
  remembered; `display_rev` key; numeric `rom_index`; the watchdog no longer respawns (a thread cannot be killed).
- `dsp/mpc_engine.cpp`: ours (the Schwung adapter's mapping onto `wrapper/engine.h`).
