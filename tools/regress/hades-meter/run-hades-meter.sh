#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# run-hades-meter.sh: the program that reads a colour meter (packages/mediacenter/hades-meter), with meters that are not
# there: fake_meters.py answers byte by byte as each model does, and looks at a display that is a spectrum
# (physics.py), so what is right is known. With the address and undefined behaviour sanitizers, but for filter and vm.
#   lists        the patches of ArgyllCMS on the source of the recipe; which of its files are in the program, each with
#                the licence that was read, and no other; what has to be the same in two places (lists_check.py)
#   codes        the codes of the i1Displays, which are in nothing that is published: without_codes.py, which takes them out
#                of the source of ArgyllCMS, and codes_gate.py, which looks for them, both ways (codes_test.py). With the
#                archive as Debian has it; the copy that goes with the sources of a release has none to try it with
#   reader       what the player takes of that archive, once somebody lets it (Kodi: Codes.h), and what it takes of any
#                other (codes_reader.cpp)
#   meters       each model: it is known, it reads colours, greys and black, its kinds of display, the light of the room
#                (meters_test.py)
#   faults       meters that break, lie, go away or are no meters, and a player that says what it should not
#                (faults_test.py)
#   corrections  .ccss, .ccmx and .edr: the good ones make the readings right, and any other is refused
#                (corrections_test.py)
#   lights       by how much the readings are better when the kind of display is told (lights_check.py)
#   fuzz         files of corrections and descriptors of USB changed at random (files_fuzz.c)
#   filter       what the program can still ask of the kernel once it has shut itself in (filter_test.c)
#   link         the player's side of it (Kodi: xbmc/windowing/gbm/measure/MeterLink.h) with a program at the other end
#                that says anything, and how it knows that a meter was plugged in (link_test.cpp)
#   calibration  the player's calibration (Kodi: xbmc/windowing/gbm/measure) on displays that are not there, judged by
#                what they show and not by what their meter says: its numbers, what goes wrong, and a hundred displays at
#                random, none of which may be worse for it (calibration_test.cpp, displays.h)
#   guide        what a person goes through (Kodi: Guide.h), with people who do anything, cuts of every kind, and what they
#                read in each step; and what is kept of a calibration, and put back (Kept.h), stopped at each of its writes
#                (guide_test.cpp, kept_test.cpp)
#   player       the player's side, the program and a meter, all three at once (player_test.cpp, player_test.py)
#   vm           the program built as in the image, with the image's kernel, systemd and udev, its units and its rule, in
#                a virtual machine without a network; the meters are plugged into its USB (vm_test.py, usbredir.py).
#                What its unit alone would let it reach. It needs KVM, and an image made in the build folder
# and each with the mutants of mutants.py, which must fail.
# reader, link, calibration, guide and player take Kodi's sources from REGRESS_KODI_GIT, and the headers they need from REGRESS_LE_BUILD.
# usage: run-hades-meter.sh all | verdict [<log>] | <stage>...       (settings: lib/regress.sh)
#   REGRESS_METER_ROUNDS   how many meters broken at random (default 300)
#   REGRESS_METER_DISPLAYS how many displays at random (default 100)
#   REGRESS_METER_PEOPLE   how many people who press anything (default 100)
# Nothing of it opens a device or listens in a network. Writes only under $REGRESS_WORK/hades-meter.
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../lib/regress.sh"
rg_init hades-meter
. "$RG_LIB/each.sh"
export PYTHONDONTWRITEBYTECODE=1
ROUNDS=${REGRESS_METER_ROUNDS:-300}
PACKAGE=packages/mediacenter/hades-meter
DISPLAYS=${REGRESS_METER_DISPLAYS:-100}
PEOPLE=${REGRESS_METER_PEOPLE:-100}
T=$RG_W/tree # package/ and argyll/, patched, and kodi/ (measure/, dvbridge/)

prepare() {
  local ver sha tb p
  rg_fresh "$RG_W/le" "$T"
  rg_le_tree "$RG_W/le" $PACKAGE packages/graphics/argyll || return 1
  ver=$(rg_pkgvar packages/graphics/argyll PKG_VERSION)
  sha=$(rg_pkgvar packages/graphics/argyll PKG_SHA256)
  tb=$(rg_source argyll "argyll-$ver.tar.xz") || { echo "no argyll-$ver.tar.xz in REGRESS_SOURCES"; return 1; }
  mv "$RG_W/le/$PACKAGE" "$T/package"
  ln -s "$tb" "$T/archive"
  mkdir "$T/argyll"
  tar -xJf "$tb" -C "$T/argyll" --strip-components=1 --wildcards '*/spectro/*.[ch]' '*/xicc/*.[ch]' '*/cgats/*.[ch]' '*/numlib/*.[ch]' '*/doc/Environment.html' &&
    python3 -I "$RG_W/le/packages/graphics/argyll/without_codes.py" --tree "$T/argyll" "$tb" "$sha" || return 1
  if [ -n "${REGRESS_KODI_GIT:-}" ]; then
    local k
    k=$(rg_kodi) || return 1
    mkdir "$T/kodi" && cp -r "$k/xbmc/windowing/gbm/measure" "$k/tools/dvbridge" "$T/kodi/" &&
      cp "$k/addons/resource.language.en_gb/resources/strings.po" "$k/system/hades/overlays/DialogHadesMeter.xml" "$T/kodi/" &&
      cp "$k/system/language-overlay/resource.language.es_es/strings.po" "$T/kodi/es_es.po" || return 1
  fi
  for p in "$RG_W"/le/packages/graphics/argyll/patches/*.patch; do
    patch -d "$T/argyll" -p1 --fuzz=0 -s < "$p" || { echo "$(basename "$p") does not apply"; return 1; }
  done
}

options() { # <tree>
  echo "-std=gnu17 -D_GNU_SOURCE -DSALONEINSTLIB -I$1/package/sources/include -I$1/package/sources
        -isystem $1/argyll/spectro -isystem $1/argyll/xicc -isystem $1/argyll/cgats -isystem $1/argyll/numlib"
}

# build <tree> <out> asan | plain | image: the objects, and hades-meter or the program of the test
build() {
  local t=$1 o=$2 kind=$3 cc=gcc f c more own drivers
  rg_fresh "$o"
  own="-Wall -Wextra -Wshadow -Wformat=2 -Wno-unused-function"
  case $kind in
    asan) c="-g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined -DHADES_METER_TEST_NO_FILTER -DSLEEPS_FASTER=100" more="-lm -lpthread" ;;
    plain) c="-g -O2" more="-lseccomp -lm -lpthread" ;;
    image)
      local s
      s=$(find "$REGRESS_LE_BUILD/build" -maxdepth 1 -name 'libseccomp-*' | head -n 1)
      cc=$REGRESS_LE_BUILD/toolchain/bin/x86_64-libreelec-linux-gnu-gcc
      c="-march=x86-64-v3 -O2 -D_FORTIFY_SOURCE=3 -fstack-protector-strong"
      own="$own -I$s/include $(find "$s"/.x86_64* -name include -type d -printf '-I%p ')"
      more="$(find "$s" -name libseccomp.so | head -n 1) -Wl,--as-needed -Wl,-z,relro,-z,now -lm" ;;
  esac
  drivers=$(sed -nE 's/^HADES_METER_DRIVERS="([^"]*)"/\1/p' "$t/package/package.mk")
  {
    # (a shift of a byte into the sign of an int, in a driver, which the compilers all do as it means)
    for f in $drivers; do echo "$c -w $([ $kind = asan ] && echo -fno-sanitize=shift-base) -c $t/argyll/spectro/$f.c -o $o/driver-$f.o"; done
    for f in "$t"/package/sources/*.c; do
      [ $kind = asan ] && [ "$(basename "$f")" = usbfs.c ] && continue # test_usb.c in its place
      echo "$c $own -c $f -o $o/$(basename "$f" .c).o"
    done
    [ $kind != asan ] || echo "$c $own -c $HERE/test_usb.c -o $o/test_usb.o"
  } | xargs -P "$RG_JOBS" -d '\n' -I{} sh -c "$cc $(options "$t" | tr '\n' ' ') {}" || return 1
  # shellcheck disable=SC2086
  case $kind in
    plain)
      rm "$o/hades-meter.o"
      gcc $(options "$t") $c $own "$HERE/filter_test.c" "$o"/*.o $more -o "$o/filter_test" ;;
    *) $cc $c "$o"/*.o $more -o "$o/hades-meter" ;;
  esac
}
build_fuzz() { # <tree> <out>
  rm "$2/hades-meter.o"
  # shellcheck disable=SC2046
  gcc $(options "$1") -g -O2 -fsanitize=address,undefined -fno-sanitize-recover=undefined -Wall -Wextra -Wno-unused-function \
    "$HERE/files_fuzz.c" "$2"/*.o -lm -lpthread -o "$2/files_fuzz"
}

# sheets <tree> <built folder>: what the test of the page has for the screens of the guide is what the guide says
sheets() {
  STALE=
  "$2/guide_test" "$1/kodi/strings.po" sheets "$1/kodi/es_es.po" "$1/kodi/DialogHadesMeter.xml" > "$2/sheets.json" &&
    cmp "$2/sheets.json" "$HERE/../hades-web/tests/page/sheets.json" && echo "ok: the page is tested with the screens of this guide" && return
  echo "FAIL: hades-web/tests/page/sheets.json is not what guide_test says: write it again with 'guide_test <en_gb> sheets <es_es> <its window>'"
  STALE=1
  [ -n "${FEW:-}" ] # (of a variant, what has to fail may come after)
}

# one <test> <tree> <built folder>: runs it
one() {
  case $1 in
    lists) python3 "$HERE/lists_check.py" "$2/package" "$2/argyll" "$2/kodi" gcc $(options "$2") ;;
    reader) "$3/codes_reader" && python3 "$HERE/codes_test.py" "$2/archive" "$3/work" "$3/codes_reader" ;;
    meters) python3 "$HERE/meters_test.py" "$3/hades-meter" ;;
    faults) python3 "$HERE/faults_test.py" "$3/hades-meter" "$ROUNDS" ;;
    corrections) python3 "$HERE/corrections_test.py" "$3/hades-meter" "$2/package/sources" "$3/samples" ;;
    lights) python3 "$HERE/lights_check.py" "$3/hades-meter" "$2/package/sources" 4 ;;
    fuzz)
      python3 "$HERE/corrections_test.py" "$RG_W/samples-of" "$2/package/sources" "$3/samples" > /dev/null &&
        "$3/files_fuzz" 30000 "$3"/samples/* ;;
    filter) "$3/filter_test" ;;
    # Each run has its own directory. Keep socket names short even in deep build trees.
    link) (cd "$3" && ./link_test . 1500) ;;
    calibration)
      "$3/calibration_test" maths && "$3/calibration_test" faults && "$3/fast/calibration_test" own &&
        "$3/fast/calibration_test" random "${FEW:-$DISPLAYS}" ;;
    guide) "$3/kept_test" && sheets "$2" "$3" && "$3/guide_test" "$2/kodi/strings.po" && "$3/fast/guide_test" "$2/kodi/strings.po" "${FEW:-$PEOPLE}" && [ -z "$STALE" ] ;;
    player) (cd "$3" && python3 "$HERE/player_test.py" ./hades-meter ./player_test . ${VM_SHORT:-}) ;;
    vm)
      mkdir -p "$3/vm"
      python3 "$HERE/vm_test.py" "$REGRESS_LE_BUILD" "$2/package" "$3/hades-meter" "$3/vm" ${VM_SHORT:-}
      local e=$?
      cat "$3/vm/console.log"
      return $e ;;
  esac
}
parts() { # <test>: the files of measure/ that it needs
  case $1 in
    kept_test) echo Kept ;;
    codes_reader) echo Codes ;;
    link_test) echo MeterLink Plugged ;;
    guide_test) echo Guide GuideWords Calibration DisplayModel MeterLink ;;
    *) echo DisplayModel Calibration MeterLink ;;
  esac
}
# build_kodi <tree> <out> <test> [fast]: the player's side, with one of the tests in C++; fast: without the sanitizers
build_kodi() {
  local t=$1/kodi o=$2 f c="-g -O2 -Wall -Wextra -Wshadow -Wdouble-promotion" more=
  [ "${4:-}" = fast ] || c+=" -fsanitize=address,undefined -fno-sanitize-recover=undefined"
  [ -d "$t" ] || { echo "error: no Kodi (REGRESS_KODI_GIT)"; return 1; }
  c+=" -I$t/measure -I$t/dvbridge -isystem $REGRESS_LE_BUILD/toolchain/x86_64-libreelec-linux-gnu/sysroot/usr/include"
  mkdir -p "$o/kodi"
  {
    for f in $(parts "$3"); do echo "g++ -std=c++20 $c -c $t/measure/$f.cpp -o $o/kodi/$f.o"; done
    echo "g++ -std=c++20 $c -c $HERE/$3.cpp -o $o/kodi/$3.o"
    # (what reads the .cube when a video is played; what of it draws is not used, and nor is libplacebo)
    [ "$3" != calibration_test ] || echo "gcc $c -c $t/dvbridge/dvbridge_lut.c -o $o/kodi/dvbridge_lut.o"
  } | xargs -P "$RG_JOBS" -d '\n' -I{} sh -c '{}' || return 1
  case $3 in
    calibration_test) more="-no-pie -Wl,--unresolved-symbols=ignore-all" ;;
    codes_reader) more=-l:liblzma.so.5 ;;
  esac
  # shellcheck disable=SC2086
  g++ $c "$o"/kodi/*.o $more -o "$o/$3" -lpthread
}
make_one() { # <test> <tree> <out>
  case $1 in
    lists) return 0 ;;
    filter) build "$2" "$3" plain ;;
    reader) rg_fresh "$3" && build_kodi "$2" "$3" codes_reader ;;
    link) rg_fresh "$3" && build_kodi "$2" "$3" link_test ;;
    calibration)
      rg_fresh "$3" && build_kodi "$2" "$3" calibration_test && build_kodi "$2" "$3/fast" calibration_test fast ;;
    guide)
      rg_fresh "$3" && build_kodi "$2" "$3/kept" kept_test && mv "$3/kept/kept_test" "$3/" &&
        build_kodi "$2" "$3" guide_test && build_kodi "$2" "$3/fast" guide_test fast ;;
    player) build "$2" "$3" asan && build_kodi "$2" "$3" player_test ;;
    vm) build "$2" "$3" image ;;
    fuzz) build "$2" "$3" asan && build_fuzz "$2" "$3" ;;
    *) build "$2" "$3" asan ;;
  esac
}
SAYS='^(PASSED: 0 failed of [1-9]|[1-9][0-9]* changed at random, [1-9])'

check() {
  local t=$1 L=$RG_W/logs/$1.log m v own O=$RG_W/$1
  if ! prepare > "$L.build" 2>&1; then
    rg_item "$t" FAILED "no source: $(tail -n 1 "$L.build" | cut -c1-200)"
    return 1
  fi
  if ! rg_log "$L.build" make_one "$t" "$T" "$O" || grep -a -q 'warning:' "$L.build"; then
    rg_item "$t" FAILED "it does not build without a warning: $(grep -a -m1 -E 'error|warning' "$L.build" | cut -c1-200)"
    return 1
  fi
  # (its samples are the ones that corrections_test.py writes, with the program that is not the mutant's)
  [ "$t" = fuzz ] && { build "$T" "$RG_W/fuzz-program" asan && cp "$RG_W/fuzz-program/hades-meter" "$RG_W/samples-of"; }
  rg_log "$L" one "$t" "$T" "$O"
  # shellcheck disable=SC2046
  rg_item "$t" $(rg_pass "$L" "$SAYS")
  rg_each_start
  for m in $($RG_PY "$HERE/mutants.py" list "$t"); do
    rg_each_slot
    (
      RG_JOBS=2
      L=$RG_W/logs/$t-$m.log
      rg_fresh "$O-mutant.$m"
      cp -r "$T/." "$O-mutant.$m/tree"
      if ! $RG_PY "$HERE/mutants.py" apply "$m" "$O-mutant.$m/tree" > "$L.build" 2>&1 ||
        ! rg_log "$L.build" make_one "$t" "$O-mutant.$m/tree" "$O-mutant.$m/out"; then
        rg_item "$t.$m" FAILED "the mutant cannot be made: $(grep -a -v '^==' "$L.build" | tail -n 1 | cut -c1-200)"
        exit 0
      fi
      VM_SHORT=short FEW=8 rg_log "$L" one "$t" "$O-mutant.$m/tree" "$O-mutant.$m/out"
      own=$($RG_PY "$HERE/mutants.py" own "$m")
      if [ "$own" = SANITIZER ]; then
        v="FAILED no report of a sanitizer: $(rg_last "$L")"
        [ "$(rg_san "$L")" -gt 0 ] && v="PASSED a sanitizer finds it: $(grep -a -m1 -E 'ERROR: |runtime error' "$L" | cut -c1-120)"
      else
        v=$(rg_fails "$L" - '^FAIL:' "$own")
      fi
      # shellcheck disable=SC2086
      rg_item "$t.$m" $v
      rg_rm "$O-mutant.$m"
    ) > "$RG_EACH_OUT" 2>&1 &
  done
  rg_each_end
  rg_rm "$O" "$RG_W/fuzz-program" "$RG_W/samples-of"
}

stage_lists() { check lists; }
stage_codes() {
  local tb L m own
  tb=$(rg_source argyll "argyll-$(rg_pkgvar packages/graphics/argyll PKG_VERSION).tar.xz") || { rg_item codes FAILED "no source of argyll in REGRESS_SOURCES"; return 1; }
  if [ "$(sha256sum "$tb" | cut -c1-64)" != "$(rg_pkgvar packages/graphics/argyll PKG_SHA256)" ]; then
    rg_item codes FAILED "$(basename "$tb") is not the archive as Debian has it: there is nothing to try it with"
    return 1
  fi
  L=$RG_W/logs/codes.log
  rg_log "$L" python3 -I -B "$HERE/codes_test.py" "$tb" "$RG_W/codes"
  # shellcheck disable=SC2046
  rg_item codes $(rg_pass "$L" "$SAYS")
  rg_each_start
  for m in $($RG_PY "$HERE/mutants.py" list codes); do
    rg_each_slot
    (
      RG_JOBS=2
      L=$RG_W/logs/codes-$m.log
      rg_fresh "$RG_W/codes-mutant.$m"
      mkdir -p "$RG_W/codes-mutant.$m/tools/regress/hades-meter" "$RG_W/codes-mutant.$m/packages/graphics/argyll"
      cp "$HERE"/codes_*.py "$RG_W/codes-mutant.$m/tools/regress/hades-meter/"
      cp "$HERE/../../../packages/graphics/argyll/without_codes.py" "$RG_W/codes-mutant.$m/packages/graphics/argyll/"
      if ! $RG_PY "$HERE/mutants.py" apply "$m" "$RG_W/codes-mutant.$m" > "$L" 2>&1; then
        rg_item "codes.$m" FAILED "the mutant cannot be made: $(tail -n 1 "$L" | cut -c1-200)"
        exit 0
      fi
      rg_log "$L" python3 -I -B "$RG_W/codes-mutant.$m/tools/regress/hades-meter/codes_test.py" "$tb" "$RG_W/codes-mutant.$m/work"
      own=$($RG_PY "$HERE/mutants.py" own "$m")
      # shellcheck disable=SC2046
      rg_item "codes.$m" $(rg_fails "$L" - '^FAIL:' "$own")
      rg_rm "$RG_W/codes-mutant.$m"
    ) > "$RG_EACH_OUT" 2>&1 &
  done
  rg_each_end
  rg_rm "$RG_W/codes"
}
stage_reader() { check reader; }
stage_meters() { check meters; }
stage_faults() { check faults; }
stage_corrections() { check corrections; }
stage_lights() { check lights; }
stage_fuzz() { check fuzz; }
stage_filter() { check filter; }
stage_link() { check link; }
stage_calibration() { check calibration; }
stage_guide() { check guide; }
stage_player() { check player; }
stage_vm() {
  : "${REGRESS_LE_BUILD:?set REGRESS_LE_BUILD}"
  if [ ! -w /dev/kvm ] || [ ! -d "$REGRESS_LE_BUILD/image/system" ] || ! compgen -G "$REGRESS_LE_BUILD/build/linux-[0-9]*/arch/x86/boot/bzImage" > /dev/null; then
    rg_item vm FAILED "no image in the build folder, or no KVM on this computer"
    return 1
  fi
  # (one virtual machine at a time)
  local RG_EACH_MOST=1
  check vm
}

rg_main "lists codes reader meters faults corrections lights fuzz filter link calibration guide player vm" "$@"
