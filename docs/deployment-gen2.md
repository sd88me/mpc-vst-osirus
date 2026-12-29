# Build and deploy Osirus on MPC Gen 2

Osirus targets AArch64 Gen 2 standalone MPCs. This guide follows the native build in `build-sdk.sh` and the two package formats produced by `tools/package_catalog.sh`. External plugin support through `VST2 Plugins` requires MPC OS 3.10.1 or later and the **Enable Enhancements** and **External Plugin Support** options under **Preferences → Enhancements (Beta)**. Record the target MPC's firmware before choosing an installation method. [Installing Osirus](../README.md#install) · [Akai SDK guide](https://github.com/inmusic-software/mpc-plugin-builder-sdk/blob/main/docs/install-and-test.md)

## 1. Prepare the build

- Work from the repository root in Bash on x86-64 Linux or WSL. Verify Docker and access to its engine, Python 3 with Pillow, G++, CMake, Ninja, Git, `unzip` and `sha256sum`. Run builds and tests sequentially in a single checkout because some commands share intermediate outputs.
- Set `MPC_VST` to an absolute path to a checkout of `mpc-vst-plugins` that contains `wrapper/engine.h` and the `release.py`, `catalog_check.py` and `sdk_zip.py` tools in `tools/`. The scripts use different defaults for `MPC_VST`. Set `MPC_SDK` only to override the SDK supplied in `vendor/mpc-plugin-builder-sdk`.
- For audio tests or a private Beta, set `OSIRUS_ROMS` to the directory containing ROMs you own. If `tests/data/legacy-0.2.11.chunk` is missing, the test generates it using tag `v0.2.11` and the history of `MPC_VST`. Keep the ROM and this test file in a private location. [Host test](../tests/run.sh) · [Legacy state generation](../tests/make_legacy_chunk.sh)
- Record the Osirus commit and any included local changes, the version in `plugin.json`, the SDK version or revision, the `MPC_VST` revision and any non-default options such as `OSIRUS_AUDIO_RING_FRAMES`. For an installation, also record the model, firmware, volume, installation method and currently installed version.

## 2. Build, validate and package the Release

The AArch64 SDK build defaults to a 1,152-frame live reserve and can allocate the spare fast core to the fourth DSP when the host's affinity allows it. Set `OSIRUS_LIVE_RESERVE_FRAMES` to 768 or 1536 to reproduce those comparison configurations. The x86 host build defaults to 768. [ARM64 hardware checks](tests/2026-12-05-four-instance-reserve.md#release-build-default)

Export `MPC_VST` in the shell and export `OSIRUS_ROMS` for tests, then run the following commands. Run the SDK validator separately because `build-sdk.sh` continues if internal validation fails. If a ROM or fixture is missing, record the blocked tests and complete the package checks that the available inputs support. [SDK build](../build-sdk.sh) · [Packaging](../tools/package_catalog.sh)

```bash
./build-sdk.sh test
```

Review the test results before proceeding. Fix plugin failures before installation.

```bash
(
  set -euo pipefail
  folder='build/sdk/sd88me - VST - Osirus'

  ./build-sdk.sh
  python3 tools/validate_arm64.py "$folder" --strict
  ./tools/package_catalog.sh

  version=$(python3 -c 'import json, sys; print(json.load(open(sys.argv[1]))["version"])' "$folder/plugin.json")
  for format in mpc-sdk mpc-aarch64; do
    archive="dist/Osirus-$version-$format.zip"
    unzip -t "$archive"
    sha256sum "$archive"
  done
  sha256sum "$folder/VST/osirus-arm64.so"
)
```

The ARM64 entry point runs the SDK checks with `file32` optional. Extract the selected ZIP into an empty staging directory under `build/`, then run `tools/validate_arm64.py` against the extracted plugin folder. Add `--params` when a dump from the same binary is available. Compare the SHA-256 of the binary specified by `file64` with the validated build. Check the Release identity `OsrS` and confirm the archive is free of ROMs, banks, favourites and test state. Text instructions shipped in the data directories can stay in the package. For OpenMPC, keep the catalog check result from `tools/package_catalog.sh`.

For a **private Beta**, `./build-sdk.sh beta` produces `build/sdk/sd88me - VST - Osirus 2 Beta` with identity `OsrB`. Validate that directory separately and record the SHA-256 of `VST/osirus2beta-arm64.so`. The Beta directory may already contain the user's ROM. Use it only on the authorized test MPC with a dedicated test project. [Beta mode](../build-sdk.sh)

## 3. Back up and install on the MPC

Identify the MPC, volume and active directory. For an update, keep the existing installation method and record the locations. Confirm you have a readable copy of the current directory or the previous ZIP. Separately back up `roms/`, `banks/` and `favourites.dat` from the active data directory. For OpenMPC or `install.sh`, also back up the active `MPC.settings` before proceeding. Store backups outside directories scanned by the plugin browser. Save and close the current project before replacing the plugin or restarting. [Osirus backups](../README.md#backing-up-your-favourites-and-sounds)

| Method | Procedure | Data directory |
|---|---|---|
| SDK, `VST2 Plugins` | Extract `Osirus-<version>-mpc-sdk.zip`, then copy the entire `sd88me - VST - Osirus` directory into `VST2 Plugins` at the root of the selected volume. Restore user data, restart MPC to reload the plugin and its skins, then open **External Plugins**. | `osirus/` beside the binary named by `file64`. The catalog-derived ZIP puts both at the plugin directory root. The unpackaged `build-sdk.sh` output puts them under `VST/`. |
| OpenMPC or `install.sh` | Select the local `Osirus-<version>-mpc-aarch64.zip` in OpenMPC Plugin Manager. For manual installation, follow `INSTALL.md` in the ZIP, check the `-t` option before running `install.sh` and plan to stop and restart MPC. The README uses `/nvme/Synths` as its Live III example. | `osirus/` inside the plugin directory. |

Confirm that only one Release copy with identity `OsrS` is active. Check the destination binary's SHA-256 when access allows and record which file you checked. If installation fails, capture the manager or installer output, then check the plugin directory and registration before retrying.

## 4. Run acceptance tests and record the results

Use `$akai-mpc-plugin-testing` to complete these checks in the MPC application with the installed artifact and a known private ROM. Select cases that apply to the change and installation method.

| Case | Expected observation |
|---|---|
| `REL-01`, `CNT-01` | Osirus appears on the track, loads the intended ROM and retains data during an update. Compare user file hashes before and after installation if exact preservation is required. |
| `AUD-01`, `UI-02`, `PAR-02` | The notes and chords in the reference sequence produce audio. The touchscreen, encoder and Q-Links operate the expected controls. |
| `STA-03`, `STA-04` | A copy of a project from the previous version opens with the correct sound and expected mappings. A preset edited in a test project retains its values and sound after reopening. |
| `AUD-05` | **Bounce to Audio Track** produces a clip that plays with the source muted and continues to play after reopening the project. Also check **Resample L + R** if it is in scope. |
| `LIF-01` | With two instances loaded, one keeps playing after the other is removed. Removing the last instance and reopening the project both complete without hanging. |

Record `Pass`, `Fail`, `Blocked` or `N/A` for each case, along with the observation, model and firmware. Include the version, revisions, installation method, SHA-256 hashes and date. Add hardware results intended for the project's test register to `tested.json`. Historical tests document the versions and scenarios each entry identifies. [Test register](../tested.json)

## 5. Restore the previous version

After the first successful favourites edit in 1.1.0, `favourites.dat` uses the sparse version 2 format. Keep the pre-update file for rollback to a version 1 reader. Preserve the newer file separately if it contains edits you want to recover with 1.1.0.

If the plugin fails to load, destabilizes MPC or alters a reference project, suspend testing and close the project. Restore the previous installation using the same method and restore its backed-up data. For SDK installation, remove the candidate directory from the scanned volume, put back the previous directory and restart MPC. With OpenMPC or `install.sh`, reinstall the previous package and restore registration from the `MPC.settings` backup if the installation left it inconsistent. Stop MPC and review changes made since the backup before restoring that configuration. Confirm the restored version, audio output and ability to open a copy of the reference project.
