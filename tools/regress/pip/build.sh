#!/bin/bash
# build.sh <name> [commit], inside view.sh: the files of the tree that differ go into the view, the archives that
# Kodi is linked from are built again and it is linked with hostmain.cpp in the place of its main()
set -e
T=$PIP_WORK/tree L=$PIP_WORK/log
rm -rf "$T"; mkdir -p "$T"
if [ -n "${2:-}" ]; then
  git -C "$PIP_KODI" archive "$2" | tar x -C "$T"
else
  (cd "$PIP_KODI" && git ls-files -z | tar -c --null -T -) | tar x -C "$T"
fi
rsync -rc --out-format='%n' "$T/" "$KSRC/"; rm -rf "$T"
# (what CMake was told may have changed with the files)
"$P/bin/ninja" build.ninja > "$L/cmake.log" 2>&1 || { tail -20 "$L/cmake.log"; exit 1; }
# a library of DVDs whose patches changed is extracted again: they do not apply to what is patched already
for s in build/build-libdvd*/src/build-libdvd*-stamp; do
  l=${s##*/}; l=${l%-stamp}
  ! "$P/bin/ninja" -n "$s/$l-patch" | grep -q "patch step" || rm -f "$s/$l-download"
done
"$P/bin/ninja" -t commands kodi.bin | tail -1 > "$L/link.txt"
# shellcheck disable=SC2046
nice -n 5 "$P/bin/ninja" -j "${J:-6}" $(tr ' ' '\n' < "$L/link.txt" | grep -E '^build/.*\.a$' | sort -u) \
  CMakeFiles/kodi.dir/xbmc/platform/posix/main.cpp.o > "$L/ninja.log" 2>&1 || { grep -m 20 error "$L/ninja.log"; exit 1; }
# the settings and the English texts are read from the folder of the build
for f in system/settings/settings.xml addons/resource.language.en_gb/resources/strings.po; do
  cp "$KSRC/$f" "$KBD/$f"
done
# (the package of Kodi puts it into the textures of Estuary)
[ ! -f "$H/../../../packages/mediacenter/kodi/hades/commentary.png" ] ||
  install -D "$H/../../../packages/mediacenter/kodi/hades/commentary.png" "$KBD/addons/skin.estuary/media/osd/fullscreen/buttons/commentary.png"
python3 "$H/link.py" "$PIP_WORK/bin/$1" "$H/hostmain.cpp" "$L/link.txt"
