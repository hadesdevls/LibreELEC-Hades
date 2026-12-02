#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# run-bdj.sh: host tests of Hades' patches to the Java side of libbluray (BD-J), against the jar of the recipe at
# REGRESS_LE_REF: libbluray's archive (checked against PKG_SHA256 of packages/multimedia/libbluray) with every patch
# of the recipe applied with -F0, compiled as packages/multimedia/libbluray-bdj does it (with the javac that openjdk
# leaves in the build folder, against the classes of the image's Java), and the test run with that same Java, linked
# with one module more (jdk.unsupported, which the test uses):
#   havi    HaviBestTest.java: HGraphicsDevice, HVideoDevice (of a 3D player: the 3D mode of the template chosen) and
#           HBackgroundDevice give the configuration that matches a template
#           best, the first on a tie, and PREFERRED and PREFERRED_NOT count (libbluray-9107). And the other way: the
#           jar without the patch that does it (found by its content, not by its number) must fail the test.
# usage: run-bdj.sh all | verdict [<log>] | <stage>...       (settings: lib/regress.sh)
# Needs REGRESS_SOURCES (the archive of libbluray that its recipe names) and REGRESS_LE_BUILD, with openjdk built.
# Writes only under $REGRESS_WORK/bdj.
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../lib/regress.sh"
rg_init bdj
P=packages/multimedia/libbluray
K=$(ls -d "${REGRESS_LE_BUILD:?set REGRESS_LE_BUILD to a LibreELEC build folder}"/build/openjdk-*/.x86_64-*/buildjdk/jdk 2> /dev/null | sort | tail -n 1)
O=${K%/buildjdk/jdk}
JRE=$RG_W/jre
# the classes of the image's Java, as the recipe takes them
CP=$(for m in java.base java.datatransfer java.desktop java.logging java.prefs java.rmi java.xml; do printf '%s:' "$O/jdk/modules/$m"; done)
CP=${CP%:}
B=$RG_W/b

# jartree <dest> <ERE of patch names left out, or ^$>: <dest>, libbluray's source with the patches of the recipe but
# those whose names match, its jar built in <dest>.build; a "JARTREE" line says what was applied and left out
jartree() {
  local D=$1 skip=$2 ver sha url tb T p n=0 out=""
  ver=$(rg_pkgvar $P PKG_VERSION); sha=$(rg_pkgvar $P PKG_SHA256)
  [ -n "$ver" ] && [ -n "$sha" ] || { echo "BDJ: no version or hash of $P at $REGRESS_LE_REF"; return 1; }
  url=$(rg_pkgvar $P PKG_URL)
  tb=$(rg_source libbluray "libbluray-$ver.tar.${url##*.tar.}") || { echo "BDJ: no libbluray-$ver.tar.${url##*.tar.} in REGRESS_SOURCES"; return 1; }
  [ "$(sha256sum < "$tb" | cut -c1-64)" = "$sha" ] || { echo "BDJ: sha256 of $tb is not PKG_SHA256 $sha"; return 1; }
  [ -n "$K" ] && [ -x "$K/bin/javac" ] || { echo "BDJ: no javac of openjdk in $REGRESS_LE_BUILD"; return 1; }
  T=$D.le
  rg_le_tree "$T" $P/patches packages/multimedia/libbluray-bdj || { echo "BDJ: the patches of $REGRESS_LE_REF"; return 1; }
  rg_fresh "$D"
  tar -xf "$tb" --strip-components=1 -C "$D" || { echo "BDJ: unpack $tb"; return 1; }
  for p in $(ls "$T/$P/patches"/*.patch | sort); do
    if basename "$p" | grep -E -q -- "$skip"; then out="$out $(basename "$p")"; continue; fi
    patch -d "$D" -p1 -F0 -s --no-backup-if-mismatch < "$p" || { echo "BDJ: PATCH FAILED $(basename "$p")"; return 1; }
    n=$((n + 1))
  done
  echo "JARTREE libbluray $ver, $n patches of $REGRESS_LE_REF applied with -F0; left out:${out:- none}"
  rg_fresh "$D.build"
  ( cd "$D" && LC_ALL=C find contrib/asm/src src/libbluray/bdj/java src/libbluray/bdj/java-j2se \
      src/libbluray/bdj/java-build-support -name '*.java' | sort > "$D.sources" &&
    LC_ALL=C.UTF-8 "$K/bin/javac" -g -encoding UTF-8 -proc:none -nowarn -source 8 -target 8 -Xlint:-options,-removal \
      -XDignore.symbol.file -bootclasspath "$CP" -d "$D.build/classes" "@$D.sources" ) > "$D.javac.log" 2>&1 ||
    { tail -n 30 "$D.javac.log"; return 1; }
  $RG_PY "$T/packages/multimedia/libbluray-bdj/scripts/jar-of-classes.py" "$D.build/classes" \
    "$D.build/libbluray-j2se-$ver.jar" 2026-01-01 52 bdj || return 1
  rg_rm "$T"
  if [ ! -x "$JRE/bin/java" ]; then
    rg_rm "$JRE"
    "$K/bin/jlink" --module-path "$O/images/jmods" --add-modules java.desktop,java.rmi,java.xml,jdk.unsupported \
      --output "$JRE" || return 1
  fi
  ls "$D.build"/libbluray-j2se-*.jar
}
# havi_run <tree> <log>: HaviBestTest against the jar of <tree>
havi_run() {
  local jar C
  jar=$(ls "$1.build"/libbluray-j2se-*.jar | head -n 1)
  C=$1.classes
  rg_fresh "$C"
  "$K/bin/javac" -nowarn -source 8 -target 8 -Xlint:-options -bootclasspath "$CP" -cp "$jar" -d "$C" \
    "$HERE/HaviBestTest.java" || return 1
  rg_log "$2" timeout 120 "$JRE/bin/java" -Djava.awt.headless=true -cp "$C:$jar" org.havi.ui.HaviBestTest
}

stage_havi() {
  local L v the n
  L=$RG_W/logs/tree.log
  if ! rg_log "$L" jartree "$B/all" '^$'; then
    rg_item havi FAILED "no jar with the patches: $(rg_last "$L")"
    rg_item havi.without FAILED "no jar with the patches"
    return 1
  fi
  echo "$(grep -a '^JARTREE' "$L")"
  L=$RG_W/logs/havi.log
  if havi_run "$B/all" "$L" > "$RG_W/logs/havi.build.log" 2>&1; then
    v=$(rg_pass "$L" '^ALL PASSED$' '^FAIL')
    rg_item havi "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -m1 '^HAVI-BEST' "$L")"
  else
    rg_item havi FAILED "$(grep -a -m1 -E 'error|^FAIL' "$RG_W/logs/havi.build.log" "$L" 2> /dev/null | cut -c1-180)"
  fi
  # the other way: the patch that scores the preferences, found by its content, left out (it has to fail 9 checks)
  rg_le_tree "$RG_W/le-list" $P/patches
  the=$(grep -l -F 'a preference is a score, never a refusal' "$RG_W/le-list/$P/patches"/*.patch | head -n 1)
  rg_rm "$RG_W/le-list"
  if [ -z "$the" ]; then rg_item havi.without FAILED "no patch of $P scores the HAVi preferences"; return 1; fi
  the=$(basename "$the")
  L=$RG_W/logs/tree-without.log
  if ! rg_log "$L" jartree "$B/without" "^$(printf '%s' "$the" | sed 's/[.]/[.]/g')\$"; then
    rg_item havi.without FAILED "no jar without $the: $(rg_last "$L")"; return 1
  fi
  L=$RG_W/logs/havi-without.log
  havi_run "$B/without" "$L" > "$RG_W/logs/havi-without.build.log" 2>&1
  n=$(grep -a -c '^FAIL' "$L")
  [ "$n" = 9 ] && rg_item havi.without PASSED "without $the the test fails, as it must: $n checks" ||
    rg_item havi.without FAILED "without $the: $n failed checks, not 9"
  rg_rm "$B"
  rg_rm "$JRE"
}

rg_main "havi" "$@"
