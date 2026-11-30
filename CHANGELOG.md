# Changelog

## Unreleased

### Memory improvements

- Share matching ROM images and read-only user-bank patch data across instances.
- Allocate DSP fallback memory and parts of the JIT cache only when needed. Use 1,024-frame DSP audio rings by default on MPC.
- Reduce the number of frames in Galaxpel knob animations and reuse skin assets where possible.

### Fixes

- Correct the DSP virtual memory reservation size and release the full Linux mapping when an instance closes, including after partial setup.
- Stop and join emulator workers during shutdown, including when an instance is removed during startup.
- Preserve edited presets when saving or restoring a project before the DSP finishes starting.
- Clear buffered samples when the host sample rate changes.
