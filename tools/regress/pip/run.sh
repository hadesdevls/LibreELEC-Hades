#!/bin/bash
# run.sh <program> <name> <option on|off> <disc> <plan> [variable=value ...]: Kodi whole on a disc, driven by
# drive.py, in a network of its own. Inside view.sh
set -e
BIN=$1 NAME=$2 ON=$3 DISC=$4 PLAN=$5; shift 5
export "$@" X=1
BIN=$PIP_WORK/bin/$BIN; I=$REGRESS_LE_BUILD/image/system/usr; O=$PIP_WORK/out/$NAME; rm -rf "$O"; mkdir -p "$O/home/.kodi/userdata" "$O/tmp"
ip link set lo up
[ "$ON" = on ] && OPT=true || OPT=false
cat > "$O/home/.kodi/userdata/guisettings.xml" <<X
<settings version="2">
<setting id="disc.playback">2</setting>
<setting id="disc.secondaryvideo">$OPT</setting>
<setting id="disc.secondaryaudiodecode">${DECODE:-false}</setting>
<setting id="audiooutput.audiodevice">BENCH:bench</setting>
<setting id="audiooutput.passthroughdevice">BENCH:bench</setting>
<setting id="audiooutput.channels">8</setting>
<setting id="audiooutput.passthrough">${PASS:-false}</setting>
<setting id="audiooutput.ac3passthrough">${PASS:-false}</setting>
<setting id="audiooutput.eac3passthrough">${PASS:-false}</setting>
<setting id="general.addonupdates">2</setting>
<setting id="services.esenabled">true</setting>
<setting id="services.zeroconf">false</setting>
<setting id="videoplayer.adjustrefreshrate">0</setting>
<setting id="lookandfeel.skin">${SKIN:-skin.estuary}</setting>
<setting id="videolibrary.updateonstartup">false</setting>
<setting id="screensaver.mode"></setting>
</settings>
X
echo '<advancedsettings><loglevel>1</loglevel></advancedsettings>' > "$O/home/.kodi/userdata/advancedsettings.xml"
export HOME=$O/home TMPDIR=$O/tmp KODI_HOME=$KBD KODI_BIN_HOME=$I/lib/kodi KODI_TEMP=$O/tmp HADES_BENCH=$O LANG=C.UTF-8 LC_ALL=C.UTF-8
export LIBGL_ALWAYS_SOFTWARE=1 EGL_PLATFORM=surfaceless LP_NUM_THREADS=3 PYTHONHOME=$I
# (another skin goes with Estuary, as in the image; it stays in the layer over the build folder)
if [ -n "${SKIN:-}" ]; then
  rm -rf "${KBD:?}/addons/${SKIN:?}"; cp -a "$PIP_WORK/skins/$SKIN" "$KBD/addons/"; M=$KBD/system/addon-manifest.xml
  grep -q ">$SKIN<" "$M" || sed -i "s#^.*>skin.estuary<.*#&\n  <addon optional=\"true\">$SKIN</addon>#" "$M"
fi
cd "$O"
"$I/lib/ld-linux-x86-64.so.2" --library-path $PIP_WORK/gl:${PIP_OVER:+$PIP_OVER/lib:}$I/lib:$I/lib/samba:$I/lib/pulseaudio:$I/lib/mariadb:/usr/lib/x86_64-linux-gnu "$BIN" --standalone > "$O/kodi.out" 2>&1 &
PID=$!
env -u PYTHONHOME /usr/bin/python3 -I "$H/drive.py" $PID "$O" "$PIP_WORK/discs/$DISC" "$PLAN" || echo "drive: $?"
# as systemd ends it: Application.Quit only keeps the exit code in LibreELEC (its patch 1007 to Kodi)
kill -TERM $PID 2>/dev/null || true
for i in $(seq 40); do kill -0 $PID 2>/dev/null || break; sleep 0.5; done
kill -9 $PID 2>/dev/null && echo "kodi had to be killed"; wait $PID 2>/dev/null || true
