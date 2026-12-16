#!/bin/sh
# NAM MPC boot helper (started by nam-mpc.service after MPC). Every plugin built into the firmware has an entry in
# /usr/lib/nam-mpc/entries/*.xml (NAM MPC, the Dragonfly reverbs, ...). If MPC.settings is missing any of them:
# stop MPC, back the settings up, add the missing entries (all at once, so MPC restarts only once) and start MPC
# again. An entry already there is left alone unless its maker (manufacturer=, the folder MPC lists it under) or its
# name (name=, what MPC shows; e.g. Quad Rig became 0Quad Rig to list first, then 0dd Rig) has changed, when it's replaced; an
# entry for one of ours whose file isn't in the firmware any more (Dragonfly and Airwindows were taken out) is removed; nothing else is touched, and any problem leaves the settings as they were.
# Log: /tmp/nam-mpc-boot.log
DIR=/usr/lib/nam-mpc
exec >>/tmp/nam-mpc-boot.log 2>&1
echo "== $(date) nam-mpc boot"

i=0   # MPC.settings may appear only once MPC has run (a brand-new device); wait up to two minutes for it
while :; do
    SETTINGS=$(ls /media/az01-internal/Settings/*/MPC.settings 2>/dev/null | head -n 1)
    [ -n "$SETTINGS" ] && break
    i=$((i + 1))
    [ $i -ge 120 ] && { echo "MPC.settings not found; will try again next boot"; exit 0; }
    sleep 1
done

# Packages (payload/<name>.tar.zst, too big for the system partition as they are, e.g. Schéma Light): unpacked into
# /data/other-things/<name> when that doesn't hold this exact package yet (its SHA-256 in .payload); unpacked beside it
# first and swapped in, so a failed unpack leaves the old copy. Before the entries, so a link to it resolves.
for p in "$DIR"/payload/*.tar.zst; do
    [ -f "$p" ] || continue
    name=$(basename "$p" .tar.zst); dest=/data/other-things/$name; sum=$(cat "$p.sha256" 2>/dev/null)
    if [ -n "$sum" ] && [ "$(cat "$dest/.payload" 2>/dev/null)" = "$sum" ]; then echo "package $name: current"; continue; fi
    mkdir -p /data/other-things && rm -rf "$dest.new" && mkdir "$dest.new" &&
    zstd -dc "$p" | tar -x -C "$dest.new" && echo "$sum" > "$dest.new/.payload" &&
    rm -rf "$dest.old" && { [ ! -e "$dest" ] || mv "$dest" "$dest.old"; } && mv "$dest.new" "$dest" && rm -rf "$dest.old" &&
    echo "package $name: unpacked into $dest" || { echo "package $name: unpack failed"; rm -rf "$dest.new"; }
done
# a package this firmware no longer carries (Schéma Light, taken out Dec 2026): its unpacked copy goes
for d in /data/other-things/*/.payload; do
    [ -f "$d" ] || continue
    dest=$(dirname "$d"); name=$(basename "$dest")
    [ -f "$DIR/payload/$name.tar.zst" ] || { rm -rf "$dest"; echo "package $name: removed (not in this firmware)"; }
done
# what the 3.11 + HAKAI image (az01/hakai-boot.sh, mpc-unpack.sh) left on internal storage, when this firmware has
# neither (the user went back to plain 3.11, Dec 2026): HAKAI's download (~1.3 GB) and the unpacked MPC copy (119 MB)
if [ ! -e /usr/lib/nam-mpc/bin/hakai-boot.sh ]; then
    for d in /data/other-things/hakai /data/other-things/hakai.new /data/other-things/hakai.old /data/other-things/hakai-download.zip /data/other-things/hakai-download.zip.part; do
        [ -e "$d" ] && rm -rf "$d" && echo "removed $d (HAKAI is not in this firmware)"
    done
fi
if [ ! -e /usr/lib/other-things/MPC.xz ] && ! grep -q ' /usr/bin/MPC ' /proc/self/mountinfo; then
    for d in /data/other-things/MPC /data/other-things/MPC.ok /data/other-things/MPC.tmp; do
        [ -e "$d" ] && rm -f "$d" && echo "removed $d (not used by this firmware)"
    done
fi

file_of() { sed -n 's/.* file="\([^"]*\)".*/\1/p' "$1"; }
entry_of() {   # the whole <PLUGIN .../> element listing file $1 (JUCE may wrap one over several lines), on one line
    awk -v ours="file=\"$1\"" '/<PLUGIN([ \t]|$)/ { e = "" ; on = 1 } on { e = e " " $0 } on && /\/>/ { on = 0; if (index(e, ours)) print e }' "$SETTINGS"
}
missing=""
for e in "$DIR"/entries/*.xml; do
    [ -f "$e" ] || continue
    f=$(file_of "$e")
    [ -n "$f" ] || { echo "skipping $e: no file= in it"; continue; }
    m=$(sed -n 's/.* manufacturer="\([^"]*\)".*/\1/p' "$e")
    n=$(sed -n 's/.* name="\([^"]*\)".*/\1/p' "$e")
    if ! grep -qF "file=\"$f\"" "$SETTINGS"; then missing="$missing $e"
    elif ! entry_of "$f" | grep -qF "manufacturer=\"$m\""; then echo "new maker ($m): $f"; missing="$missing $e"
    elif [ -n "$n" ] && ! entry_of "$f" | grep -qF " name=\"$n\""; then echo "new name ($n): $f"; missing="$missing $e"
    else echo "listed: $f"; fi
done
stale=""   # ours, listed, but no longer in the firmware
for f in $(grep -o "file=\"$DIR/plugins/[^\"]*\"" "$SETTINGS" | sed 's/^file="//; s/"$//' | sort -u); do
    [ -f "$f" ] || { echo "no longer in the firmware: $f"; stale="$stale $f"; }
done
[ -n "$missing$stale" ] || { echo "all plugins already listed in $SETTINGS"; exit 0; }   # (a changed one counts as missing)

echo "adding to $SETTINGS:$missing; removing:$stale"
systemctl stop acvs
i=0; while pidof MPC >/dev/null && [ $i -lt 30 ]; do sleep 1; i=$((i + 1)); done
if pidof MPC >/dev/null; then echo "MPC did not stop; leaving settings alone"; systemctl start acvs; exit 0; fi

cp "$SETTINGS" "$SETTINGS.bak-nam-mpc"
cp "$SETTINGS" "$SETTINGS.work"
ok=1
for e in $missing; do   # entry file names have no spaces (they're ours)
    f=$(file_of "$e")
    if awk -v mode=add -v file="$f" -v entryfile="$e" -f "$DIR/plugin_list.awk" "$SETTINGS.work" > "$SETTINGS.new" &&
       [ "$(grep -cF "file=\"$f\"" "$SETTINGS.new")" = 1 ] && grep -q '</PROPERTIES>' "$SETTINGS.new"; then
        mv "$SETTINGS.new" "$SETTINGS.work"
    else
        echo "edit failed for $f"
        ok=0
        break
    fi
done
for f in $stale; do
    [ $ok = 1 ] || break
    if awk -v mode=remove -v file="$f" -f "$DIR/plugin_list.awk" "$SETTINGS.work" > "$SETTINGS.new" &&
       ! grep -qF "file=\"$f\"" "$SETTINGS.new" && grep -q '</PROPERTIES>' "$SETTINGS.new"; then
        mv "$SETTINGS.new" "$SETTINGS.work"
    else
        echo "removal failed for $f"
        ok=0
    fi
done
if [ $ok = 1 ]; then
    mv "$SETTINGS.work" "$SETTINGS"
    echo "added (backup: $SETTINGS.bak-nam-mpc)"
else
    rm -f "$SETTINGS.work" "$SETTINGS.new"
    echo "settings unchanged"
fi
sync
systemctl start acvs
