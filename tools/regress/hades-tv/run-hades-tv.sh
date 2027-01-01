#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# run-hades-tv.sh: the program that talks to the television of the home (packages/mediacenter/hades-tv), with televisions
# that are not there: televisions.py answers as what is published of each brand says, at the real addresses and ports of a
# home, in a network that only the test is in (unshare -rn). With the address and undefined behaviour sanitizers, but for
# filter, shut and vm.
#   words        what it reads of whoever answers, before it knows what it is, well written and changed at random (words_test.c)
#   brands       each brand, from the first time to what is given back (televisions_test.py)
#   faults       televisions that say nothing, hang up, never end, or say anything; and a player that says what it should
#                not, or goes away
#   seek         who there is when all are asked; with devices that send it to somebody else
#   shut         brands and seek once more, with the filter on, as in the image
#   filter       what the program can still ask of the kernel once it has shut itself in (filter_test.c)
#   player       the player's side of it (Kodi: xbmc/network/TvLink.h, TvPlan.h, TvStore.h): with programs that say what they
#                should not, with evenings of films at random, whether all that was changed is given back or written down to
#                be; and with hades-tv itself and the same televisions (player_test.cpp)
#   wires        where it is tied to Kodi, in its sources and in both skins: what is off until it is chosen, when it is told of
#                films and of the PC, and that the log never says whose television it is (wires_test.py)
#   vm           the program built as in the image, with the image's kernel and systemd and its units, in a virtual machine:
#                whom it can reach from there (vm_test.py). It needs KVM, and an image made in the build folder
# and each with the mutants of mutants.py, which must fail.
# usage: run-hades-tv.sh all | verdict [<log>] | <stage>...       (settings: lib/regress.sh)
#   REGRESS_LE_BUILD   a build folder: the OpenSSL that the program is linked with is that of its sysroot
#   REGRESS_TV_ROUNDS  how many times each brand says anything at all, to the whole program (default 60)
# Writes only under $REGRESS_WORK/hades-tv. Nothing of it leaves this computer.
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../lib/regress.sh"
rg_init hades-tv
. "$RG_LIB/each.sh"
export PYTHONDONTWRITEBYTECODE=1
ROUNDS=${REGRESS_TV_ROUNDS:-60}
T=$RG_W/tree # package/, near/, openssl/, and for player kodi/ (xbmc/)

prepare() {
  local k sys=${REGRESS_LE_BUILD:?set REGRESS_LE_BUILD}/toolchain/x86_64-libreelec-linux-gnu/sysroot/usr
  rg_fresh "$RG_W/le" "$T"
  rg_le_tree "$RG_W/le" packages/mediacenter/hades-tv packages/mediacenter/hades-near || return 1
  mv "$RG_W/le/packages/mediacenter/hades-tv" "$T/package" && mv "$RG_W/le/packages/mediacenter/hades-near" "$T/near" || return 1
  # (its headers alone: the sysroot has another C library)
  mkdir "$T/openssl" && cp -r "$sys/include/openssl" "$T/openssl/" && cp "$sys"/lib/lib{ssl,crypto}.a "$T/openssl/" || return 1
  if [ "$1" = player ]; then
    k=$(rg_kodi) || return 1
    mkdir -p "$T/kodi/xbmc/network" && cp "$k"/xbmc/network/{HelperLink,TvLink,TvStore}.{h,cpp} "$k/xbmc/network/TvPlan.h" "$T/kodi/xbmc/network/"
  elif [ "$1" = wires ]; then
    k=$(rg_kodi) && rg_le_tree "$RG_W/le" packages/mediacenter/kodi-theme-Hades/overlay/xml || return 1
    mv "$RG_W/le/packages/mediacenter/kodi-theme-Hades/overlay/xml" "$T/skin" && mkdir "$T/kodi" && (
      cd "$k" && cp -r --parents system/settings/settings.xml addons/resource.language.en_gb/resources/strings.po addons/skin.estuary/xml xbmc/ServiceManager.cpp \
        xbmc/{application,network,dialogs,guilib,input,powermanagement,settings,video/dialogs,windowing/gbm} "$T/kodi/"
    ) || return 1
  fi
}

# build <tree> <out> <test>
build() {
  local s=$1/package/sources n=$1/near/sources o=$2 own="-std=gnu17 -D_GNU_SOURCE -DOPENSSL_NO_DEPRECATED -Wall -Wextra -Wshadow -Wformat=2 -I$1/package/sources -I$1/near/sources -isystem $1/openssl"
  local asan="-g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined" ssl="$1/openssl/libssl.a $1/openssl/libcrypto.a" near="$1/near/sources/brands.c $1/near/sources/formats.c $1/near/sources/seek.c"
  rg_fresh "$o"
  [ "$3" != wires ] || return 0
  # shellcheck disable=SC2086
  case $3 in
    # (google.c and hades-tv.c go in those tests whole)
    words) gcc $own $asan "$HERE/words_test.c" "$s"/{json,wire,lg,samsung,sony,roku,look}.c $near $ssl -o "$o/words_test" ;;
    filter) gcc $own -g -O2 "$HERE/filter_test.c" "$s"/{json,wire,lg,samsung,sony,google,roku,look}.c $near $ssl -lseccomp -o "$o/filter_test" ;;
    shut) gcc $own -g -O2 "$s"/*.c $near $ssl -lseccomp -o "$o/hades-tv" ;;
    vm)
      local l sys=$REGRESS_LE_BUILD/toolchain/x86_64-libreelec-linux-gnu/sysroot/usr
      l=$(find "$REGRESS_LE_BUILD/build" -maxdepth 1 -name 'libseccomp-*' | head -n 1)
      # (as its package.mk does it, and linked with the OpenSSL of the image)
      "$REGRESS_LE_BUILD/toolchain/bin/x86_64-libreelec-linux-gnu-gcc" -std=gnu17 -D_GNU_SOURCE -DOPENSSL_NO_DEPRECATED -Wall -Wextra -Wshadow -Wformat=2 -march=x86-64-v3 -O2 -D_FORTIFY_SOURCE=3 \
        -fstack-protector-strong -I"$s" -I"$n" -I"$l/include" $(find "$l"/.x86_64* -name include -type d -printf '-I%p ') "$s"/*.c $near "$sys"/lib/lib{ssl,crypto}.so $(find "$l" -name libseccomp.so | head -n 1) \
        -Wl,--as-needed -Wl,-z,relro,-z,now -o "$o/hades-tv" ;;
    player)
      gcc $own $asan -DHADES_TV_TEST_NO_FILTER "$s"/*.c $near $ssl -o "$o/hades-tv" &&
        g++ -std=c++20 -Wall -Wextra -Wshadow $asan -I"$1/kodi/xbmc" "$HERE/player_test.cpp" "$1"/kodi/xbmc/network/*.cpp -o "$o/player_test" -lpthread ;;
    *) gcc $own $asan -DHADES_TV_TEST_NO_FILTER "$s"/*.c $near $ssl -o "$o/hades-tv" ;;
  esac
}

# one <test> <tree> <built folder>: runs it
one() {
  case $1 in
    words) unshare -rn sh -c 'ip link set lo up; exec "$@"' sh "$3/words_test" "${FEW:-400000}" ;;
    filter) "$3/filter_test" ;;
    faults) python3 "$HERE/televisions_test.py" "$3/hades-tv" faults "${FEW:-$ROUNDS}" ;;
    shut)
      python3 "$HERE/televisions_test.py" "$3/hades-tv" seek & local seek=$!
      python3 "$HERE/televisions_test.py" "$3/hades-tv" brands && wait $seek ;;
    player) "$3/player_test" "${FEW:-5000}" && python3 "$HERE/televisions_test.py" "$3/hades-tv" player "$3/player_test" ;;
    vm) mkdir -p "$3/vm" && python3 "$HERE/vm_test.py" "$REGRESS_LE_BUILD" "$2/package" "$3/hades-tv" "$3/vm" ;;
    wires) python3 -I "$HERE/wires_test.py" "$2/kodi" "$2/skin" ;;
    *) python3 "$HERE/televisions_test.py" "$3/hades-tv" "$1" ;;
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
      # (OpenSSL is a hundred megabytes, and none of them touches it)
      mkdir "$O-mutant.$m/tree" && cp -r "$T/package" "$T/near" "$O-mutant.$m/tree/" && ln -s "$T/openssl" "$O-mutant.$m/tree/openssl"
      [ ! -d "$T/kodi" ] || cp -r "$T/kodi" "$O-mutant.$m/tree/"
      [ ! -d "$T/skin" ] || cp -r "$T/skin" "$O-mutant.$m/tree/"
      if ! $RG_PY "$HERE/mutants.py" apply "$m" "$O-mutant.$m/tree" > "$L.build" 2>&1 ||
        ! rg_log "$L.build" build "$O-mutant.$m/tree" "$O-mutant.$m/out" "$t"; then
        rg_item "$t.$m" FAILED "the mutant cannot be made: $(grep -a -v '^==' "$L.build" | tail -n 1 | cut -c1-200)"
        exit 0
      fi
      FEW=$(case $t in words) echo 60000 ;; faults) echo 1 ;; *) echo 1500 ;; esac) rg_log "$L" one "$t" "$O-mutant.$m/tree" "$O-mutant.$m/out"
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
stage_brands() { check brands; }
stage_faults() { check faults; }
stage_seek() { check seek; }
stage_shut() { check shut; }
stage_filter() { check filter; }
stage_player() { check player; }
stage_wires() { check wires; }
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

rg_main "words brands faults seek shut filter player wires vm" "$@"
