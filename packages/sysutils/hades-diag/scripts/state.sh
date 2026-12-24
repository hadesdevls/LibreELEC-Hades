#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# state.sh: how LibreELEC Hades itself is set up on this PC, for the diagnostics: what the seal and the protection
# level found in this start, whether the storage is encrypted and what opened it, the menu of systems, the last update, Hades in the browser, the screens before the
# interface, and the settings that somebody changed. Written to stdout, a section "== ..." for each. It only reads, and
# it only says what the system wrote of itself: how many phones there are and what they may, never their names or keys;
# whether a file is there, never what somebody wrote in it. The settings of Kodi are the exception that needs a list:
# a value is said where it is a number, yes or no, or one of the few texts that name hardware or a choice (TEXTS); of
# any other text, such as a password, an address or the path of a folder, only that it was changed.
#
# STATE_ROOT (tests): a folder in front of every path.
R=${STATE_ROOT:-}
one() { [ -r "$R$1" ] && head -c 400 "$R$1" 2>/dev/null | tr -s '\n\000' '  '; }
there() { [ -e "$R$1" ] && echo yes || echo no; }

echo "== protection of this start (Settings > LibreELEC > System)"
echo "seal: $(one /dev/.hades_seal)"
echo "protection: $(one /dev/.hades_protection)"
echo "system copy that started: $(one /dev/.hades_system)"
# (init, the encryption of the storage: "open tpm", "open pin", "open recovery", "closed" or "failed"; no file, not encrypted)
crypt=$(one /dev/.hades_crypt)
echo "encrypted storage: ${crypt:-no}"
echo "key of this computer: $(head -n 1 "$R/dev/.hades_key" 2>/dev/null | cut -c1-100)"
echo "kernel: seal=$(one /sys/kernel/security/hades/seal) refused=$(one /sys/kernel/security/hades/refused)"
# (the first line says how many of the things that start by themselves were allowed or refused; the rest names them)
echo "what starts by itself: $(head -n 1 "$R/dev/.hades_autorun" 2>/dev/null | cut -c1-200)"
for f in clean first_start drive_how scripts internal_disks other_disks_hidden; do
  [ -e "$R/dev/.hades_$f" ] && echo "$f: $(one /dev/.hades_$f)"
done
for f in internal-read-only clock-zone rtc-never-written; do [ -e "$R/run/hades/$f" ] && echo "$f: $(one /run/hades/$f)"; done
echo "on the boot partition: hades-unsealed=$(there /flash/hades-unsealed) hades-boot-allowed=$(there /flash/hades-boot-allowed) hades-text=$(there /flash/hades-text) HADES-SB.CER=$(there /flash/HADES-SB.CER) hades-key.txt=$(there /flash/hades-key.txt)"

echo "== menu of systems and starts"
echo "menu: $(one /dev/.hades_systems)"
# (GRUB, grub-9034: the outputs, screens and modes that the firmware had for the boot menu and the one that it took: a
# variable of the firmware, UTF-16 behind 4 bytes of attributes, that is gone at the next start)
screen=$(for f in "$R"/sys/firmware/efi/efivars/HadesScreen-*; do [ -r "$f" ] && tail -c +5 "$f" | head -c 2400; done 2>/dev/null | tr -d '\000' | tr -c ' -~' ' ')
echo "screen of the boot menu: ${screen:-not said}"
[ -e "$R/run/hades-bootnext" ] && echo "asked for in this start: $(one /run/hades-bootnext)"
[ -r "$R/run/kodi-failed-notice/count" ] && echo "times in a row that the media centre stopped at its start: $(one /run/kodi-failed-notice/count)"

echo "== updates"
# (its first line: "hades-update-result-1 <reason> <MB missing, or 0>", of an update that was not installed)
echo "an update that was not installed: $(head -n 1 "$R/storage/.cache/hades-update/last-update-result" 2>/dev/null | cut -c1-200)"
echo "copies of the system kept: $(ls -1 "$R/storage/.hades-update/backups" 2>/dev/null | grep -c .)"
echo "waiting in .update: $(ls -1 "$R/storage/.update" 2>/dev/null | grep -c .) file(s)"

echo "== free space (KiB): partition, size, used, free"
df -P -k "${R:-}/flash" "${R:-}/storage" 2>/dev/null | awk 'NR > 1 { print $NF ": " $2 " " $3 " " $4 }'

echo "== Hades in the browser"
W=$R/storage/.cache/hades-web
echo "turned on: $([ -e "$W/on" ] && echo yes || echo no); the page answers: $(systemctl is-active hades-web 2>/dev/null)"
# phone <key> <what it may> <since> <last used> <name>; action <id> <key> <what it may> <name>: how many of each
[ -r "$W/phones" ] && awk '$1 == "phone" { n[$3]++; t++ } END { s = ""; for (l in n) s = s " level " l ": " n[l] ";"; print "phones: " t + 0 ";" s }' "$W/phones" 2>/dev/null
[ -r "$W/keys" ] && awk '$1 == "action" { t++ } END { print "keys of home automation: " t + 0 }' "$W/keys" 2>/dev/null

echo "== keyboards, remote controls and controllers"
awk '/^I:/ { id = $0; sub(/^I: /, "", id) } /^N:/ { n = $0; sub(/^N: Name=/, "", n) } /^H:/ { h = $0; sub(/^H: Handlers=/, "", h); print n " " id " " h }' "$R/proc/bus/input/devices" 2>/dev/null | head -n 60

echo "== what leaves the graphics card (as its driver says it; a card that is off is not woken)"
for f in "$R"/sys/kernel/debug/dri/*/crtc-*/hades_output; do [ -r "$f" ] && { echo "--- ${f#"$R"}"; head -c 2000 "$f"; }; done 2>/dev/null

echo "== settings of the media centre that were changed"
S=$R/storage/.kodi/userdata/guisettings.xml
[ -r "$S" ] && awk '
BEGIN {
  # texts that name hardware, a format or a choice, and nothing of whose PC it is
  n = split("videoscreen.monitor videoscreen.screenmode videoscreen.whitelist videoscreen.hadesdvpath videoscreen.hadesdvstep videoscreen.hadesfinehdr videoscreen.hadesfinesdr audiooutput.audiodevice audiooutput.passthroughdevice locale.language locale.audiolanguage locale.subtitlelanguage lookandfeel.skin lookandfeel.skintheme subtitles.charset", T, " ")
  for (i = 1; i <= n; i++) text[T[i]] = 1
}
/<setting id="/ && !/default="true"/ {
  if (!match($0, /id="[^"]*"/)) next
  id = substr($0, RSTART + 4, RLENGTH - 5)
  v = $0; sub(/^[^>]*>/, "", v)
  if ($0 ~ /\/>[ \t\r]*$/) v = ""
  else if (v !~ /<\/setting>/) v = "\001"
  sub(/<\/setting>.*/, "", v)
  if (v == "") print id "="
  else if (v ~ /^(true|false|-?[0-9]+(\.[0-9]+)?)$/ && id !~ /(pin|password|token|name|user|address|server|workgroup|uuid|confirmed|folder|path)$/) print id "=" v
  else if (id in text && v != "\001") print id "=" substr(v, 1, 400)
  else print id " (changed; its text is not said here)"
}' "$S" | head -n 500
exit 0
