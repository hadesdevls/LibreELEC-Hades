#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# run-bdj.sh: host tests of Hades' patches to libbluray, on libbluray's archive of the recipe at REGRESS_LE_REF
# (checked against PKG_SHA256 of packages/multimedia/libbluray) with every patch of the recipe applied with -F0.
# The Java side (BD-J): the jar compiled as packages/multimedia/libbluray-bdj does it (with the javac that openjdk
# leaves in the build folder, against the classes of the image's Java), and the test run with that same Java, linked
# with one module more (jdk.unsupported, which the test uses):
#   havi    HaviBestTest.java: HGraphicsDevice, HVideoDevice (of a 3D player: the 3D mode of the template chosen) and
#           HBackgroundDevice give the configuration that matches a template
#           best, the first on a tie, and PREFERRED and PREFERRED_NOT count (libbluray-9107). And the other way: the
#           jar without the patch that does it (found by its content, not by its number) must fail the test.
# The C side, built for the host with the sanitizers:
#   imagecache  imagecache_test.c: the cache of an image that the application reads (BLURAY_PLAYER_SETTING_IMAGE_CACHE)
#           and its read ahead of a clip read in order, udf_fs.c of the tree against udf_fs.c of the tree without the
#           patch that reads ahead (found by its content), over libudfread of its recipe and an image that
#           imagecache_disc.py makes with genisoimage; and each mutant of imagecache_mutants.py caught.
# usage: run-bdj.sh all | verdict [<log>] | <stage>...       (settings: lib/regress.sh)
# Needs REGRESS_SOURCES (the archives of libbluray and libudfread that their recipes name), REGRESS_LE_BUILD, with
# openjdk built, and genisoimage.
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

# pkgtree <package folder> <dest> <ERE of patch names left out, or ^$>: <dest>, the package's source (its archive
# checked against PKG_SHA256) with the patches of its recipe but those whose names match, applied with -F0; a "PKGTREE"
# line says what was applied and left out
pkgtree() {
  local Q=$1 D=$2 skip=$3 name ver sha url tb T p n=0 out=""
  name=$(rg_pkgvar $Q PKG_NAME); ver=$(rg_pkgvar $Q PKG_VERSION); sha=$(rg_pkgvar $Q PKG_SHA256)
  [ -n "$name" ] && [ -n "$ver" ] && [ -n "$sha" ] || { echo "BDJ: no name, version or hash of $Q at $REGRESS_LE_REF"; return 1; }
  url=$(rg_pkgvar $Q PKG_URL)
  tb=$(rg_source $name "$name-$ver.tar.${url##*.tar.}") || { echo "BDJ: no $name-$ver.tar.${url##*.tar.} in REGRESS_SOURCES"; return 1; }
  [ "$(sha256sum < "$tb" | cut -c1-64)" = "$sha" ] || { echo "BDJ: sha256 of $tb is not PKG_SHA256 $sha"; return 1; }
  T=$D.le
  rg_le_tree "$T" $Q/patches || { echo "BDJ: the patches of $Q at $REGRESS_LE_REF"; return 1; }
  rg_fresh "$D"
  tar -xf "$tb" --strip-components=1 -C "$D" || { echo "BDJ: unpack $tb"; return 1; }
  for p in $(ls "$T/$Q/patches"/*.patch 2> /dev/null | sort); do
    if basename "$p" | grep -E -q -- "$skip"; then out="$out $(basename "$p")"; continue; fi
    patch -d "$D" -p1 -F0 -s --no-backup-if-mismatch < "$p" || { echo "BDJ: PATCH FAILED $(basename "$p")"; return 1; }
    n=$((n + 1))
  done
  rg_rm "$T"
  echo "PKGTREE $name $ver, $n patches of $REGRESS_LE_REF applied with -F0; left out:${out:- none}"
}
# jartree <dest> <ERE of patch names left out, or ^$>: <dest>, libbluray's source with the patches of the recipe but
# those whose names match (pkgtree), its jar built in <dest>.build
jartree() {
  local D=$1 skip=$2 ver T
  [ -n "$K" ] && [ -x "$K/bin/javac" ] || { echo "BDJ: no javac of openjdk in $REGRESS_LE_BUILD"; return 1; }
  pkgtree $P "$D" "$skip" || return 1
  ver=$(rg_pkgvar $P PKG_VERSION)
  T=$D.le
  rg_le_tree "$T" packages/multimedia/libbluray-bdj || { echo "BDJ: libbluray-bdj of $REGRESS_LE_REF"; return 1; }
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
  echo "$(grep -a '^PKGTREE' "$L")"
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

# the C side: udf_fs.c of a tree (imagecache_side.c), its functions under the names of a side (after, before)
IC_CF="-std=gnu99 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -DHAVE_PTHREAD_H=1 -DHAVE_UNISTD_H=1
  -DHAVE_FCNTL_H=1"
ic_side() { # <side> <tree> <out .o> [-Werror]: (a mutant may leave a variable unused)
  local s=$1
  # shellcheck disable=SC2086
  gcc $IC_CF -Wall -Wextra ${4:-} -Dbdpriv_udf_file_open=${s}_udf_file_open -Dbdpriv_udf_dir_open=${s}_udf_dir_open \
    -Dbdpriv_udf_image_open=${s}_udf_image_open -Dbdpriv_udf_volume_id=${s}_udf_volume_id \
    -Dbdpriv_udf_image_close=${s}_udf_image_close -DSIDE_INPUT=${s}_input -I "$2/src" -I "$IC/udf/src" \
    -c "$HERE/imagecache_side.c" -o "$3"
}
# ic_test <after tree> <out>: imagecache_test against udf_fs.c of that tree and of the tree without the read ahead
ic_test() {
  ic_side after "$1" "$2.after.o" "${3:-}" &&
    gcc $IC_CF "$IC/o/test.o" "$2.after.o" "$IC/o/before.o" "$IC"/o/lib-*.o -lpthread -o "$2"
}
ic_trees() {
  pkgtree $P "$IC/after" '^$' && pkgtree $P "$IC/before" "^$(printf '%s' "$the" | sed 's/[.]/[.]/g')\$" &&
    pkgtree packages/multimedia/libudfread "$IC/udf" '^$' && $RG_PY "$HERE/imagecache_disc.py" "$IC/disc" &&
    mkdir -p "$IC/o" && ic_side before "$IC/before" "$IC/o/before.o" -Werror &&
    for f in util/logging.c util/mutex.c file/file.c file/file_posix.c util/strutl.c; do
      # shellcheck disable=SC2086
      gcc $IC_CF -w -I "$IC/after/src" -c "$IC/after/src/$f" -o "$IC/o/lib-$(basename "$f" .c).o" || return 1
    done &&
    for f in udfread.c ecma167.c default_blockinput.c; do
      # shellcheck disable=SC2086
      gcc $IC_CF -w -I "$IC/udf/src" -c "$IC/udf/src/$f" -o "$IC/o/lib-${f%.c}.o" || return 1
    done &&
    gcc $IC_CF -Wall -Wextra -Werror -I "$IC/after/src" -I "$IC/udf/src" -c "$HERE/imagecache_test.c" -o "$IC/o/test.o"
}
stage_imagecache() {
  local IC=$B/ic L v the name want M
  rg_le_tree "$RG_W/le-list" $P/patches
  the=$(grep -l -F 'SI_AHEAD_MAX' "$RG_W/le-list/$P/patches"/*.patch | head -n 1)
  rg_rm "$RG_W/le-list"
  if [ -z "$the" ]; then rg_item imagecache FAILED "no patch of $P reads ahead in its image cache"; return 1; fi
  the=$(basename "$the")
  L=$RG_W/logs/imagecache-trees.log
  if ! rg_log "$L" ic_trees; then rg_item imagecache FAILED "$(rg_last "$L")"; return 1; fi
  grep -a -E '^PKGTREE|^IMAGECACHE-DISC' "$L"
  L=$RG_W/logs/imagecache.log
  if ic_test "$IC/after" "$IC/o/t" -Werror > "$RG_W/logs/imagecache.build.log" 2>&1; then
    rg_log "$L" timeout 900 "$IC/o/t" "$IC/disc/disc.iso" "$IC/disc/disc"
    v=$(rg_pass "$L" '^ALL PASSED: [0-9]+ of [0-9]+$' '^FAIL')
    rg_item imagecache "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -m1 '^CALLS through libudfread, a clip' "$L")"
  else
    rg_item imagecache FAILED "not built: $(grep -a -m1 -E 'error' "$RG_W/logs/imagecache.build.log" | cut -c1-180)"
  fi
  # the mutants, each a rule of the read ahead changed in a copy of udf_fs.c
  $RG_PY "$HERE/imagecache_mutants.py" list > "$RG_W/logs/imagecache-mutants.txt" || {
    rg_item imagecache.mutants FAILED "imagecache_mutants.py list failed"; return 1; }
  while read -r name want; do
    M=$IC/mut/$name
    rg_fresh "$M"
    cp -a "$IC/after/src" "$M/src"
    L=$RG_W/logs/imagecache-mut-$name.log
    if ! $RG_PY "$HERE/imagecache_mutants.py" apply "$name" "$M/src/libbluray/disc/udf_fs.c" > "$M.apply.log" 2>&1; then
      rg_item imagecache.mut.$name FAILED "the mutant no longer applies: $(tail -n 1 "$M.apply.log" | cut -c1-160)"
    elif ! ic_test "$M" "$M/t" > "$M.build.log" 2>&1; then
      rg_item imagecache.mut.$name FAILED "not built: $(grep -a -m1 error "$M.build.log" | cut -c1-160)"
    else
      rg_log "$L" timeout 900 "$M/t" "$IC/disc/disc.iso" "$IC/disc/disc"
      v=$(rg_fails "$L" "$want")
      rg_item imagecache.mut.$name "$(rg_say "$v")" "$(rg_rest "$v")"
    fi
    rg_rm "$M"
  done < "$RG_W/logs/imagecache-mutants.txt"
  rg_rm "$IC"
}

rg_main "havi imagecache" "$@"
