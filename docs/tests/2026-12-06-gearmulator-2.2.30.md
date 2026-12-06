# Gearmulator 2.2.30 migration · 2026-12-06

The candidate is based on `65dcf0f` with the local source changes in this checkout. Gearmulator is pinned to `451e71abb1bd4c7edb35d7fc7d514456270c7218`. See [source provenance](../../src/VENDORED.md) for the scope of the import.

The MPC DSP mappings, lazy JIT metadata, ARM64 division path, 1,024-frame DSP rings, and sample-timed MIDI bridge remain in the sources.

## Local verification

- **Source integration.** The upstream comparison matched the existing DSP56300, mc68k and AsmJit revisions. The Git whitespace check passed.
- **BLD-02 · ARM64 module.** **Pass.** The Linux AArch64 candidate exports only `VSTPluginMain`, requires glibc up to 2.34, and has no RPATH or RUNPATH. Module SHA-256 `26a2e4e35343c5538aff283c8f6137aeb5232050f5d8792d792cd2cd929a2eeb`.
- **Native checks.** The Windows x64 MIDI clock and offline MIDI scheduling harness passed.

## MPC One Gen 2

**Not run.** The hardware session was deferred. On-device CPU, PSS and playable latency, saved-project recall, and Arrange Bounce to Audio Track (AUD-05) remain to be measured with the exact ARM64 module. For AUD-05, the bounced track must be verified after reopening with the source muted.
