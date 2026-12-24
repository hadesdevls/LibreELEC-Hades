#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Host test of what samba-config opens to a guest. Samba with a password (SAMBA_SECURE="true"), turned off, and
# without a password for every share (SAMBA_GUEST_ALL="true", as in LibreELEC) must give what the reference gives;
# without a password otherwise, only the media shares open to a guest, and the shares that can change the system
# ask for the user and the password. The test runs samba-config INSIDE the system tree of an image (in a user,
# mount and network namespace of its own, without privilege; /run, /var and /tmp on tmpfs), reads what it wrote
# with the image's testparm, and then asks the image's smbd itself, on the loopback of that namespace, with the
# image's smbclient: as nobody (no user), as a user that Samba does not know, with the user and the password, and
# with a wrong password. Encryption (SAMBA_ENCRYPT) is seen on the wire: smbclient, as a device of today and as one that
# goes no higher than SMB 2.1, reads a file through a relay that says whether its text went by in the clear.
# In a user namespace made without privilege, setgroups() is refused, and smbd stops where it calls it: a stand-in
# (compiled here with the host's gcc, loaded only into smbd) answers it without changing anything. Groups play no
# part in what is tested: every user of these shares is root, and Samba decides who reaches a share by the session
# (guest or not), not by groups.
#
# Usage: guest_test.sh <system tree of an image> <samba-config> <reference samba-config>
# WORK=<folder> keeps the outputs there. Exit 0 when every check passes, 1 when one fails, 2 when the test could not
# run.
set -u
export LC_ALL=C
SYS=$1; SCRIPT=$2; REF=$3
HERE=$(cd "$(dirname "$0")" && pwd)
W=${WORK:-$(mktemp -d)}
for t in busybox testparm smbclient smbpasswd; do
  [ -x "$SYS/usr/bin/$t" ] || { echo "not a system tree with $t: $SYS"; exit 2; }
done
[ -x "$SYS/usr/sbin/smbd" ] || { echo "not a system tree with smbd: $SYS"; exit 2; }
for d in dev proc storage run var tmp; do [ -d "$SYS/$d" ] || { echo "the tree has no /$d"; exit 2; }; done
command -v gcc > /dev/null || { echo "no gcc on this host for the stand-in of setgroups()"; exit 2; }
rm -rf "$W/storage"; mkdir -p "$W/storage/test" "$W/storage/ref" "$W/storage/lib"
cp "$SCRIPT" "$W/storage/test/samba-config" && cp "$REF" "$W/storage/ref/samba-config" || exit 2
cat > "$W/setgroups.c" <<'EOF'
/* setgroups() for smbd in a user namespace made without privilege: answered, nothing changed */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <grp.h>
#include <stdarg.h>
#include <sys/syscall.h>
long syscall(long n, ...)
{
	static long (*real)(long, ...);
	long a[6];
	va_list ap;
	va_start(ap, n);
	for (int i = 0; i < 6; i++)
		a[i] = va_arg(ap, long);
	va_end(ap);
	if (n == SYS_setgroups)
		return 0;
	if (!real)
		real = (long (*)(long, ...))dlsym(RTLD_NEXT, "syscall");
	return real(n, a[0], a[1], a[2], a[3], a[4], a[5]);
}
int setgroups(size_t n, const gid_t *g)
{
	(void)n;
	(void)g;
	return 0;
}
EOF
gcc -O2 -shared -fPIC -o "$W/storage/lib/setgroups-stand-in.so" "$W/setgroups.c" || exit 2
cat > "$W/storage/lib/relay.py" <<'EOF'
"""Relay one connection of port 4445 to smbd and say whether the text of the file went by in the clear."""
import select
import socket
import sys
import time

out, text = sys.argv[1], b"IN-THE-CLEAR"
listener = socket.create_server(("127.0.0.1", 4445))
listener.settimeout(20)
open(out + ".ready", "w").close()
client, _ = listener.accept()
server = socket.create_connection(("127.0.0.1", 445))
seen, end = {client: b"", server: b""}, time.monotonic() + 20
while time.monotonic() < end:
    for s in select.select([client, server], [], [], 1)[0]:
        data = s.recv(65536)
        if not data:
            end = 0
            break
        seen[s] += data
        (server if s is client else client).sendall(data)
with open(out, "w") as f:
    f.write("clear" if text in seen[server] else "not-clear")
EOF
cat > "$W/storage/run.sh" <<'EOF'
#!/bin/sh
# Inside the image: each case with the samba-config under test (and with the reference, those it must match)
O=/storage/out
SV=/storage/.cache/services
rm -rf $O; mkdir -p $O $SV /storage/fakebin
mkdir -p /var/lib/samba/private /var/cache/samba /var/lock /var/log
# the folders of /storage, a drive, a link named like a media folder that leads to the settings
for d in /storage /storage/videos /storage/videos/sub /storage/music /storage/tvshows /storage/recordings \
         /storage/downloads /storage/pictures /storage/emulators /storage/screenshots /storage/picons /storage/.config \
         /storage/.kodi /storage/.kodi/userdata /storage/.update /storage/backup /storage/logfiles /storage/.kodi.FAILED \
         /var/media/USBDISK; do
  mkdir -p "$d" && echo MARK > "$d/MARK"
done
for d in /storage/videos /storage/.config; do echo IN-THE-CLEAR > $d/TEXT; done
ln -s /storage/.config /storage/linked
ln -s /storage/.config /storage/videos/escape
printf '#!/bin/sh\nexit 1\n' > /storage/fakebin/testparm; chmod 755 /storage/fakebin/testparm
# svc <case>: the settings of the service for the case
svc() {
  rm -f $SV/samba.conf $SV/samba.disabled /storage/.cache/hades-network /storage/.config/samba.conf \
        /storage/.config/samba-more.conf
  login='SAMBA_USERNAME="tester"\nSAMBA_PASSWORD="Pw123456"\n'
  case $1 in
    secure) printf "SAMBA_AUTOSHARE=\"true\"\nSAMBA_SECURE=\"true\"\nSAMBA_ENCRYPT=\"off\"\n$login" > $SV/samba.conf ;;
    # the encryption that the user chose: with a password; with a password and a configuration that says otherwise of
    # its own, and one with a share that must be encrypted; without a password, the media shares; without a password,
    # every share. "encown" chose none
    encdes) printf "SAMBA_SECURE=\"true\"\nSAMBA_ENCRYPT=\"desired\"\n$login" > $SV/samba.conf ;;
    encshare) printf "SAMBA_SECURE=\"true\"\nSAMBA_ENCRYPT=\"desired\"\n$login" > $SV/samba.conf ;;
    encreq|encuser) printf "SAMBA_SECURE=\"true\"\nSAMBA_ENCRYPT=\"required\"\nSAMBA_MAXPROTOCOL=\"SMB2\"\n$login" > $SV/samba.conf ;;
    encmedia) printf "SAMBA_SECURE=\"false\"\nSAMBA_GUEST_ALL=\"false\"\nSAMBA_ENCRYPT=\"required\"\n$login" > $SV/samba.conf ;;
    encall) printf "SAMBA_SECURE=\"false\"\nSAMBA_GUEST_ALL=\"true\"\nSAMBA_ENCRYPT=\"required\"\n$login" > $SV/samba.conf ;;
    encown) printf "SAMBA_SECURE=\"true\"\nSAMBA_ENCRYPT=\"off\"\n$login" > $SV/samba.conf ;;
    off) printf "SAMBA_AUTOSHARE=\"true\"\nSAMBA_SECURE=\"false\"\n$login" > $SV/samba.disabled ;;
    all) printf "SAMBA_AUTOSHARE=\"true\"\nSAMBA_SECURE=\"false\"\nSAMBA_GUEST_ALL=\"true\"\n$login" > $SV/samba.conf ;;
    media|userconf|tpfail)
      printf "SAMBA_AUTOSHARE=\"true\"\nSAMBA_SECURE=\"false\"\nSAMBA_GUEST_ALL=\"false\"\n$login" > $SV/samba.conf ;;
    # as 1.3.2 left it: no SAMBA_GUEST_ALL, LibreELEC's user, no password
    upgrade|upgradele)
      printf 'SAMBA_AUTOSHARE="true"\nSAMBA_SECURE="false"\nSAMBA_USERNAME="libreelec"\nSAMBA_PASSWORD=""\n' > $SV/samba.conf ;;
  esac
  [ $1 = upgradele ] && echo libreelec > /storage/.cache/hades-network
  case $1 in
    encown) sed -e 's/^  smb encrypt = .*/  Server SMB Encrypt = desired/' /etc/samba/smb.conf > /storage/.config/samba.conf ;;
    encshare) { cat /etc/samba/smb.conf; printf '\n[Mine]\n  path = /storage/videos\n  smb encrypt = required\n'; } > /storage/.config/samba.conf ;;
    encuser) sed -e 's/^  smb encrypt = .*/  Server SMB Encrypt = off/' /etc/samba/smb.conf > /storage/.config/samba.conf ;;
  esac
  if [ $1 = userconf ]; then
    # a configuration of the user's own: a share of all of /storage ("Public" with capitals), a link, a path with
    # "..", a link in the videos that leads to the settings, a share with no path, one that takes "guest ok" from
    # [global], one that is "guest only", a macro, one in an included file; and a folder of the videos
    { awk '{ print } /^\[global\]$/ { print "  guest ok = yes" }' /etc/samba/smb.conf
      printf '\n[Everything]\n  path = /storage\n  Public = Yes\n\n[Linked]\n  path = /storage/linked\n  public = yes\n'
      printf '\n[DotDot]\n  path = /storage/videos/../.kodi\n  public = yes\n\n[VideoLink]\n  path = /storage/videos/escape\n'
      printf '  guest ok = yes\n\n[NoPath]\n  comment = no path\n\n[Inherit]\n  path = /storage/.kodi\n\n[OnlyGuest]\n'
      printf '  path = /storage/backup\n  guest only = yes\n  guest ok = yes\n\n[Macro]\n  path = /storage/videos/%%U\n'
      printf '  public = yes\n\n[Sub]\n  path = /storage/videos/sub\n  guest ok = yes\n\n'
      printf 'include = /storage/.config/samba-more.conf\n'
    } > /storage/.config/samba.conf
    printf '[Included]\n  path = /storage/.config\n  guest ok = yes\n' > /storage/.config/samba-more.conf
  fi
}
# pass <variant> <case>: samba-config of that variant, what it wrote, and what testparm reads in it
pass() {
  rm -rf /run/samba
  svc $2
  if [ $2 = tpfail ]; then
    PATH=/storage/fakebin:$PATH /bin/sh /storage/$1/samba-config > $O/$1-$2.log 2>&1
  else
    /bin/sh /storage/$1/samba-config > $O/$1-$2.log 2>&1
  fi
  echo $? > $O/$1-$2.rc
  cp /run/samba/smb.conf $O/$1-$2.conf
  cat /run/samba/samba.map > $O/$1-$2.map 2> /dev/null || echo NONE > $O/$1-$2.map
  cat $SV/samba.conf $SV/samba.disabled > $O/$1-$2.svc 2> /dev/null
  testparm -s -l -v /run/samba/smb.conf > $O/$1-$2.tp 2> $O/$1-$2.tperr
}
# probe <variant> <case> <who> <share> <smbclient options>: whether that share can be read (the file MARK in it)
probe() {
  local v=$1 c=$2 who=$3 share=$4 out r res
  shift 4
  out=$(smbclient "$@" "//127.0.0.1/$share" -c 'get MARK /dev/null' 2>&1); r=$?
  if [ $r = 0 ]; then
    res=OK
  else
    res=$(printf '%s\n' "$out" | grep -o 'NT_STATUS_[A-Z_]*' | head -n 1)
    [ -n "$res" ] || res="FAILED-$r"
  fi
  printf '%s %s %s %s\n' "$c" "$who" "$share" "$res" >> $O/$v-e2e
}
# wire <case> <who> <share> <smbclient options>: the file TEXT of that share through the relay: "clear" or "not-clear"
# where it could be read, as its text went by, or the NT_STATUS of the refusal
wire() {
  local c=$1 who=$2 share=$3 seen=/tmp/wire-$1-$2-$3 out r res i=0
  shift 3
  python3 /storage/lib/relay.py $seen 2>> $O/relay.log &
  while [ ! -e $seen.ready ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done
  out=$(smbclient "$@" -p 4445 "//127.0.0.1/$share" -c 'get TEXT /dev/null' 2>&1); r=$?
  wait $!
  if [ $r = 0 ]; then
    res=$(cat $seen)
  else
    res=$(printf '%s\n' "$out" | grep -o 'NT_STATUS_[A-Z_]*' | head -n 1)
  fi
  printf '%s %s %s %s\n' "$c" "$who" "$share" "${res:-FAILED-$r}" >> $O/test-e2e
}
# smbd_up / smbd_down: the image's smbd with what the last pass wrote, on the loopback
smbd_up() {
  LD_PRELOAD=/storage/lib/setgroups-stand-in.so smbd -F --debug-stdout --debuglevel=1 \
    >> $O/smbd.log 2>&1 &
  SMBD=$!
  # (listening on port 445 of this namespace's loopback: 01BD in /proc/net/tcp, state 0A)
  i=0
  while [ $i -lt 50 ]; do
    grep -q ':01BD 00000000:0000 0A' /proc/net/tcp 2> /dev/null && return 0
    kill -0 $SMBD 2> /dev/null || return 1
    sleep 0.2; i=$((i + 1))
  done
  return 1
}
smbd_down() { kill $SMBD 2> /dev/null; wait $SMBD 2> /dev/null; sleep 0.5; }
asks() { # <variant> <case> <who> <smbclient options>: the probes of the shares of every kind (Logfiles only where it
  # must refuse: one that lets in runs the report of the diagnostics, its "root preexec")
  local v=$1 c=$2 who=$3 s
  shift 3
  for s in Videos USBDISK Update Configfiles Userdata Backup Kodi-Failed; do probe $v $c $who $s "$@"; done
  case $c:$who in
    media:anon|media:stranger|upgrade:anon|upgrade:stranger|userconf:anon|userconf:stranger) probe $v $c $who Logfiles "$@" ;;
  esac
}
for c in secure off all upgradele encown; do pass ref $c; done
for c in off upgradele tpfail encown encuser encshare; do pass test $c; done
# and what smbd lets in: without a password for the media shares only (also with the user's own shares, and after an
# update, with the login that samba-config made), with a password, and every share
: > $O/test-e2e
for c in media upgrade userconf secure all; do
  pass test $c
  echo "== $c" >> $O/smbd.log
  if ! smbd_up; then echo "$c smbd did-not-start -" >> $O/test-e2e; smbd_down; continue; fi
  asks test $c anon -N
  asks test $c stranger -U 'stranger%x'
  if [ $c = upgrade ]; then
    pw=$(sed -n 's/^SAMBA_PASSWORD="\(.*\)"$/\1/p' $SV/samba.conf)
    asks test $c user -U "libreelec%$pw"
  else
    asks test $c user -U 'tester%Pw123456'
    asks test $c wrongpw -U 'tester%nope'
  fi
  if [ $c = userconf ]; then
    for s in Everything Linked DotDot VideoLink Inherit OnlyGuest Included Sub; do probe test $c anon $s -N; done
  fi
  smbd_down
done
# encryption, with a device of today and an old one (SMB 2.1, which has none), with the login and as a guest
OLD='--option=clientmaxprotocol=SMB2_10'
for c in secure encdes encreq encmedia encall; do
  pass test $c
  echo "== $c" >> $O/smbd.log
  if ! smbd_up; then echo "$c smbd did-not-start -" >> $O/test-e2e; smbd_down; continue; fi
  for s in Videos Configfiles; do
    wire $c today $s -U 'tester%Pw123456'
    wire $c old $s -U 'tester%Pw123456' $OLD
    wire $c todayguest $s -N
    wire $c oldguest $s -N $OLD
  done
  smbd_down
done
exit 0
EOF
ROOT=$(mktemp -d)
unshare --user --map-root-user --net --mount bash -c '
  set -e
  SYS=$1; W=$2; ROOT=$3
  ip link set lo up
  mount --rbind "$SYS" "$ROOT"
  mount --rbind /dev "$ROOT/dev"
  mount --rbind /proc "$ROOT/proc"
  mount --bind "$W/storage" "$ROOT/storage"
  mount -t tmpfs tmpfs "$ROOT/run"
  mount -t tmpfs tmpfs "$ROOT/var"
  mount -t tmpfs tmpfs "$ROOT/tmp"
  mount -o remount,bind,ro "$ROOT"
  exec chroot "$ROOT" /bin/sh /storage/run.sh
' bash "$SYS" "$W" "$ROOT"
rc=$?
rmdir "$ROOT" 2> /dev/null
[ $rc -eq 0 ] || { echo "the run inside the image failed ($rc)"; exit 2; }
echo "outputs: $W/storage/out"
python3 -I "$HERE/guest_verdict.py" "$W/storage/out"
