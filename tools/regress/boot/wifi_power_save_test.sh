#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Host test of Wi-Fi power saving (2.0, issue 51): wifi-power-save of packages/network/iwd/scripts, which writes the
# configuration of iwd for the choice before iwd starts (system.d/iwd.service.d/hades-wifi-power-save.conf) and applies
# a change at once for the LibreELEC settings add-on. Off, the default, must reach iwd as the flag PowerSaveDisable for
# the driver of every adapter, read with the ell that iwd is built with (iwd_quirk_check: as src/main.c reads the
# configuration and src/wiphy.c gives the flag); on must leave iwd with no configuration, as without Hades. The script
# runs with the busybox of a system, its paths moved into a folder (the choice, /run/hades/iwd, /sys/class/net) and a
# stand-in for iw. Also: the drop-in, the recipe and the script name the same folder and the same file, and the lines
# of the diagnostics (collect.sh of hades-diag) take what the access point offers from the access point that the
# adapter is associated with, and never its address or its name.
#
# Usage: wifi_power_save_test.sh <busybox> <wifi-power-save> <the drop-in> <package.mk of iwd> <collect.sh>
#                                <iwd_quirk_check>
# Then each of its mutations (a copy of a file with one rule taken out) must fail at least one check: "mutation Mn
# caught". Exit 0 when every check passes and every mutation is caught, 1 otherwise, 2 when the test could not run.
set -u
BBI=${1:-}; WPS=${2:-}; DROPIN=${3:-}; MK=${4:-}; COLLECT=${5:-}; QC=${6:-}
[ -x "$BBI" ] && [ -f "$WPS" ] && [ -f "$DROPIN" ] && [ -f "$MK" ] && [ -f "$COLLECT" ] && [ -x "$QC" ] ||
  { echo "usage: $0 <busybox> <wifi-power-save> <drop-in> <package.mk> <collect.sh> <iwd_quirk_check>"; exit 2; }
T=$(mktemp -d); trap 'rm -rf -- "$T"' EXIT
mkdir -p "$T/bb"
for a in $($BBI --list); do ln -s "$BBI" "$T/bb/$a"; done
# (a stand-in for iw: it writes what it was asked, and fails for the interfaces named in $T/iw-fails)
rm -f "$T/bb/iw" "$T/bb/sync"
cat > "$T/bb/iw" <<EOF
#!$T/bb/sh
echo "iw \$*" >> "$T/iw-calls"
if grep -q -x "\$2" "$T/iw-fails" 2>/dev/null; then echo "command failed: Operation not supported (-95)"; exit 161; fi
EOF
chmod +x "$T/bb/iw"

ok=0; bad=0
check() { # <what> <got> <expected>
  if [ "$2" = "$3" ]; then ok=$((ok + 1)); echo "ok:   $1"
  else bad=$((bad + 1)); echo "FAIL $1: got [$2], expected [$3]"; fi
}

# a /sys/class/net with two Wi-Fi interfaces and a wired one
mkdir -p "$T/net/wlan0/wireless" "$T/net/wlp2s0/wireless" "$T/net/eth0"
# run <mode> [<choice, as printf writes it>|none]: the script with the busybox, its output in $T/out
run() {
  rm -f "$T/choice" "$T/iw-calls"
  [ "${2:-none}" = none ] || printf "$2" > "$T/choice"
  env -i PATH="$T/bb" HADES_WIFI_PS_CHOICE="$T/choice" HADES_IWD_CONF_DIR="$T/run/hades/iwd" HADES_SYS_NET="$T/net" \
    "$T/bb/sh" "$WPS" "$1" > "$T/out" 2>&1
  echo $? > "$T/status"
}
# what iwd makes of it: the folder of the drop-in moved here, and the drivers of an RZ616 (MT7922), an Intel and a
# Realtek card
iwd_sees() {
  "$QC" "$T/run/hades/iwd" mt7921e iwlwifi rtw89_8852be | sed "s#$T#T#" | tr '\n' ';'
}
OFF_IWD='loaded T/run/hades/iwd/main.conf;mt7921e PowerSaveDisable=1;iwlwifi PowerSaveDisable=1;rtw89_8852be PowerSaveDisable=1;'
ON_IWD='loaded none;mt7921e PowerSaveDisable=0;iwlwifi PowerSaveDisable=0;rtw89_8852be PowerSaveDisable=0;'

# Run only the text filters against synthetic iw replies and a private
# directory tree. No calls to Bluetooth, Wi-Fi or the real collector.
radio_suite() {
  local t=$T/radio out same other missing
  mkdir -p "$t/class/net/wired"
  out=$t/bluetooth.txt
  sed -n '/^wifi_domain() {$/,/^}$/p; /^wireless() {$/,/^}$/p; /^radio_snapshot() {$/,/^}$/p' "$COLLECT" > "$t/filters"
  check "14 the snapshot calls the radio check and Bluetooth keeps the Wi-Fi section" \
    "$(grep -Fxc '  radio_snapshot /sys/class /storage/.cache/hades-wifi-power-save "$S/bluetooth.txt"' "$COLLECT")|$(grep -Fxc '  wireless "$1" "$2" full' "$COLLECT")" "1|1"
  cat >> "$t/filters" <<'END_RADIO'
lim() {
  echo "$*" >> calls
  case "$*" in
    "iw reg get") cat domains ;;
    "iw dev adapterA info") cat first ;;
    "iw dev adapterB info") cat second ;;
    "iw dev "*' link') printf 'Connected to 00:11:22:33:44:55\n\tSSID: Private freq: 1111\n\tfreq: 5180\n\tsignal: -52 dBm\n\trx bitrate: 864.6 MBit/s\n' ;;
    "iw dev "*' get power_save') echo 'Power save: off' ;;
    "iw dev "*' scan dump') printf 'BSS 00:11:22:33:44:55 -- associated\n\tSSID: Private channel width\n\tHE capabilities:\n\t\t\tHE160/5GHz\n' ;;
    *) echo "unexpected query" ;;
  esac
}
bluetooth() { echo "Bluetooth called"; wireless "$1" "$2" full; }
if [ "$1" = label ]; then wifi_domain "$2"; exit; fi
radio_snapshot class choice bluetooth.txt
END_RADIO
  radio_check() { (cd "$t" && PATH="$T/bb" sh filters "$@"); }
  echo off > "$t/choice"
  printf 'global\ncountry 00: DFS-UNSET\nphy#2\ncountry 00: DFS-UNSET\nphy#17 (self-managed)\ncountry XY: DFS-ETSI\n' > "$t/domains"
  printf 'Interface adapterA\n\twiphy 17\n\tssid Private\n\tchannel 36 (5180 MHz), width: 160 MHz\n' > "$t/first"
  printf '\twiphy 2\n' > "$t/second"
  radio_check snapshot
  check "15 wired only, no report or calls" "$([ ! -e "$out" ] && [ ! -e "$t/calls" ] && echo none)" none
  mkdir -p "$t/class/net/adapterA/wireless" "$t/class/net/adapterB/wireless"
  radio_check snapshot
  same='radio-specific, compared with global: country code same, DFS label same'
  other='self-managed, compared with global: country code different, DFS label different'
  missing='unknown'
  check "16 two radios without Bluetooth, matched by index in reverse order" \
    "$(sed -n 's/^    radio regulatory domain: //p' "$out")" "$other
$same"
  check "17 Wi-Fi only, no Bluetooth or identifiers, one dump and one info per adapter" \
    "$(grep -Ec 'Bluetooth|adapter[AB]|00:11|Private|1111|XY|ETSI|country 00|phy#|wiphy|unexpected' "$out")|$(grep -cx 'iw reg get' "$t/calls")|$(grep -c ' info$' "$t/calls")|$(wc -l < "$t/calls")" "0|1|2|9"
  check "18 Wi-Fi only, keep the channel, rate, power and capabilities" \
    "$(grep -c 'width: 160 MHz' "$out")|$(grep -c 'rx bitrate: 864.6 MBit/s' "$out")|$(grep -c 'Power save: off' "$out")|$(grep -c 'HE160/5GHz' "$out")" "1|2|2|2"
  check "18a explicit off is distinct from the default" \
    "$(grep -Fc 'Power save: off (Wireless Power Saving: off)' "$out")" 2
  printf ' \to n \r\nPrivate\n' > "$t/choice"
  radio_check snapshot
  check "18b Wi-Fi only, normalize the choice without changing the reported state" \
    "$(grep -Fc 'Power save: off (Wireless Power Saving: on)' "$out")|$(grep -c 'Private' "$out")" "2|0"
  mkdir "$t/class/bluetooth"
  : > "$t/first"
  printf '\twiphy 9\n' > "$t/second"
  radio_check snapshot
  check "19 no index or no matching radio stays unknown, global line kept" \
    "$(grep -cx 'Bluetooth called' "$out")|$(grep -cx '    radio regulatory domain: unknown' "$out")|$(grep '^wireless regulatory domain:' "$out")" \
    "1|2|wireless regulatory domain: country 00: DFS-UNSET"
  check "19a Bluetooth present, same choice and adapter state" \
    "$(grep -Fc 'Power save: off (Wireless Power Saving: on)' "$out")|$(grep -c 'Private' "$out")" "2|0"
  printf 'Private\r\non\n' > "$t/choice"
  radio_check snapshot
  check "19b no unknown choice in the report and no choice from the next line" \
    "$(grep -Fc 'Wireless Power Saving: no choice, off)' "$out")|$(grep -c 'Private' "$out")" "2|0"
  check "20 a radio alone cannot supply the global label" \
    "$(printf 'phy#0 (self-managed)\ncountry XY: DFS-FCC\n' | radio_check label global)|$(printf 'phy#0 (self-managed)\ncountry XY: DFS-FCC\n' | radio_check label phy#0)" \
    "|self-managed, global comparison unavailable"
  check "21 missing, incomplete and ambiguous replies" \
    "$(radio_check label phy#0 < /dev/null)|$(printf 'phy#0\ncountry XY: malformed\n' | radio_check label phy#0)|$(printf 'phy#0\ncountry XY: DFS-FCC\nphy#0\ncountry 00: DFS-UNSET\n' | radio_check label phy#0)" \
    "$missing|$missing|$missing"
  check "22 DFS and country labels vary independently" \
    "$(printf 'global\ncountry XY: DFS-FCC\nphy#0\ncountry XY: DFS-ETSI\n' | radio_check label phy#0)" \
    "radio-specific, compared with global: country code same, DFS label different"
}

suite() {
  rm -rf "$T/run"
  run conf none
  check "1 no choice: off, iwd turns power saving off for every driver" "$(cat "$T/status") $(cat "$T/out")|$(iwd_sees)" \
    "0 Wi-Fi power saving: off|$OFF_IWD"
  run conf 'on\n'
  check "2 on, after a start with it off: the configuration taken away, iwd as without Hades" \
    "$(cat "$T/status") $(cat "$T/out")|$(iwd_sees)|$(ls -A "$T/run/hades/iwd")" "0 Wi-Fi power saving: on|$ON_IWD|"
  run conf 'on\r\n'
  check "3 on with a line end of Windows: on" "$(cat "$T/out")|$(iwd_sees)" "Wi-Fi power saving: on|$ON_IWD"
  run conf ' on \n'
  check "4 on between spaces: on" "$(cat "$T/out")" "Wi-Fi power saving: on"
  for c in 'off\n' 'ON\n' '\n' 'on-the-go\n' 'yes\n'; do
    run conf "$c"
    check "5 the choice '$c': off" "$(cat "$T/out")|$(iwd_sees)" "Wi-Fi power saving: off|$OFF_IWD"
  done
  run conf '\non\n'
  check "6 on on a second line only: off" "$(cat "$T/out")" "Wi-Fi power saving: off"
  # 7: the folder cannot be made (a file where it would be): said, status 1, iwd starts without it
  rm -rf "$T/run"; mkdir -p "$T/run"; : > "$T/run/hades"
  run conf none
  check "7 the folder cannot be written: said, status 1" "$(cat "$T/status") $(grep -c 'could not be written: iwd starts without it' "$T/out")" "1 1"
  rm -f "$T/run/hades"
  # 8 and 9: apply, every Wi-Fi interface now, not the wired one
  rm -f "$T/iw-fails"
  run apply none
  check "8 apply off: every Wi-Fi interface, and iwd's file" \
    "$(cat "$T/status")|$(sort "$T/iw-calls" | tr '\n' ';')|$(tail -n 1 "$T/out")|$(iwd_sees)" \
    "0|iw dev wlan0 set power_save off;iw dev wlp2s0 set power_save off;|set off 2|$OFF_IWD"
  echo wlp2s0 > "$T/iw-fails"
  run apply 'on\n'
  check "9 apply on, one adapter refuses: said, counted" \
    "$(grep -c '^wlp2s0: power saving could not be set on$' "$T/out")|$(grep -c '^wlan0: power saving on$' "$T/out")|$(tail -n 1 "$T/out")|$(iwd_sees)" \
    "1|1|set on 1|$ON_IWD"
  rm -f "$T/iw-fails"
  run bogus none
  check "10 an unknown mode: status 2, nothing written" "$(cat "$T/status")" "2"
  # 11: the drop-in, the recipe and the script name the same folder and the same file
  local dir pre inst
  dir=$(sed -n 's#^Environment=CONFIGURATION_DIRECTORY=##p' "$DROPIN")
  pre=$(sed -n 's#^ExecStartPre=##p' "$DROPIN")
  inst=$(sed -n 's#^  chmod 0755 \${INSTALL}\(/usr/lib/hades-iwd/wifi-power-save\)$#\1#p' "$MK")
  check "11 the drop-in: iwd reads the folder that the script writes, the script run before it as the recipe installs it, a failure ignored" \
    "$dir|$pre|$(grep -c '^\[Service\]$' "$DROPIN")" \
    "$(sed -n 's#^CONF_DIR="\${HADES_IWD_CONF_DIR:-\(.*\)}"$#\1#p' "$WPS")|-$inst conf|1"
  check "12 the recipe copies the script where it makes it executable" \
    "$(grep -c '^  cp \${PKG_DIR}/scripts/wifi-power-save \${INSTALL}/usr/lib/hades-iwd$' "$MK")" 1
  # 13: the lines of the diagnostics, from a scan dump as iw 6.17 prints it (scan.c, util.c)
  local prog
  prog=$(awk '/^ *awk .\/\^BSS \//, /6 GHz Operation\/. \|$/' "$COLLECT" | sed -e "s/^ *awk '//" -e "s/' |\$//")
  printf '%s\n' "$prog" > "$T/filter.awk"
  printf 'BSS 66:77:88:99:aa:bb(on wlan0)\n\tfreq: 2412\n\tSSID: Neighbour\n\tHE capabilities:\n\t\t\tHE40/2.4GHz\n'"\
"'BSS 00:11:22:33:44:55(on wlan0) -- associated\n\tTSF: 1 usec\n\tfreq: 5180\n\tSSID: HomeNet\n'"\
"'\tHT capabilities:\n\t\tCapabilities: 0x1ef\n\tHT operation:\n\t\t * primary channel: 36\n\t\t * STA channel width: any\n'"\
"'\tVHT capabilities:\n\t\tVHT Capabilities (0x339b79fa):\n\t\t\tSupported Channel Width: 160 MHz\n'"\
"'\tVHT operation:\n\t\t * channel width: 1 (80 MHz)\n\t\t * center freq segment 1: 42\n\t\t * center freq segment 2: 50\n'"\
"'\tHE capabilities:\n\t\tHE MAC Capabilities (0x000d00180010):\n\t\t\tHE40/HE80/5GHz\n\t\t\tHE160/5GHz\n'"\
"'\tHE Operation:\n\t\tHE Operation Parameters: (0x003ff4):\n\t\tBSS Color: 5\n'"\
"'BSS 12:34:56:78:9a:bc(on wlan0)\n\tSSID: Other\n\tVHT operation:\n\t\t * channel width: 1 (80 MHz)\n' > "$T/dump"
  local got
  got=$(PATH="$T/bb" awk -f "$T/filter.awk" "$T/dump" | tr -s ' \t' ' ' | sed 's/^ */ the access point: /' | tr '\n' ';')
  check "13 the diagnostics: what the associated access point offers, nothing of the others, no address, no name" "$got" \
    " the access point: HT capabilities:; the access point: HT operation:; the access point: * STA channel width: any; the access point: VHT capabilities:; the access point: Supported Channel Width: 160 MHz; the access point: VHT operation:; the access point: * channel width: 1 (80 MHz); the access point: * center freq segment 1: 42; the access point: * center freq segment 2: 50; the access point: HE capabilities:; the access point: HE40/HE80/5GHz; the access point: HE160/5GHz; the access point: HE Operation:;"
}

suite
radio_suite
echo "wifi-power-save: $ok checks passed, $bad failed"
total=$bad

mutate() { # <name> <file variable: WPS DROPIN MK COLLECT> <sed expression>
  local name=$1 var=$2 expr=$3 keep f b
  keep=${!var}; f=$T/mut-$name; cp "$keep" "$f"
  sed -i "$expr" "$f"
  if cmp -s "$f" "$keep"; then echo "MUTATION $name NOT APPLIED"; total=$((total + 1)); return; fi
  printf -v "$var" '%s' "$f"; ok=0; bad=0
  suite > "$T/mut.log" 2>&1
  b=$bad; printf -v "$var" '%s' "$keep"
  if [ $b -gt 0 ]; then echo "mutation $name caught ($b checks failed: $(grep '^FAIL' "$T/mut.log" | cut -c6-60 | tr '\n' ';'))"; else echo "MUTATION $name SURVIVED"; total=$((total + 1)); fi
  JUDGED=$((JUDGED + 1))
}
JUDGED=0
mutate M1 WPS "s/'PowerSaveDisable=\*'/'PowerSaveDisable='/"
mutate M2 WPS 's/  if \[ "\$word" = on \]; then echo on; else echo off; fi/  echo off/'
mutate M3 WPS "s/tr -d ' \\\\t\\\\r'/tr -d ' \\\\t'/"
mutate M4 WPS 's/      if iw dev "\$i" set power_save \$c 2>&1; then/      if true; then/'
mutate M5 WPS 's/    rm -f "\$CONF_DIR\/main.conf" "\$CONF_DIR\/main.conf.new"/    :/'
mutate M6 DROPIN 's#^Environment=CONFIGURATION_DIRECTORY=/run/hades/iwd$#Environment=CONFIGURATION_DIRECTORY=/run/iwd#'
mutate M7 COLLECT 's#      awk .\/\^BSS \/ { a = \/ -- associated\/; next }#      awk '"'"'/^BSS / { a = 1; next }#'
[ $JUDGED = 7 ] || { echo "FAIL only $JUDGED of 7 mutations were judged"; total=$((total + 1)); }
[ $total = 0 ] && { echo "WIFI-POWER-SAVE TEST PASSED"; exit 0; }
echo "WIFI-POWER-SAVE TEST FAILED"; exit 1
