#!/bin/sh
# HAKAI's full mode at every boot, with no launcher menu (no dual boot; the user's ask, Dec 2026): once MPC is up and
# the drive with HAKAI's Hakai/ folder is mounted ("MPC SSD" first, as HAKAI expects), this does what HAKAI's menu
# does after its full mode is picked: launcher-mode 2, then HAKAI's own hakai-deploy-gen1.sh (it stages HAKAI into
# /run, adds its preload drop-in for acvs.service and restarts MPC; our mpc-launch adds mpc-buttons.so after it).
# A file named hakai-off at the top of the drive skips it (MPC with our things only). HAKAI on 3.11 is normally started
# from its own menu tile (Launchers/, which runs the drive's root autorun.sh): keep its install as it is.
exec >>/tmp/other-things-hakai.log 2>&1
echo "===== HAKAI at boot $(date 2>/dev/null) ====="
[ -e /run/other-things/hakai-started ] && { echo "already ran this boot"; exit 0; }
i=0
while [ $i -lt 120 ] && ! systemctl is-active --quiet acvs.service; do sleep 1; i=$((i + 1)); done
ROOT=
i=0
while [ $i -lt 90 ] && [ -z "$ROOT" ]; do   # (up to 3 minutes for a slow drive)
    for d in "/media/MPC SSD" /media/*; do
        [ -r "$d/Hakai/hakai-deploy-gen1.sh" ] && { ROOT=$d; break; }
    done
    [ -n "$ROOT" ] || { sleep 2; i=$((i + 1)); }
done
[ -n "$ROOT" ] || { echo "no drive with Hakai/: MPC runs without HAKAI"; exit 0; }
[ -e "$ROOT/hakai-off" ] && { echo "$ROOT/hakai-off: not starting HAKAI"; exit 0; }
# after our plugin-list step (nam-mpc.service may stop and start MPC once)
i=0
while [ $i -lt 300 ] && systemctl is-active --quiet nam-mpc.service; do sleep 1; i=$((i + 1)); done
# HAKAI's full mode puts its saved copy of MPC.settings back each time (Hakai/usr/Hakai/MPC.settings, written when its
# menu is used): with no menu, the settings in use are already the full mode's, so its copy is refreshed from them
# first (else an old copy would undo the plugin list and preferences at every boot)
ACTIVE=/media/az01-internal/Settings/MPC/MPC.settings
if [ -r "$ACTIVE" ] && [ -d "$ROOT/Hakai/usr/Hakai" ]; then
    cp -f "$ACTIVE" "$ROOT/Hakai/usr/Hakai/MPC.settings.tmp" && sync && mv -f "$ROOT/Hakai/usr/Hakai/MPC.settings.tmp" "$ROOT/Hakai/usr/Hakai/MPC.settings" && sync &&
        echo "HAKAI's MPC.settings copy refreshed from the settings in use"
fi
mkdir -p /run/other-things /run/Hakai && : > /run/other-things/hakai-started
rm -f /run/Hakai/launcher-mode.appchoice /run/Hakai/launcher-cancel
printf '2\n' > /run/Hakai/launcher-mode
sleep 3   # (let MPC finish its first start)
echo "HAKAI from $ROOT: full mode (2), no menu"
HAKAI_AUTORUN_CONFIRMED=YES exec /bin/sh "$ROOT/Hakai/hakai-deploy-gen1.sh"
