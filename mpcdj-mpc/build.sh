#!/usr/bin/env bash
# MPC DJ (github.com/bigdoodah/mpc-dj v1.1.0, GPL-2.0-only, by its own author; not ours) ported to the user's MPC Live
# II: the upstream source is ../MPC-DJ-1.1.0-source.zip, unpacked into build/src and changed by port.py (data folder
# on /data, MP3 through the MPC's mpg123). A touchscreen scratch instrument: it plays its own loaded sample, so it
# goes on a plugin track (an instrument), not an insert.
#   ./build.sh [host|arm|test|skin|bundle]
#     host: unpack + port + the upstream test suite on this PC; arm: the plugin for the MPC (build/MPC-DJ.so);
#     test: upstream's VST2 tests against the ARM build under qemu (ARM_SYSROOT=<MPC rootfs libraries>);
#     skin: its page (upstream's own, native/skin_m7g, as their packager picks it); bundle: build/bundle for
#     nam-mpc/firmware/patch_image.sh (EXTRA=...)
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="$(dirname "$HERE")"
MODE="${1:-arm}"
B="$HERE/build"
S="$B/src"
SYSROOT="${ARM_SYSROOT:-/usr/arm-linux-gnueabihf}"
PAGE="VinylG2 - VST - MPC DJ"
DATA=/data/other-things/mpc-dj
SRCS=(native/engine.c native/browser.c native/vst2_arm64_bridge.c native/raw_touch.c native/scratch_midi.c)
DEFS=(-D_GNU_SOURCE -DVS_ENABLE_FFMPEG -DVS_RAW_EXPERIMENT -DVS_MPG123='"/usr/bin/mpg123"')
ARMF=(-march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard -mtune=cortex-a17)
mkdir -p "$B"
unpack() {   # a fresh copy of upstream's source, ported
  rm -rf "$S" && mkdir -p "$S"
  (cd "$S" && unzip -q "$REPO/MPC-DJ-1.1.0-source.zip")
  python3 "$HERE/port.py" "$S"
  (cd "$S" && python3 native/generate_param_table.py >/dev/null)
}
case "$MODE" in
host)
  unpack
  # upstream's suite (it builds the plugin for this PC itself; it has no VS_MPG123, so their decoder tests run as theirs)
  (cd "$S" && bash tests/run_all.sh) 2>&1 | tail -5
  # ours: the ported build for this PC, with the data folder in a temporary place
  gcc -std=c11 -O2 -Wall -Wextra -fPIC -shared "${DEFS[@]}" -DVS_DATA_DIR="\"$B/hostdata\"" -I"$S/native" -I"$S/tests" \
    "${SRCS[@]/#/$S/}" -lm -pthread -ldl -o "$B/MPC-DJ-host.so"
  echo "built $B/MPC-DJ-host.so" ;;
arm)
  [ -d "$S/native" ] || unpack
  arm-linux-gnueabihf-gcc -std=c11 -O2 -DNDEBUG -fPIC -shared -fvisibility=hidden "${ARMF[@]}" "${DEFS[@]}" -DVS_DATA_DIR="\"$DATA\"" \
    -I"$S/native" -I"$S/tests" "${SRCS[@]/#/$S/}" -ldl -lm -lpthread -Wl,-z,defs -Wl,--strip-all -o "$B/MPC-DJ.so"
  echo "built $B/MPC-DJ.so" ;;
test)   # upstream's VST2 tests, compiled for ARM, against the ARM plugin (data folder redirected) under qemu
  T="$B/armtest" && rm -rf "$T" && mkdir -p "$T/data/samples"
  arm-linux-gnueabihf-gcc -std=c11 -O2 -fPIC -shared "${ARMF[@]}" "${DEFS[@]}" -DVS_DATA_DIR="\"$T/data\"" -I"$S/native" -I"$S/tests" \
    "${SRCS[@]/#/$S/}" -ldl -lm -lpthread -o "$T/MPC-DJ-test.so"
  python3 "$S/tests/make_test_tones.py" "$T/fixtures" >/dev/null
  cp "$T"/fixtures/1.wav "$T"/fixtures/2.wav "$T/data/samples/"   # (upstream's run_all puts them next to its test build)
  for t in test_vst2_state test_vst2_ui_notifications test_vst2_action_ack; do
    arm-linux-gnueabihf-gcc -std=c11 -O1 "${ARMF[@]}" -I"$S/tests" "$S/tests/$t.c" -ldl -lm -lpthread -o "$T/$t"
    qemu-arm -L "$SYSROOT" "$T/$t" "$T/MPC-DJ-test.so" | tail -1
  done ;;
skin)   # upstream's page: native/skin_m7g's TUI.json, Q-Links.json and the pictures TUI.json uses (their packager's set)
  [ -d "$S/native" ] || unpack
  rm -rf "$B/skin" && mkdir -p "$B/skin/$PAGE/Plugin Skins"
  python3 - "$S/native/skin_m7g" "$B/skin/$PAGE/Plugin Skins" <<'EOF'
import json, re, shutil, sys
src, dst = sys.argv[1:]
tui = open(src + "/TUI.json").read()
files = {"TUI.json", "Q-Links.json"} | set(re.findall(r'"([^"]+\.png)"', tui))
for f in sorted(files):
    shutil.copy2(src + "/" + f, dst + "/" + f)
print("page: %d files" % len(files))
EOF
  printf '<?xml version="1.0" encoding="utf-8"?>\n<plugincontent version="1.0">\n    <version>1.1.0.0</version>\n    <uiversion>0.1.0.0</uiversion>\n</plugincontent>\n' \
    > "$B/skin/$PAGE/version.xml"
  python3 "$REPO/tools/png_shrink.py" "$B/skin" >/dev/null 2>&1 || true   # (256-colour pictures: firmware space)
  du -sh "$B/skin/$PAGE" ;;
bundle)
  [ -f "$B/MPC-DJ.so" ] && [ -d "$B/skin" ] || { echo "run ./build.sh arm and ./build.sh skin first" >&2; exit 1; }
  arm-linux-gnueabihf-gcc -O2 -Wall -o "$B/vst-probe-arm" "$REPO/nam-mpc/firmware/vst-probe.c" -ldl
  rm -rf "$B/bundle" && mkdir -p "$B/bundle/plugins" "$B/bundle/skins" "$B/bundle/entries"
  cp "$B/MPC-DJ.so" "$B/bundle/plugins/"
  cp -a "$B"/skin/* "$B/bundle/skins/"
  qemu-arm -L "$SYSROOT" "$B/vst-probe-arm" "$B/bundle/plugins/MPC-DJ.so" /usr/lib/nam-mpc/plugins/MPC-DJ.so \
    > "$B/bundle/entries/MPC-DJ.xml"
  cat "$B/bundle/entries/MPC-DJ.xml"
  [ -d "$B/bundle/skins/$PAGE" ] || { echo "no page folder for MPC DJ" >&2; exit 1; } ;;
*) echo "usage: $0 [host|arm|test|skin|bundle]" >&2; exit 2 ;;
esac
