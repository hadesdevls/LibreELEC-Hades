#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# run-python.sh: Hades' patches to Python (packages/lang/Python3) and Kodi's side of them, on the Python of the recipe
# at $REGRESS_LE_REF (its archive checked against PKG_SHA256, every patch of the recipe applied with -F0; configure as
# the archive has it, so the patches that change configure.ac change nothing here) built for the host with
# AddressSanitizer:
#   lookup  a lookup of a name for both families that does not wait for an IPv6 answer that never comes
#           (Python3-9927): dns_test.sh in a network and a mount namespace of its own (unshare, no privilege) with a DNS
#           server of its own (dns_servers.py), with IPv6 off on the interface (as ConnMan turns it off), on, and in a
#           network of IPv6 alone; against the delay 0 (the lookup before) and the Python of the host. And Kodi's side,
#           "Fast name lookups for add-ons" (System > Internet access, Expert): SetResolutionDelay() of
#           $REGRESS_KODI_REF (xbmc/interfaces/python/HadesResolutionDelay.h) in that Python embedded as Kodi embeds it,
#           an interpreter for each add-on (kodi_delay_test.cpp), and in the source the setting and where Kodi calls it
#           (kodi_delay_src.py). Seven mutants (mutants/*.py), each a check taken out, each built and run on its own,
#           each with the number of failed checks measured when it was written.
# usage: run-python.sh all | verdict [<log>] | <stage>...
# Settings: lib/regress.sh (REGRESS_SOURCES: the archive of Python3; REGRESS_KODI_GIT, REGRESS_KODI_REF). The host's
# python3 runs the DNS server and is the Python without the patch. Writes only under $REGRESS_WORK/python; the build of
# Python is deleted at the end of the stage (the logs stay).
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../lib/regress.sh"
rg_init python
PKG=packages/lang/Python3
export ASAN_OPTIONS=detect_leaks=0
# the mutants of Python3-9927, each "<name>:<network of dns_test.sh>"; each takes out one check
PY_MUTANTS="no-delay:off ipv4-first:off delay-ignored:off route-ignored:only"

# py_build <dest>: <dest>/src, the Python of the recipe with every patch of the recipe (-F0), built for the host with
# AddressSanitizer; a "PYSRC" line says what was applied
py_build() {
  local D=$1 ver sha tb T p n=0
  ver=$(rg_pkgvar $PKG PKG_VERSION); sha=$(rg_pkgvar $PKG PKG_SHA256)
  [ -n "$ver" ] && [ -n "$sha" ] || { echo "PY: no version or hash of Python3 at $REGRESS_LE_REF"; return 1; }
  tb=$(rg_source Python3 "Python3-$ver.tar.xz") || tb=$(rg_source Python3 "Python-$ver.tar.xz") ||
    { echo "PY: no Python3-$ver.tar.xz in REGRESS_SOURCES"; return 1; }
  [ "$(sha256sum < "$tb" | cut -c1-64)" = "$sha" ] || { echo "PY: sha256 of $tb is not PKG_SHA256 $sha"; return 1; }
  T=$D.tree
  rg_le_tree "$T" $PKG/patches || { echo "PY: the patches of $REGRESS_LE_REF"; return 1; }
  rg_fresh "$D"
  mkdir -p "$D/src"
  tar --no-same-owner -xf "$tb" --strip-components=1 -C "$D/src" || { echo "PY: unpack $tb"; return 1; }
  for p in $(ls "$T/$PKG/patches"/*.patch | sort); do
    patch -d "$D/src" -p1 -F0 -s --no-backup-if-mismatch < "$p" || { echo "PY: PATCH FAILED $(basename "$p")"; return 1; }
    n=$((n + 1))
  done
  rg_rm "$T"
  echo "PYSRC Python $ver, $n patches of $REGRESS_LE_REF applied with -F0"
  ( cd "$D/src" && ./configure --with-address-sanitizer --without-pymalloc --enable-ipv6 --without-ensurepip \
      --disable-test-modules ) > "$RG_W/logs/configure.log" 2>&1 || { echo "PY: configure failed (logs/configure.log)"; return 1; }
  make -C "$D/src" -j"$RG_JOBS" > "$RG_W/logs/make.log" 2>&1 || { echo "PY: make failed (logs/make.log)"; return 1; }
  if ldd "$D/src/python" | grep -q libasan; then echo "PYBUILD with AddressSanitizer"; else echo "PYBUILD without AddressSanitizer"; fi
}

# kodi_embed <binary> <folder with HadesResolutionDelay.h>: kodi_delay_test.cpp linked with the Python built (static,
# as ./python is linked) into the build folder of Python, so that it finds its library as ./python does; then run
kodi_embed() {
  local S=$RG_W/py/src vars
  printf 'hades-vars:\n\t@echo "$(LIBRARY)|$(LINKFORSHARED)|$(LIBS) $(MODLIBS) $(SYSLIBS)"\n' > "$RG_W/vars.mk"
  vars=$(make -s -C "$S" -f Makefile -f "$RG_W/vars.mk" hades-vars) || { echo "the link of Python: no variables"; return 1; }
  # shellcheck disable=SC2046
  g++ -std=c++20 -g -O1 -fsanitize=address -Wall -Wextra -I"$2" -I"$S/Include" -I"$S" -o "$1" \
    "$HERE/kodi_delay_test.cpp" -Wl,--whole-archive "$S/$(echo "$vars" | cut -d'|' -f1)" -Wl,--no-whole-archive \
    $(echo "$vars" | cut -d'|' -f2) $(echo "$vars" | cut -d'|' -f3) || { echo "kodi_delay_test.cpp does not build"; return 1; }
  "$1"
}

# py_mutant <name> <network of dns_test.sh>: socketmodule.c of the build edited by mutants/<name>.py, _socket built
# again, dns_test.sh quick
py_mutant() {
  local D=$RG_W/py
  cp "$D/socketmodule.c.orig" "$D/src/Modules/socketmodule.c" &&
    rg_edit "$D/src/Modules/socketmodule.c" "$HERE/mutants/$1.py" &&
    make -C "$D/src" -j"$RG_JOBS" > "$RG_W/logs/mutant-$1-make.log" 2>&1 &&
    unshare -rnm bash "$HERE/dns_test.sh" "$D/src/python" "$RG_W/ns-$2" "$2" - quick
}

# kodi_mutant <Kodi tree> <name> <file>: <file> of a copy of the three files of kodi_delay_src.py edited by
# mutants/<name>.py, then the check of the source; <name> kodi-wrong-module: HadesResolutionDelay.h, then the embedded test
kodi_mutant() {
  local K=$1 KM=$RG_W/kodi/$2
  rg_fresh "$KM"
  if [ "$2" = kodi-wrong-module ]; then
    cp "$K/xbmc/interfaces/python/HadesResolutionDelay.h" "$KM/" &&
      rg_edit "$KM/HadesResolutionDelay.h" "$HERE/mutants/$2.py" &&
      kodi_embed "$RG_W/py/src/hades-kodi-delay-mutant" "$KM"
    return
  fi
  cp "$K/system/settings/settings.xml" "$K/xbmc/settings/Settings.h" "$K/xbmc/interfaces/python/PythonInvoker.cpp" "$KM/" &&
    rg_edit "$KM/$3" "$HERE/mutants/$2.py" &&
    $RG_PY "$HERE/kodi_delay_src.py" "$KM/settings.xml" "$KM/Settings.h" "$KM/PythonInvoker.cpp"
}

# Match the check that each control removes, including the network mode.
lookup_rejection() {
  local log=$1 rule
  case $2 in
    no-delay) rule='IPv6 off, no AAAA answer: getaddrinfo\(\) gives the IPv4 address at once' ;;
    ipv4-first) rule='IPv6 off, both answered: the same answer as before' ;;
    delay-ignored) rule='IPv6 off, no AAAA answer, the delay 0: as before' ;;
    route-ignored) rule='IPv6 only, no route to IPv4, AAAA 300 ms after A: both families after 300 ms' ;;
    kodi-wrong-module) rule='\.\.\. the socket module that the add-on imports afterwards' ;;
    kodi-not-called) rule='CPythonInvoker::onInitialization\(\): SetResolutionDelay\(0\)' ;;
    kodi-default-off) rule='network\.hadesaddonlookup: a toggle of System > Internet access' ;;
    *) echo "FAILED unknown lookup control $2"; return ;;
  esac
  if [ "$(rg_exit "$log")" = 1 ]; then
    rg_fails "$log" 1 '^FAIL' "^FAIL: $rule"
  else echo "FAILED expected a failed lookup, exit $(rg_exit "$log")"; fi
}
lookup_pass() {
  local n
  n=$(grep -ac '^ok:' "$1")
  if [ "$n" -ge "$2" ]; then rg_pass "$1" '^0 failed$'
  else echo "FAILED only $n checks, expected at least $2"; fi
}
stage_lookup() {
  local D=$RG_W/py P L v m mode n plain K
  command -v python3 > /dev/null || { rg_item build FAILED "no python3 on the host (the DNS server)"; return 1; }
  plain=$(command -v python3)
  L=$RG_W/logs/build.log
  rg_log "$L" py_build "$D"
  n=$(grep -a -c 'Modules/socketmodule.c:[0-9]*:[0-9]*: warning' "$RG_W/logs/make.log" 2> /dev/null)
  if [ "$(rg_exit "$L")" != 0 ]; then
    rg_item build FAILED "$(rg_last "$L")"; return 1
  elif ! grep -a -q '^PYBUILD with AddressSanitizer$' "$L" || [ "${n:-0}" != 0 ]; then
    rg_item build FAILED "$(grep -a -m1 '^PYBUILD' "$L"); ${n:-0} warnings in socketmodule.c"; return 1
  fi
  rg_item build PASSED "$(grep -a -m1 '^PYSRC' "$L" | cut -c7-), with AddressSanitizer; no warning in socketmodule.c"
  P=$D/src/python
  for mode in off on only; do
    rg_fresh "$RG_W/ns-$mode"
    L=$RG_W/logs/dns-$mode.log
    rg_log "$L" unshare -rnm bash "$HERE/dns_test.sh" "$P" "$RG_W/ns-$mode" "$mode" "$([ "$mode" = off ] && echo "$plain" || echo -)"
    case $mode in off) v=$(lookup_pass "$L" 19) ;; on) v=$(lookup_pass "$L" 18) ;; only) v=$(lookup_pass "$L" 4) ;; esac
    rg_item "dns.$mode" "$(rg_say "$v")" "IPv6 $mode, $(grep -a -c '^ok:' "$L") checks: $(rg_rest "$v")"
  done

  # Kodi's side: SetResolutionDelay() in the Python embedded as Kodi embeds it, and the source
  K=$(rg_kodi) || K=
  if [ -n "$K" ]; then
    rg_fresh "$RG_W/kodi"
    L=$RG_W/logs/kodi-embed.log
    rg_log "$L" kodi_embed "$D/src/hades-kodi-delay" "$K/xbmc/interfaces/python"
    v=$(lookup_pass "$L" 10)
    rg_item kodi.embed "$(rg_say "$v")" "$(grep -a -c '^ok:' "$L") checks: $(rg_rest "$v")"
    L=$RG_W/logs/kodi-src.log
    rg_log "$L" $RG_PY "$HERE/kodi_delay_src.py" "$K/system/settings/settings.xml" "$K/xbmc/settings/Settings.h" \
      "$K/xbmc/interfaces/python/PythonInvoker.cpp"
    v=$(lookup_pass "$L" 3)
    rg_item kodi.source "$(rg_say "$v")" "$(grep -a -c '^ok:' "$L") checks: $(rg_rest "$v")"
  else
    rg_item kodi.embed FAILED "no Kodi tree of $REGRESS_KODI_REF (REGRESS_KODI_GIT)"
    rg_item kodi.source FAILED "no Kodi tree of $REGRESS_KODI_REF (REGRESS_KODI_GIT)"
  fi

  # the mutants of Python3-9927: socketmodule.c edited, _socket built again, the checks that each takes out
  cp "$D/src/Modules/socketmodule.c" "$D/socketmodule.c.orig"
  for m in $PY_MUTANTS; do
    mode=${m#*:} m=${m%%:*}
    L=$RG_W/logs/mutant-$m.log
    rg_log "$L" py_mutant "$m" "$mode"
    v=$(lookup_rejection "$L" "${m%%:*}")
    rg_item "mutant.$m" "$(rg_say "$v")" "$(rg_rest "$v")"
  done
  cp "$D/socketmodule.c.orig" "$D/src/Modules/socketmodule.c"

  # the mutants of Kodi's side
  if [ -n "$K" ]; then
    for m in kodi-wrong-module:- kodi-not-called:PythonInvoker.cpp kodi-default-off:settings.xml; do
      L=$RG_W/logs/mutant-${m%%:*}.log
      rg_log "$L" kodi_mutant "$K" "${m%%:*}" "${m#*:}"
      v=$(lookup_rejection "$L" "${m%%:*}")
      rg_item "mutant.${m%%:*}" "$(rg_say "$v")" "$(rg_rest "$v")"
    done
  fi
  rg_rm "$D" "$RG_W/kodi" "$RG_W/ns-off" "$RG_W/ns-on" "$RG_W/ns-only" "$RG_W/vars.mk"
}

rg_main "lookup" "$@"
