#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# What draws the screens before the interface, made of a tree for this computer, as the recipe of hades-picture
# (packages/sysutils/hades-picture/package.mk) makes it for the image:
#
#   screens_build.sh <tree> <source of LibreELEC-settings with its patches> <build folder of LibreELEC> <out>
#
#   <out>/kit           their texts in every language, their typefaces and their code (tools/make-kit.py)
#   <out>/screens-test  src/screens-test.c: a screen, or the writing of the boot menu, into a picture
#
#   screens_build.sh program <tree> <build folder of LibreELEC> <out> <name>=<its hades-picture.c>...
#
#   <out>/<name>        hades-picture for an image, with that main file (picture_race_qemu.sh)
#
# HarfBuzz, FriBidi, libpng, the typefaces that Kodi and hades-fonts bring and the compiler are those of the build folder.
# About a minute, most of it HarfBuzz. Exit 0 when all of it is there.
set -eu
PROGRAMS=""
if [ "$1" = program ]; then T=$2 B=$3 O=$4; shift 4; PROGRAMS=$*
else T=$1 SET=$2 B=$3 O=$4; fi
P=$T/packages/sysutils/hades-picture K=$T/packages/mediacenter/kodi
one() { ls -d $1 2> /dev/null | sort | tail -n 1; }
HB=$(one "$B/build/harfbuzz-[0-9]*")/src KB=$(one "$B/build/kodi-[0-9a-f]*") X=$B/toolchain/bin/x86_64-libreelec-linux-gnu-
SR=$B/toolchain/x86_64-libreelec-linux-gnu/sysroot
[ -f "$HB/harfbuzz.cc" ] && [ -d "$KB/addons" ] && [ -x "${X}gcc" ] || { echo "no harfbuzz, no kodi or no toolchain in $B"; exit 2; }
mkdir -p "$O"
[ -n "$PROGRAMS" ] ||
  g++ -O1 -std=c++17 -I"$HB" -o "$O/subset-font" "$P/tools/subset-font.cc" "$HB/harfbuzz-subset.cc" -lpthread &
${X}g++ -Os -march=x86-64-v2 -std=c++11 -fno-exceptions -fno-rtti -fno-threadsafe-statics -ffunction-sections -fdata-sections \
  -DHB_TINY -DHB_CONFIG_OVERRIDE_H=\"hb-override.h\" -I"$P/src" -c "$HB/harfbuzz.cc" -o "$O/hb.o"
wait $!
cc() {
  ${X}gcc -O2 -march=x86-64-v2 -Wall -Wextra -Werror -std=gnu11 -I"$P/src" -I"$HB" -I"$SR/usr/include/fribidi" \
    -I"$SR/usr/include/libdrm" -Wl,--gc-sections "$@"
}
PARTS="$(echo "$P"/src/{type,paint,screens,menu,picture}.c) $O/hb.o $SR/usr/lib/libfribidi.a"
for p in $PROGRAMS; do
  cc -o "$O/${p%%=*}" "${p#*=}" $PARTS -ldrm -Wl,-Bstatic -lpng16 -lz -Wl,-Bdynamic -lm
done
[ -z "$PROGRAMS" ] || exit 0
# (the names of the scripts, out of the recipe)
scripts=$(sed -n 's/^HADES_SCRIPTS="\(.*\)"$/\1/p' "$P/package.mk")
address=$(sed -n 's/^HADES_HELP_ADDRESS="\(.*\)"$/\1/p' "$P/package.mk")
[ -n "$scripts" ] && [ -n "$address" ] || { echo "no HADES_SCRIPTS or no HADES_HELP_ADDRESS in the recipe"; exit 1; }
fonts="$K/brand/src/Jost-VariableFont_wght.ttf $KB/addons/skin.estuary/fonts/NotoSans-Regular.ttf $KB/media/Fonts/arial.ttf"
for f in $scripts; do fonts="$fonts $(ls "$(one "$B/build/noto-sans-$f-[0-9]*")"/*.ttf)"; done
rm -rf "$O/kit"
python3 -I -B "$P/tools/make-kit.py" --out "$O/kit" --settings "$SET" --subset "$O/subset-font" --help-address "$address" \
  $fonts "$K/fonts/DejaVuSans.ttf"
cc -static -o "$O/screens-test" "$P/src/screens-test.c" $PARTS -lpng16 -lz -lm
echo "screens: made ($(du -sk "$O/kit" | cut -f 1) KB of texts and typefaces)"
