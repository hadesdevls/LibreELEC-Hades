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
#           namespace, no privilege, the tree read only): binding data only (ldd -d) and everything (ldd -r). No
#           executable may leave a symbol unresolved or a library unfound bound at load, and a module only symbols that
#           some ELF of the tree defines (the program that loads it). And the other way: a program built here with the
#           toolchain of the build folder whose library calls a function that nothing defines, which binding lazily
#           never notices, must be found; and so must a library built here bound at load by its own flag (-z now)
#           that calls one, which the loader leaves unresolved binding data only too.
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
  rm -f "$W/mut/"*.c
  { $RG_PY "$HERE/harden_check.py" census "$SYS" | awk -F'\t' '$2 != "error" {print "/" $1}'; echo /storage/mut/hmut
    echo /storage/mut/libhmutnow.so; } > "$W/list.txt"
  cat > "$W/run.sh" << 'EOF'
LD=/usr/lib/ld-linux-x86-64.so.2
: > /storage/res-d.txt; : > /storage/res-r.txt
while IFS= read -r f; do
  LD_TRACE_LOADED_OBJECTS=1 LD_WARN=yes $LD "$f" 2>&1 | grep -E 'undefined symbol:|=> not found' | sed "s|^|$f\t|" >> /storage/res-d.txt
  LD_TRACE_LOADED_OBJECTS=1 LD_WARN=yes LD_BIND_NOW=yes $LD "$f" 2>&1 | grep -E 'undefined symbol:|=> not found' | sed "s|^|$f\t|" >> /storage/res-r.txt
done < /storage/list.txt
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
  rg_log "$L" $RG_PY "$HERE/harden_check.py" loader "$SYS" "$W/res-d.txt" "$W/res-r.txt" "$HERE/exceptions.tsv" \
    "/storage/mut/hmut=$W/mut/hmut" "/storage/mut/libhmutnow.so=$W/mut/libhmutnow.so"
  if [ "$(rg_exit "$L")" = 0 ]; then
    rg_item loader PASSED "$(grep -a -m1 '^executables' "$L")"
  else
    rg_item loader FAILED "$(grep -a -m1 '^FAIL' "$L" | cut -c1-200)"
  fi
  if grep -a -q -F '/storage/mut/hmut	' "$W/res-r.txt" && ! grep -a -q -F '/storage/mut/hmut	' "$W/res-d.txt"; then
    rg_item loader.mutant PASSED "a program whose library calls a function defined nowhere: unnoticed binding lazily, found binding at load"
  else
    rg_item loader.mutant FAILED "the mutant: $(grep -a -c -F '/storage/mut/hmut' "$W/res-d.txt") lines binding data only, $(grep -a -c -F '/storage/mut/hmut' "$W/res-r.txt") binding at load"
  fi
  if grep -a -q -F '/storage/mut/libhmutnow.so	' "$W/res-d.txt" && grep -a -q -F '/storage/mut/libhmutnow.so	' "$W/res-r.txt" &&
    grep -a -q -F 'mutant /storage/mut/libhmutnow.so: found (library, bound at load by its own flag:' "$L"; then
    rg_item loader.mutant.now PASSED "a library bound at load by its own flag that calls a function defined nowhere: unresolved in both traces, found"
  else
    rg_item loader.mutant.now FAILED "the mutant bound at load: $(grep -a -c -F '/storage/mut/libhmutnow.so' "$W/res-d.txt") lines binding data only, $(grep -a -c -F '/storage/mut/libhmutnow.so' "$W/res-r.txt") binding at load, $(grep -a -c -F 'mutant /storage/mut/libhmutnow.so: found' "$L") found"
  fi
  rg_rm "$W"
}

rg_main "elf loader" "$@"
