#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Host test of the folders of the starts that the diagnostics saved (hades-diag/start-N on the boot partition) as the two
# scripts that read them take them: the report of the settings (report.sh now, "Create a diagnostic report") and the
# copy to a USB drive (to-usb.sh). Each folder has a file .filtered that says which filter it went through; a reader
# takes only the folders of the filter of this version, which folder.sh sets for the scripts that write them. A start
# is saved here as those write it (the FILTERED of folder.sh in its .filtered), and one with the number of an earlier
# filter beside it:
#   1  FILTERED is set in folder.sh only: no other script of the diagnostics sets a value of its own
#   2  the report holds the start saved with the filter of this version (saved/start-3), and its note does not leave
#      it out
#   3  the report leaves out the start of an earlier filter (saved/start-2), and its note says so
#   4  to-usb.sh list: the start saved with the filter of this version is something to copy (exit 0)
#   5  to-usb.sh list: with only the start of an earlier filter, there is nothing to copy (exit 10)
# report.sh runs INSIDE the system tree of an image (in a user, mount and network namespace of its own, without
# privilege), with the scripts of the diagnostics under test in the place of the image's, /flash and /storage folders of
# the test, and /run and /tmp on tmpfs; what it collects of this host is filtered and not read here.
#
# Usage: saved_starts_test.sh <system tree of an image> <folder of the scripts of hades-diag>
# One line per check, "  ok   <n> ..." or "  FAIL <n> ...", and "SAVED: <n> checks passed, <f> failed". Exit 0 when
# every check passes, 1 when one fails, 2 when it could not run.
set -u
export LC_ALL=C
SYS=${1:-}; SD=${2:-}
[ -x "$SYS/usr/bin/busybox" ] && [ -f "$SD/report.sh" ] && [ -f "$SD/to-usb.sh" ] && [ -f "$SD/folder.sh" ] ||
  { echo "usage: $0 <system tree> <folder of the scripts of hades-diag>"; exit 2; }
for d in dev proc storage run tmp flash usr/lib/hades-diag; do [ -d "$SYS/$d" ] || { echo "the tree has no /$d"; exit 2; }; done
T=$(mktemp -d); trap 'rm -rf -- "$T"' EXIT
mkdir -p "$T/st" "$T/flash"
PASS=0 FAILS=0
# (the status is taken before the message is made: a command substitution in the message would set $? to its own)
check() { if [ "$2" = 0 ]; then echo "  ok   $1"; PASS=$((PASS + 1)); else echo "  FAIL $1"; FAILS=$((FAILS + 1)); fi; }

echo "1. where the filter of this version is set"
set_in=$(cd "$SD" && grep -l -E '^[[:space:]]*(readonly[[:space:]]+|export[[:space:]]+)?FILTERED=' -- * 2>/dev/null | tr '\n' ' ')
[ "$set_in" = "folder.sh " ]
check "1 FILTERED is set in folder.sh only (set in: ${set_in:-none})" $?

cat > "$T/st/run.sh" <<'EOF'
#!/bin/sh
# Inside the image: a start saved as the writers save it, one of an earlier filter, the report and the list of the copy
. /usr/lib/hades-diag/folder.sh
D=/flash/hades-diag
mkdir -p $D/start-3 $D/start-2
echo "what start 3 saved" > $D/start-3/results.txt
echo $FILTERED > $D/start-3/.filtered
echo "what start 2 saved" > $D/start-2/results.txt
echo 1 > $D/start-2/.filtered
echo "$FILTERED" > /storage/filtered
sh /usr/lib/hades-diag/report.sh now > /storage/report.out 2> /storage/report.err; echo $? > /storage/report.rc
sh /usr/lib/hades-diag/to-usb.sh list > /storage/list.out 2>&1; echo $? > /storage/list.rc
rm -rf $D/start-3
sh /usr/lib/hades-diag/to-usb.sh list > /storage/list-old.out 2>&1; echo $? > /storage/list-old.rc
exit 0
EOF
echo "2. the report and the copy to a USB drive"
timeout 300 unshare --user --map-root-user --net --mount bash -c '
  set -e
  SYS=$1; SD=$2; T=$3
  mkdir -p "$T/root"
  ip link set lo up
  mount --rbind "$SYS" "$T/root"
  mount --rbind /dev "$T/root/dev"
  mount --rbind /proc "$T/root/proc"
  mount --bind "$T/st" "$T/root/storage"
  mount --bind "$T/flash" "$T/root/flash"
  mount -t tmpfs tmpfs "$T/root/run"
  mount -t tmpfs tmpfs "$T/root/tmp"
  mount --bind "$SD" "$T/root/usr/lib/hades-diag"
  exec chroot "$T/root" /bin/sh /storage/run.sh
' bash "$SYS" "$SD" "$T"
rc=$?
[ $rc -eq 0 ] && [ -f "$T/st/report.rc" ] && [ -f "$T/st/list-old.rc" ] || { echo "the run inside the image failed ($rc)"; exit 2; }
echo "   the filter of this version, as folder.sh says it: $(cat "$T/st/filtered"); report.sh now: exit $(cat "$T/st/report.rc")"
Z=$(cut -f1 "$T/st/report.out" | sed -n 's|^/storage/|'"$T/st/"'|p' | head -n 1)
python3 -I - "${Z:-none}" > "$T/zip.txt" <<'EOF'
import sys, zipfile
try:
    z = zipfile.ZipFile(sys.argv[1])
except (OSError, zipfile.BadZipFile):
    print("NOZIP")
    sys.exit(0)
for n in z.namelist():
    parts = n.split("/", 1)
    print("FILE " + (parts[1] if len(parts) == 2 else n))
for n in z.namelist():
    if n.endswith("/report.txt"):
        for line in z.read(n).decode("utf-8", "replace").splitlines():
            if line.startswith("Left out: saved/"):
                print("NOTE " + line)
EOF
[ "$(cat "$T/st/report.rc")" = 0 ] && grep -qx 'FILE saved/start-3/results.txt' "$T/zip.txt" &&
  ! grep -q '^NOTE Left out: saved/start-3 ' "$T/zip.txt"
check "2 the report holds saved/start-3, saved with the filter of this version, and its note does not leave it out" $?
[ "$(cat "$T/st/report.rc")" = 0 ] && ! grep -q '^FILE saved/start-2/' "$T/zip.txt" &&
  grep -q '^NOTE Left out: saved/start-2 (saved by an earlier version' "$T/zip.txt"
check "3 the report leaves out saved/start-2, of an earlier filter, and its note says so" $?
lr=$(cat "$T/st/list.rc"); lo=$(cat "$T/st/list-old.rc")
[ "$lr" = 0 ]
check "4 to-usb.sh list: the start saved with the filter of this version is something to copy (exit $lr)" $?
[ "$lo" = 10 ]
check "5 to-usb.sh list: with only the start of an earlier filter, nothing to copy (exit $lo)" $?
grep -E '^(FILE saved|NOTE)' "$T/zip.txt" | sed 's/^/   /'
echo "SAVED: $PASS checks passed, $FAILS failed"
[ $FAILS -eq 0 ]
