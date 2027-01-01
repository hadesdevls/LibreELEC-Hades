#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Host test of what the start asks hades-picture to draw: boot-picture (packages/sysutils/hades-picture/scripts, the
# picture of the start once the graphics driver has its frame buffer), kodi-display-notice and kodi-failed-notice
# (packages/mediacenter/kodi/scripts, the notices of Kodi's start). A hades-picture of the test answers as it is told
# and writes down how it was called; the paths of the scripts (/sys, /run, /dev/tty1, /dev/fb0, /flash, /proc/uptime,
# /proc/cmdline, /proc/self/mountinfo, /etc/os-release) are moved into a folder. The wait for a frame buffer is 0.3 s instead of 30 s.
# The system busybox runs them.
#
# Usage: picture_scripts_test.sh <busybox> <boot-picture> <kodi-display-notice> <kodi-failed-notice> <functions> <switch.sh>
# (functions: packages/sysutils/busybox/scripts, which makes the lines of a screen; switch.sh: packages/sysutils/hades-diag/
# scripts, the switch of the diagnostics.) What the screens say is asked of what they are drawn from, the lines that the
# scripts hand to hades-picture; screens_test.py draws them.
# With scripts that do nothing, 35 of its 49 checks fail. Exit 0 when every check passes, 1 when one fails, 2 when the test
# could not run.
set -u
BBI=${1:-}; BP=${2:-}; DN=${3:-}; FN=${4:-}; FU=${5:-}; SW=${6:-}
[ -x "$BBI" ] && [ -f "$BP" ] && [ -f "$DN" ] && [ -f "$FN" ] && [ -f "$FU" ] && [ -f "$SW" ] ||
  { echo "usage: $0 <busybox> <boot-picture> <kodi-display-notice> <kodi-failed-notice> <functions> <switch.sh>"; exit 2; }
# Work inside the fixture so replacing /run/ cannot rewrite a path inserted for /sys/ or /dev/tty1.
[[ $BBI = /* ]] || BBI=$PWD/$BBI
[[ $BP = /* ]] || BP=$PWD/$BP
[[ $DN = /* ]] || DN=$PWD/$DN
[[ $FN = /* ]] || FN=$PWD/$FN
[[ $FU = /* ]] || FU=$PWD/$FU
[[ $SW = /* ]] || SW=$PWD/$SW
work=$(mktemp -d) || exit 2
[[ $work = /* ]] || work=$PWD/$work
trap 'rm -rf -- "$work"' EXIT
cd -- "$work" || exit 2
T=.
mkdir -p "$T/bb" "$T/flash" "$T/etc"
for a in $("$BBI" --list); do ln -s "$BBI" "$T/bb/$a"; done
printf 'PRETTY_NAME="LibreELEC (Hades 1.1): devel-test"\n' > "$T/etc/os-release"
# the hades-picture of the test: "show" and "fb" answer what $T/answer-<show|fb> says, with the status of the first word
# (answer-show: one line a call, the last one for every call after it); the lines of a screen go to $T/scene
cat > "$T/bb/hades-picture" <<EOF
#!/usr/bin/env sh
echo "\$*" >> $T/calls
case "\$1 \$2" in "show scene"|"fb scene") cat > $T/scene ;; esac
case "\$1" in
  show) a=\$(head -n 1 $T/answer-show 2>/dev/null); [ -n "\$a" ] || a="ok kms"
        [ -f $T/answer-show ] && [ "\$(wc -l < $T/answer-show)" -gt 1 ] && sed -i 1d $T/answer-show ;;
  fb) a=\$(cat $T/answer-fb 2>/dev/null || echo "ok fb0") ;;
  *) a="ok nothing is held" ;;
esac
# The service has dropped its busy flag before it answers. Kodi can start here.
if [ "\$1" = show ] && [ "\$RELEASE_AFTER_NONE" = 1 ]; then
  if [ -e $T/run/hades-picture.kodi ]; then a="no Kodi was started"
  elif [ "\$a" = "none no display is on" ]; then : > $T/run/hades-picture.kodi
  fi
fi
# A second open of the same file cannot take the lock during a direct write.
if [ "\$1" = fb ] && [ "\$PROBE_FB" = 1 ]; then
  if flock -n 8 8>$T/run/hades-picture.boot-fb; then echo free; else echo held; fi >> $T/run/during-fb
fi
echo "\$a"
case "\$a" in ok*) exit 0 ;; none*) exit 3 ;; *) exit 1 ;; esac
EOF
# the choice of the display, as Kodi would make it: what $T/answer-which says, or that it is not sure
cat > "$T/bb/which-display" <<EOF
#!/usr/bin/env sh
cat $T/answer-which 2>/dev/null
EOF
# the boot partition is made writable and read-only by the switch of the diagnostics
cat > "$T/bb/mount" <<EOF
#!/usr/bin/env sh
case "\$2" in *,rw) m=rw ;; *) m=ro ;; esac
echo "x $T/flash vfat \$m,noatime 0 0" > $T/mounts
EOF
rm -f "$T/bb/systemctl"
printf '#!/usr/bin/env sh\necho "systemctl $*" >> %s\n' "$T/calls" > "$T/bb/systemctl"
chmod +x "$T/bb/hades-picture" "$T/bb/which-display" "$T/bb/mount" "$T/bb/systemctl"
place() {
  sed -e "s#/sysroot/#$T/init-#g" -e "s#/proc/self/mountinfo#$T/mountinfo#g" \
      -e "s#/sys/#$T/sys/#g" -e "s#/run/#$T/run/#g" -e "s#/dev/tty1#$T/tty1#g" -e "s#cat /dev/zero >/dev/fb0#echo zeroed >$T/fb0#" \
      -e "s#/flash/#$T/flash/#g" -e "s#^FLASH=/flash\$#FLASH=$T/flash#" -e "s#^RUNDIR=/run\$#RUNDIR=$T/run#" -e "s#/proc/uptime#$T/uptime#" \
      -e "s#/usr/lib/libreelec/functions#$T/functions.sh#" -e "s#/usr/share/hades-picture#$T/kit#" -e "s#/usr/lib/kodi/kodi-which-display#$PWD/bb/which-display#" \
      -e "s#/usr/lib/hades-diag/switch.sh#$T/switch.sh#" -e "s#/usr/lib/hades-diag/#$T/diag/#" -e "s#/proc/mounts#$T/mounts#" \
      -e "s#/storage/#$T/storage/#g" -e "s#/dev/\.#$T/dev/.#g" -e 's#^PATH=/usr/bin:/usr/sbin$#PATH=$PATH#' \
      -e "s#/proc/cmdline#$T/cmdline#g" -e "s#/etc/os-release#$T/etc/os-release#" -e "s#-ge 300 \]#-ge 3 ]#" "$1" > "$2"
}
# what the console writes in each language that has it all (make-kit.py); Czech is one that its font cannot write
mkdir -p "$T/kit/console"; echo "https://example.org/help" > "$T/kit/help.address"
for l in en_gb es_mx; do for n in 34755 34756 34757 34758 34759 34760 34761 34762 34807 34808 34809; do echo "$n $l says $n"; done > "$T/kit/console/$l"; done
place "$BP" "$T/bp.sh"; place "$DN" "$T/dn.sh"; place "$FN" "$T/fn.sh"
place "$FU" "$T/functions.sh"; place "$SW" "$T/switch-body.sh"
# The boot partition is a regular directory here. Sync its files and the directory itself.
# The -f flag would flush the entire file system hosting the test.
cat > "$T/switch.sh" <<'EOF'
sync() {
  if [ "$#" = 2 ] && [ "$1" = -f ] && [ "$2" = ./flash ]; then shift; fi
  [ "$#" = 1 ] || return 1
  case "$1" in
    ./flash|./flash/DIAG-ON.TXT|./flash/DIAG-OFF.TXT) ./bb/sync "$1" ;;
    *) return 1 ;;
  esac
}
EOF
cat "$T/switch-body.sh" >> "$T/switch.sh"
# No block devices back this fixture. A host mount must never count as a missing drive.
: > "$T/mountinfo"
if grep -Eq '/proc/self/mountinfo|/sysroot[./]' "$T/fn.sh" "$T/functions.sh"; then
  echo "picture-scripts: mount or language paths still point outside the fixture" >&2
  exit 2
fi
ok=0; bad=0
check() { if [ "$2" = "$3" ]; then ok=$((ok + 1)); echo "ok   $1"; else bad=$((bad + 1)); echo "FAIL $1"; echo "     got:  $2"; echo "     want: $3"; fi; }
# a system: <connected displays> [<name of fb0>]
system() {
  : > "$T/cmdline"
  rm -rf "$T/sys" "$T/run" "$T/calls" "$T/scene" "$T/tty1" "$T/fb0" "$T/answer-"* "$T/flash/"* "$T/storage" "$T/dev"
  mkdir -p "$T/dev"; echo "x $T/flash vfat ro,noatime 0 0" > "$T/mounts"
  mkdir -p "$T/sys/class/graphics/fb0" "$T/sys/class/vtconsole/vtcon0" "$T/run" "$T/sys/bus/pci/devices"
  echo "${2:-virtio_gpudrmfb}" > "$T/sys/class/graphics/fb0/name"
  echo "(S) dummy device" > "$T/sys/class/vtconsole/vtcon0/name"; echo 1 > "$T/sys/class/vtconsole/vtcon0/bind"
  local i
  for i in 1 2 3; do
    mkdir -p "$T/sys/class/drm/card0-HDMI-A-$i"
    if [ "$i" -le "$1" ]; then echo connected; else echo disconnected; fi > "$T/sys/class/drm/card0-HDMI-A-$i/status"
  done
}
run() { local s=$1; shift; env -i PATH="$PWD/bb" "$@" "$T/bb/sh" "$T/$s.sh" "${ARG:-}" >> "$T/out" 2>&1; }
# the lines of the last screen, one after another
scene() { tr '\t\n' ' |' < "$T/scene" 2>/dev/null; }
# somebody chose the language $1 in Kodi's settings
language() {
  mkdir -p "$T/storage/.kodi/userdata"
  printf '<settings version="2">\n    <setting id="locale.language">resource.language.%s</setting>\n</settings>\n' "$1" \
    > "$T/storage/.kodi/userdata/guisettings.xml"
}
calls() { cat "$T/calls" 2>/dev/null | tr '\n' '|'; }
at() { echo "$1.42 9.00" > "$T/uptime"; }
fstop() { at "$1"; ARG=stop run fn SERVICE_RESULT="$2" EXIT_CODE=exited EXIT_STATUS=1; }
fstart() { at "$1"; ARG=start run fn; }

# --- boot-picture
check_fb_lock() {
  local held free
  held=$(cat "$T/run/during-fb" 2>/dev/null)
  free=$("$T/bb/flock" -n 8 8>"$T/run/hades-picture.boot-fb" && echo free)
  check "boot: $1 holds the lock only while drawing" "$held/$free" "held/free"
}
system 1; : > "$T/run/hades-picture.kodi"; ARG= run bp
check "boot: Kodi was started: nothing is asked for" "$(calls)" ""
system 1; ARG= run bp
check "boot: the picture of the start, by its role and the splash screens of the system" "$(calls)" "show fit boot /usr/share/splash/splash|"
for count in 1 2; do
  system "$count"; echo "none no display is on" > "$T/answer-show"; ARG= run bp RELEASE_AFTER_NONE=1
  check "boot: Kodi started after the service found no display on ($count connected): no direct write" \
    "$([ -e "$T/run/hades-picture.kodi" ] && echo released)/$(grep -c '^fb ' "$T/calls" 2>/dev/null)" "released/0"
done
system 1; echo "none no display is on" > "$T/answer-show"; ARG= run bp PROBE_FB=1
check_fb_lock "the picture in fb0"
check "boot: no display on, one connected: into the frame buffer" "$(calls)" "show fit boot /usr/share/splash/splash|fb fit /usr/share/splash/splash|"
system 2; printf 'none no display is on
ok kms
' > "$T/answer-show"; ARG= run bp PROBE_FB=1
check_fb_lock "lighting the displays black"
check "boot: no display on, two connected: lit black, then each its own" "$(calls)" "show fit boot /usr/share/splash/splash|fb black|show fit boot /usr/share/splash/splash|"
system 2; echo "no a driver refused" > "$T/answer-show"; ARG= run bp
check "boot: not shown on each display: into the frame buffer, as the init draws it" "$(calls)" "show fit boot /usr/share/splash/splash|fb fit /usr/share/splash/splash|"
system 1; mkdir -p "$T/sys/class/vtconsole/vtcon1"; echo "(M) frame buffer device" > "$T/sys/class/vtconsole/vtcon1/name"
echo 1 > "$T/sys/class/vtconsole/vtcon1/bind"; ARG= run bp
check "boot: the console has the screen: left as it is" "$(calls)" ""
system 1; : > "$T/flash/oemsplash.png"; ARG= run bp
check "boot: a picture of the user is stretched, as the init does" "$(calls)" "show stretch boot $T/flash/oemsplash|"
system 1 "EFI VGA"; ARG= run bp
check "boot: no frame buffer of a graphics driver: nothing drawn, said" "$(calls)/$(grep -c 'is not the frame buffer of a graphics driver' "$T/out")" "/1"
system 1; echo "quiet nosplash boot=LABEL=TEST" > "$T/cmdline"; ARG= run bp
check "boot: nosplash also skips the second drawing" "$?/$(calls)" "0/"
system 2; echo "quiet nosplash" > "$T/cmdline"; : > "$T/flash/oemsplash.png"
echo "none no display is on" > "$T/answer-show"; ARG= run bp
check "boot: nosplash leaves both displays alone, even with a custom image" "$?/$(calls)" "0/"
system 1 "EFI VGA"; echo nosplash > "$T/cmdline"; : > "$T/out"; ARG= run bp
check "boot: nosplash skips the wait for a driver" "$?/$(calls)/$(grep -c 'nosplash: nothing drawn' "$T/out")" "0//1"
system 1; echo "nonosplash nosplash-extra name=nosplash nosplash=1" > "$T/cmdline"; ARG= run bp
check "boot: only a separate nosplash flag counts" "$?/$(calls)" "0/show fit boot /usr/share/splash/splash|"

# --- kodi-display-notice
system 1; ARG= run dn
check "notice: one display: nothing drawn" "$(calls)" ""
rule="layout card|lang en_gb|splash /usr/share/splash/splash fit|card tv plain|cardtitle 34755|cardline 34756|"
system 2; ARG= run dn
check "notice: two displays, not sure which one Kodi takes: the same card on each, over the picture of the start, that names none, in English where no language was chosen" "$(calls)/$(scene)" "show scene kodi|/$rule"
check "notice: held on the displays: nothing to clear from the frame buffer, and no text" "$([ -f "$T/run/kodi-display-notice.drawn" ] && echo drawn)/$([ -s "$T/tty1" ] && echo text)" "/"
system 2; language es_mx; ARG= run dn
check "notice: a language was chosen: in that one" "$(scene)" "$(echo "$rule" | sed 's/lang en_gb/lang es_mx/')"
system 2; language es_es; printf 'card0-HDMI-A-2\tLG TV SSCR2\n' > "$T/answer-which"; ARG= run dn
check "notice: the display that Kodi takes is known: that one says so, and the others name it" "$(calls)/$(scene)" "show scene kodi|/layout card|lang es_es|splash /usr/share/splash/splash fit|card tv plain|cardtitle 34753|cardline 34754 LG TV SSCR2|on card0-HDMI-A-2|layout card|splash /usr/share/splash/splash fit|card tv on|cardtitle 34752|"
system 2; language es_es; printf 'card0-HDMI-A-2\t\n' > "$T/answer-which"; ARG= run dn
check "notice: it has no name: the others say that LibreELEC Hades shows on one" "$(scene | cut -d'|' -f3-6)" "splash /usr/share/splash/splash fit|card tv plain|cardtitle 34753|cardline 34755"
system 2; printf 'card0-HDMI-A-2\tLG TV SSCR2\n' > "$T/answer-which"; ARG= run dn
check "notice: the same in English, and in nothing else, where none was chosen" "$(scene)" "layout card|lang en_gb|splash /usr/share/splash/splash fit|card tv plain|cardtitle 34753|cardline 34754 LG TV SSCR2|on card0-HDMI-A-2|layout card|splash /usr/share/splash/splash fit|card tv on|cardtitle 34752|"
# (with the second display of Kodi on: $1, and its output)
second() {
  mkdir -p "$T/storage/.kodi/userdata"
  printf '<settings version="2">\n    <setting id="videoscreen.hadessecondscreen"%s>%s</setting>\n    <setting id="videoscreen.hadessecondoutput">%s</setting>\n</settings>\n' "${3:-}" "$1" "$2" > "$T/storage/.kodi/userdata/guisettings.xml"
}
says="layout card|splash /usr/share/splash/splash fit|card tv on|cardtitle 34752|"
off="layout card|lang en_gb|splash /usr/share/splash/splash fit|card tv plain|cardtitle 34753|cardline 34754 LG TV SSCR2|"
for mode in 1 2; do
  system 2; second $mode ""; ARG= run dn
  check "notice: the second display on ($mode): both say that it shows there" "$(calls)/$(scene)" "show scene kodi|/layout card|lang en_gb|$says"
done
system 2; second 1 HDMI-A-1; printf 'card0-HDMI-A-2\tLG TV SSCR2\n' > "$T/answer-which"; ARG= run dn
check "notice: the same where it is known which is the first" "$(scene)" "layout card|lang en_gb|$says"
system 2; second 0 "" ' default="true"'; printf 'card0-HDMI-A-2\tLG TV SSCR2\n' > "$T/answer-which"; ARG= run dn
check "notice: the second display off: the other one turns off" "$(scene)" "${off}on card0-HDMI-A-2|$says"
system 3; second 1 ""; printf 'card0-HDMI-A-2\tLG TV SSCR2\n' > "$T/answer-which"
echo 90 > "$T/sys/class/drm/card0-HDMI-A-1/connector_id"; echo 110 > "$T/sys/class/drm/card0-HDMI-A-2/connector_id"; echo 9 > "$T/sys/class/drm/card0-HDMI-A-3/connector_id"; ARG= run dn
check "notice: of three, the second one is the first of the others as the kernel has them, and the third turns off" "$(scene)" "${off}on card0-HDMI-A-2|${says}on card0-HDMI-A-3|$says"
system 3; second 1 HDMI-A-1; printf 'card0-HDMI-A-2\tLG TV SSCR2\n' > "$T/answer-which"; echo 9 > "$T/sys/class/drm/card0-HDMI-A-3/connector_id"; ARG= run dn
check "notice: ... or the one that was chosen" "$(scene)" "${off}on card0-HDMI-A-2|${says}on card0-HDMI-A-1|$says"
system 2; second 1 HDMI-A-7; mkdir -p "$T/sys/class/drm/card1-DP-1"; echo connected > "$T/sys/class/drm/card1-DP-1/status"
printf 'card1-DP-1\tLG TV SSCR2\n' > "$T/answer-which"; ARG= run dn
check "notice: none of another graphics card" "$(scene)" "${off}on card1-DP-1|$says"
system 3; second 1 ""; ARG= run dn
check "notice: three, and not sure which two: nothing that could be false" "$(calls)/$(grep -c 'not sure which two of 3 displays' "$T/out")" "/1"
system 2; second 1 ""; echo "no a driver refused" > "$T/answer-show"; echo "no no fb0" > "$T/answer-fb"; ARG= run dn
check "notice: as text, none that says that one of them turns off" "$(sed 's/\x1b\[[?0-9]*[A-Za-z]//g' "$T/tty1" | tr -d '\n ')" ""
system 2; printf 'card0-HDMI-A-2\tLG TV SSCR2\n' > "$T/answer-which"; echo "no a driver refused" > "$T/answer-show"; ARG= run dn
check "notice: one picture for all of them: the card that names none, also where the display is known" "$(calls)/$(scene)" "show scene kodi|fb scene|/$rule"
system 2; echo "ok fb 2 display(s) of 1920x1080" > "$T/answer-show"; ARG= run dn
check "notice: drawn into the frame buffer: cleared from it later" "$(calls)/$([ -f "$T/run/kodi-display-notice.drawn" ] && echo drawn)" "show scene kodi|/drawn"
ARG=clear run dn
check "notice: clear lets go of a picture held and makes the frame buffer black" "$(calls)/$(cat "$T/fb0" 2>/dev/null)" "show scene kodi|stop|/zeroed"
system 3; echo "no a driver refused" > "$T/answer-show"; ARG= run dn
check "notice: not on each display: into the frame buffer" "$(calls)/$([ -f "$T/run/kodi-display-notice.drawn" ] && echo drawn)" "show scene kodi|fb scene|/drawn"
system 2; echo "no a driver refused" > "$T/answer-show"; echo "no no fb0" > "$T/answer-fb"; ARG= run dn
text() { sed 's/\x1b\[[?0-9]*[A-Za-z]//g' "$T/tty1" 2>/dev/null | sed -n 's/^    //p' | tr '\n' '|'; }
check "notice: no picture at all: the text, in English" "$(text)" "en_gb says 34755|en_gb says 34756|"
system 2; language es_mx; echo "no a driver refused" > "$T/answer-show"; echo "no no fb0" > "$T/answer-fb"; ARG= run dn
check "notice: the text in the language that was chosen" "$(text)" "es_mx says 34755|es_mx says 34756|"
system 2; language cs_cz; echo "no a driver refused" > "$T/answer-show"; echo "no no fb0" > "$T/answer-fb"; ARG= run dn
check "notice: the text in English for a language that the console cannot write" "$(text)" "en_gb says 34755|en_gb says 34756|"
system 2; echo kms > "$T/run/kodi-failed-notice.shown"; ARG= run dn; ARG=clear run dn
check "notice: the notice that Kodi could not start stays, also at clear" "$(calls)" ""

# --- kodi-failed-notice
system 2; : > "$T/out"
fstart 10; fstop 14 exit-code; fstart 16; fstop 20 exit-code
check "failed: two quick failures: nothing drawn" "$(calls)" ""
fstart 22; fstop 26 exit-code
version="cardline =LibreELEC (Hades 1.1): devel-test|"
begin="layout side|lang en_gb|title 34757|line 34758|card again plain|cardtitle 34759|cardline 34760|"
saved="card report plain|cardtitle 34761|cardline 34762|"
help="card - plain|code|cardtitle 34744|cardline 34745|$version"
diag() { ls "$T/flash" | tr '\n' ' '; [ ! -f "$T/storage/.cache/hades-diag/on-by-itself" ] || echo "by itself"; }
check "failed: the third: the notice, held on the displays, with the version and the help" "$(calls)/$(cat "$T/run/kodi-failed-notice.shown" 2>/dev/null)/$([ -s "$T/tty1" ] && echo text)/$(scene)" "show scene kodi|/kms//$begin$help"
check "failed: the diagnostics are for a person to turn on where DIAG-OFF.TXT was deleted" "$(diag)/$(grep -c 'the diagnostics stay off' "$T/out")" "/1"
check "failed: the journal has the count and the version" "$(grep -c '3 time(s) in a row; LibreELEC (Hades 1.1): devel-test' "$T/out")" "1"
: > "$T/flash/DIAG-ON.TXT"; rm -f "$T/calls"; echo "no a driver refused" > "$T/answer-show"; echo "ok fb0" > "$T/answer-fb"
fstart 28; fstop 31 signal
check "failed: with the diagnostics on, into the frame buffer, and it says that they are saved" "$(calls)/$(cat "$T/run/kodi-failed-notice.shown" 2>/dev/null)/$(scene)" "show scene kodi|fb scene|/fb/$begin$saved$help"
fstart 33; fstop 600 success
check "failed: Kodi ran: the notice is taken from the frame buffer" "$([ -f "$T/run/kodi-failed-notice.shown" ] && echo shown)/$(cat "$T/fb0" 2>/dev/null)" "/zeroed"
check "failed: and diagnostics that a person turned on stay on" "$(diag)" "DIAG-ON.TXT "

system 2; language pt_br; : > "$T/flash/DIAG-OFF.TXT"
fstart 10; fstop 14 exit-code; fstart 16; fstop 20 exit-code
check "diagnostics: off until the third failure" "$(diag)" "DIAG-OFF.TXT "
fstart 22; fstop 26 exit-code
check "diagnostics: on by themselves at the third one, and they save this start" "$(diag)/$(calls)" "DIAG-ON.TXT by itself/systemctl --no-block start hades-diag.service|show scene kodi|"
check "diagnostics: the notice says so, in the language that was chosen" "$(scene)" "layout side|lang pt_br|title 34757|line 34758|card again plain|cardtitle 34759|cardline 34760|card report plain|cardtitle 34761|cardline 34762|card - plain|code|cardtitle 34744|cardline 34745|$version"
fstart 28; fstop 31 exit-code
check "diagnostics: once in a start" "$(diag)/$(calls)" "DIAG-ON.TXT by itself/systemctl --no-block start hades-diag.service|show scene kodi|show scene kodi|"
fstart 33; fstop 60 success
check "diagnostics: a Kodi that ended by itself at once says nothing of the failure: they stay on" "$(diag)" "DIAG-ON.TXT by itself"
fstart 70; fstop 140 success
check "diagnostics: off again once Kodi ran for a minute" "$(diag)/$(awk '{ print $4 }' "$T/mounts")" "DIAG-OFF.TXT /ro,noatime"
sw() { env -i PATH="$PWD/bb" "$T/bb/sh" "$T/switch.sh" "$@" 2>&1; echo "$?"; }
sw on by-itself > /dev/null; sw on > /dev/null
check "switch: what a person asks for is theirs: not turned off by itself" "$(diag)/$(sw off by-itself | tr '\n' ' ')/$(diag)" "DIAG-ON.TXT /on 0 /DIAG-ON.TXT "
check "switch: and off is off" "$(sw off | tr '\n' ' ')/$(diag)" "off 0 /DIAG-OFF.TXT "
system 2; : > "$T/flash/DIAG-OFF.TXT"; mkdir -p "$T/storage/.cache"; : > "$T/storage/.cache/hades-diag"
check "switch: not on by itself where that cannot be noted" "$(sw on by-itself | tail -n 1)/$(diag)" "20/DIAG-OFF.TXT "
system 2; echo "no a driver refused" > "$T/answer-show"; echo "no no fb0" > "$T/answer-fb"
fstart 40; fstop 42 exit-code; fstart 44; fstop 46 exit-code; fstart 48; fstop 50 exit-code
check "failed: no picture at all: the text, with the count" "$(grep -c '^    Kodi (3): ' "$T/tty1" 2>/dev/null)/$(cat "$T/run/kodi-failed-notice.shown" 2>/dev/null)" "1/text"
ARG=clear run dn
check "failed: clear leaves the text of the notice" "$(grep -c '^    Kodi (3): ' "$T/tty1" 2>/dev/null)" "1"
echo "picture-scripts: $ok checks passed, $bad failed"
[ $bad = 0 ]
