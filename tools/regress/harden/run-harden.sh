#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# run-harden.sh: the hardening of the programs and libraries of an image (from 2.0), on the system tree of the image
# in REGRESS_LE_BUILD (image/system, made by "make image"; read only) or in REGRESS_LE_SYSTEM:
#   elf     every dynamic executable is a PIE and every dynamic executable and library has full RELRO (bound at
#           load), read from their own headers (harden_check.py elf), but for the files of exceptions.tsv (prebuilt by
#           NVIDIA, syslinux's UEFI module), each with its reason. And the other way: a copy of one PIE with full RELRO
#           of the tree, made an ordinary executable that binds lazily, must be found twice; so must a copy whose
#           PT_GNU_RELRO is 0 bytes and one cut short in its program headers; and an exception for both that a copy
#           needs for one only is stale for the other. And every one of the initramfs of REGRESS_LE_BUILD (its init
#           runs as root before the seal), with no exception.
#   loader  every dynamic ELF of the tree through the image's own loader, in the tree as its root (a user and mount
#           namespace, no privilege, the tree read only): binding data only (ldd -d) and everything (ldd -r), keeping
#           every line the loader writes and its exit status. Every file is traced once each way, and the loader ends
#           well and says nothing but what it loads, what it leaves unresolved and what it does not find. No
#           executable may leave a symbol unresolved or a library unfound bound at load, and a module only symbols that
#           some ELF of the tree defines (the program that loads it). And the other way: a program built here with the
#           toolchain of the build folder whose library calls a function that nothing defines, which binding lazily
#           never notices, must be found, and so must a copy of it in a path with spaces; so must a library built here
#           bound at load by its own flag (-z now) that calls one, which the loader leaves unresolved binding data only
#           too; a program that needs a version that its library does not have; and one whose library is cut short,
#           on which the loader dies. And a trace that lost one file must fail.
#   ifunc   every executable of the tree, and every library that some ELF of it needs (what a program loads at its
#           start, bound at load), takes each function that a library of the tree chooses through an IFUNC resolver
#           from a library it needs, itself or through the ones it needs; else the loader may relocate it first and run
#           the resolver of a library not yet relocated, which a trace never shows (harden_check.py ifunc), but for
#           the files of exceptions.tsv. And the other way: a library built here with the toolchain of the build folder
#           that calls floor and is linked without libm, needed by a program, must be found, and the same library
#           linked with libm, beside it, must not.
# The images before 2.0 are not PIE: elf fails on them, as it must.
# usage: run-harden.sh all | verdict [<log>] | <stage>...       (settings: lib/regress.sh)
# Writes only under $REGRESS_WORK/harden.
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../lib/regress.sh"
rg_init harden
SYS=${REGRESS_LE_SYSTEM:-${REGRESS_LE_BUILD:+$REGRESS_LE_BUILD/image/system}}

rg_sys() {
  [ -n "$SYS" ] && [ -d "$SYS/usr/lib" ] && [ -x "$SYS/usr/lib/ld-linux-x86-64.so.2" ] && [ -d "$SYS/storage" ] ||
    { rg_item "$1" FAILED "no system tree of an image (REGRESS_LE_SYSTEM, or image/system of REGRESS_LE_BUILD): ${SYS:-unset}"; return 1; }
}

stage_elf() {
  local M=$RG_W/elf-mutant L one
  rg_sys elf || return 1
  L=$RG_W/logs/elf.log
  rg_log "$L" $RG_PY "$HERE/harden_check.py" elf "$SYS" "$HERE/exceptions.tsv"
  if [ "$(rg_exit "$L")" = 0 ]; then
    rg_item elf PASSED "$(grep -a -m1 '^executables' "$L")"
  else
    rg_item elf FAILED "$(grep -a -m1 '^executables' "$L"); $(grep -a -m1 '^FAIL' "$L" | cut -c1-160)"
  fi
  # the initramfs of the build folder, whose init runs as root before the seal: built with the same flags, and with
  # no exception
  if [ -n "${REGRESS_LE_BUILD:-}" ] && [ -d "$REGRESS_LE_BUILD/initramfs/usr/lib" ]; then
    rg_fresh "$RG_W/elf-initramfs"
    printf '# none\n' > "$RG_W/elf-initramfs/none.tsv"
    L=$RG_W/logs/elf-initramfs.log
    rg_log "$L" $RG_PY "$HERE/harden_check.py" elf "$REGRESS_LE_BUILD/initramfs" "$RG_W/elf-initramfs/none.tsv"
    if [ "$(rg_exit "$L")" = 0 ]; then
      rg_item elf.initramfs PASSED "$(grep -a -m1 '^executables' "$L")"
    else
      rg_item elf.initramfs FAILED "$(grep -a -m1 '^executables' "$L"); $(grep -a -m1 '^FAIL' "$L" | cut -c1-160)"
    fi
    rg_rm "$RG_W/elf-initramfs"
  else
    rg_item elf.initramfs NOT-RUN "no initramfs/ of a build folder (REGRESS_LE_BUILD)"
  fi
  # the other way: one PIE of the tree with full RELRO (the smallest), made an ordinary executable bound lazily
  one=$($RG_PY "$HERE/harden_check.py" census "$SYS" | awk -F'\t' '$2 == "executable" && $3 == "pie=1" && $4 == "now=1" && $5 == "relro=1" {print $1}' |
    while IFS= read -r p; do echo "$(stat -c %s "$SYS/$p") $p"; done | sort -n | head -n 1 | cut -d' ' -f2-)
  if [ -z "$one" ]; then
    rg_item elf.mutant FAILED "no PIE with full RELRO in the tree to make a mutant of"
    return 1
  fi
  rg_fresh "$M"
  cp "$SYS/$one" "$M/mutant"
  $RG_PY - "$M" << 'PY'
import struct, sys
m = sys.argv[1]
src = open(m + '/mutant', 'rb').read()
phoff, = struct.unpack_from('<Q', src, 32)
phentsize, phnum = struct.unpack_from('<HH', src, 54)
ph = [(phoff + i * phentsize,) + struct.unpack_from('<IIQQQQ', src, phoff + i * phentsize) for i in range(phnum)]

def lazy(b, keep_pie):
    for at, t, _, off, _, _, sz in ph:
        if t == 2:
            for j in range(off, off + sz - 15, 16):
                tag, val = struct.unpack_from('<qQ', b, j)
                if tag == 0:
                    break
                if tag == 24:                            # DT_BIND_NOW -> DT_DEBUG
                    struct.pack_into('<q', b, j, 21)
                elif tag == 30:                          # DT_FLAGS without DF_BIND_NOW
                    struct.pack_into('<Q', b, j + 8, val & ~0x8)
                elif tag == 0x6ffffffb:                  # DT_FLAGS_1 without DF_1_NOW (and DF_1_PIE)
                    struct.pack_into('<Q', b, j + 8, val & ~(0x1 if keep_pie else 0x08000001))
    return b

b = lazy(bytearray(src), False)                          # an ordinary executable bound lazily
struct.pack_into('<H', b, 16, 2)                         # e_type: ET_EXEC
open(m + '/mutant', 'wb').write(b)
open(m + '/pie-lazy', 'wb').write(lazy(bytearray(src), True))
b = bytearray(src)
for at, t, *_ in ph:
    if t == 0x6474e552:                                  # PT_GNU_RELRO of 0 bytes
        struct.pack_into('<QQ', b, at + 32, 0, 0)
open(m + '/relro0', 'wb').write(b)
open(m + '/cut', 'wb').write(src[:phoff + phentsize + 8])
PY
  printf 'pie-lazy\tboth\ta PIE bound lazily, which needs the exception for one of the two only\n' > "$M/exc.tsv"
  L=$RG_W/logs/elf-mutant.log
  rg_log "$L" $RG_PY "$HERE/harden_check.py" elf "$M" "$M/exc.tsv"
  if [ "$(rg_exit "$L")" != 0 ] && grep -a -q '^FAIL mutant: executable not PIE$' "$L" && grep -a -q '^FAIL mutant: executable without BIND_NOW$' "$L"; then
    rg_item elf.mutant PASSED "a copy of $one made an ordinary executable bound lazily is found twice"
  else
    rg_item elf.mutant FAILED "a copy of $one made an ordinary executable bound lazily: $(rg_last "$L")"
  fi
  if grep -a -q '^FAIL relro0: executable BIND_NOW with a PT_GNU_RELRO of 0 bytes$' "$L"; then
    rg_item elf.mutant.relro PASSED "a copy whose PT_GNU_RELRO is 0 bytes is found"
  else
    rg_item elf.mutant.relro FAILED "a copy whose PT_GNU_RELRO is 0 bytes: $(grep -a -c '^FAIL relro0' "$L") findings"
  fi
  if grep -a -q '^FAIL cut: program headers cut short: ' "$L"; then
    rg_item elf.mutant.cut PASSED "a copy cut short in its program headers is found, not left out of the census"
  else
    rg_item elf.mutant.cut FAILED "a copy cut short in its program headers: $(grep -a -c '^FAIL cut' "$L") findings"
  fi
  if grep -a -q '^FAIL exceptions: pie-lazy (both) matches no file that needs it to be exempt from pie: stale$' "$L" &&
    ! grep -a -q '^FAIL pie-lazy' "$L"; then
    rg_item elf.mutant.both PASSED "an exception for both, used by a PIE bound lazily for one only, is stale for the other"
  else
    rg_item elf.mutant.both FAILED "an exception for both, used for one only: $(grep -a -c 'pie-lazy' "$L") lines"
  fi
  if [ "$(grep -a -c '^FAIL' "$L")" = 5 ]; then
    rg_item elf.mutant.only PASSED "the copies give their five findings and no other"
  else
    rg_item elf.mutant.only FAILED "the copies give $(grep -a -c '^FAIL' "$L") findings, not 5"
  fi
  rg_rm "$M"
}

stage_loader() {
  local W=$RG_W/loader ROOT TB L rc
  rg_sys loader || return 1
  : "${REGRESS_LE_BUILD:?set REGRESS_LE_BUILD to a LibreELEC build folder (its toolchain builds the mutant)}"
  TB=$REGRESS_LE_BUILD/toolchain/bin/x86_64-libreelec-linux-gnu-gcc
  [ -x "$TB" ] || { rg_item loader FAILED "no compiler of the toolchain: $TB"; return 1; }
  rg_fresh "$W" "$W/mut"
  # the mutant: a program whose library calls a function that nothing defines; it binds lazily
  printf 'extern void hades_regress_absent(void);\nvoid hmut_call(void) { hades_regress_absent(); }\n' > "$W/mut/libhmut.c"
  printf 'void hmut_call(void);\nint main(int argc, char **argv) { (void)argv; if (argc > 5) hmut_call(); return 0; }\n' > "$W/mut/hmut.c"
  # (the compiler of the toolchain is ccache's: nothing of this goes into a cache)
  CCACHE_DISABLE=1 "$TB" -O2 -fPIC -shared -Wl,-z,lazy -o "$W/mut/libhmut.so" "$W/mut/libhmut.c" &&
    CCACHE_DISABLE=1 "$TB" -O2 -Wl,-z,lazy -Wl,--allow-shlib-undefined -o "$W/mut/hmut" "$W/mut/hmut.c" \
      -L"$W/mut" -lhmut -Wl,-rpath,/storage/mut > "$RG_W/logs/loader-mutant-build.log" 2>&1 ||
    { rg_item loader FAILED "the mutant does not build: $(tail -n 1 "$RG_W/logs/loader-mutant-build.log" | cut -c1-160)"; return 1; }
  # the second: a library bound at load by its own flag that calls a function that nothing defines
  printf 'extern void hades_regress_absent_now(void);\nvoid hmutnow_call(void) { hades_regress_absent_now(); }\n' \
    > "$W/mut/libhmutnow.c"
  CCACHE_DISABLE=1 "$TB" -O2 -fPIC -shared -Wl,-z,now -o "$W/mut/libhmutnow.so" "$W/mut/libhmutnow.c" \
    >> "$RG_W/logs/loader-mutant-build.log" 2>&1 ||
    { rg_item loader FAILED "the mutant bound at load does not build: $(tail -n 1 "$RG_W/logs/loader-mutant-build.log" | cut -c1-160)"; return 1; }
  # the third, the same program in a path with spaces; the fourth, a program that needs a version of its library
  # (HMUT_2) that the library in the tree does not have (HMUT_1 only); the fifth, a program whose library is cut short
  cp "$W/mut/hmut" "$W/mut/h mut"
  mkdir -p "$W/mut/v2" "$W/mut/cut"
  printf 'HMUT_1 { global: hmutv_one; local: *; };\n' > "$W/mut/v1.map"
  printf 'HMUT_1 { global: hmutv_one; local: *; };\nHMUT_2 { global: hmutv_two; } HMUT_1;\n' > "$W/mut/v2.map"
  printf 'void hmutv_one(void) {}\n' > "$W/mut/libhmutv1.c"
  printf 'void hmutv_one(void) {}\nvoid hmutv_two(void) {}\n' > "$W/mut/libhmutv2.c"
  printf 'void hmutv_two(void);\nint main(int argc, char **argv) { (void)argv; if (argc > 5) hmutv_two(); return 0; }\n' \
    > "$W/mut/hmutv.c"
  { CCACHE_DISABLE=1 "$TB" -O2 -fPIC -shared -Wl,--version-script="$W/mut/v2.map" -Wl,-soname,libhmutv.so \
      -o "$W/mut/v2/libhmutv.so" "$W/mut/libhmutv2.c" &&
    CCACHE_DISABLE=1 "$TB" -O2 -fPIC -shared -Wl,--version-script="$W/mut/v1.map" -Wl,-soname,libhmutv.so \
      -o "$W/mut/libhmutv.so" "$W/mut/libhmutv1.c" &&
    CCACHE_DISABLE=1 "$TB" -O2 -o "$W/mut/hmutver" "$W/mut/hmutv.c" -L"$W/mut/v2" -lhmutv -Wl,-rpath,/storage/mut &&
    CCACHE_DISABLE=1 "$TB" -O2 -fPIC -shared -Wl,--version-script="$W/mut/v2.map" -Wl,-soname,libhmutcut.so \
      -o "$W/mut/v2/libhmutcut.so" "$W/mut/libhmutv2.c" &&
    CCACHE_DISABLE=1 "$TB" -O2 -o "$W/mut/hmutcut" "$W/mut/hmutv.c" -L"$W/mut/v2" -lhmutcut -Wl,-rpath,/storage/mut/cut &&
    head -c 2000 "$W/mut/v2/libhmutcut.so" > "$W/mut/cut/libhmutcut.so"; } >> "$RG_W/logs/loader-mutant-build.log" 2>&1 ||
    { rg_item loader FAILED "the mutants of a version and of a library cut short do not build: $(tail -n 1 "$RG_W/logs/loader-mutant-build.log" | cut -c1-160)"; return 1; }
  rm -rf "$W/mut/v2"
  rm -f "$W/mut/"*.c "$W/mut/"*.map
  $RG_PY "$HERE/harden_check.py" census "$SYS" > "$W/census.txt"
  { awk -F'\t' '$2 != "error" {print "/" $1}' "$W/census.txt"
    printf '%s\n' /storage/mut/hmut /storage/mut/libhmutnow.so '/storage/mut/h mut' /storage/mut/hmutver /storage/mut/hmutcut
  } > "$W/list.txt"
  # every line the loader writes, after the path and a tab, and its exit status ("@exit N"), each way
  cat > "$W/run.sh" << 'EOF'
LD=/usr/lib/ld-linux-x86-64.so.2
: > /storage/res-d.txt; : > /storage/res-r.txt
while IFS= read -r f; do
  LD_TRACE_LOADED_OBJECTS=1 LD_WARN=yes $LD "$f" > /storage/one.txt 2>&1; rc=$?
  F=$f awk -v rc=$rc '{ print ENVIRON["F"] "\t" $0 } END { print ENVIRON["F"] "\t@exit " rc }' /storage/one.txt >> /storage/res-d.txt
  LD_TRACE_LOADED_OBJECTS=1 LD_WARN=yes LD_BIND_NOW=yes $LD "$f" > /storage/one.txt 2>&1; rc=$?
  F=$f awk -v rc=$rc '{ print ENVIRON["F"] "\t" $0 } END { print ENVIRON["F"] "\t@exit " rc }' /storage/one.txt >> /storage/res-r.txt
done < /storage/list.txt
rm -f /storage/one.txt
echo "traced $(wc -l < /storage/list.txt)"
EOF
  ROOT=$(mktemp -d "$RG_W/tmp/root.XXXXXX")
  L=$RG_W/logs/loader-trace.log
  rg_log "$L" unshare --user --map-root-user --mount bash -c '
    set -e
    mount --rbind "$1" "$3"
    mount --rbind /dev "$3/dev"
    mount --rbind /proc "$3/proc"
    mount --bind "$2" "$3/storage"
    mount -o remount,bind,ro "$3"
    exec chroot "$3" /bin/sh /storage/run.sh
  ' bash "$SYS" "$W" "$ROOT"
  rc=$(rg_exit "$L")
  rmdir "$ROOT" 2> /dev/null
  [ "$rc" = 0 ] || { rg_item loader FAILED "the trace in the tree did not end well: $(rg_last "$L")"; return 1; }
  L=$RG_W/logs/loader.log
  set -- "/storage/mut/hmut=$W/mut/hmut" "/storage/mut/libhmutnow.so=$W/mut/libhmutnow.so" "/storage/mut/h mut=$W/mut/h mut" \
    "/storage/mut/hmutver=$W/mut/hmutver" "/storage/mut/hmutcut=$W/mut/hmutcut"
  rg_log "$L" $RG_PY "$HERE/harden_check.py" loader "$SYS" "$W/res-d.txt" "$W/res-r.txt" "$HERE/exceptions.tsv" "$@"
  if [ "$(rg_exit "$L")" = 0 ]; then
    rg_item loader PASSED "$(grep -a -m1 '^executables' "$L")"
  else
    rg_item loader FAILED "$(grep -a -m1 '^FAIL' "$L" | cut -c1-200)"
  fi
  local T=$'\t' u
  u="/storage/mut/hmut${T}undefined symbol: "
  if grep -a -q -F "$u" "$W/res-r.txt" && ! grep -a -q -F "$u" "$W/res-d.txt"; then
    rg_item loader.mutant PASSED "a program whose library calls a function defined nowhere: unnoticed binding lazily, found binding at load"
  else
    rg_item loader.mutant FAILED "the mutant: $(grep -a -c -F "$u" "$W/res-d.txt") lines binding data only, $(grep -a -c -F "$u" "$W/res-r.txt") binding at load"
  fi
  u="/storage/mut/libhmutnow.so${T}undefined symbol: "
  if grep -a -q -F "$u" "$W/res-d.txt" && grep -a -q -F "$u" "$W/res-r.txt" &&
    grep -a -q -F 'mutant /storage/mut/libhmutnow.so: found (library, bound at load by its own flag:' "$L"; then
    rg_item loader.mutant.now PASSED "a library bound at load by its own flag that calls a function defined nowhere: unresolved in both traces, found"
  else
    rg_item loader.mutant.now FAILED "the mutant bound at load: $(grep -a -c -F "$u" "$W/res-d.txt") lines binding data only, $(grep -a -c -F "$u" "$W/res-r.txt") binding at load, $(grep -a -c -F 'mutant /storage/mut/libhmutnow.so: found' "$L") found"
  fi
  if grep -a -q -F 'mutant /storage/mut/h mut: found (executable, bound at load: 1 undefined)' "$L"; then
    rg_item loader.mutant.spaces PASSED "the same program in a path with spaces is found"
  else
    rg_item loader.mutant.spaces FAILED "the same program in a path with spaces: $(grep -a -c -F '/storage/mut/h mut' "$L") lines"
  fi
  if grep -a -q -E '^mutant /storage/mut/hmutver: found \(the loader said, binding data only, .*version .HMUT_2. not found' "$L"; then
    rg_item loader.mutant.version PASSED "a program that needs a version its library does not have is found binding data only too"
  else
    rg_item loader.mutant.version FAILED "a program that needs a version its library does not have: $(grep -a -m1 -F '/storage/mut/hmutver' "$L" | cut -c1-160)"
  fi
  if grep -a -q -E '^mutant /storage/mut/hmutcut: found \(the loader ended with [1-9][0-9]* binding data only;.* the loader ended with [1-9][0-9]* binding at load' "$L"; then
    rg_item loader.mutant.cut PASSED "a program whose library is cut short, on which the loader dies, is found both ways"
  else
    rg_item loader.mutant.cut FAILED "a program whose library is cut short: $(grep -a -m1 -F '/storage/mut/hmutcut' "$L" | cut -c1-160)"
  fi
  # a trace that lost one file of the tree (its lines and its end, binding data only)
  u=$(awk -F'\t' '$2 == "executable" {print "/" $1; exit}' "$W/census.txt")
  F=$u awk -F'\t' '$1 != ENVIRON["F"]' "$W/res-d.txt" > "$W/res-d-lost.txt"
  L=$RG_W/logs/loader-lost.log
  rg_log "$L" $RG_PY "$HERE/harden_check.py" loader "$SYS" "$W/res-d-lost.txt" "$W/res-r.txt" "$HERE/exceptions.tsv" "$@"
  if [ "$(rg_exit "$L")" = 1 ] && [ "$(grep -a -c '^FAIL' "$L")" = 1 ] && grep -a -q -x -F "FAIL $u: traced 0 times binding data only" "$L"; then
    rg_item loader.lost PASSED "a trace that lost $u fails, for that alone"
  else
    rg_item loader.lost FAILED "a trace that lost $u: $(grep -a -m1 '^FAIL' "$L" | cut -c1-160)"
  fi
  rg_rm "$W"
}

stage_ifunc() {
  local M=$RG_W/ifunc-mutant L TB
  rg_sys ifunc || return 1
  L=$RG_W/logs/ifunc.log
  rg_log "$L" $RG_PY "$HERE/harden_check.py" ifunc "$SYS" "$HERE/exceptions.tsv"
  if [ "$(rg_exit "$L")" = 0 ]; then
    rg_item ifunc PASSED "$(grep -a -m1 '^loaded at start' "$L")"
  else
    rg_item ifunc FAILED "$(grep -a -m1 '^loaded at start' "$L"); $(grep -a -m1 '^FAIL' "$L" | cut -c1-160)"
  fi
  # the other way: a library that calls floor, linked without libm, and the same linked with it, both needed by a program,
  # in a tree with the image's libc and libm
  : "${REGRESS_LE_BUILD:?set REGRESS_LE_BUILD to a LibreELEC build folder (its toolchain builds the mutant)}"
  TB=$REGRESS_LE_BUILD/toolchain/bin/x86_64-libreelec-linux-gnu-gcc
  [ -x "$TB" ] || { rg_item ifunc.mutant FAILED "no compiler of the toolchain: $TB"; return 1; }
  rg_fresh "$M" "$M/usr/lib" "$M/usr/bin"
  printf 'double floor(double);\ndouble hifunc_down(double x) { return floor(x); }\n' > "$M/hifunc.c"
  printf 'double floor(double);\ndouble hifuncm_down(double x) { return floor(x); }\n' > "$M/hifuncm.c"
  printf 'double hifunc_down(double);\ndouble hifuncm_down(double);\nint main(int argc, char **argv) { (void)argv; return argc > 5 ? (int)(hifunc_down(argc) + hifuncm_down(argc)) : 0; }\n' \
    > "$M/main.c"
  # (the compiler of the toolchain is ccache's: nothing of this goes into a cache)
  { cp "$(readlink -f "$SYS/usr/lib/libc.so.6")" "$M/usr/lib/libc.so.6" &&
    cp "$(readlink -f "$SYS/usr/lib/libm.so.6")" "$M/usr/lib/libm.so.6" &&
    CCACHE_DISABLE=1 "$TB" -O2 -fno-builtin -fPIC -shared -Wl,-z,now -Wl,-soname,libhifunc.so \
      -o "$M/usr/lib/libhifunc.so" "$M/hifunc.c" &&
    CCACHE_DISABLE=1 "$TB" -O2 -fno-builtin -fPIC -shared -Wl,-z,now -Wl,-soname,libhifuncm.so \
      -o "$M/usr/lib/libhifuncm.so" "$M/hifuncm.c" -lm &&
    CCACHE_DISABLE=1 "$TB" -O2 -Wl,-z,now -Wl,--allow-shlib-undefined -o "$M/usr/bin/hifunc" "$M/main.c" \
      -L"$M/usr/lib" -lhifunc -lhifuncm; } > "$RG_W/logs/ifunc-mutant-build.log" 2>&1 ||
    { rg_item ifunc.mutant FAILED "the mutant does not build: $(tail -n 1 "$RG_W/logs/ifunc-mutant-build.log" | cut -c1-160)"; return 1; }
  rm -f "$M/"*.c
  : > "$M/exc.tsv"
  L=$RG_W/logs/ifunc-mutant.log
  rg_log "$L" $RG_PY "$HERE/harden_check.py" ifunc "$M" "$M/exc.tsv"
  if [ "$(rg_exit "$L")" = 1 ] && [ "$(grep -a -c '^FAIL' "$L")" = 1 ] &&
    grep -a -q -x -F 'FAIL usr/lib/libhifunc.so: takes floor (an IFUNC of libm.so.6) from no library it needs' "$L"; then
    rg_item ifunc.mutant PASSED "a library linked without the libm whose floor it calls is found, and the same linked with libm is not"
  else
    rg_item ifunc.mutant FAILED "a library linked without libm, and one with it: $(grep -a -c '^FAIL' "$L") findings; $(grep -a -m1 '^FAIL' "$L" | cut -c1-160)"
  fi
  rg_rm "$M"
}

rg_main "elf loader ifunc" "$@"
