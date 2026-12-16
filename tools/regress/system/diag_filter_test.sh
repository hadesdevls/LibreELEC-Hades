#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Host test of what the filter of the diagnostics (packages/sysutils/hades-diag/scripts/redact.sh) leaves of a
# password, of the name of a drive and of a serial number in the files that it does not treat as logs, and of what
# pastekodi uploads. It runs with the busybox of an image (its sh, awk and sed), and pastekodi INSIDE the system tree of
# the image (in a user and mount namespace of its own, without privilege), with a stand-in of pastebinit that keeps
# what it is given:
#   1  the kernel's command line with a password, a pre-shared key, a token and an address with a password in it, as
#      results.txt and the kernel log hold it, through "redact.sh ids" and "redact.sh tree" (results.txt, dmesg.txt,
#      dmesg.txt.gz): none of them is left, and what tells about the system (iommu.passthrough=1, a key ID) is
#   2  the configuration of Samba with the shares of drives whose names Samba could not take as they are (a link in
#      /run/samba/media: spaces folded, brackets and "%" made "_", "-2" after a name taken), through the filter for
#      logs and through "ids": no name of a drive is left, in a section or in its path, and the shares of the system
#      keep theirs
#   3  an EDID with a DisplayID block that holds a serial number: whole, cut short in that block, and with a section
#      longer than its block: the serial number is gone, the length stays, and the checksums of the base and of the
#      block are as right as they were
#   4  pastekodi: what it uploads has been through the filter (no password, no name of a drive); "-u" uploads it as it
#      is and "-c" prints it as it is (what Submit Log reads and filters itself); without the filter nothing is uploaded
#      and the exit status is not 0
#
# Usage: diag_filter_test.sh <system tree of an image> <folder of redact.sh, redact-ids.awk, redact.sed> <pastekodi>
# One line per check, "  ok   <n> ..." or "  FAIL <n> ...", and "DIAGFILTER: <n> checks passed, <f> failed". Exit 0
# when every check passes, 1 when one fails, 2 when it could not run.
set -u
export LC_ALL=C
SYS=${1:-}; SD=${2:-}; PK=${3:-}
[ -x "$SYS/usr/bin/busybox" ] && [ -f "$SD/redact.sh" ] && [ -f "$SD/redact-ids.awk" ] && [ -f "$SD/redact.sed" ] && [ -f "$PK" ] ||
  { echo "usage: $0 <system tree> <folder of redact.sh> <pastekodi>"; exit 2; }
for d in dev proc storage run tmp; do [ -d "$SYS/$d" ] || { echo "the tree has no /$d"; exit 2; }; done
[ -f "$SYS/usr/bin/pastebinit" ] && [ -d "$SYS/usr/lib/hades-diag" ] || { echo "the tree has no pastebinit or hades-diag"; exit 2; }
T=$(mktemp -d); trap 'rm -rf -- "$T"' EXIT
mkdir -p "$T/bb" "$T/bt"
for a in $("$SYS/usr/bin/busybox" --list); do ln -s "$SYS/usr/bin/busybox" "$T/bb/$a"; done
printf '%s\n' 0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef > "$T/key"
PASS=0 FAILS=0
# (the status is taken before the message is made: a command substitution in the message would set $? to its own)
check() { if [ "$2" = 0 ]; then echo "  ok   $1"; PASS=$((PASS + 1)); else echo "  FAIL $1"; FAILS=$((FAILS + 1)); fi; }
rf() { PATH="$T/bb" HADES_REDACT_KEY="$T/key" HADES_REDACT_HOST=myhtpc HADES_REDACT_BT="$T/bt" /usr/bin/timeout 120 "$T/bb/sh" "$SD/redact.sh" "$@"; }
SECRETS='hunter2|s3cr3t-psk|tok123x|pw9z|bobpw77'
kept() { grep -q 'iommu\.passthrough=1' "$1" && grep -q 'module\.sig_enforce=1' "$1" && grep -q 'sig_key=1A2B3C4D' "$1"; }

echo "1. a password on the kernel's command line"
CL='BOOT_IMAGE=/KERNEL quiet my_password=hunter2 wifi.psk=s3cr3t-psk api_token=tok123x pass=pw9z iommu.passthrough=1 module.sig_enforce=1 sig_key=1A2B3C4D nfsroot=nfs://bob:bobpw77@nas/root'
mkdir -p "$T/in"
printf '== cmdline\n%s\n' "$CL" > "$T/in/results.txt"
printf '[    0.000000] Kernel command line: %s\n[    0.100000] Unknown kernel command line parameters "my_password=hunter2", will be passed to user space.\n' "$CL" > "$T/in/dmesg.txt"
gzip -c "$T/in/dmesg.txt" > "$T/in/dmesg-old.txt.gz"
rf ids < "$T/in/results.txt" > "$T/ids.txt"; rc=$?
[ $rc = 0 ] && ! grep -q -E "$SECRETS" "$T/ids.txt" && kept "$T/ids.txt"
check "1a redact.sh ids: no password, key, token or password of an address left; iommu, sig_enforce and the key ID kept" $?
rf tree "$T/in" "$T/out"; rc=$?
{ cat "$T/out/results.txt" "$T/out/dmesg.txt"; gzip -dc "$T/out/dmesg-old.txt.gz"; } > "$T/tree.txt" 2> /dev/null
[ $rc = 0 ] && [ -s "$T/out/results.txt" ] && [ -s "$T/out/dmesg.txt" ] && ! grep -q -E "$SECRETS" "$T/tree.txt" && kept "$T/tree.txt"
check "1b redact.sh tree: results.txt, dmesg.txt and dmesg.txt.gz without them, the rest kept" $?

echo "2. the shares of drives in the configuration of Samba"
cat > "$T/smb.conf" <<'C'
[global]
  server string = LibreELEC
[Videos]
  path = /storage/videos
[Juan Disk]
  path = /media/Juan Disk
[Familia Norte]
  path = /run/samba/media/Familia Norte
[Familia Norte-2]
  path = /run/samba/media/Familia Norte-2
[Ana_s Fotos 100_]
  path = /run/samba/media/Ana_s Fotos 100_
[Kodi-Failed]
  path = /storage/.kodi.FAILED
C
NAMES='Juan|Familia|Norte|Ana_s|Fotos'
for m in log ids; do
  if [ $m = log ]; then rf < "$T/smb.conf" > "$T/smb.$m"; else rf ids < "$T/smb.conf" > "$T/smb.$m"; fi
  rc=$?
  [ $rc = 0 ] && ! grep -q -E "$NAMES" "$T/smb.$m" && [ "$(grep -c '^\[\[volume-[0-9a-f]*\]\]$' "$T/smb.$m")" = 4 ] &&
    [ "$(grep -c '^  path = /run/samba/media/\[volume-[0-9a-f]*\]$' "$T/smb.$m")" = 3 ] &&
    grep -q -x '\[Videos\]' "$T/smb.$m" && grep -q -x '\[Kodi-Failed\]' "$T/smb.$m" && grep -q -x '\[global\]' "$T/smb.$m" &&
    [ "$(grep -c '' "$T/smb.$m")" = 14 ]
  st=$?
  if [ $m = log ]; then n="2a through the filter for logs"; else n='2b through the filter for "ids"'; fi
  check "$n: no name of a drive left, a marker for each of the 4 shares and the 3 links, the shares of the system kept" $st
done

echo "3. the serial number in a DisplayID block of an EDID"
python3 -I - "$T" <<'PY'
import sys
T = sys.argv[1]
base = bytearray(128)
base[0:8] = b'\x00\xff\xff\xff\xff\xff\xff\x00'; base[8:10] = b'\x1e\x6d'; base[12:16] = b'\x04\x03\x02\x01'
base[18] = 1; base[19] = 4; base[126] = 1
base[127] = (-sum(base[:127])) % 256
def ext(seclen):
    b = bytearray(128)
    b[0] = 0x70; b[1] = 0x20; b[2] = seclen; b[3] = 0; b[4] = 0
    p = 5
    b[p:p + 3] = bytes([0x20, 0, 12])                  # product identification, 12 bytes
    b[p + 3:p + 15] = bytes([0x00, 0x1a, 0x2b, 0x34, 0x12, 0xde, 0xad, 0xbe, 0xef, 1, 33, 0])
    end = 5 + 15
    if seclen == 15: b[end] = (-sum(b[1:end])) % 256   # the checksum of the section
    b[127] = (-sum(b[:127])) % 256
    return b
open(f'{T}/whole.bin', 'wb').write(base + ext(15))
open(f'{T}/cut.bin', 'wb').write((base + ext(15))[:128 + 40])
open(f'{T}/long.bin', 'wb').write(base + ext(200))
PY
for e in whole cut long; do
  rf edid "$T/$e.bin" "$T/$e.out"; rc=$?
  python3 -I - "$T/$e.bin" "$T/$e.out" <<'PY'
import sys
a, b = open(sys.argv[1], 'rb').read(), open(sys.argv[2], 'rb').read()
ok = len(a) == len(b) and b'\xde\xad\xbe\xef' not in b and b[12:16] == b'\0\0\0\0'
ok = ok and sum(b[:128]) % 256 == sum(a[:128]) % 256
if len(a) >= 256:
    ok = ok and sum(b[128:256]) % 256 == sum(a[128:256]) % 256
sys.exit(0 if ok else 1)
PY
  st=$?
  [ $rc = 0 ] && [ $st = 0 ]
  st=$?
  case $e in whole) n="3a whole" ;; cut) n="3b cut short in that block" ;; long) n="3c its section longer than the block" ;; esac
  check "$n: an EDID with a DisplayID block, no serial number, the same length and checksums" $st
done

echo "4. pastekodi"
mkdir -p "$T/st/.kodi/temp" "$T/root" "$T/diag" "$T/nodiag" "$T/st/out"
cp "$SD"/redact.sh "$SD"/redact-ids.awk "$SD"/redact.sed "$T/diag/"
cp "$PK" "$T/pastekodi"
printf '2026-12-16 10:00:00.000 T:1   info <general>: password=hunter2, the drive /var/media/Juan Disk/Film/film.mkv\n' > "$T/st/.kodi/temp/kodi.log"
printf '#!/bin/sh\ncat > /storage/out/uploaded.$$\necho https://paste.example.invalid/x\n' > "$T/pastebinit"
chmod 0755 "$T/pastekodi" "$T/pastebinit"
cat > "$T/st/run.sh" <<'R'
#!/bin/sh
# Inside the image
mkdir -p /run/samba && printf '[Juan Disk]\n  path = /media/Juan Disk\n' > /run/samba/smb.conf
o=/storage/out
pastekodi > $o/default.stdout 2> $o/default.stderr; echo $? > $o/default.rc; ls $o | grep -c '^uploaded\.' > $o/default.n
for f in $o/uploaded.*; do mv "$f" $o/default.up; done
pastekodi -u > $o/u.stdout 2> $o/u.stderr; echo $? > $o/u.rc
for f in $o/uploaded.*; do mv "$f" $o/u.up; done
pastekodi -c > $o/c.stdout 2> $o/c.stderr; echo $? > $o/c.rc; ls $o | grep -c '^uploaded\.' > $o/c.n
mount --bind /storage/nodiag /usr/lib/hades-diag 2> /dev/null || echo "no bind" > $o/nodiag.err
pastekodi > $o/nf.stdout 2> $o/nf.stderr; echo $? > $o/nf.rc; ls $o | grep -c '^uploaded\.' > $o/nf.n
echo done > $o/done
R
mv "$T/diag" "$T/nodiag" "$T/st/"
timeout 300 unshare --user --map-root-user --mount bash -c '
  set -e
  SYS=$1; T=$2
  mount --rbind "$SYS" "$T/root"
  mount --rbind /dev "$T/root/dev"
  mount --rbind /proc "$T/root/proc"
  mount --bind "$T/st" "$T/root/storage"
  mount -t tmpfs tmpfs "$T/root/run"
  mount -t tmpfs tmpfs "$T/root/tmp"
  mount --bind "$T/st/diag" "$T/root/usr/lib/hades-diag"
  mount --bind "$T/pastekodi" "$T/root/usr/bin/pastekodi"
  mount --bind "$T/pastebinit" "$T/root/usr/bin/pastebinit"
  exec chroot "$T/root" /bin/sh /storage/run.sh
' bash "$SYS" "$T" > "$T/inside.log" 2>&1
O=$T/st/out
[ -f "$O/done" ] && [ ! -f "$O/nodiag.err" ] || { echo "the run inside the image did not end:"; tail -n 5 "$T/inside.log"; exit 2; }
[ "$(cat "$O/default.rc")" = 0 ] && [ "$(cat "$O/default.n")" = 1 ] && [ -s "$O/default.up" ] &&
  ! grep -q -E 'hunter2|Juan' "$O/default.up" && grep -q 'Juan\|password=' "$O/c.stdout" &&
  grep -q -x '\[\[volume-[0-9a-f]*\]\]' "$O/default.up"
st=$? rc=$(cat "$O/default.rc")
check "4a pastekodi uploads what went through the filter: no password, no name of a drive (exit $rc)" $st
[ "$(cat "$O/u.rc")" = 0 ] && grep -q 'hunter2' "$O/u.up" && grep -q -x '\[Juan Disk\]' "$O/u.up"
check "4b pastekodi -u uploads it as it is" $?
[ "$(cat "$O/c.n")" = 0 ] && grep -q 'hunter2' "$O/c.stdout" && grep -q -x '\[Juan Disk\]' "$O/c.stdout"
check "4c pastekodi -c prints it as it is, and uploads nothing" $?
[ "$(cat "$O/nf.rc")" != 0 ] && [ "$(cat "$O/nf.n")" = 0 ] && grep -q 'nothing was uploaded' "$O/nf.stderr"
st=$? rc=$(cat "$O/nf.rc")
check "4d without the filter: nothing uploaded, exit $rc, and it says why" $st

echo "DIAGFILTER: $PASS checks passed, $FAILS failed"
[ $FAILS = 0 ]
