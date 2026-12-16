#!/bin/sh
# Boot report (MPC OS 3.11 image, other-things-report.service): three snapshots, 1, 3 and 7 minutes after boot, of
# what our boot pieces and HAKAI did, written to other-things-report.txt at the top of every writable USB drive (the
# user can't reach the MPC's shell). Read-only apart from that file.
snap() {
    echo "################ $1: $(date 2>/dev/null), up $(cut -d' ' -f1 /proc/uptime) s"
    echo "== image"; cat /usr/lib/other-things/MPC.sha256 2>/dev/null; cat /etc/az0x-release /usr/lib/az0x-release 2>/dev/null | head -5
    echo "== /usr/bin/MPC binding"; grep ' /usr/bin/MPC ' /proc/self/mountinfo || echo "(not bound)"
    ls -l /usr/bin/MPC /data/other-things/ 2>&1
    echo "== units"
    for u in other-things-mpc other-things-hakai nam-mpc mpc-remote acvs az01-script-runner hakai-vnc-server hakai-idle-monitor; do
        printf '%-24s %s\n' "$u" "$(systemctl is-active $u.service 2>&1)"
    done
    echo "== failed units"; systemctl --failed --no-legend --no-pager 2>&1 | head -20
    echo "== acvs.service drop-ins"; for f in /etc/systemd/system/acvs.service.d/* /run/systemd/system/acvs.service.d/*; do [ -f "$f" ] && { echo "-- $f"; cat "$f"; }; done
    echo "== MPC processes"
    for p in /proc/[0-9]*; do
        exe=$(readlink "$p/exe" 2>/dev/null)
        case "$exe" in */MPC|*/MPC\ \(deleted\)) ;; *) continue ;; esac
        echo "pid ${p#/proc/} exe=$exe"
        tr '\0' '\n' < "$p/environ" 2>/dev/null | grep -E '^LD_PRELOAD|^HAKAI' 
        grep -oE '[^ ]*(hakai|mpc_cursor|mpc-buttons|mpcStream|customBuffer)[^ ]*\.so' "$p/maps" 2>/dev/null | sort -u
    done
    echo "== drives"; ls -la /media 2>&1; for d in /media/*; do [ -d "$d" ] && { echo "-- $d"; ls "$d" 2>&1 | head -30; }; done
    df -k / /data /run /tmp 2>&1
    for f in /tmp/other-things-mpc.log /tmp/other-things-hakai.log /tmp/nam-mpc-boot.log /run/hakai-gen1-deploy.log /tmp/hakai-gen1-autorun.log /tmp/mpc-buttons.log /tmp/other-things-boot.log; do
        [ -f "$f" ] && { echo "== $f (last 80 lines)"; tail -n 80 "$f"; }
    done
    echo "== journal: acvs + ours (last 150)"
    journalctl -b --no-pager -n 150 -u acvs.service -u other-things-mpc.service -u other-things-hakai.service -u nam-mpc.service -u mpc-remote.service 2>&1
    echo "== journal: errors this boot (last 80)"
    journalctl -b --no-pager -p err -n 80 2>&1
}
write_all() {   # $1 = file with the report so far
    for d in /media/*; do
        [ -d "$d" ] && [ -w "$d" ] || continue
        case "$d" in /media/acvs*) continue ;; esac   # (az01-internal = the MPC's internal storage: there too)
        cp -f "$1" "$d/other-things-report.txt.tmp" 2>/dev/null && mv -f "$d/other-things-report.txt.tmp" "$d/other-things-report.txt" 2>/dev/null
    done
    sync
}
R=/tmp/other-things-report.txt
: > "$R"
for t in 60 180 420; do
    up=$(cut -d. -f1 /proc/uptime)
    [ "$up" -lt "$t" ] && sleep $((t - up))
    snap "after ${t} s" >> "$R" 2>&1
    write_all "$R"
done
