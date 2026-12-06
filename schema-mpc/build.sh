#!/usr/bin/env bash
# Schéma Light + Schéma Input (Schema Lab, github.com/domjancik/schema-mpc, MIT; the user's ask, Dec 2026): lighting
# from the MPC (fixture patch, effect stacks, audio-driven, Art-Net or USB-DMX through an FT232R adapter). Not ours:
# the author's own 32-bit (armv7) release builds, pinned by SHA-256 below and checked to load with our firmware's
# libraries (vst-probe under qemu). Built for MPC OS 3.10.1's drive loading; here they go into the firmware:
#   Light (20 MB .so + Content/ helpers): too big for the system partition as is, so it travels compressed
#     (payload/schema-light.tar.zst, ~6 MB) and nam-mpc-boot.sh unpacks it to /data/other-things/schema-light before
#     adding its entry; /usr/lib/nam-mpc/plugins/Schema-Light.so is a link to the unpacked .so (Akai's SDK finds the
#     plugin folder, Content/ and plugin.json, from the real path in /proc/self/maps, so the link is fine).
#   Input (200 KB): an ordinary plugin file.
#   Pages: both, in the system's Synths folder like ours (png_shrink'd).
#   ./build.sh [fetch|bundle]     (bundle fetches first; ARM_SYSROOT=<MPC libraries> for the load check)
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="$(dirname "$HERE")"
MODE="${1:-bundle}"
B="$HERE/build"
SYSROOT="${ARM_SYSROOT:-/usr/arm-linux-gnueabihf}"
REL=https://github.com/domjancik/schema-mpc/releases/download
LIGHT_ZIP=schema-light-0.1.0-mpc-armv7.zip LIGHT_SHA=56645ce76335d24c83249dea9fc89aff54f89870fb374e8c82a37cacd2be7842
INPUT_ZIP=schema-input-0.1.0-mpc-armv7.zip INPUT_SHA=e38cfecfe69f5b5cfb8c731100226d2083117cb60b0157c4b933631aac4211f3
LIGHT_DIR="Schema Lab - VST - Schéma Light" INPUT_DIR="Schema Lab - VST - Schéma Input"
DATA=/data/other-things/schema-light
mkdir -p "$B/dl"
fetch() {   # <zip> <tag> <sha256>
  [ -f "$B/dl/$1" ] && [ "$(sha256sum < "$B/dl/$1" | cut -d' ' -f1)" = "$3" ] && return 0
  curl -sSfL -o "$B/dl/$1.part" "$REL/$2/$1"
  [ "$(sha256sum < "$B/dl/$1.part" | cut -d' ' -f1)" = "$3" ] || { echo "$1: checksum differs from the pinned release" >&2; exit 1; }
  mv "$B/dl/$1.part" "$B/dl/$1"
}
fetch "$LIGHT_ZIP" schema-light-v0.1.0 "$LIGHT_SHA"
fetch "$INPUT_ZIP" schema-input-v0.1.0 "$INPUT_SHA"
[ "$MODE" = fetch ] && exit 0
[ "$MODE" = bundle ] || { echo "usage: $0 [fetch|bundle]" >&2; exit 2; }

rm -rf "$B/x" "$B/bundle" && mkdir -p "$B/x" "$B/bundle/plugins" "$B/bundle/skins" "$B/bundle/entries" "$B/bundle/payload"
(cd "$B/x" && unzip -q "$B/dl/$LIGHT_ZIP" && unzip -q "$B/dl/$INPUT_ZIP")
L="$B/x/schema-light-0.1.0/portable/$LIGHT_DIR" I="$B/x/schema-input-0.1.0/portable/$INPUT_DIR"
# pages
cp -a "$L/Plugin Skins" "$B/x/light-skins" && mkdir -p "$B/bundle/skins/$LIGHT_DIR" && mv "$B/x/light-skins" "$B/bundle/skins/$LIGHT_DIR/Plugin Skins"
cp -a "$I/Plugin Skins" "$B/bundle/skins/$INPUT_DIR/" 2>/dev/null || { mkdir -p "$B/bundle/skins/$INPUT_DIR"; cp -a "$I/Plugin Skins" "$B/bundle/skins/$INPUT_DIR/"; }
cp "$L/version.xml" "$B/bundle/skins/$LIGHT_DIR/" && cp "$I/version.xml" "$B/bundle/skins/$INPUT_DIR/"
python3 "$REPO/tools/png_shrink.py" "$B/bundle/skins" >/dev/null 2>&1 || true
# Light: the plugin folder without its pages, compressed; the link; its entry (from the real .so)
rm -rf "$L/Plugin Skins"
(cd "$L" && tar --owner=0 --group=0 --numeric-owner -cf - .) | zstd -q -19 -T0 -o "$B/bundle/payload/schema-light.tar.zst"
sha256sum < "$B/bundle/payload/schema-light.tar.zst" | cut -d' ' -f1 > "$B/bundle/payload/schema-light.tar.zst.sha256"
echo "Schema-Light.so $DATA/VST/schema-light-arm32.so" > "$B/bundle/plugin-links.txt"
arm-linux-gnueabihf-gcc -O2 -Wall -o "$B/vst-probe-arm" "$REPO/nam-mpc/firmware/vst-probe.c" -ldl
qemu-arm -L "$SYSROOT" "$B/vst-probe-arm" "$L/VST/schema-light-arm32.so" /usr/lib/nam-mpc/plugins/Schema-Light.so \
  > "$B/bundle/entries/Schema-Light.xml"
# Input: an ordinary plugin
cp "$I/VST/schema-input-arm32.so" "$B/bundle/plugins/Schema-Input.so"
qemu-arm -L "$SYSROOT" "$B/vst-probe-arm" "$B/bundle/plugins/Schema-Input.so" /usr/lib/nam-mpc/plugins/Schema-Input.so \
  > "$B/bundle/entries/Schema-Input.xml"
cat "$B/bundle/entries/"*.xml
grep -q 'name="Schéma Light"' "$B/bundle/entries/Schema-Light.xml" || { echo "Light's entry name isn't \"Schéma Light\" (its page folder)" >&2; exit 1; }
grep -q 'name="Schéma Input"' "$B/bundle/entries/Schema-Input.xml" || { echo "Input's entry name isn't \"Schéma Input\"" >&2; exit 1; }
du -sh "$B/bundle/payload" "$B/bundle/skins"/*
