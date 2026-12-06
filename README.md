# Osirus for MPC (Gen2)

> [!NOTE]
> **What's changed in this fork**
>
> - Osirus follows the MPC's tempo and song position for clock-synced patches and supports automatic **Bounce to Audio Track** on the One G2.
> - DSP workers are distributed across available fast cores. The emulator and UI workers wait when idle, and the ARM64 build maintains a 1,152-frame reserve during live playback.
> - Smaller DSP and JIT allocations and shared ROM data reduce memory use. Removing an instance releases its DSP mappings and stops its workers.
> - Edited presets survive project save and restore during DSP startup. The full Galaxpel artwork and 101-frame knobs are back, with improved menu and Q-Link visibility.
>
> [Changelog](CHANGELOG.md) · [MPC CPU and latency benchmarks](docs/cpu-benchmark.md) · [MPC memory measurements](docs/memory-benchmark.md)

This is a fork of [sd88me/mpc-vst-osirus](https://github.com/sd88me/mpc-vst-osirus). The build instructions below apply to this fork.
The Releases link in the Install section points to the original project's builds.

An emulation of the Access Virus A, B and C synthesizers as a native VST2 instrument for **Akai MPC Gen2** standalone devices (MPC Live III
and kin: aarch64, MPC OS 3.x), with a touchscreen skin and Q-Link control on every page. It runs the original Virus firmware on
[gearmulator](https://github.com/dsp56300/gearmulator)'s DSP56300 emulator ("Osirus" is gearmulator's name for its Virus emulation).

![The PLAY page](docs/screenshots/osirus-play.png)

**Version 1.1.1.** The native plugin keeps the name and identity of 0.2.x so existing projects and Q-Link assignments can load. [MPC One Gen 2 qualification](docs/tests/2026-12-06-release-1.1.1.md)
The upstream release was tested on a Live III with a Virus C ROM. The fork's unreleased changes have device and bench results on the One G2, described below. Hardware checks for this update cover Virus C. The plugin targets Gen2 devices and uses the DSP emulator's ARM64 JIT.

*Osirus is an independent project, not affiliated with or endorsed by Access Music. "Virus" is the name of the instrument it emulates.*

## You need your own ROM
No ROM is included, and none may be shared. Put your own Virus ROM in `osirus/roms/` inside the plugin folder (see [Install](#install) for where that is). No other location is searched, and ROMs are read when the plugin loads. If none is found, the PLAY page's status shows the exact folder it looked in:
- **Virus A:** the OS update and preset files as `.mid` (for example `First_A_28.mid` together with `second_A_28.mid`).
- **Virus B / C:** the flash image as `.bin`.

The plugin finds the ROMs when it starts; with several, **ROM NUMBER** on the PLAY page picks one (A, then B, then C). The choice is saved with the project. Changing it restarts the emulator once, a moment after you stop turning the knob (the status line says "switching..."); stepping through values never restarts it once per step, which crashed some hosts. Extra banks from
SysEx `.mid` or `.syx` dumps in `osirus/banks/` show up as banks after the ROM's own.

## Using it
Add *Osirus* to a plugin track. Pages (tabs at the bottom): **PLAY** (one display with the ROM, status, bank and preset steppers and the
DROPOUTS / CPU readout; PANIC, RANDOM and INIT; patch, filter, amp envelope and setup controls), **BANKS** (12 banks a page, the patches of
the current bank in four columns of eight, RANDOM, +FAV and -FAV),
**OSC** (oscillators 1-3, mixer, ring mod, sub, unison, portamento), **FILTER**, **ENV**, **LFO 1+2**, **LFO 3 / ARP**, **MOD** (slots 4-6 appear on a Virus B or C only), **FX 1** (distortion, analog boost, punch, phaser, chorus), **FX 2** (equalizer, delay and reverb), **VELOCITY**.
Every four Q-Links form a column that MPC outlines on the page; every knob shows its value under its label. The data wheel steps the preset.

Clock-synced patches follow the host tempo and song position during playback, including loop wraps and seeks. If MPC does not provide usable transport timing, Osirus can receive MIDI clock instead.

## Your own patches: banks and favourites
- **Banks.** Put Virus SysEx bank dumps (`.mid` or `.syx`, the single-patch dumps a Virus or a patch editor exports) in `osirus/banks/` inside the plugin folder
  and reload the plugin. Sub-folders work (two levels deep): each file is an extra bank after the ROM's own, named `Folder/File`, up to 64 banks in all,
  paged on the BANKS page.
- **RANDOM** (PLAY and BANKS) loads a random patch from all loaded banks.
- **Favourites.** On the BANKS page, **+FAV** opens a keyboard with the patch's name: edit it and press SAVE to store the current patch, including your knob
  changes, from any bank (ROM or your own). **-FAV** removes the favourite that is currently loaded. Up to 64 are kept in `osirus/favourites.dat`; they show by name in MPC's PRESET menu, where picking one loads it.
  A favourite holds the patch itself, so it still works if the bank file it came from is gone. It remembers the Virus model it was made on (A, B or C):
  the PRESET menu lists it as `Name [C]` on a matching ROM and as `Name <C>` on another, which is not loaded.

## Rendering Osirus to an audio track

In the MPC Arranger, hold the instrument track header, choose **Bounce to Audio Track**, and confirm. Osirus uses the host's offline mode when available and detects the One G2's accelerated Arranger render automatically. MIDI note timing is preserved across takes. To record in real time, solo Osirus and use **Resample L + R** in the Sampler.

## Levels and crackle
There are three levels, in signal order:
1. **Inside the Virus:** the oscillator and sub levels, filter drive and effects, then **PATCH VOLUME** (saved with each patch).
2. **Headroom (automatic):** the emulated Virus clips its own output when several loud voices stack (heavy chords at high velocity), which is heard as crackle even
   with DROPOUTS at 0. Osirus holds the Virus's channel volume at about 100 and gives the difference back after it, with a soft limiter, so ordinary patches are as loud
   as before and hot ones no longer clip. There is no control for it.
3. **OUTPUT LEVEL %** (PLAY page): the plugin's volume on the track, applied last. It sets loudness only; it cannot remove clipping that happened earlier.

If a very hot patch still crackles, lower its PATCH VOLUME, the oscillator levels or the velocity amounts. A keyboard's CC 7 volume slider is scaled into the Virus's
headroom range and cannot undo it. A keyboard on any MIDI channel plays Osirus (the track decides the routing).

**DSP CLOCK %** on the PLAY page controls the emulated DSP speed. At 100% it runs at the original instrument's speed. The `DSP CPU` readout measures the DSP thread for that instance as a percentage of one core. `DROPOUTS` counts occasions when the emulator could not supply audio on time. If the count rises, check the workload and reduce DSP CLOCK where the ROM model allows it.

## Performance and validation

- **Playing latency.** In an ARM64 engine test on a One G2 with Virus C and DirectbsSV, the 768-to-512-frame output reserve reduced the median note onset after the first key release from **28.84 to 22.06 ms**. This measures MIDI-to-engine output, including the preset attack. [CPU and latency benchmark](docs/cpu-benchmark.md)
- **CPU and multiple instances.** The same One G2 benchmark records CPU, render time and dropouts for idle, held-chord and preset-change workloads. It includes separate measurements for core placement, ARM64 division and the UI worker. [CPU and latency benchmark](docs/cpu-benchmark.md)
- **Memory.** The corrected DSP virtual address range is **192 MiB per instance**, down from **768 MiB**. A One G2 test saw the corrected DSP views return to zero after removal. Total hardware RAM savings for the full fork still need a controlled comparison. [Memory measurements](docs/memory-benchmark.md)
- **MPC application.** On November 30, 2026, automatic bounce produced an audio clip on a One G2 running MPC 3.10.1.12. The saved clip played after reopening the project with the source track muted. The Galaxpel touch menus and Q-Link highlights were also checked on a One G2.

## Install
Two zips per release, both for 64-bit MPCs (MPC OS 3.x):
- `Osirus-<version>-mpc-sdk.zip`: one plugin folder to copy into the `VST2 Plugins` folder of a drive (on a Live III, `/nvme/VST2 Plugins/`). Put your ROM in
  `osirus/roms/` beside the binary named by `file64` in `plugin.json`, then restart MPC.
- `Osirus-<version>-mpc-aarch64.zip`: the installer format below, for plugins listed in `MPC.settings`. It upgrades a 0.2.x install in place.

| How you install it | Plugin folder | How to add your ROM |
|---|---|---|
| With the **OpenMPC Plugin Manager** | `sd88me - VST - Osirus/` in the Synths folder it installed to | Use its **Your ROMs and files** step: it checks each file and copies it into `osirus/roms/`. Or copy it by hand. |
| By hand: download `Osirus-<version>-mpc-aarch64.zip` from [Releases](https://github.com/sd88me/mpc-vst-osirus/releases), unzip it, copy the folder to the device and run `sh install.sh` as root (it stops and restarts MPC and backs up `MPC.settings`; on a Live III add `-t /nvme/Synths`; the zip's `INSTALL.md` has the details) | `sd88me - VST - Osirus/` in the Synths folder you installed to, for example `/nvme/Synths/sd88me - VST - Osirus/` on a Live III | By hand: with `scp`, over USB, or with the MPC's file browser, into `osirus/roms/` (make the folder if it isn't there). |

The release has no ROM in it. Then add Osirus to a plugin track.

**Upgrading:** the OpenMPC Plugin Manager and `install.sh` upgrade in place and keep `osirus/roms/`, `osirus/banks/` and your favourites (`osirus/favourites.dat`; releases up to 0.2.9 did not keep them, so back the file up before upgrading from those).

![PLAY](docs/screenshots/osirus-play.png)
![BANKS](docs/screenshots/osirus-banks.png)

## Backing up your favourites and sounds

Your favourites and your own files are kept in the plugin folder on the MPC, not in your projects (a project keeps only the sound its
track uses). Back them up before you update the plugin or MPC OS, reset the device, or move to another MPC. These are the files to keep,
inside the plugin folder `sd88me - VST - Osirus`:

| File or folder | What it holds |
|---|---|
| `osirus/favourites.dat` | your favourites (+FAV) |
| `osirus/banks/` | your banks |
| `osirus/roms/` | your ROMs |

Your ROMs are yours to keep with your backup, but don't share them.

### Where the plugin folder is
It is in `VST2 Plugins` on one of the MPC's drives, or in a Synths folder (`/sdcard/Synths`, or `/nvme/Synths` on a Live III),
depending on how Osirus was installed. Over SSH (root access), this prints its path:

```bash
ssh root@<device-ip> 'find /sdcard /nvme /media -maxdepth 3 -type d -name "sd88me - VST - Osirus" 2>/dev/null'
```

### Backing up
- **The plugin folder is on an SD card or USB drive:** plug the drive into a computer and copy the files above to it.
- **Over SSH**, from a computer: this copies the whole plugin folder into one file, `osirus-backup.tar`. Put the folder that holds the
  plugin folder (the path above without its last part) in place of `<parent folder>`:

  ```bash
  ssh root@<device-ip> 'cd "<parent folder>" && tar cf - "sd88me - VST - Osirus"' > osirus-backup.tar
  ```

### Restoring
Install Osirus first (on the new device, or after the reset or update), then put back only the files above. Don't copy the whole
old folder over the new one: that would put the old version of the plugin back too.

- **From a drive:** copy the files back to the same places in the new plugin folder.
- **Over SSH:** unpack the backup on your computer and send the files back. List only the ones your backup has, and put the new
  plugin folder's path (found as above) in place of `<plugin folder>`:

  ```bash
  mkdir osirus-backup && tar xf osirus-backup.tar -C osirus-backup
  tar cf - -C "osirus-backup/sd88me - VST - Osirus" "osirus/favourites.dat" "osirus/banks" "osirus/roms" | ssh root@<device-ip> 'cd "<plugin folder>" && tar xf -'
  ```

Then remove Osirus from its tracks and add it again (or reopen the project), so it reads the restored files.

## Building
The native build needs Docker, Python 3 with Pillow, and a checkout of `mpc-vst-plugins` with the wrapper headers and packaging tools.
Set `MPC_VST` to that checkout for both the build and packaging commands. [mpc-vst-plugins](https://github.com/sd88me/mpc-vst-plugins)

```bash
./build-sdk.sh             # Build the ARM64 plugin folder and native skin
./build-sdk.sh test        # Run the host tests with your own ROM
./tools/package_catalog.sh # Create both release ZIPs in dist/ without ROMs
```

The build and host tests use the bundled MPC Plugin SDK 1.1. Set `MPC_SDK=/path/to/mpc-plugin-builder-sdk` to use another SDK checkout. [Bundled SDK version](vendor/mpc-plugin-builder-sdk/VERSION)

The MPC build uses **1,024 frames per DSP audio ring** and the original **101 images per knob animation**. Set `OSIRUS_AUDIO_RING_FRAMES=4096` to compare the previous ring capacity.

`osirus_engine_test <dir> [seconds] [--single-rom]` reads a ROM from `<dir>/roms/` and exercises sound, preset selection and saved state. `osirus_midi_clock_test` tests transport and offline MIDI scheduling without a ROM.

The legacy wrapper build remains available through `./build.sh all` and `./build.sh test`. `tools/preview.sh X` draws its skin pages in `vst/preview/X/`.

## How it is put together
`src/gearmulator/` is the vendored Virus emulation and the DSP56300 JIT; `src/dsp/virus_plugin.cpp` is
[schwung-virus](https://github.com/charlesvestal/schwung-virus)'s glue, changed to run the emulator on a thread of MPC's own process;
`src/dsp/mpc_engine.cpp` maps it to the plugin wrapper of mpc-vst-plugins. `tools/gen_params.py` writes the parameter list from the
source; `tools/make_layout.py` cuts sections out of the Galaxpel skin art and places the live controls. Details and what was changed:
`src/VENDORED.md`, `docs/DEVELOPMENT.md`.

## Credits and licences
Osirus stands on the work of others; see [CREDITS.md](CREDITS.md) for the full list and each licence. In short:
the Virus emulation and the DSP56300 emulator are **[gearmulator](https://github.com/dsp56300/gearmulator) / [dsp56300](https://github.com/dsp56300/dsp56300)** (GPL-3.0),
the plugin glue is adapted from **[schwung-virus](https://github.com/charlesvestal/schwung-virus)** by Charles Vestal (GPL-3.0),
the skin art is the **"Galaxpel" skin by Emre Babus** from gearmulator's Osirus plugin (GPL-3.0), the JIT is **[AsmJit](https://github.com/asmjit/asmjit)** (zlib),
and the font is Bebas Neue (SIL OFL 1.1). Osirus is **GPL-3.0** ([LICENSE](LICENSE)).
Not affiliated with or endorsed by Access Music; no ROM is included.
