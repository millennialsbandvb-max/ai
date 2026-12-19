#!/usr/bin/env bash
# Build the complete MPC Live II firmware from the user's Hakai image, or Akai's own 3.10.1+ image (the AZ01 container,
# e.g. MPC-3.11.0-Gen1-update.img: the version comes from its file name), in one go:
#   tools/build_firmware.sh <MPC-<version>-Gen1-update.img> <output dir>
# The result is named after the image's MPC OS version: MPC-<version>-Gen1-update.img (+ .part1 to .part7).
# Builds every plugin for ARM (NAM, SFZ, Duo FX, Tri Chorus, the vocal ones, Ambient Lab, Quad Rig, Ergo EUB, the EQs, MPC Browser) with their touchscreen pages, the browser remote,
# puts them into the image with nam-mpc/firmware/patch_image.sh, and splits the result into 7 pieces under 30 MiB
# (the most a single file can be when sent to the user in chat). Prints each piece's name and the image's SHA-256.
# Needs: arm-linux-gnueabihf-gcc/g++, cmake, ninja, qemu-arm, python3 (+PIL), e2fsprogs, xz, upx, unzip.
set -euo pipefail
REPO="$(cd "$(dirname "$0")/.." && pwd)"
IN="$(realpath "$1")"
OUT="$(mkdir -p "$2" && realpath "$2")"
W="$OUT/work"
mkdir -p "$W"
if [ "$(head -c 4 "$IN")" = AZ01 ]; then
  AZ01=1
  VER="$(basename "$IN" | sed -n 's/^MPC-\([0-9][0-9.]*[0-9]\)-Gen1.*/\1/p')"
else
  AZ01=
  VER="$(python3 "$REPO/nam-mpc/firmware/mpcfit.py" info "$IN" | sed -n 's/^\/:inmusic,version *//p')"
fi
[ -n "$VER" ] || { echo "can't read the image's MPC OS version" >&2; exit 1; }
IMG="MPC-$VER-Gen1-update.img"
# a sysroot unpacked from another image would test the plugins against the wrong libraries
[ "$(cat "$W/sysroot.from" 2>/dev/null)" = "$(sha256sum < "$IN")" ] || rm -rf "$W/sysroot"

# The image's own libraries, so the ARM plugin probes (which write each plugin's MPC.settings entry) run under
# qemu exactly as on the MPC.
if [ ! -f "$W/sysroot/usr/lib/ld-linux-armhf.so.3" ]; then
  echo "== unpacking the image's libraries"
  if [ -n "$AZ01" ]; then python3 -I "$REPO/nam-mpc/firmware/az01img.py" extract "$IN" "$W/rootfs.xz" >/dev/null
  else python3 "$REPO/nam-mpc/firmware/mpcfit.py" extract "$IN" "$W/rootfs.xz"; fi
  xz -dc "$W/rootfs.xz" > "$W/rootfs.ext4" && rm "$W/rootfs.xz"
  rm -rf "$W/sysroot" && mkdir -p "$W/sysroot"
  debugfs -R "rdump /usr $W/sysroot" "$W/rootfs.ext4" >/dev/null 2>&1
  ln -sfn usr/lib "$W/sysroot/lib"
  rm "$W/rootfs.ext4"
  sha256sum < "$IN" > "$W/sysroot.from"
fi
export ARM_SYSROOT="$W/sysroot"

echo "== NAM"
(cd "$REPO/nam-mpc" && ./build.sh arm >/dev/null && ./build.sh skin >/dev/null)
# (Dragonfly and Airwindows were taken out of the firmware at the user's ask, Oct 2026; their sources stay in the repo
# and the boot script removes their entries from MPC's plugin list)
echo "== SFZ (sax player)"
(cd "$REPO/sfizz-mpc" && ./build.sh arm >/dev/null && ./build.sh skin >/dev/null 2>&1 && ./build.sh bundle >/dev/null)
echo "== Duo FX (H90-style dual effect)"
(cd "$REPO/duofx-mpc" && ./build.sh arm >/dev/null && ./build.sh skin >/dev/null 2>&1 && ./build.sh bundle >/dev/null)
echo "== Tri Chorus"
(cd "$REPO/trichorus-mpc" && ./build.sh arm >/dev/null && ./build.sh skin >/dev/null 2>&1 && ./build.sh bundle >/dev/null)
echo "== vocal plugins (VoxLive 3X, HedRush Harmony, Vocal Rack)"
(cd "$REPO/vocal-mpc" && ./build.sh arm >/dev/null && ./build.sh skin >/dev/null 2>&1 && ./build.sh bundle >/dev/null)
echo "== Ambient Lab"
(cd "$REPO/ambient-mpc" && ./build.sh arm >/dev/null && ./build.sh skin >/dev/null 2>&1 && ./build.sh bundle >/dev/null)
echo "== Quad Rig (four effects + a NAM amp)"
(cd "$REPO/quadrig-mpc" && ./build.sh host >/dev/null && ./build.sh arm >/dev/null && ./build.sh skin >/dev/null 2>&1 && ./build.sh bundle >/dev/null)
echo "== Ergo EUB (the upright bass rigs in one insert)"
(cd "$REPO/ergo-mpc" && ./build.sh arm >/dev/null && ./build.sh skin >/dev/null 2>&1 && ./build.sh bundle >/dev/null)
echo "== Enz0 X (guitar synth)"
(cd "$REPO/enzo-mpc" && ./build.sh arm >/dev/null && ./build.sh skin >/dev/null 2>&1 && ./build.sh bundle >/dev/null)
echo "== Chr0ma Console (four effect modules)"
(cd "$REPO/chroma-mpc" && ./build.sh arm >/dev/null && ./build.sh skin >/dev/null 2>&1 && ./build.sh bundle >/dev/null)
echo "== EQs and dynamics (31 Smashly, X-Para EQ, Fairchyld 670)"
(cd "$REPO/eq-mpc" && ./build.sh arm >/dev/null && ./build.sh skin >/dev/null 2>&1 && ./build.sh bundle >/dev/null)
echo "== TONE3000 (browse and download TONE3000 captures on the MPC)"
(cd "$REPO/t3k-mpc" && ./build.sh arm >/dev/null && ./build.sh skin >/dev/null 2>&1 && ./build.sh bundle >/dev/null)
echo "== MPC DJ (bigdoodah/mpc-dj v1.1.0, GPL-2.0, ported to 32-bit: mpcdj-mpc/)"
(cd "$REPO/mpcdj-mpc" && rm -rf build/src && ./build.sh arm >/dev/null && ./build.sh skin >/dev/null 2>&1 && ./build.sh bundle >/dev/null)
echo "== MPC Looper (sttm/mpc-looper v0.7.12, MIT: looper-mpc/)"
(cd "$REPO/looper-mpc" && rm -rf build/src && ./build.sh arm >/dev/null 2>&1 && ./build.sh skin >/dev/null 2>&1 && ./build.sh bundle >/dev/null)
echo "== thinkin DMX + Light Show (DMX lighting: dmx-mpc/)"
(cd "$REPO/dmx-mpc" && ./build.sh arm >/dev/null 2>&1 && ./build.sh skin >/dev/null 2>&1 && ./build.sh bundle >/dev/null)
# (Pitch to MIDI, p2m-mpc/, left the firmware in Dec 2026: MPC 3.11 has its own; the boot script drops its entry)
echo "== MPC Browser (the browser's page on the MPC's screen)"
(cd "$REPO/browser-mpc" && ./build.sh bundle >/dev/null 2>&1)
echo "== browser remote"
(cd "$REPO/mpc-remote/server" && ./build.sh >/dev/null)

echo "== one bundle of everything"
rm -rf "$W/extra" && mkdir -p "$W/extra"
for b in sfizz-mpc/build/bundle duofx-mpc/build/bundle \
         trichorus-mpc/build/bundle vocal-mpc/build/bundle ambient-mpc/build/bundle quadrig-mpc/build/bundle ergo-mpc/build/bundle enzo-mpc/build/bundle chroma-mpc/build/bundle \
         eq-mpc/build/bundle t3k-mpc/build/bundle mpcdj-mpc/build/bundle looper-mpc/build/bundle dmx-mpc/build/bundle browser-mpc/build/bundle \
         mpc-remote/server/build/bundle; do
  cp -a "$REPO/$b/." "$W/extra/"
done
echo "plugins: $(ls "$W/extra/plugins" | tr '\n' ' ')"
# a stamp of this build: mpc-launch gives mpc-buttons.so a fresh start count after every firmware update (its own
# file often doesn't change between builds, so a count left at 3 kept the remote's buttons off for good, Dec 2026)
mkdir -p "$W/extra/bin" && (cat "$W/extra/plugins"/*.so "$W/extra/bin"/* 2>/dev/null; date +%s) | cksum | cut -d' ' -f1 > "$W/extra/bin/build-stamp"
if [ -n "$AZ01" ] && [ "${HAKAI:-0}" = 1 ]; then   # HAKAI=1: HAKAI's full mode at every boot, no menu (nam-mpc/firmware/az01/;
  # the user tried it and went back to plain 3.11, Dec 2026: "too many bugs")
  cp "$REPO/nam-mpc/firmware/az01/hakai-boot.sh" "$W/extra/bin/"
  cp "$REPO/nam-mpc/firmware/az01/other-things-hakai.service" "$W/extra/services/"
  cp "$REPO/nam-mpc/firmware/az01/other-things-report.sh" "$W/extra/bin/"   # (a boot report on the USB drives)
  cp "$REPO/nam-mpc/firmware/az01/other-things-report.service" "$W/extra/services/"
fi

echo "== card versions (MPC OS 3.10.1+ External Plugin Support: <drive>/VST2 Plugins/)"
python3 "$REPO/tools/card_packages.py" "$W/extra" "$REPO/nam-mpc/build/NAM-MPC.so" \
  "$REPO/nam-mpc/build/skin/Other Things - VST - NAM MPC" "$OUT/card"

echo "== the image"
rm -f "$OUT/$IMG"
EXTRA="$W/extra" AZ01_SYSROOT="$W/sysroot" MPC_KEEP=$([ -n "$AZ01" ] && [ "${HAKAI:-0}" = 1 ] && echo xz || echo upx) "$REPO/nam-mpc/firmware/patch_image.sh" "$IN" "$OUT/$IMG" | grep -E 'root filesystem OK|wrote|MPC:|verify'

echo "== 7 pieces"
rm -f "$OUT"/MPC-*-Gen1-update.img.part*
(cd "$OUT" && split -n 7 -d -a 1 "$IMG" piece. &&
  for i in 0 1 2 3 4 5 6; do mv "piece.$i" "$IMG.part$((i + 1))"; done)
ls -l "$OUT/$IMG".part*
echo "size $(stat -c %s "$OUT/$IMG") bytes, SHA-256 $(sha256sum "$OUT/$IMG" | cut -d' ' -f1)"
