#!/bin/sh
# MPC OS 3.11 in our image: Akai's root filesystem has ~21 MB free, too little for our plugins, so the image keeps
# MPC (Akai's /usr/bin/MPC, 119 MB) xz-compressed in /usr/lib/other-things/MPC.xz and /usr/bin/MPC is a small script.
# The exact original is unpacked once (per firmware) to /data/other-things/MPC (checked by SHA-256; /run or /tmp if
# /data has no room) and bind-mounted over /usr/bin/MPC before MPC starts: to MPC and to HAKAI (whose add-ons read
# /proc/self/exe and check its SHA-256) it is Akai's own program at its own path.
#   mpc-unpack.sh prepare      other-things-mpc.service, before acvs.service
#   mpc-unpack.sh run ARGS...  /usr/bin/MPC while nothing is bound over it: unpack if needed, then run it
XZ=/usr/lib/other-things/MPC.xz
SUM=$(cat /usr/lib/other-things/MPC.sha256 2>/dev/null)
SIZE=$(cat /usr/lib/other-things/MPC.size 2>/dev/null)
LOG=/tmp/other-things-mpc.log
log() { echo "$(date '+%Y-%m-%d %H:%M:%S') $*" >> "$LOG"; }
# the path of an exact MPC (unpacking it first if there's none); fails only if no place has room
real() {
    for d in /data/other-things /run/other-things /tmp/other-things; do
        f=$d/MPC
        [ -f "$f" ] && [ "$(cat "$f.ok" 2>/dev/null)" = "$SUM $SIZE" ] && [ "$(stat -c %s "$f")" = "$SIZE" ] && { echo "$f"; return 0; }
    done
    for d in /data/other-things /run/other-things /tmp/other-things; do
        mkdir -p "$d" 2>/dev/null || continue
        f=$d/MPC
        rm -f "$f" "$f.ok" "$f.tmp"
        avail=$(df -k "$d" 2>/dev/null | awk 'NR==2 {print $4}')
        [ "${avail:-0}" -gt $((SIZE / 1024 + 8192)) ] || { log "no room in $d (${avail:-?} KB free)"; continue; }
        log "unpacking MPC to $f"
        if xzcat "$XZ" > "$f.tmp" && [ "$(sha256sum "$f.tmp" | cut -d' ' -f1)" = "$SUM" ]; then
            chmod 0755 "$f.tmp" && mv -f "$f.tmp" "$f" && sync && echo "$SUM $SIZE" > "$f.ok" && sync && { log "MPC ready: $f"; echo "$f"; return 0; }
        fi
        log "unpacking to $d failed"
        rm -f "$f.tmp" "$f"
    done
    return 1
}
case "$1" in
prepare)
    if grep -q ' /usr/bin/MPC ' /proc/self/mountinfo; then log "already bound"; exit 0; fi
    f=$(real) || { log "ERROR: no exact MPC; /usr/bin/MPC will try again"; exit 0; }
    if mount --bind "$f" /usr/bin/MPC; then log "bound $f over /usr/bin/MPC"; else log "bind failed: /usr/bin/MPC will run $f"; fi ;;
run)
    shift
    f=$(real) || { log "ERROR: MPC could not be unpacked anywhere"; exit 1; }
    exec "$f" "$@" ;;
*) echo "usage: $0 prepare | run ARGS..." >&2; exit 2 ;;
esac
