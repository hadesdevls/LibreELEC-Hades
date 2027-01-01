#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# run-hades-near.sh: the program that asks a receiver of the home what it plays (packages/mediacenter/hades-near), with
# receivers that are not there: receivers.py answers as the published protocol of each brand says, at the real addresses
# and ports of a home, in a network that only the test is in (unshare -rn). With the address and undefined behaviour
# sanitizers, but for filter, shut and vm.
#   words        what it understands of the words of each brand, of answers cut at every byte and of answers changed at
#                random; and that nothing that it can send is anything but a question (words_test.c)
#   answers      each brand, from the player's question to the answer (receivers_test.py)
#   faults       receivers that say nothing, hang up, never end, are slow, are none, or answer anything; and a player that
#                says what it should not, or goes away
#   seek         who there is when all are asked; with devices that send it to somebody else
#   shut         answers and seek once more, with the filter on, as in the image
#   filter       what the program can still ask of the kernel once it has shut itself in (filter_test.c)
#   player       the player's side of it (Kodi: xbmc/network/ReceiverLink.h and ReceiverPlan.h): with programs that say what they
#                should not, with hades-near itself and the same receivers, whether what a receiver says is what Hades sends,
#                and when it is asked (player_test.cpp)
#   vm           the program built as in the image, with the image's kernel and systemd and its units, in a virtual machine:
#                whom it can reach from there (vm_test.py). It needs KVM, and an image made in the build folder
# and each with the mutants of mutants.py, which must fail.
# usage: run-hades-near.sh all | verdict [<log>] | <stage>...       (settings: lib/regress.sh)
#   REGRESS_NEAR_ROUNDS   how many answers broken at random, each to the whole program (default 150)
# Writes only under $REGRESS_WORK/hades-near. Nothing of it leaves this computer.
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../lib/regress.sh"
rg_init hades-near
. "$RG_LIB/each.sh"
export PYTHONDONTWRITEBYTECODE=1
ROUNDS=${REGRESS_NEAR_ROUNDS:-150}
PACKAGE=packages/mediacenter/hades-near
T=$RG_W/tree # package/, and for player kodi/ (xbmc/)

prepare() {
  rg_fresh "$RG_W/le" "$T"
  rg_le_tree "$RG_W/le" $PACKAGE || return 1
  mv "$RG_W/le/$PACKAGE" "$T/package" || return 1
  if [ "$1" = player ]; then
    local k
    k=$(rg_kodi) || return 1
    mkdir -p "$T/kodi/xbmc/cores/AudioEngine" "$T/kodi/libav" && cp -r "$k/xbmc/cores/AudioEngine/Utils" "$T/kodi/xbmc/cores/AudioEngine/" &&
      mkdir "$T/kodi/xbmc/network" && cp "$k"/xbmc/network/{HelperLink.h,HelperLink.cpp,ReceiverLink.h,ReceiverLink.cpp,ReceiverPlan.h} "$T/kodi/xbmc/network/" &&
      cp -r "${REGRESS_LE_BUILD:?set REGRESS_LE_BUILD}/toolchain/x86_64-libreelec-linux-gnu/sysroot/usr/include/libavutil" "$T/kodi/libav/"
  fi
}

# build <tree> <out> <test>
build() {
  local s=$1/package/sources o=$2 cc=gcc more own="-std=gnu17 -D_GNU_SOURCE -Wall -Wextra -Wshadow -Wformat=2 -I$1/package/sources"
  local asan="-g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined"
  rg_fresh "$o"
  # shellcheck disable=SC2086
  case $3 in
    words) gcc $own $asan "$HERE/words_test.c" "$s"/{brands,formats,seek}.c -o "$o/words_test" ;;
    filter) gcc $own -g -O2 "$HERE/filter_test.c" "$s"/{brands,formats,seek}.c -lseccomp -o "$o/filter_test" ;;
    player)
      gcc $own $asan -DHADES_NEAR_TEST_NO_FILTER "$s"/*.c -o "$o/hades-near" &&
        g++ -std=c++20 -Wall -Wextra -Wshadow $asan -isystem "$1/kodi/libav" -I"$1/kodi/xbmc" "$HERE/player_test.cpp" "$1"/kodi/xbmc/network/*.cpp -o "$o/player_test" -lpthread ;;
    shut) gcc $own -g -O2 "$s"/*.c -lseccomp -o "$o/hades-near" ;;
    vm)
      local l
      l=$(find "$REGRESS_LE_BUILD/build" -maxdepth 1 -name 'libseccomp-*' | head -n 1)
      cc=$REGRESS_LE_BUILD/toolchain/bin/x86_64-libreelec-linux-gnu-gcc
      more="$(find "$l" -name libseccomp.so | head -n 1) -Wl,--as-needed -Wl,-z,relro,-z,now"
      $cc $own -march=x86-64-v3 -O2 -D_FORTIFY_SOURCE=3 -fstack-protector-strong -I"$l/include" $(find "$l"/.x86_64* -name include -type d -printf '-I%p ') \
        "$s"/*.c $more -o "$o/hades-near" ;;
    *) gcc $own $asan -DHADES_NEAR_TEST_NO_FILTER "$s"/*.c -o "$o/hades-near" ;;
  esac
}

# one <test> <tree> <built folder>: runs it
one() {
  case $1 in
    words) "$3/words_test" "${FEW:-400000}" ;;
    filter) "$3/filter_test" ;;
    faults) python3 "$HERE/receivers_test.py" "$3/hades-near" faults "${FEW:-$ROUNDS}" ;;
    shut)
      python3 "$HERE/receivers_test.py" "$3/hades-near" seek & local seek=$!
      python3 "$HERE/receivers_test.py" "$3/hades-near" answers && wait $seek ;;
    player) python3 "$HERE/receivers_test.py" "$3/hades-near" player "$3/player_test" && "$3/player_test" "${FEW:-5000}" ;;
    vm) mkdir -p "$3/vm" && python3 "$HERE/vm_test.py" "$REGRESS_LE_BUILD" "$2/package" "$3/hades-near" "$3/vm" ;;
    *) python3 "$HERE/receivers_test.py" "$3/hades-near" "$1" ;;
  esac
}
SAYS='^PASSED: 0 failed of [1-9]'

check() {
  local t=$1 L=$RG_W/logs/$1.log m v own O=$RG_W/$1
  if ! prepare "$t" > "$L.build" 2>&1; then
    rg_item "$t" FAILED "no source: $(tail -n 1 "$L.build" | cut -c1-200)"
    return 1
  fi
  if ! rg_log "$L.build" build "$T" "$O" "$t" || grep -a -q 'warning:' "$L.build"; then
    rg_item "$t" FAILED "it does not build without a warning: $(grep -a -m1 -E 'error|warning' "$L.build" | cut -c1-200)"
    return 1
  fi
  rg_log "$L" one "$t" "$T" "$O"
  # shellcheck disable=SC2046
  rg_item "$t" $(rg_pass "$L" "$SAYS")
  rg_each_start
  for m in $($RG_PY "$HERE/mutants.py" list "$t"); do
    rg_each_slot
    (
      L=$RG_W/logs/$t-$m.log
      rg_fresh "$O-mutant.$m"
      cp -r "$T/." "$O-mutant.$m/tree"
      if ! $RG_PY "$HERE/mutants.py" apply "$m" "$O-mutant.$m/tree" > "$L.build" 2>&1 ||
        ! rg_log "$L.build" build "$O-mutant.$m/tree" "$O-mutant.$m/out" "$t"; then
        rg_item "$t.$m" FAILED "the mutant cannot be made: $(grep -a -v '^==' "$L.build" | tail -n 1 | cut -c1-200)"
        exit 0
      fi
      FEW=$([ "$t" = words ] && echo 100000 || echo 0) rg_log "$L" one "$t" "$O-mutant.$m/tree" "$O-mutant.$m/out"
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
  rg_rm "$O"
}

stage_words() { check words; }
stage_answers() { check answers; }
stage_faults() { check faults; }
stage_seek() { check seek; }
stage_shut() { check shut; }
stage_filter() { check filter; }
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

rg_main "words answers faults seek shut filter player vm" "$@"
