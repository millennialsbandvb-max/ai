#!/usr/bin/env bash
# Build thinkin DMX (thinkin's DMX lighting as an MPC instrument; src/thinkin_dmx.c, our own code).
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
PAGE="Other Things - VST - thinkin DMX"
ARMF=(-march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard -mtune=cortex-a17)
mkdir -p "$B"
case "$MODE" in
host)
  gcc -O2 -Wall -Wextra -fPIC -shared -fvisibility=hidden -I"$REPO/vocal-mpc/src" -I"$REPO/nam-mpc/src" -Wno-unused-function -Wno-format-truncation "$HERE/src/thinkin_dmx.c" -lm -lpthread \
    -Wl,--version-script="$REPO/nam-mpc/src/exports.map" -o "$B/thinkin-DMX-host.so"
  gcc -O2 -Wall -Wextra "$HERE/test/dmx_test.c" -ldl -lm -lpthread -o "$B/dmx-test-host"
  echo "built $B/thinkin-DMX-host.so" ;;
arm)
  arm-linux-gnueabihf-gcc -O2 -Wall -Wextra "${ARMF[@]}" -fPIC -shared -fvisibility=hidden -I"$REPO/vocal-mpc/src" -I"$REPO/nam-mpc/src" -Wno-unused-function -Wno-format-truncation \
    "$HERE/src/thinkin_dmx.c" -lm -lpthread -Wl,--no-undefined -Wl,--version-script="$REPO/nam-mpc/src/exports.map" -o "$B/thinkin-DMX.so"
  arm-linux-gnueabihf-strip "$B/thinkin-DMX.so"
  arm-linux-gnueabihf-gcc -O2 "${ARMF[@]}" "$HERE/test/dmx_test.c" -ldl -lm -lpthread -o "$B/dmx-test-arm"
  echo "built $B/thinkin-DMX.so" ;;
test)
  "$B/dmx-test-host" "$B/thinkin-DMX-host.so" "$B/t-host"
  qemu-arm -L "$SYSROOT" "$B/dmx-test-arm" "$B/thinkin-DMX.so" "$B/t-arm" ;;
skin)   # the parameter list comes from the plugin's own table
  gcc -O2 -DDMX_PARAMS -I"$REPO/vocal-mpc/src" -I"$REPO/nam-mpc/src" -Wno-unused-function -Wno-format-truncation "$HERE/src/thinkin_dmx.c" -lm -lpthread -o "$B/gen-params"
  "$B/gen-params" > "$HERE/page/params.json"
  "$REPO/tools/build_pages.sh" "$B" "$B/skin" "$HERE/page/"
  # the presets that come with it: in the page folder (the plugin lists them under Load)
  rm -rf "$B/presets" && python3 "$HERE/presets/make_presets.py" "$B/presets" >/dev/null
  mkdir -p "$B/skin/$PAGE/Presets" && cp "$B/presets/thinkin DMX/"*.thinkin "$B/skin/$PAGE/Presets/" ;;
bundle)
  [ -f "$B/thinkin-DMX.so" ] && [ -d "$B/skin" ] || { echo "run ./build.sh arm and ./build.sh skin first" >&2; exit 1; }
  arm-linux-gnueabihf-gcc -O2 -Wall -o "$B/vst-probe-arm" "$REPO/nam-mpc/firmware/vst-probe.c" -ldl
  rm -rf "$B/bundle" && mkdir -p "$B/bundle/plugins" "$B/bundle/skins" "$B/bundle/entries"
  cp "$B/thinkin-DMX.so" "$B/bundle/plugins/"
  cp -a "$B"/skin/* "$B/bundle/skins/"
  qemu-arm -L "$SYSROOT" "$B/vst-probe-arm" "$B/bundle/plugins/thinkin-DMX.so" /usr/lib/nam-mpc/plugins/thinkin-DMX.so \
    > "$B/bundle/entries/thinkin-DMX.xml"
  cat "$B/bundle/entries/thinkin-DMX.xml"
  [ -d "$B/bundle/skins/$PAGE" ] || { echo "no page folder for thinkin DMX" >&2; exit 1; } ;;
*) echo "usage: $0 [host|arm|test|skin|bundle]" >&2; exit 2 ;;
esac
