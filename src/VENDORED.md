# Vendored source

- `gearmulator/` (baseLib, synthLib, libresample, virusLib, dsp56300/{dsp56kBase,dsp56kEmu,asmjit,vtuneSdk}): from
  https://github.com/charlesvestal/gearmulator commit `c445e8386c000a13a012b8de45b1ec105b979af7` (a snapshot of dsp56300/gearmulator),
  with its `source/dsp56300` submodule at `f8a4480165a0dba8a4ac9da4c0477ab829d198a6` (charlesvestal/dsp56300) and asmjit at
  `3577608cab0bc509f856ebf6e41b2f9d9f71acc4`. GPL-3.0. Only the Virus subset is vendored (no JUCE, no Waldorf libraries).
  Local memory changes: JIT builds skip the interpreter opcode cache. DspSingle allocates fallback DSP RAM only if the MMU
  mapping fails, constructs the active peripherals, and releases temporary boot data after transfer. Factory single banks
  are read from ROM, with private copies for the writable banks. Linux leaves unused DSP scratch pages nonresident,
  including when the host locks future mappings. JIT metadata is allocated in 1024-address pages, the dispatch table
  reserves only the required address ranges, and the recycled block pool grows on demand.
  Audio queue cells keep two slots inline, with spill storage for wider frames. The MPC build defaults to 1024 frames per ring.
  The ARM64 JIT folds the carry into the divisor for short `REP DIV` loops and rotates the bounded remainder for divisor magnitude `0x400`.
  Linux can emit symbols for sampling generated code.
- `dsp/virus_plugin.cpp`, `dsp/program_selection.*`: from https://github.com/charlesvestal/schwung-virus commit
  `26e1292a5a97314ed7660b493cee1b9782a5df1a` (GPL-3.0). Changes: the forked child process became an in-process emulator thread
  (state struct on the heap, per instance); active ROMs and user bank patches are shared across instances when the path
  and contents match. ROMs are validated one at a time and catalogued by path and model. User banks are streamed with a limit of
  128 patches per file. No signal handlers and no realtime policy for the whole process
  (only a nice value on the emulator thread); log only when `OSIRUS_LOG` names a file; bank/preset set before the boot finishes is
  remembered; `display_rev` key; numeric `rom_index`; the watchdog no longer respawns (a thread cannot be killed).
- `dsp/mpc_engine.cpp`: ours (the Schwung adapter's mapping onto `wrapper/engine.h`).
