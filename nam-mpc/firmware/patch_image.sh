#!/usr/bin/env bash
# Make a USB-update firmware image that installs NAM MPC, from an MPC OS Gen1 update image (Akai's own, or a mod
# such as Hakai built on it): the device-tree format (3.9 / 3.10.0, e.g. MPC-3.9.1-Gen1-update.img) or the "AZ01"
# container of 3.10.1 and later (e.g. Akai's MPC-3.11.0-Gen1-update.img; az01img.py). Where the root filesystem
# hasn't room for everything (Akai's 3.11 has ~21 MB free) and MPC isn't UPX-packed, MPC is packed with upx -9, as
# MPC 3.10's was (3.11 ships it unpacked, 119 MB -> 54 MB); upx -d of the packed copy must give back the original.
#   patch_image.sh <MPC update .img> <output .img>
#   patch_image.sh --rootfs <rootfs.ext4>          only add NAM MPC to an extracted root filesystem (for tests)
# Env: BUILD (nam-mpc/build: NAM-MPC.so and skin/ from build.sh); EXTRA: optional folder of more plugins to build in,
#      laid out as plugins/*.so, skins/<page folders>, entries/*.xml (their MPC.settings entries, file= pointing at
#      /usr/lib/nam-mpc/plugins/<name>.so), e.g. dragonfly-mpc/build/bundle from dragonfly-mpc/build.sh bundle.
#      Optionally also bin/ (tools, installed in /usr/lib/nam-mpc/bin/) and services/*.service (systemd services,
#      installed in /etc/systemd/system/ and enabled), e.g. mpc-remote/probe's, and dropins/<unit>.d/*.conf
#      (systemd drop-ins for the image's own units, e.g. mpc-remote's for acvs.service, which runs MPC).
# Nothing in the official image is changed except what NAM MPC adds:
#   /usr/lib/nam-mpc/{NAM-MPC.so, nam-mpc-boot.sh, plugin_list.awk, entries/*.xml, plugins/*.so (EXTRA)}
#   /usr/share/Akai/Content/Synths/Other Things - VST - NAM MPC/   (its touchscreen page, and EXTRA's pages)
#   /etc/systemd/system/nam-mpc.service (+ its multi-user.target.wants link)
# Needs: python3, xz, e2fsprogs (debugfs, e2fsck), binutils (readelf, strings), and upx when MPC is UPX-packed.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
BUILD="${BUILD:-$(dirname "$HERE")/build}"
SO="$BUILD/NAM-MPC.so"
SKIN_NAME="Other Things - VST - NAM MPC"
SKIN="$BUILD/skin/$SKIN_NAME"
die() { echo "error: $*" >&2; exit 1; }
dbg() { debugfs -R "$1" "$ROOTFS" 2>/dev/null; }
exists() { grep -q '^Inode:' <<<"$(debugfs -R "stat \"$1\"" "$ROOTFS" 2>&1)"; }
# resolve <path>: follow symlinks (absolute or relative) inside the image; prints the real path
resolve() {
  local p="$1" i t
  for i in 1 2 3 4 5 6 7 8; do
    exists "$p" || return 1
    t="$(dbg "stat \"$p\"" | sed -n 's/^Fast link dest: "\(.*\)"$/\1/p')"
    [ -z "$t" ] && { echo "$p"; return 0; }
    case "$t" in /*) p="$t" ;; *) p="$(dirname "$p")/$t" ;; esac
  done
  return 1
}

check_rootfs() {
  echo "== checking the root filesystem"
  grep -q 'ext[234] filesystem' <<<"$(file -b "$ROOTFS")" || die "rootfs isn't ext2/3/4 ($(file -b "$ROOTFS"))"
  local tmp; tmp="$(mktemp -d)"
  exists /usr/bin/MPC || die "no /usr/bin/MPC: not an MPC OS image"
  dbg "dump /usr/bin/MPC $tmp/MPC" >/dev/null
  grep -q 'ARM$' <<<"$(readelf -h "$tmp/MPC")" || die "MPC isn't a 32-bit ARM program: this is not a Gen1 image (use the Gen1 update)"
  strings -n 4 "$tmp/MPC" > "$tmp/strings"
  if grep -q 'UPX!' "$tmp/strings"; then   # Hakai ships MPC UPX-packed: look inside a copy
    command -v upx >/dev/null || die "MPC is UPX-packed; install upx to check it"
    upx -d -q "$tmp/MPC" >/dev/null || die "couldn't unpack MPC to check it"
  fi
  strings -n 4 "$tmp/MPC" > "$tmp/strings"
  for s in KNOWNPLUGINS VSTPluginMain pluginList; do
    grep -qx "$s" "$tmp/strings" || grep -q "$s" "$tmp/strings" || die "MPC has no '$s': this firmware has no VST2 plugin host"
  done
  grep -q N4juce15VSTPluginFormatE "$tmp/strings" || die "MPC has no JUCE VST2 host"
  { exists /lib/systemd/system/acvs.service || exists /usr/lib/systemd/system/acvs.service || exists /etc/systemd/system/acvs.service; } ||
    die "no acvs.service (the unit that runs MPC)"
  exists /usr/share/Akai/Content/Synths || die "no /usr/share/Akai/Content/Synths"
  { exists /usr/bin/awk || exists /bin/awk; } || die "no awk on the device"
  local libc need have
  libc="$(resolve /lib/libc.so.6)" || libc="$(resolve /usr/lib/libc.so.6)" || die "no libc.so.6 in the firmware"
  dbg "dump \"$libc\" $tmp/libc" >/dev/null
  have="$(strings "$tmp/libc" | grep -oE 'GNU C Library.* version [0-9]+\.[0-9]+' | grep -oE '[0-9]+\.[0-9]+$' | head -n 1)"
  need="$(readelf -V "$SO" | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1 | sed 's/GLIBC_//')"
  echo "glibc: firmware ${have:-unknown}, plugin needs $need"
  [ -n "$have" ] && [ "$(printf '%s\n%s\n' "$need" "$have" | sort -V | head -n 1)" = "$need" ] ||
    die "the plugin needs glibc $need but this firmware has ${have:-unknown}"
  rm -rf "$tmp"
}

# MPC UPX-packed (as 3.10's was) to make room: the packed copy must unpack to the original byte for byte
pack_mpc() {
  local tmp; tmp="$(mktemp -d)"
  dbg "dump /usr/bin/MPC $tmp/MPC" >/dev/null
  if upx -q -t "$tmp/MPC" >/dev/null 2>&1; then rm -rf "$tmp"; return; fi   # (already packed)
  echo "== packing MPC with upx -9 to make room (as MPC 3.10's was)"
  command -v upx >/dev/null || die "upx needed to make room"
  chmod 755 "$tmp/MPC"   # (debugfs dumps without the mode)
  upx -q -9 -o "$tmp/MPC.upx" "$tmp/MPC" >/dev/null || die "upx failed"
  upx -q -t "$tmp/MPC.upx" >/dev/null || die "the packed MPC doesn't test"
  cp "$tmp/MPC.upx" "$tmp/back" && upx -q -d "$tmp/back" >/dev/null && cmp -s "$tmp/back" "$tmp/MPC" || die "the packed MPC doesn't unpack to the original"
  printf 'rm /usr/bin/MPC\nwrite "%s" /usr/bin/MPC\nsif /usr/bin/MPC uid 0\nsif /usr/bin/MPC gid 0\nsif /usr/bin/MPC mode 0100755\n' "$tmp/MPC.upx" |
    debugfs -w -f - "$ROOTFS" > "$tmp/log" 2>&1
  dbg "dump /usr/bin/MPC $tmp/check" >/dev/null
  cmp -s "$tmp/check" "$tmp/MPC.upx" || die "the packed MPC read back differs"
  grep -q 'Mode:  0755' <<<"$(dbg "stat /usr/bin/MPC")" || die "MPC isn't executable after packing"
  echo "MPC: $(stat -c %s "$tmp/MPC") -> $(stat -c %s "$tmp/MPC.upx") bytes"
  rm -rf "$tmp"
}

# MPC kept xz-compressed (MPC_KEEP=xz; for HAKAI, whose add-ons read MPC's own file): /usr/lib/other-things/MPC.xz
# (+ .sha256, .size) and az01/mpc-unpack.sh, which other-things-mpc.service runs before MPC to unpack the exact
# original once (to /data) and bind it over /usr/bin/MPC; /usr/bin/MPC becomes az01/MPC, a script doing the same if
# the service hasn't. The compressed copy must unpack to the original byte for byte.
keep_mpc_xz() {
  local tmp az="$HERE/az01"; tmp="$(mktemp -d)"
  dbg "dump /usr/bin/MPC $tmp/MPC" >/dev/null
  upx -q -t "$tmp/MPC" >/dev/null 2>&1 && die "MPC is UPX-packed here; MPC_KEEP=xz wants Akai's own"
  echo "== keeping MPC xz-compressed (unpacked at boot, for HAKAI)"
  xz -9e -T1 --check=crc32 -c "$tmp/MPC" > "$tmp/MPC.xz" || die "xz failed"
  xz -dc "$tmp/MPC.xz" | cmp -s - "$tmp/MPC" || die "the compressed MPC doesn't unpack to the original"
  sha256sum "$tmp/MPC" | cut -d' ' -f1 > "$tmp/MPC.sha256"
  stat -c %s "$tmp/MPC" > "$tmp/MPC.size"
  local u=/etc/systemd/system/other-things-mpc.service
  {
    echo "rm /usr/bin/MPC"   # (first: the room for the compressed copy)
    echo "mkdir /usr/lib/other-things"; echo "sif /usr/lib/other-things mode 040755"; echo "sif /usr/lib/other-things uid 0"; echo "sif /usr/lib/other-things gid 0"
    for f in MPC.xz MPC.sha256 MPC.size; do echo "write $tmp/$f /usr/lib/other-things/$f"; echo "sif /usr/lib/other-things/$f mode 0100644"; echo "sif /usr/lib/other-things/$f uid 0"; echo "sif /usr/lib/other-things/$f gid 0"; done
    echo "write $az/mpc-unpack.sh /usr/lib/other-things/mpc-unpack.sh"; echo "sif /usr/lib/other-things/mpc-unpack.sh mode 0100755"; echo "sif /usr/lib/other-things/mpc-unpack.sh uid 0"; echo "sif /usr/lib/other-things/mpc-unpack.sh gid 0"
    echo "write $az/MPC /usr/bin/MPC"; echo "sif /usr/bin/MPC mode 0100755"; echo "sif /usr/bin/MPC uid 0"; echo "sif /usr/bin/MPC gid 0"
    exists /etc/systemd/system/multi-user.target.wants || { echo "mkdir /etc/systemd/system/multi-user.target.wants"; echo "sif /etc/systemd/system/multi-user.target.wants mode 040755"; }
    echo "write $az/other-things-mpc.service $u"; echo "sif $u mode 0100644"; echo "sif $u uid 0"; echo "sif $u gid 0"
    echo "symlink /etc/systemd/system/multi-user.target.wants/other-things-mpc.service $u"
  } | debugfs -w -f - "$ROOTFS" > "$tmp/log" 2>&1
  if grep -iE 'error|not found|could not|failed|exists' "$tmp/log" | grep -v '^debugfs'; then die "debugfs reported problems (above)"; fi
  local f
  for f in MPC.xz MPC.sha256 MPC.size; do dbg "dump /usr/lib/other-things/$f $tmp/c" >/dev/null; cmp -s "$tmp/c" "$tmp/$f" || die "$f read back differs"; done
  dbg "dump /usr/lib/other-things/mpc-unpack.sh $tmp/c" >/dev/null; cmp -s "$tmp/c" "$az/mpc-unpack.sh" || die "mpc-unpack.sh read back differs"
  dbg "dump /usr/bin/MPC $tmp/c" >/dev/null; cmp -s "$tmp/c" "$az/MPC" || die "/usr/bin/MPC script read back differs"
  grep -q 'Mode:  0755' <<<"$(dbg "stat /usr/bin/MPC")" || die "/usr/bin/MPC isn't executable"
  grep -q "Fast link dest: \"$u\"" <<<"$(dbg "stat /etc/systemd/system/multi-user.target.wants/other-things-mpc.service")" || die "other-things-mpc.service link missing"
  echo "MPC: $(cat "$tmp/MPC.size") bytes kept as $(stat -c %s "$tmp/MPC.xz") (sha256 $(cat "$tmp/MPC.sha256"))"
  rm -rf "$tmp"
}

inject() {
  [ -f "$SO" ] || die "$SO missing: run build.sh first"
  [ -f "$SKIN/Plugin Skins/TUI.json" ] || die "$SKIN missing: run build.sh skin first"
  check_rootfs
  local free need
  free=$(dbg stats | awk -F: '/^Free blocks:/ {f=$2} /^Block size:/ {b=$2} END {print f*b}')
  need=$(( $(du -sb "$SO" | cut -f1) + $(du -sb "$SKIN" | cut -f1) + $( [ -n "${EXTRA:-}" ] && du -sb "$EXTRA" | cut -f1 || echo 0) + 1048576 ))
  if [ -n "${EXTRA:-}" ]; then
    [ -d "$EXTRA/plugins" ] && [ -d "$EXTRA/skins" ] && [ -d "$EXTRA/entries" ] || die "EXTRA=$EXTRA needs plugins/, skins/ and entries/"
    local e f
    for e in "$EXTRA"/entries/*.xml; do   # every entry must point at a plugin we're adding
      f=$(sed -n 's/.* file="\([^"]*\)".*/\1/p' "$e")
      case "$f" in /usr/lib/nam-mpc/plugins/*) [ -f "$EXTRA/plugins/$(basename "$f")" ] ||
                     grep -q "^$(basename "$f") " "$EXTRA/plugin-links.txt" 2>/dev/null || die "$e: no $(basename "$f") in $EXTRA/plugins" ;;
                   *) die "$e: file= must be under /usr/lib/nam-mpc/plugins/ (is $f)" ;; esac
    done
    echo "extra plugins: $(cd "$EXTRA/plugins" && ls | tr '\n' ' ')"
  fi
  echo "free space: $free bytes, NAM MPC needs about $need"
  if [ "$free" -le $((need + 25165824)) ]; then if [ "${MPC_KEEP:-upx}" = xz ]; then keep_mpc_xz; else pack_mpc; fi; free=$(dbg stats | awk -F: '/^Free blocks:/ {f=$2} /^Block size:/ {b=$2} END {print f*b}'); echo "free space now: $free bytes"; fi
  # (keep 24 MB free after adding everything: it used to be "twice what we add", our own margin, which Schéma Light's
  # 14 MB no longer fitted)
  [ "$free" -gt $((need + 25165824)) ] || die "not enough free space in the root filesystem"
  exists /usr/lib/nam-mpc && die "this image already has NAM MPC"

  echo "== adding NAM MPC"
  local cmds f rel d syn="/usr/share/Akai/Content/Synths/$SKIN_NAME"
  cmds="$(mktemp)"
  own() { echo "sif \"$1\" uid 0"; echo "sif \"$1\" gid 0"; echo "sif \"$1\" mode $2"; }
  mkd() { echo "mkdir \"$1\""; own "$1" 040755; }
  put() { echo "write \"$1\" \"$2\""; own "$2" "$3"; }   # <local file> <image path> <mode>
  {
    mkd /usr/lib/nam-mpc
    put "$SO" /usr/lib/nam-mpc/NAM-MPC.so 0100755
    put "$HERE/nam-mpc-boot.sh" /usr/lib/nam-mpc/nam-mpc-boot.sh 0100755
    put "$HERE/../release/plugin_list.awk" /usr/lib/nam-mpc/plugin_list.awk 0100644
    mkd /usr/lib/nam-mpc/entries
    put "$HERE/entries-nam-mpc.xml" /usr/lib/nam-mpc/entries/nam-mpc.xml 0100644
    if [ -n "${EXTRA:-}" ]; then
      mkd /usr/lib/nam-mpc/plugins
      for f in "$EXTRA"/plugins/*.so; do put "$f" "/usr/lib/nam-mpc/plugins/$(basename "$f")" 0100755; done
      for f in "$EXTRA"/entries/*.xml; do put "$f" "/usr/lib/nam-mpc/entries/$(basename "$f")" 0100644; done
      (cd "$EXTRA/skins" && find . -mindepth 1 -type d | sort) | while read -r d; do mkd "/usr/share/Akai/Content/Synths/${d#./}"; done
      (cd "$EXTRA/skins" && find . -type f | sort) | while read -r rel; do put "$EXTRA/skins/${rel#./}" "/usr/share/Akai/Content/Synths/${rel#./}" 0100644; done
      if [ -f "$EXTRA/plugin-links.txt" ]; then   # <name>.so <target>: a plugin that lives elsewhere (Schéma Light in /data)
        while read -r f d; do [ -n "$f" ] && echo "symlink \"/usr/lib/nam-mpc/plugins/$f\" \"$d\""; done < "$EXTRA/plugin-links.txt"
      fi
      if [ -d "$EXTRA/payload" ]; then   # compressed packages nam-mpc-boot.sh unpacks into /data
        mkd /usr/lib/nam-mpc/payload
        for f in "$EXTRA"/payload/*; do put "$f" "/usr/lib/nam-mpc/payload/$(basename "$f")" 0100644; done
      fi
      if [ -d "$EXTRA/bin" ]; then
        mkd /usr/lib/nam-mpc/bin
        for f in "$EXTRA"/bin/*; do put "$f" "/usr/lib/nam-mpc/bin/$(basename "$f")" 0100755; done
      fi
    fi
    exists /etc/systemd/system/multi-user.target.wants || mkd /etc/systemd/system/multi-user.target.wants
    if [ -n "${EXTRA:-}" ] && [ -d "$EXTRA/services" ]; then
      for f in "$EXTRA"/services/*.service; do
        put "$f" "/etc/systemd/system/$(basename "$f")" 0100644
        echo "symlink /etc/systemd/system/multi-user.target.wants/$(basename "$f") /etc/systemd/system/$(basename "$f")"
      done
    fi
    if [ -n "${EXTRA:-}" ] && [ -d "$EXTRA/dropins" ]; then   # drop-ins changing the image's own units
      for d in "$EXTRA"/dropins/*.d; do
        exists "/etc/systemd/system/$(basename "$d")" || mkd "/etc/systemd/system/$(basename "$d")"
        for f in "$d"/*.conf; do put "$f" "/etc/systemd/system/$(basename "$d")/$(basename "$f")" 0100644; done
      done
    fi
    put "$HERE/nam-mpc.service" /etc/systemd/system/nam-mpc.service 0100644
    echo "symlink /etc/systemd/system/multi-user.target.wants/nam-mpc.service /etc/systemd/system/nam-mpc.service"
    mkd "$syn"
    (cd "$SKIN" && find . -mindepth 1 -type d | sort) | while read -r d; do mkd "$syn/${d#./}"; done
    (cd "$SKIN" && find . -type f | sort) | while read -r rel; do put "$SKIN/${rel#./}" "$syn/${rel#./}" 0100644; done
  } > "$cmds"
  debugfs -w -f "$cmds" "$ROOTFS" > "$cmds.log" 2>&1
  if grep -iE 'error|not found|could not|failed|exists' "$cmds.log" | grep -v '^debugfs'; then die "debugfs reported problems (above)"; fi
  rm -f "$cmds" "$cmds.log"

  echo "== verifying"
  e2fsck -fn "$ROOTFS" >/dev/null || die "filesystem check failed after the edit"
  local tmp; tmp="$(mktemp -d)"
  dbg "dump /usr/lib/nam-mpc/NAM-MPC.so $tmp/so" >/dev/null
  cmp -s "$tmp/so" "$SO" || die "plugin read back differs"
  dbg "dump \"/usr/share/Akai/Content/Synths/$SKIN_NAME/Plugin Skins/TUI.json\" $tmp/tui" >/dev/null
  cmp -s "$tmp/tui" "$SKIN/Plugin Skins/TUI.json" || die "skin read back differs"
  grep -q 'Fast link dest: "/etc/systemd/system/nam-mpc.service"' <<<"$(dbg "stat /etc/systemd/system/multi-user.target.wants/nam-mpc.service")" ||
    die "service link missing"
  grep -q 'Mode:  0755' <<<"$(dbg "stat /usr/lib/nam-mpc/nam-mpc-boot.sh")" || die "boot script isn't executable"
  if [ -n "${EXTRA:-}" ]; then   # every extra plugin, entry and page file reads back identical
    local f rel
    for f in "$EXTRA"/plugins/*.so "$EXTRA"/entries/*.xml; do
      case "$f" in *.so) d=plugins ;; *) d=entries ;; esac
      dbg "dump \"/usr/lib/nam-mpc/$d/$(basename "$f")\" $tmp/x" >/dev/null; cmp -s "$tmp/x" "$f" || die "$f read back differs"
    done
    while read -r rel; do
      dbg "dump \"/usr/share/Akai/Content/Synths/${rel#./}\" $tmp/x" >/dev/null
      cmp -s "$tmp/x" "$EXTRA/skins/${rel#./}" || die "page file ${rel#./} read back differs"
    done < <(cd "$EXTRA/skins" && find . -type f)
    for f in "$EXTRA"/payload/*; do   # packages, if any
      [ -f "$f" ] || continue
      dbg "dump \"/usr/lib/nam-mpc/payload/$(basename "$f")\" $tmp/x" >/dev/null; cmp -s "$tmp/x" "$f" || die "$f read back differs"
    done
    if [ -f "$EXTRA/plugin-links.txt" ]; then
      while read -r f d; do
        [ -n "$f" ] || continue
        grep -qF "Fast link dest: \"$d\"" <<<"$(dbg "stat \"/usr/lib/nam-mpc/plugins/$f\"")" || die "link $f missing"
      done < "$EXTRA/plugin-links.txt"
    fi
    for f in "$EXTRA"/bin/* "$EXTRA"/services/*.service; do   # tools and services, if any
      [ -f "$f" ] || continue
      case "$f" in *.service) d=/etc/systemd/system ;; *) d=/usr/lib/nam-mpc/bin ;; esac
      dbg "dump \"$d/$(basename "$f")\" $tmp/x" >/dev/null; cmp -s "$tmp/x" "$f" || die "$f read back differs"
      case "$f" in
        *.service) grep -q "Fast link dest: \"$d/$(basename "$f")\"" <<<"$(dbg "stat /etc/systemd/system/multi-user.target.wants/$(basename "$f")")" ||
                     die "$(basename "$f"): service link missing" ;;
        *) grep -q 'Mode:  0755' <<<"$(dbg "stat \"$d/$(basename "$f")\"")" || die "$(basename "$f") isn't executable" ;;
      esac
    done
  fi
  if [ -n "${EXTRA:-}" ] && [ -d "$EXTRA/dropins" ]; then
    for f in "$EXTRA"/dropins/*.d/*.conf; do
      d="/etc/systemd/system/$(basename "$(dirname "$f")")"
      dbg "dump \"$d/$(basename "$f")\" $tmp/x" >/dev/null; cmp -s "$tmp/x" "$f" || die "$f read back differs"
    done
  fi
  rm -rf "$tmp"
  echo "root filesystem OK"
}

if [ "${1:-}" = --rootfs ]; then
  ROOTFS="$2"
  inject
  exit
fi

[ $# = 2 ] || die "usage: $0 <MPC update .img> <output .img>"
IN="$1"; OUT="$2"
if [ "$(head -c 4 "$IN")" = AZ01 ]; then   # 3.10.1 and later: the AZ01 container
  AZ="python3 -I $HERE/az01img.py"
  WORK="$(mktemp -d "${TMPDIR:-/tmp}/nam-fw.XXXXXX")"
  trap 'rm -rf "$WORK"' EXIT
  echo "== input image (AZ01)"
  $AZ info "$IN"
  $AZ info "$IN" | grep -q "sha1 check   ok" || die "the input image's checksum is wrong"
  echo "== unpacking the root filesystem"
  $AZ extract "$IN" "$WORK/rootfs.xz"
  grep -q 'CRC32' <<<"$(xz -lvv "$WORK/rootfs.xz")" || die "unexpected xz check type"
  xz -dc "$WORK/rootfs.xz" > "$WORK/rootfs.ext4"
  rm "$WORK/rootfs.xz"
  ROOTFS="$WORK/rootfs.ext4"
  inject
  echo "== building the new image (xz -6, CRC32, 24 MiB blocks: Akai's settings)"
  # Akai's az01-image takes the rootfs only if its compressed length is a multiple of 8 (Dec 2026, 3.11: found by
  # trying; 4 bytes over is "invalid image: file corrupt"): if it isn't, a small filler file changes and it's packed again
  for try in 1 2 3 4 5 6 7 8 9 10 11 12; do
    xz -6 -T0 --check=crc32 --block-size=25165824 -c "$ROOTFS" > "$WORK/new.xz"
    [ $(( $(stat -c %s "$WORK/new.xz") % 8 )) = 0 ] && break
    [ "$try" = 12 ] && die "couldn't get the rootfs to a multiple of 8 bytes"
    echo "(compressed length $(stat -c %s "$WORK/new.xz") isn't a multiple of 8: changing the filler, try $((try + 1)))"
    head -c $((try * 37)) /dev/urandom > "$WORK/align"
    { exists /usr/lib/nam-mpc/.align && echo "rm /usr/lib/nam-mpc/.align"; echo "write $WORK/align /usr/lib/nam-mpc/.align"; } | debugfs -w -f - "$ROOTFS" >/dev/null 2>&1
    e2fsck -fn "$ROOTFS" >/dev/null || die "filesystem check failed after the filler"
  done
  xz -dc "$WORK/new.xz" | cmp -s - "$ROOTFS" || die "the new rootfs doesn't decompress to the patched filesystem"
  $AZ build "$IN" "$WORK/new.xz" "$OUT"
  echo "== checking the new image"
  $AZ info "$OUT" | grep -q "sha1 check   ok" || die "the new image's checksum is wrong"
  diff <($AZ info "$IN" | grep -vE '^(length|hash|sha1 check)') <($AZ info "$OUT" | grep -vE '^(length|hash|sha1 check)') ||
    die "the new image's header differs from the input's beyond the rootfs"
  if [ -n "${AZ01_SYSROOT:-}" ]; then   # Akai's own checker, under qemu (the sysroot holds usr/ from the image)
    ck="$AZ01_SYSROOT/usr/bin/az01-image"; [ -x "$ck" ] || ck="$AZ01_SYSROOT/bin/az01-image"
    [ -x "$ck" ] || die "no az01-image in $AZ01_SYSROOT"
    qemu-arm -L "$AZ01_SYSROOT" "$ck" --verify "$OUT" || die "az01-image --verify failed"
  fi
  echo "new image: $OUT"
  sha256sum "$OUT"
  exit 0
fi
FIT="python3 $HERE/mpcfit.py"
WORK="$(mktemp -d "${TMPDIR:-/tmp}/nam-fw.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT
echo "== input image"
$FIT info "$IN" | grep -v '^properties'
echo "== unpacking the root filesystem"
$FIT extract "$IN" "$WORK/rootfs.xz"
grep -q 'CRC64' <<<"$(xz -lvv "$WORK/rootfs.xz")" || die "unexpected xz check type"
xz -dc "$WORK/rootfs.xz" > "$WORK/rootfs.ext4"
rm "$WORK/rootfs.xz"
ROOTFS="$WORK/rootfs.ext4"
inject

echo "== building the new image (xz -6, one block, CRC64: the same settings as the original)"
xz -6 -T1 -C crc64 -c "$ROOTFS" > "$WORK/new.xz"
$FIT build "$IN" "$WORK/new.xz" "$OUT"
echo "== checking the new image"
$FIT info "$OUT" | grep -v '^properties' > "$WORK/out-info.txt"
diff <($FIT info "$IN" | grep -vE 'rootfs (data|sha1)') <($FIT info "$OUT" | grep -vE 'rootfs (data|sha1)') ||
  die "the new image's header differs from the input's beyond the rootfs"
$FIT extract "$OUT" "$WORK/check.xz"
xz -t "$WORK/check.xz" || die "the new rootfs doesn't decompress"
xz -dc "$WORK/check.xz" | cmp -s - "$ROOTFS" || die "the new image doesn't unpack to the patched filesystem"
echo "new image: $OUT"
sha256sum "$OUT"
