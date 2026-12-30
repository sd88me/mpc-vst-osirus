#!/usr/bin/env bash
# Real-time check that the plugin does not flood the host with parameter updates (tests/flood_test.cpp). Must print OK.
# Same ROM folders and variables as tests/run.sh.
set -euo pipefail
cd "$(dirname "$0")/.."
SDK="${MPC_SDK:-$PWD/vendor/mpc-plugin-builder-sdk}"
[ -f "$SDK/framework/mpc_plugin.h" ] || { echo "MPC Plugin SDK header missing: $SDK/framework/mpc_plugin.h" >&2; exit 1; }
MV="${MPC_VST:-$HOME/mpc-vst-plugins}"
ROMS="$(cd "${OSIRUS_ROMS:-$HOME/roms/virus/Access Virus C (am29f040b_6v6)}" && pwd)"
python3 tools/gen_sdk_params.py >/dev/null
cmake -S . -B build/x86 -G Ninja -DCMAKE_BUILD_TYPE=Release -DMPC_VST="$MV" >/dev/null
cmake --build build/x86 --target osirus_dsp -j"$(nproc)" > build/engine-x86.log 2>&1 || { grep -E "error" build/engine-x86.log | head -20; exit 1; }
B=build/x86; libs=""
for l in libosirus_dsp.a virusLib/libvirusLib.a synthLib/libsynthLib.a baseLib/libbaseLib.a libresample/libresample.a dsp56kEmu/libdsp56kEmu.a dsp56kBase/libdsp56kBase.a asmjit/libasmjit.a vtuneSdk/libvtuneSdk.a; do libs="$libs $B/$l"; done
T=build/flood; mkdir -p "$T"
S="-O2 -std=c++17 -pthread -w"
N="${OSIRUS_NAME:-Osirus}"
g++ $S -Wall -Wextra -DOSIRUS_TEST -DOSIRUS_NAME="\"$N\"" -I"$SDK/framework" -I"$MV/wrapper" -Isrc -c src/OsirusPlugin.cpp -o "$T/plugin.o"
g++ $S -DOSIRUS_EXPECT_NAME="\"$N\"" -I"$SDK/framework" -Isrc -c tests/flood_test.cpp -o "$T/host_test.o"
g++ $S -o "$T/ostest" "$T/plugin.o" "$T/host_test.o" -Wl,--start-group $libs -Wl,--end-group -ldl -lm
pf="$(mktemp -d)"; trap 'rm -rf "$pf"' EXIT
mkdir -p "$pf/VST/osirus"; mkdir -p "$pf/VST/osirus/roms"; for f in "$ROMS"/*; do case "$f" in *Zone.Identifier) ;; *) cp "$f" "$pf/VST/osirus/roms/";; esac; done; cp plugin.json "$pf/"
[ -n "${OSIRUS_FAVS:-}" ] && cp "$OSIRUS_FAVS" "$pf/VST/osirus/favourites.dat"   # a favourites file (the insert check needs some stored)
MPC_PLUGIN_FOLDER="$pf" timeout 300 "$T/ostest" warm >/dev/null 2>&1 || echo "warm run failed"
MPC_PLUGIN_FOLDER="$pf" timeout 300 "$T/ostest" 2>&1 | grep -E "^(==|  |OK|[0-9]+ FAILED)"
