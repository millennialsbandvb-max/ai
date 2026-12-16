#!/bin/sh
# HAKAI's full mode at every boot with no menu and no drive (no dual boot; the user's asks, Dec 2026: "i do not want
# dual boot", "without the drive bs, make it operate like the old firmware updates").
#   - HAKAI (github.com/medampire/HAKAI, closed source, free) lives on the MPC's internal storage (/data, which MPC
#     shows as Internal): the first boot with internet downloads its Gen1 release (HAKAI_URL, SHA-256 checked, with
#     our debfetch) and unzips it to /data/other-things/hakai; a later firmware with a newer HAKAI replaces it.
#   - HAKAI's programs expect their files at /media/MPC SSD (a drive of that name), so that folder is bound there
#     (/media is a tmpfs) unless a real drive named MPC SSD with HAKAI on it is mounted, which is then used instead.
#   - then what HAKAI's menu does after Option 2: launcher-mode 2 and HAKAI's own Hakai/hakai-deploy-gen1.sh (stages
#     HAKAI into /run, adds its preload drop-in for acvs.service, restarts MPC; our mpc-launch adds ours after it).
# Off switch: a file named hakai-off at the top of a USB drive, or /data/other-things/hakai-off.
HAKAI_URL=https://github.com/medampire/HAKAI/releases/download/HAKAI_V2026-12-15/HAKAI_Gen1_MPC_2026-12-15.zip
HAKAI_SHA=11db433b4a48d0fd5c8db35d2359591ef583b349a885f94159adc9a26f861207
HOME_DIR=/data/other-things/hakai
SSD="/media/MPC SSD"
FETCH=/usr/lib/nam-mpc/bin/debfetch
exec >>/tmp/other-things-hakai.log 2>&1
echo "===== HAKAI at boot $(date 2>/dev/null) ====="
[ -e /run/other-things/hakai-started ] && { echo "already ran this boot"; exit 0; }
i=0
while [ $i -lt 120 ] && ! systemctl is-active --quiet acvs.service; do sleep 1; i=$((i + 1)); done
for d in /media/*; do [ -e "$d/hakai-off" ] && { echo "$d/hakai-off: not starting HAKAI"; exit 0; }; done
[ -e /data/other-things/hakai-off ] && { echo "/data/other-things/hakai-off: not starting HAKAI"; exit 0; }

# HAKAI on internal storage: downloaded once (retried each minute for half an hour, then next boot)
install_hakai() {
    [ "$(cat "$HOME_DIR/.release" 2>/dev/null)" = "$HAKAI_SHA" ] && [ -r "$HOME_DIR/Hakai/hakai-deploy-gen1.sh" ] && return 0
    mkdir -p /data/other-things || return 1
    avail=$(df -k /data | awk 'NR==2 {print $4}')
    [ "${avail:-0}" -gt 2400000 ] || { echo "internal storage has ${avail:-?} KB free; HAKAI needs about 2.4 GB to install"; return 1; }
    zip=/data/other-things/hakai-download.zip
    n=0
    until "$FETCH" get "$HAKAI_URL" "$HAKAI_SHA" "$zip"; do
        n=$((n + 1)); [ $n -ge 30 ] && { echo "couldn't download HAKAI (no internet?); next boot tries again"; return 1; }
        echo "download failed (try $n); again in a minute"; sleep 60
    done
    echo "downloaded HAKAI; unpacking"
    rm -rf "$HOME_DIR.new" && mkdir -p "$HOME_DIR.new" && unzip -q -o "$zip" -d "$HOME_DIR.new" &&
        [ -r "$HOME_DIR.new/Hakai/hakai-deploy-gen1.sh" ] || { echo "unpacking failed"; rm -rf "$HOME_DIR.new"; return 1; }
    # (HAKAI's own settings and files from an older copy are kept: its usr/Hakai/*.cfg, runtime/)
    if [ -d "$HOME_DIR/Hakai/usr/Hakai" ]; then
        for f in "$HOME_DIR"/Hakai/usr/Hakai/*.cfg "$HOME_DIR/Hakai/usr/Hakai/MPC.settings"; do [ -f "$f" ] && cp -f "$f" "$HOME_DIR.new/Hakai/usr/Hakai/"; done
        [ -d "$HOME_DIR/Hakai/runtime" ] && mv "$HOME_DIR/Hakai/runtime" "$HOME_DIR.new/Hakai/runtime"
    fi
    rm -rf "$HOME_DIR.old" && { [ ! -e "$HOME_DIR" ] || mv "$HOME_DIR" "$HOME_DIR.old"; } && mv "$HOME_DIR.new" "$HOME_DIR" &&
        echo "$HAKAI_SHA" > "$HOME_DIR/.release" && rm -rf "$HOME_DIR.old" "$zip" && sync && echo "HAKAI installed in $HOME_DIR" && return 0
    echo "installing failed"; return 1
}

if [ -r "$SSD/Hakai/hakai-deploy-gen1.sh" ]; then
    echo "$SSD has HAKAI (a drive of that name): using it"
else
    install_hakai || exit 0
    mkdir -p "$SSD" && mount --bind "$HOME_DIR" "$SSD" || { echo "couldn't put HAKAI at $SSD"; exit 0; }
    echo "HAKAI from internal storage ($HOME_DIR) at $SSD"
fi

# after our plugin-list step (nam-mpc.service may stop and start MPC once)
i=0
while [ $i -lt 300 ] && systemctl is-active --quiet nam-mpc.service; do sleep 1; i=$((i + 1)); done
# HAKAI's full mode puts its saved copy of MPC.settings back each time (Hakai/usr/Hakai/MPC.settings, written when its
# menu is used): with no menu, the settings in use are already the full mode's, so its copy is refreshed from them
# first (else an old copy would undo the plugin list and preferences at every boot)
ACTIVE=/media/az01-internal/Settings/MPC/MPC.settings
if [ -r "$ACTIVE" ] && [ -d "$SSD/Hakai/usr/Hakai" ]; then
    cp -f "$ACTIVE" "$SSD/Hakai/usr/Hakai/MPC.settings.tmp" && sync && mv -f "$SSD/Hakai/usr/Hakai/MPC.settings.tmp" "$SSD/Hakai/usr/Hakai/MPC.settings" && sync &&
        echo "HAKAI's MPC.settings copy refreshed from the settings in use"
fi
mkdir -p /run/other-things /run/Hakai && : > /run/other-things/hakai-started
rm -f /run/Hakai/launcher-mode.appchoice /run/Hakai/launcher-cancel
printf '2\n' > /run/Hakai/launcher-mode
sleep 3   # (let MPC finish its start)
echo "HAKAI full mode (2), no menu"
HAKAI_AUTORUN_CONFIRMED=YES exec /bin/sh "$SSD/Hakai/hakai-deploy-gen1.sh"
