#!/usr/bin/env bash
# MPC Looper (github.com/sttm/mpc-looper v0.7.12, MIT, by its own author sttm; not ours): a four-loop stereo looper,
# an insert effect. Upstream's source is ../MPC-Looper-0.7.12-source.zip (git archive of c5bb1cb), unpacked into
# build/src and changed by port.py (Content/ = /data/other-things/mpc-looper: the firmware's plugin folder is read-only).
#   ./build.sh [host|arm|test|skin|bundle]
#     host: upstream's own test suite on this PC; arm: build/MPC-Looper.so; test: our plugin test under qemu
#     (ARM_SYSROOT=<MPC rootfs libraries>); skin: upstream's page; bundle: build/bundle for patch_image.sh (EXTRA=...)
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="$(dirname "$HERE")"
MODE="${1:-arm}"
B="$HERE/build"
S="$B/src/mpc-looper"
P="$S/plugins/MPC Looper Disk"
SDK="$S/vendor/mpc-plugin-builder-sdk"
SYSROOT="${ARM_SYSROOT:-/usr/arm-linux-gnueabihf}"
PAGE="sttm - VST - MPC Looper"
DATA=/data/other-things/mpc-looper
FLAGS=(-D_FILE_OFFSET_BITS=64 -std=c++17 -O2 -Wall -Wextra -pthread -isystem "$SDK/framework" -I"$P/src"
       -isystem "$P/vendor/signalsmith-stretch" -isystem "$P/vendor/signalsmith-linear/include")
SHARED=(-shared -fPIC -fvisibility=hidden -fvisibility-inlines-hidden)
mkdir -p "$B"
unpack() {
  rm -rf "$B/src" && mkdir -p "$B/src"
  (cd "$B/src" && unzip -q "$REPO/MPC-Looper-0.7.12-source.zip")
  python3 "$HERE/port.py" "$S"
}
case "$MODE" in
host)
  unpack
  (cd "$P" && make test) 2>&1 | tail -15
  # ours: the footswitch CCs + 0dd Rig's MIDI Ch (test/foot_test.c stands in for the add-on and the rig)
  # ours: the firmware's build of it (one looper, -DLOOPER_ONE) through test/foot_test.c (stands in for the add-on, the
  # rig's MIDI Ch, the MPC's buttons and transport)
  g++ "${FLAGS[@]}" "${SHARED[@]}" -DLOOPER_ONE "$P/src/MPCLooper.cpp" -o "$B/mpc-looper-one.so"
  gcc -O1 -rdynamic -o "$B/foot_test" "$HERE/test/foot_test.c" -ldl -lm
  rm -rf "$B/ft" && mkdir -p "$B/ft" && "$B/foot_test" "$B/mpc-looper-one.so" "$B/ft" ;;
arm)
  [ -d "$P/src" ] || unpack
  arm-linux-gnueabihf-g++ "${FLAGS[@]}" "${SHARED[@]}" -DLOOPER_DATA_DIR="\"$DATA\"" -DLOOPER_ONE -march=armv7-a -mfpu=neon-vfpv4 \
    -mfloat-abi=hard -static-libstdc++ -static-libgcc -Wl,--no-undefined -Wl,--version-script="$SDK/tools/exports.map" \
    -Wl,-s "$P/src/MPCLooper.cpp" -o "$B/MPC-Looper.so"
  echo "built $B/MPC-Looper.so" ;;
test)   # upstream's host simulator, built for ARM, runs the ARM plugin under qemu (data folder in build/armtest)
  T="$B/armtest" && rm -rf "$T" && mkdir -p "$T"
  arm-linux-gnueabihf-g++ -std=c++17 -O2 "$SDK/tools/host-sim/host_sim.cpp" -ldl -pthread -o "$T/host_sim"
  MPC_PLUGIN_FOLDER="$T/data" qemu-arm -L "$SYSROOT" "$T/host_sim" "$B/MPC-Looper.so" test --seconds 1 2>&1 | tail -4
  ls "$T/data/Content"
  arm-linux-gnueabihf-gcc -O1 -rdynamic -o "$T/foot_test" "$HERE/test/foot_test.c" -ldl -lm
  mkdir -p "$T/ft" && qemu-arm -L "$SYSROOT" "$T/foot_test" "$B/MPC-Looper.so" "$T/ft" | tail -3 ;;
skin)
  unpack   # always fresh: a stale copy kept an old page
  # upstream's page generator (tools/make_skin.py, patched by port.py: the 2-loop LOOPS tab) needs the parameter list
  (cd "$P" && sed -i 's/ -Werror//' Makefile && make native build/host_sim >/dev/null && ./build/host_sim build/native/mpc-looper.so dump > build/params.json &&
   python3 tools/make_skin.py)
  rm -rf "$B/skin" && mkdir -p "$B/skin/$PAGE"
  cp -a "$P/skins" "$B/skin/$PAGE/Plugin Skins"
  printf '<?xml version="1.0" encoding="utf-8"?>\n<plugincontent version="1.0">\n    <version>0.7.12.0</version>\n    <uiversion>0.1.0.0</uiversion>\n</plugincontent>\n' \
    > "$B/skin/$PAGE/version.xml"
  python3 "$REPO/tools/png_shrink.py" "$B/skin" >/dev/null 2>&1 || true
  du -sh "$B/skin/$PAGE" ;;
bundle)
  [ -f "$B/MPC-Looper.so" ] && [ -d "$B/skin" ] || { echo "run ./build.sh arm and ./build.sh skin first" >&2; exit 1; }
  arm-linux-gnueabihf-gcc -O2 -Wall -o "$B/vst-probe-arm" "$REPO/nam-mpc/firmware/vst-probe.c" -ldl
  rm -rf "$B/bundle" && mkdir -p "$B/bundle/plugins" "$B/bundle/skins" "$B/bundle/entries"
  cp "$B/MPC-Looper.so" "$B/bundle/plugins/"
  cp -a "$B"/skin/* "$B/bundle/skins/"
  qemu-arm -L "$SYSROOT" "$B/vst-probe-arm" "$B/bundle/plugins/MPC-Looper.so" /usr/lib/nam-mpc/plugins/MPC-Looper.so \
    > "$B/bundle/entries/MPC-Looper.xml"
  cat "$B/bundle/entries/MPC-Looper.xml" ;;
*) echo "usage: $0 [host|arm|test|skin|bundle]" >&2; exit 2 ;;
esac
