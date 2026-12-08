#!/usr/bin/env bash
# Build mpc-remote: build/bundle/{bin,services,dropins} for patch_image.sh's EXTRA folder (ARM), and build/mpc-remote-test,
# a PC build that shows a BMP instead of the real screen and prints touches (MPC_REMOTE_FAKE_BMP=<file>).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
B="$HERE/build"
mkdir -p "$B"
python3 - "$HERE/index.html" "$B/index_html.h" <<'PY'
import sys
data = open(sys.argv[1], "rb").read()
with open(sys.argv[2], "w") as f:
    f.write("/* generated from index.html by build.sh */\nstatic const char INDEX_HTML[] = {\n")
    for i in range(0, len(data), 24):
        f.write("  " + ",".join(str(b) for b in data[i:i + 24]) + ",\n")
    f.write("  0};\n")
PY
if command -v node >/dev/null; then node "$HERE/test_page.js"; else echo "page check skipped (no Node)"; fi
# the browser's on-screen keyboard (picture + keys), drawn with the page tools' font
[ -f "$B/fonts/TitilliumWeb-SemiBold.ttf" ] || unzip -qjo "$HERE/../../mpc-vst-plugins-main.zip" \
  "mpc-vst-plugins-main/tools/html_art/fonts/TitilliumWeb-SemiBold.ttf" -d "$B/fonts"
python3 "$HERE/make_keyboard.py" "$B/fonts/TitilliumWeb-SemiBold.ttf" "$B" >/dev/null
gcc -O2 -Wall -Wextra -DMPC_REMOTE_FAKE -I"$B" -o "$B/mpc-remote-test" "$HERE/mpc-remote.c"
rm -rf "$B/bundle" && mkdir -p "$B/bundle/bin" "$B/bundle/services"
arm-linux-gnueabihf-gcc -O2 -Wall -Wextra -march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard -mtune=cortex-a17 \
  -I"$B" -o "$B/bundle/bin/mpc-remote" "$HERE/mpc-remote.c"
arm-linux-gnueabihf-strip "$B/bundle/bin/mpc-remote"
arm-linux-gnueabihf-gcc -O2 -Wall -Wextra -march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard \
  -o "$B/bundle/bin/webin-feed" "$HERE/webin-feed.c"
arm-linux-gnueabihf-strip "$B/bundle/bin/webin-feed"
# the MPC browser's installer (it downloads Chromium onto the MPC: too big for the firmware itself)
arm-linux-gnueabihf-gcc -O2 -Wall -Wextra -march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard \
  -o "$B/bundle/bin/debfetch" "$HERE/../browser/debfetch.c" -ldl
arm-linux-gnueabihf-strip "$B/bundle/bin/debfetch"
# Widevine's loader fix-up (run on the MPC by the browser's start script; Widevine itself isn't in the firmware)
arm-linux-gnueabihf-gcc -O2 -Wall -Wextra -march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard \
  -o "$B/bundle/bin/wvfix" "$HERE/../browser/wvfix.c"
arm-linux-gnueabihf-strip "$B/bundle/bin/wvfix"
cp "$HERE/../browser/install.sh" "$B/bundle/bin/browser-install.sh"
cp "$HERE/../browser/run.sh" "$B/bundle/bin/browser-run.sh"
cp "$HERE/../browser/asoundrc" "$B/bundle/bin/browser-asoundrc"
cp "$HERE/../browser/packages.txt" "$B/bundle/bin/browser-packages.txt"
cp "$HERE/mpc-remote.service" "$HERE/mpc-cleanup.service" "$B/bundle/services/"
cp "$HERE/mpc-cleanup.sh" "$B/bundle/bin/"
# MPC's buttons: mpc-buttons.so (loaded into MPC), mpc-launch (starts MPC with it) and acvs.service's drop-in
P="$HERE/../preload"
arm-linux-gnueabihf-gcc -O2 -Wall -Wextra -shared -fPIC -march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard \
  -o "$B/bundle/bin/mpc-buttons.so" "$P/mpc-buttons.c" "$P/webin.c" "$P/overlay.c" "$P/extmidi.c" "$P/p2m.c" -ldl -lpthread -lm
arm-linux-gnueabihf-strip "$B/bundle/bin/mpc-buttons.so"
cp "$P/mpc-launch" "$B/bundle/bin/"
mkdir -p "$B/bundle/dropins/acvs.service.d"
cp "$P/mpc-remote.conf" "$B/bundle/dropins/acvs.service.d/"
echo "built $B/bundle"
