#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Host test of what the diagnostics say of how LibreELEC Hades is set up on a PC (packages/sysutils/hades-diag/scripts/
# state.sh), with the busybox of an image and a made-up system in which every name, key and password that somebody could
# have written has the word SECRET in it:
#   1  nothing of it is said: no name of a phone, no key, no password, no address, no path of a folder, in a list, in a
#      setting whose text goes on in another line, or in one of digits alone (a PIN)
#   2  the state is: the seal, the protection, the menu, the update that was not installed, the space, how many phones
#      there are at each level, the keyboards
#   3  each setting that was changed is there, with its value where it is a number, yes or no, or names hardware; the
#      ones as they came are not
#   4  a system with none of those files: every section, no error
#
# Usage: diag_state_test.sh <busybox> <state.sh>
# One line per check, "  ok   <n> ..." or "  FAIL <n> ...", and "DIAGSTATE: <n> checks passed, <f> failed". Exit 0 when
# every check passes, 1 when one fails, 2 when it could not run.
set -u
export LC_ALL=C
BB=${1:-}; ST=${2:-}
[ -x "$BB" ] && [ -f "$ST" ] || { echo "usage: $0 <busybox> <state.sh>"; exit 2; }
T=$(mktemp -d); trap 'rm -rf -- "$T"' EXIT
mkdir -p "$T/bb" "$T/none"
for a in $("$BB" --list); do ln -s "$BB" "$T/bb/$a"; done
# (systemctl is not of busybox; the state of the service is asked of it only)
printf '#!/bin/sh\necho active\n' > "$T/bb/systemctl"; chmod 0755 "$T/bb/systemctl"
PASS=0 FAILS=0
check() { if [ "$2" = 0 ]; then echo "  ok   $1"; PASS=$((PASS + 1)); else echo "  FAIL $1"; FAILS=$((FAILS + 1)); fi; }
R=$T/r
mkdir -p "$R"/dev "$R"/run/hades "$R"/run/kodi-failed-notice "$R"/flash "$R"/sys/kernel/security/hades "$R"/proc/bus/input \
  "$R"/storage/.cache/hades-web "$R"/storage/.cache/hades-update "$R"/storage/.hades-update/backups "$R"/storage/.update \
  "$R"/storage/.kodi/userdata "$R"/sys/kernel/debug/dri/0/crtc-1 "$R"/sys/firmware/efi/efivars
echo 'not sealed: hades-unsealed' > "$R/dev/.hades_seal"
echo 'level=2 seal=off notices=on ask=0' > "$R/dev/.hades_protection"
printf 'tpm not given: PCR\nSECRETline\n' > "$R/dev/.hades_key"
echo 'open pin' > "$R/dev/.hades_crypt"
printf 'refused 2\n[{"path": "/storage/.config/SECRET.sh"}]\n' > "$R/dev/.hades_autorun"
echo 'menu=on text=off default=windows system=hades' > "$R/dev/.hades_systems"
said='outputs 1; screens 2560x1440; modes 1024x768 2560x1440; mode 1024x768 to 2560x1440'
{ printf '\006\000\000\000'; printf '%s\000' "$said" | sed 's/./&\x00/g'; } > "$R/sys/firmware/efi/efivars/HadesScreen-7410c8ab-8ce5-449f-b1dc-3491368a4b6b"
echo 3 > "$R/run/kodi-failed-notice/count"
printf 'hades-update-result-1 space 412\nThe update of SECRET was not installed\n' > "$R/storage/.cache/hades-update/last-update-result"
: > "$R/flash/hades-unsealed"; echo 'key=SECRETSECRETSECRETSECR' > "$R/flash/hades-key.txt"
: > "$R/storage/.cache/hades-web/on"
{ echo 'hades phones 1'; echo 'key SECRET0123'; echo 'phone SECRETa 2 1 2 Phone of SECRET'; echo 'phone SECRETb 2 1 2 x'
  echo 'phone SECRETc 4 1 2 SECRET tablet'; } > "$R/storage/.cache/hades-web/phones"
echo 'action SECRETid SECRETkey 1,2 Lamp of SECRET' > "$R/storage/.cache/hades-web/keys"
mkdir -p "$R/storage/.cache/hades-tv"; printf 'hades-tv 1\naddress 192.168.7.77\nname TV of SECRET\nkey SECRETtv\n' > "$R/storage/.cache/hades-tv/television"
printf 'I: Bus=0003 Vendor=046d Product=c52b Version=0111\nN: Name="Logitech K400"\nP: Phys=usb-1\nU: Uniq=SECRETserial\nH: Handlers=sysrq kbd event3\n\n' > "$R/proc/bus/input/devices"
echo 'format=rgb bpc=12' > "$R/sys/kernel/debug/dri/0/crtc-1/hades_output"
cat > "$R/storage/.kodi/userdata/guisettings.xml" <<'X'
<settings version="2">
    <setting id="audiooutput.passthrough">true</setting>
    <setting id="audiooutput.audiodevice">ALSA:hdmi:CARD=NVidia,DEV=0</setting>
    <setting id="audiooutput.channels" default="true">1</setting>
    <setting id="videoscreen.whitelist">0384002160023.97600pstd,0384002160024.00000pstd</setting>
    <setting id="videoscreen.hadesprojectorpassword">SECRET1</setting>
    <setting id="videoscreen.hadeslut3dhdr">/storage/SECRET.cube</setting>
    <setting id="videoscreen.hadescurves">a SECRET
second line of SECRET</setting>
    <setting id="services.webserverpassword">12345678</setting>
    <setting id="services.webserverusername">87654321</setting>
    <setting id="services.devicename">PC of SECRET</setting>
    <setting id="pvrparental.pin">4321</setting>
    <setting id="network.httpproxyserver">10.1.2.3</setting>
    <setting id="videoscreen.hadespeak">-2.5</setting>
    <setting id="subtitles.custompath" />
</settings>
X
run() { STATE_ROOT=$1 PATH="$T/bb" "$T/bb/sh" "$ST" > "$2" 2> "$2.err"; }
O=$T/out
run "$R" "$O"; rc=$?
[ $rc = 0 ] && [ -s "$O" ] && ! grep -q -E 'SECRET|12345678|87654321|4321|10\.1\.2\.3' "$O"
st=$?; grep -E 'SECRET|12345678|87654321|4321|10\.1\.2\.3' "$O" | head -3
check "1 no name, key, password, PIN, address or path of anybody is said" $st
n=0
while IFS= read -r l; do grep -q -x -F -- "$l" "$O" || { echo "       not said: $l"; n=1; }; done <<'L'
seal: not sealed: hades-unsealed 
protection: level=2 seal=off notices=on ask=0 
encrypted storage: open pin 
key of this computer: tpm not given: PCR
what starts by itself: refused 2
menu: menu=on text=off default=windows system=hades 
screen of the boot menu: outputs 1; screens 2560x1440; modes 1024x768 2560x1440; mode 1024x768 to 2560x1440
times in a row that the media centre stopped at its start: 3 
an update that was not installed: hades-update-result-1 space 412
turned on: yes; the page answers: active
keys of home automation: 1
"Logitech K400" Bus=0003 Vendor=046d Product=c52b Version=0111 sysrq kbd event3
format=rgb bpc=12
L
grep -q '^phones: 3;.* level 2: 2;' "$O" && grep -q '^phones: 3;.* level 4: 1;' "$O" && grep -q -E '/flash: [0-9]+ [0-9]+ [0-9]+$|^/' "$O" &&
  grep -q 'hades-unsealed=yes hades-boot-allowed=no' "$O" && grep -q 'hades-key.txt=yes' "$O" || n=1
check "2 the seal, the protection, the menu, the update, the space, the phones by level, the keyboards" $n
n=0
while IFS= read -r l; do grep -q -x -F -- "$l" "$O" || { echo "       not said: $l"; n=1; }; done <<'L'
audiooutput.passthrough=true
audiooutput.audiodevice=ALSA:hdmi:CARD=NVidia,DEV=0
videoscreen.whitelist=0384002160023.97600pstd,0384002160024.00000pstd
videoscreen.hadespeak=-2.5
subtitles.custompath=
videoscreen.hadescurves (changed; its text is not said here)
services.webserverpassword (changed; its text is not said here)
pvrparental.pin (changed; its text is not said here)
videoscreen.hadeslut3dhdr (changed; its text is not said here)
L
grep -q 'audiooutput.channels' "$O" && n=1
[ "$(sed -n '/^== settings/,$p' "$O" | grep -c .)" = 14 ] || n=1
check "3 each setting that was changed, with its value where it is a number, yes or no, or names hardware" $n
run "$T/none" "$O.none"; rc=$?
[ $rc = 0 ] && grep -q -x 'encrypted storage: no' "$O.none" && grep -q -x 'screen of the boot menu: not said' "$O.none" && [ "$(grep -c '^== ' "$O.none")" = "$(grep -c '^== ' "$O")" ] && [ ! -s "$O.none.err" ] && [ ! -s "$O.err" ]
st=$?; cat "$O.none.err" "$O.err"
check "4 with none of it there: every section, and no error" $st
echo "DIAGSTATE: $PASS checks passed, $FAILS failed"
[ $FAILS = 0 ]
