#!/usr/bin/env bash
# Build Pitch to MIDI (a track's audio to MIDI notes; src/pitch_midi.c, our own code).
#   ./build.sh [host|arm|test|skin|bundle]
#     host: x86 build + offline test, arm (default): the plugin for the MPC, test: run the offline test on both
#     (ARM_SYSROOT=<MPC rootfs dump> for the ARM one), skin: its page (build/skin/, preview build/preview_page_0.png),
#     bundle: build/bundle/{plugins,skins,entries} for nam-mpc/firmware/patch_image.sh (EXTRA=...)
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="$(dirname "$HERE")"
MODE="${1:-arm}"
B="$HERE/build"
SYSROOT="${ARM_SYSROOT:-/usr/arm-linux-gnueabihf}"
PAGE="Other Things - VST - Pitch to MIDI"
ARMF=(-march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard -mtune=cortex-a17)
mkdir -p "$B"
case "$MODE" in
host)
  gcc -O2 -Wall -Wextra -fPIC -shared -fvisibility=hidden -I"$REPO/vocal-mpc/src" -I"$REPO/nam-mpc/src" -Wno-unused-function -Wno-format-truncation "$HERE/src/pitch_midi.c" -lm \
    -Wl,--version-script="$REPO/nam-mpc/src/exports.map" -o "$B/Pitch-to-MIDI-host.so"
  gcc -O2 -Wall -Wextra "$HERE/test/p2m_test.c" -rdynamic -ldl -lm -o "$B/p2m-test-host"
  echo "built $B/Pitch-to-MIDI-host.so" ;;
arm)
  arm-linux-gnueabihf-gcc -O2 -Wall -Wextra "${ARMF[@]}" -fPIC -shared -fvisibility=hidden -I"$REPO/vocal-mpc/src" -I"$REPO/nam-mpc/src" -Wno-unused-function -Wno-format-truncation \
    "$HERE/src/pitch_midi.c" -lm -Wl,--no-undefined -Wl,--version-script="$REPO/nam-mpc/src/exports.map" -o "$B/Pitch-to-MIDI.so"
  arm-linux-gnueabihf-strip "$B/Pitch-to-MIDI.so"
  arm-linux-gnueabihf-gcc -O2 "${ARMF[@]}" "$HERE/test/p2m_test.c" -rdynamic -ldl -lm -o "$B/p2m-test-arm"
  echo "built $B/Pitch-to-MIDI.so" ;;
test)
  "$B/p2m-test-host" "$B/Pitch-to-MIDI-host.so"
  qemu-arm -L "$SYSROOT" "$B/p2m-test-arm" "$B/Pitch-to-MIDI.so" ;;
skin)   # the parameter list comes from the plugin's own table
  gcc -O2 -DVC_PARAMS -I"$REPO/vocal-mpc/src" -I"$REPO/nam-mpc/src" -Wno-unused-function -Wno-format-truncation "$HERE/src/pitch_midi.c" -lm -o "$B/gen-params"
  "$B/gen-params" > "$HERE/page/params.json"
  "$REPO/tools/build_pages.sh" "$B" "$B/skin" "$HERE/page/" ;;
bundle)
  [ -f "$B/Pitch-to-MIDI.so" ] && [ -d "$B/skin" ] || { echo "run ./build.sh arm and ./build.sh skin first" >&2; exit 1; }
  arm-linux-gnueabihf-gcc -O2 -Wall -o "$B/vst-probe-arm" "$REPO/nam-mpc/firmware/vst-probe.c" -ldl
  rm -rf "$B/bundle" && mkdir -p "$B/bundle/plugins" "$B/bundle/skins" "$B/bundle/entries"
  cp "$B/Pitch-to-MIDI.so" "$B/bundle/plugins/"
  cp -a "$B"/skin/* "$B/bundle/skins/"
  qemu-arm -L "$SYSROOT" "$B/vst-probe-arm" "$B/bundle/plugins/Pitch-to-MIDI.so" /usr/lib/nam-mpc/plugins/Pitch-to-MIDI.so \
    > "$B/bundle/entries/Pitch-to-MIDI.xml"
  cat "$B/bundle/entries/Pitch-to-MIDI.xml"
  [ -d "$B/bundle/skins/$PAGE" ] || { echo "no page folder for Pitch to MIDI" >&2; exit 1; } ;;
*) echo "usage: $0 [host|arm|test|skin|bundle]" >&2; exit 2 ;;
esac
