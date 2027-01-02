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
#   5  the names that nothing in their form tells, in the lines that Kodi, sshd, the kernel, systemd, iwd and add-ons
#      write: a computer, a profile, a user, a share of the network that is mounted, a title in the data of an add-on,
#      the serial number in the name of a disk, a place on the map, who an account is of; and the names of the profiles
#      of Kodi wherever they stand (a plain word only beside "profile"), with the marker of the folder of the profile.
#      None is left, what the line says is, lines that only look like them stay as they were, and a second pass changes
#      nothing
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
rf() { PATH="$T/bb" HADES_REDACT_KEY="$T/key" HADES_REDACT_HOST=myhtpc HADES_REDACT_BT="$T/bt" HADES_REDACT_PROFILES="$T/profiles.xml" /usr/bin/timeout 120 "$T/bb/sh" "$SD/redact.sh" "$@"; }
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

echo "5. names that nothing in their form tells"
# <what must not be left, a regular expression>|<what must stay, as it is>|<the line>: the lines are the ones that Kodi,
# sshd, the kernel, systemd, iwd and add-ons write
cat > "$T/names.tsv" <<'C'
SYNTHETIC-FRAME|0 and 4096 bytes, serial number: [serial-|DVBridge: plane offsets 0 and 4096 bytes, serial number: SYNTHETIC-FRAME
nas-ana|Unable to lookup host: '[lan-name-|2026-12-23 02:00:00.000 T:1  error <general>: Unable to lookup host: 'nas-ana'
Ana|ES: Incoming connection from [name-|2026-12-23 02:00:00.000 T:1   info <general>: ES: Incoming connection from Phone of Ana
Ana|] from [lan-ip-|2026-12-23 02:00:00.000 T:1   info <general>: ES: Client Phone of Ana from 192.168.77.45 timed out
NAS-ANA|there may be trouble ahead|2026-12-23 02:00:00.000 T:1 warning <general>: WakeOnAccess failed to bring up [NAS-ANA] - there may be trouble ahead !
NAS-ANA|triggered by accessing : [lan-name-|2026-12-23 02:00:00.000 T:1   info <general>: WakeOnAccess [NAS-ANA] triggered by accessing : NAS-ANA
Ana|for profile "[name-|2026-12-23 02:00:00.000 T:1  fatal <general>: CProfileManager: unable to load settings for profile "Ana"
Ana|(mount denied)|2026-12-23 02:00:00.000 T:1  error <general>: NFS: Failed to mount nfs share: /volume1/Ana (mount denied)
Ana|.mkv' error: 'nfs_open call failed'|2026-12-23 02:00:00.000 T:1  error <general>: CNFSFile::Open: Unable to open file: 'volume1/Ana/Film of Ana (1972).mkv' error: 'nfs_open call failed'
Ana|.mkv) stat failed|2026-12-23 02:00:00.000 T:1  error <general>: NFS: Failed to stat(volume1/Ana/Film (1972).mkv) stat failed
Ana|(denied)|2026-12-23 02:00:00.000 T:1  error <general>: GetDirectory: Failed to open '/volume1/Ana' (denied)
nas-ana|not responding, timed out|kernel: nfs: server nas-ana not responding, timed out
ANA|Attempting to mount //[lan-name-|kernel: CIFS: Attempting to mount //NAS-ANA/Films_ANA
ANA|BAD_NETWORK_NAME|kernel: CIFS: VFS: \\NAS-ANA\Films_ANA BAD_NETWORK_NAME: \\NAS-ANA\Films_ANA
ana\|ANA|vers=3.1.1|//NAS-ANA/Films_ANA /storage/nas cifs rw,relatime,vers=3.1.1,username=ana,domain=ANAHOME,uid=0 0 0
ana\|Ana|vers=4.2|nas-ana:/volume1/Ana /storage/nas nfs4 rw,relatime,vers=4.2 0 0
Ana\|II|"type":"movie","year":1974|2026-12-23 02:00:00.000 T:1   info <general>: script.x: Notification: xbmc Player.OnAVChange {"item":{"title":"Film of Ana, Part \"II\" End","type":"movie","year":1974}}
Ana|'page': 1|plugin.video.x: {'query': 'Film of Ana', 'page': 1}
Ana|\"id\":3|request {\"label\":\"Film of Ana\",\"id\":3}
Ana|.es.srt" to match to the speech|2026-12-23 02:00:00.000 T:1   info <general>: CSubtitleSpeechSync: 812 lines of "Film of Ana (1972).es.srt" to match to the speech
Ana|.psk|iwd[501]: Could not read /storage/.cache/iwd/WiFi-Ana.psk
00e04c680123|flags=4163|enx00e04c680123: flags=4163<UP,BROADCAST,RUNNING,MULTICAST>  mtu 1500
ANA0007F|usb-HIKSEMI_[serial-|lrwxrwxrwx 1 root root 9 /dev/disk/by-id/usb-HIKSEMI_2015ANA0007F-0:0 -> ../../sda
ANA901234|nvme-Samsung_SSD_990_PRO_2TB_[serial-|lrwxrwxrwx 1 root root 9 /dev/disk/by-id/nvme-Samsung_SSD_990_PRO_2TB_S7KANA901234-part2 -> ../../nvme0n1p2
0123456789ABCDEF|nvme-eui.[serial-|lrwxrwxrwx 1 root root 9 /dev/disk/by-id/nvme-eui.0123456789ABCDEF -> ../../nvme0n1
WCCANA12345|Job timed out|systemd[1]: dev-disk-by\x2did-ata\x2dWDC_WD40EFRX_WD\x2dWCCANA12345\x2dpart1.device: Job timed out.
Ana\|0123456789abcdef|magnet:?|plugin.video.x: magnet:?xt=urn:btih:0123456789abcdef0123456789abcdef01234567&dn=Film+of+Ana
ana99|premium until 2027-01-01|Real-Debrid username: ana99, premium until 2027-01-01
ana|"accountName":"|{"user_id": "ana4455", "accountName":"ana"}
43\.36\|5\.84|weather|weather: lat=43.36029&lon=-5.84476
ana|nvalid user [user-|sshd[99]: Invalid user ana from 192.168.77.9 port 4001
ana|port 4001 [preauth]|sshd[99]: Connection closed by invalid user ana 192.168.77.9 port 4001 [preauth]
Eva\|Norte\|Zaragoza|"user":{"name":"[user-|[ trakt ] {"private":false,"user":{"name":"Eva Norte","location":"Zaragoza"}}
7741\|ana99|'points': 1200|[ POV ] account: {'id': 7741, 'username': 'ana99', 'points': 1200}
Ana\|ana|\"vip\":true,\"ids\":{\"slug\":\"[user-|{\"user\":{\"username\":\"ana99\",\"name\":\"Ana\",\"vip\":true,\"ids\":{\"slug\":\"ana-99\"}}}
nas-ana\|Familia|is not available|2026-12-23 02:00:00.000 T:1 warning <general>: //nas-ana.local/Familia is not available
NAS-ANA\|Familia|is not available|2026-12-23 02:00:00.000 T:1 warning <general>: \\NAS-ANA\Familia is not available
ana99|user=[redacted]|copy.sh: user=ana99 started
NAS-ANA\|Familia|VideoPlayer::OpenFile: smb://USERNAME:|VideoPlayer::OpenFile: smb://USERNAME:PASSWORD@NAS-ANA/Familia/A Film.mkv
Ana\|Zubiria|] from special://masterprofile/profiles/[name-|script.x: Loading profile Ana Zubiria from special://masterprofile/profiles/Ana Zubiria/
Zubiria|good evening, [name-|service.x: good evening, Ana Zubiria
Juan|], welcome|service.x: Juan & Ana, welcome
Ana|switching to the profile [name-|script.x: switching to the profile Ana
ana\|clave|curl -u [redacted] https://|curl -u ana:clave https://nas.example/x
Ana|of type '_http._tcp'|CZeroconfBrowserAvahi::resolveCallback Failed to resolve service 'PC of Ana' of type '_http._tcp' in domain 'local': Timeout reached
C
# (lines that look like those and say nothing of anybody: each stays as it is)
cat > "$T/plain.txt" <<'C'
2026-12-28 01:23:45.678 T:1   info <general>: DVBridge: imported as R16 and GR32 (modifier linear, pitches 3840 and 3840 bytes, 1 object), plane offsets 0 and 4177920 bytes
2026-12-23 02:00:00.000 T:1  error <general>: Unable to open file: '/usr/share/kodi/media/x.png' error: 'x'
systemd[1]: Failed to open '/etc/passwd' (denied)
the output: lat=12.5 lon=3.25 title: "Dolby Vision", label: none
kernel: Command line: BOOT_IMAGE=/KERNEL boot=LABEL=LIBREELEC disk=LABEL=STORAGE quiet
2026-12-23 02:00:00.000 T:1   info <general>: CSubtitleSeekSearch: 3 track(s), cues for 2 of them; read in 12 ms
{"title":"","label":"","query":""}
script.x: Python runs //usr/share/kodi/addons/script.x/default.py
login[7]: user=root uid=0
{"id":7741,"name":"Dolby Vision","type":"movie","user":false}
the profile of this video is Main 10, by Anabel
Ana is a plain word, and this line is of something else
C
# (the profiles of Kodi, as it writes its list of them)
cat > "$T/profiles.xml" <<'C'
<profiles>
    <profile>
        <id>0</id>
        <name>Master user</name>
        <directory pathversion="1">special://masterprofile/</directory>
    </profile>
    <profile>
        <id>1</id>
        <name>Ana Zubiria</name>
        <directory pathversion="1">profiles/Ana Zubiria/</directory>
    </profile>
    <profile>
        <name>Ana</name>
    </profile>
</profiles>
C
# (and the last good copy of it, where one of them still is)
cat > "$T/profiles.xml.good" <<'C'
<profiles>
    <profile>
        <name>Juan &amp; Ana</name>
    </profile>
</profiles>
C
for m in log ids; do
  cut -d'|' -f1- "$T/names.tsv" | python3 -I -c '
import re, sys
for line in open(sys.argv[1], encoding="utf-8"):
    print(re.split(r"(?<!\\)\|", line.rstrip("\n"), maxsplit=2)[2])' "$T/names.tsv" > "$T/names.in"
  if [ $m = log ]; then rf < "$T/names.in" > "$T/names.$m"; else rf ids < "$T/names.in" > "$T/names.$m"; fi
  rc=$?
  python3 -I - "$T/names.tsv" "$T/names.$m" > "$T/names.said" <<'PY'
import re, sys
rows = [re.split(r'(?<!\\)\|', x.rstrip('\n'), maxsplit=2) for x in open(sys.argv[1], encoding='utf-8')]
out = open(sys.argv[2], encoding='utf-8').read().splitlines()
bad = 0 if len(rows) == len(out) else 1
for (gone, stays, line), o in zip(rows, out):
    if re.search(gone.replace(r'\|', '|'), o) or stays not in o:
        bad += 1
        print('       left, or taken with it:', o[:200])
print(len(rows))
sys.exit(bad != 0)
PY
  st=$?
  grep -a 'left, or' "$T/names.said"
  [ $rc = 0 ] && [ $st = 0 ]
  st=$?
  if [ $m = log ]; then n="5a through the filter for logs"; else n='5b through the filter for "ids"'; fi
  check "$n: the names of $(tail -n 1 "$T/names.said") lines gone, what they say kept" $st
done
rf < "$T/plain.txt" > "$T/plain.log" && rf ids < "$T/plain.txt" > "$T/plain.ids" && cmp -s "$T/plain.txt" "$T/plain.log" && cmp -s "$T/plain.txt" "$T/plain.ids"
st=$?; [ $st = 0 ] || diff "$T/plain.txt" "$T/plain.log" | sed 's/^/       /'
check "5c lines that only look like them: as they were" $st
rf < "$T/names.log" > "$T/names.again" && cmp -s "$T/names.log" "$T/names.again"
check "5d what went through the filter goes through it again and stays the same" $?
m=$(sed -n 's/^script\.x: Loading profile \(\[name-[0-9a-f]*\]\) from .*\/profiles\/\1\/$/\1/p' "$T/names.log")
[ -n "$m" ] && grep -q -x -F "service.x: good evening, $m" "$T/names.log"
check "5e the name of a profile and its folder have the same marker" $?

echo "DIAGFILTER: $PASS checks passed, $FAILS failed"
[ $FAILS = 0 ]
