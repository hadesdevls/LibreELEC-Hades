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
#           S3dTest.java, with the natives of s3d_natives.c: what a menu of a 3D disc finds, in the modules of the
#           image's Java as the library starts it (libbluray-9140): the planes say the mode that was asked for, and
#           what is drawn for both eyes is on the screen (s3d_test.py, with fifteen changes that it must catch).
#   pip     PipTest.java, with the natives of pip_natives.c: what an application asks of the picture-in-picture
#           (which streams, their switches, the size, a part of the picture, how loud) gets to the register PSR14 and
#           to the player, each without a change of the others, and what it does with one that has a clock of its own
#           (libbluray-9121 to -9123). And the other way: the jar without those patches (found by their content) must
#           fail it.
#   marks   LocatorTest.java: changing between a mark and a play item before prefetch clears the old
#           position in both the locator and its external form. Uses only the build JDK.
#           CallbacksTest.java: an application of the disc that ends while its callbacks run (libbluray-9138): what they
#           have to do is done, and one that waits for what cannot come does not hold the disc (callbacks_test.py, with
#           seven changes that it must catch). Uses only the build JDK.
# The C side, built for the host with the sanitizers:
#   marks   marks_test.py and marks_test.c: two returns to a playlist's first item, with entry and link marks on
#           each starting packet. The reader and presentation queue run with a model of the Java callbacks.
#           A player that is eight seconds ahead: a mark waits for its picture (libbluray-9142).
#           padding_test.c: what is taken out of a clip is padding, with no flag left beside its PID (m2ts_filter.c),
#           and the same filter with the flags left must fail it.
#           clipname_test.c: a clip that the playlist names .fmts and that a copy of the disc holds as .m2ts opens, and
#           no other name is taken for another (disc.c); and three variants that the test must catch.
#           pgforced_test.c: with only the forced lines wanted (BLURAY_PLAYER_SETTING_PG_FORCED_ONLY) no subtitle that
#           the library selects by itself is displayed whole, the language of the audio that plays goes first, and
#           what was chosen stays (bluray.c); and four variants that the test must catch.
#   imagecache  imagecache_test.c: the cache of an image that the application reads (BLURAY_PLAYER_SETTING_IMAGE_CACHE)
#           and its read ahead of a clip read in order, udf_fs.c of the tree against udf_fs.c of the tree without the
#           patch that reads ahead (found by its content), over libudfread of its recipe and an image that
#           imagecache_disc.py makes with genisoimage; and each mutant of imagecache_mutants.py caught.
#   bdlivenet  BD-Live's table of the addresses that are not the Internet is one table in its three places: the
#           rule of bdlive_net.c (bdlivenet_test.c, built for the host with the sanitizers) and of
#           org.videolan.NetAddress of the jar (BdliveNetSweep.java) refuse the same addresses, block by block over
#           all of IPv4; the IPAddressDeny= of hades-bdj-net@.service are those addresses and all of IPv6; the
#           addresses that hades-bdj-netwall sends to are one in each range, and its Internet one in none
#           (bdlivenet_check.py); and each mutant of bdlivenet_mutants.py caught.
#   menutiming  menutiming_test.py and menutiming_test.c: the whole library on small discs that menutiming_disc.py
#           makes, played as a player does: with HDMV menu timing a page of a menu opens with its picture, and what
#           its buttons do, the keys, a seek and the end of the playlist (libbluray-9139); with it and without it, the
#           menu of each play item, in the video or in a sub-path, and the one that the disc's program chooses
#           (libbluray-9141); and each change of its MUTANTS caught. No real disc is read.
#   joins   joins_test.py and joins_test.c: the whole library on a disc made here, one transport stream cut in two clips:
#           with connection condition 6 what it gives of the two is that stream, whole; with any other, after a still, in
#           another order and after a seek, what is outside IN and OUT is left out as ever (libbluray-9143); and each
#           change of its MUTANTS caught.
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
    # (without some of them, a later one that is written on them goes too; with all of them every one has to apply)
    if [ -n "$out" ] && ! patch -d "$D" -p1 -F0 -s --dry-run < "$p" > /dev/null 2>&1; then
      out="$out $(basename "$p")"; continue
    fi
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

# Include the final FAILED line in the historical expected count, but
# also reconcile it with each individual failure and the process status.
bdj_rejection() {
  local log=$1 want=$2 total=$3 n
  # Each additional range adds a probe, and omitting a range removes one.
  case ${4:-} in
    unit-range-missing) total=$((total - 1)) ;;
    unit-range-extra) total=$((total + 1)) ;;
  esac
  n=$(grep -acE '^FAIL[: ]' "$log")
  if [ "$(rg_exit "$log")" = 1 ] && [ "$n" -gt 0 ] && [ "$n" -le "$total" ] &&
     [ "$(grep -ac '^FAILED:' "$log")" = 1 ] && grep -aFxq "FAILED: $n of $total" "$log"; then
    rg_fails "$log" "$want" '^FAIL' '^FAIL([: ]|ED:)'
  else echo "FAILED incomplete BD-J control, exit $(rg_exit "$log")"; fi
}
havi_rejection() {
  [ "$(rg_exit "$1")" = 1 ] && [ "$(rg_san "$1")" = 0 ] && [ "$(grep -ac '^FAIL' "$1")" = 9 ] &&
    grep -aFxq 'HAVI-BEST 11 checks, 9 failed' "$1"
}
stage_havi() {
  local L v the on n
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
  L=$RG_W/logs/s3d.log
  rg_log "$L" timeout 600 $RG_PY "$HERE/s3d_test.py" "$B/all.build/classes" "$B/all/src/libbluray/bdj" "$B/s3d" "$K" "$JRE" "$CP"
  v=$(rg_pass "$L" '^ALL PASSED: the menus of a 3D disc and 15 negative controls$' '^FAIL')
  rg_item havi.3d "$(rg_say "$v")" "$(rg_rest "$v")"
  # the other way: the patch that scores the preferences, found by its content, left out (it has to fail 9 checks),
  # with the one of the 3D menus, which is written on it
  rg_le_tree "$RG_W/le-list" $P/patches
  the=$(grep -l -F 'a preference is a score, never a refusal' "$RG_W/le-list/$P/patches"/*.patch | head -n 1)
  on=$(grep -l -F 'final class S3DMode' "$RG_W/le-list/$P/patches"/*.patch | xargs -r -n 1 basename | paste -sd'|')
  rg_rm "$RG_W/le-list"
  if [ -z "$the" ]; then rg_item havi.without FAILED "no patch of $P scores the HAVi preferences"; return 1; fi
  the=$(basename "$the")
  L=$RG_W/logs/tree-without.log
  if ! rg_log "$L" jartree "$B/without" "^($(printf '%s' "$the${on:+|$on}" | sed 's/[.]/[.]/g'))\$"; then
    rg_item havi.without FAILED "no jar without $the: $(rg_last "$L")"; return 1
  fi
  L=$RG_W/logs/havi-without.log
  havi_run "$B/without" "$L" > "$RG_W/logs/havi-without.build.log" 2>&1
  n=$(grep -a -c '^FAIL' "$L")
  havi_rejection "$L" && rg_item havi.without PASSED "without $the the test fails, as it must: $n checks" ||
    rg_item havi.without FAILED "without $the: $n failed checks, not 9"
  rg_rm "$B"
  rg_rm "$JRE"
}

# pip_run <tree> <log>: PipTest against the jar of <tree>
pip_run() {
  local jar C
  jar=$(ls "$1.build"/libbluray-j2se-*.jar | head -n 1)
  C=$1.classes
  rg_fresh "$C"
  "$K/bin/javac" -nowarn -source 8 -target 8 -Xlint:-options -bootclasspath "$CP" -cp "$jar" -d "$C" \
    "$HERE/PipTest.java" || return 1
  gcc -shared -fPIC -O1 -Wall -Wextra -Werror -I "$K/include" -I "$K/include/linux" "$HERE/pip_natives.c" \
    -o "$C/pip_natives.so" || return 1
  rg_log "$2" timeout 120 "$JRE/bin/java" -Djava.awt.headless=true -cp "$C:$jar" \
    org.videolan.media.content.playlist.PipTest "$C/pip_natives.so"
}
stage_pip() {
  local L v skip n
  L=$RG_W/logs/pip-tree.log
  if ! rg_log "$L" jartree "$B/pip" '^$'; then rg_item pip FAILED "no jar with the patches: $(rg_last "$L")"; return 1; fi
  grep -a '^PKGTREE' "$L"
  L=$RG_W/logs/pip.log
  if pip_run "$B/pip" "$L" > "$RG_W/logs/pip.build.log" 2>&1; then
    v=$(rg_pass "$L" '^ALL PASSED$' '^FAIL')
    rg_item pip "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -m1 '^PIP ' "$L")"
  else
    rg_item pip FAILED "$(grep -a -m1 -E 'error|^FAIL' "$RG_W/logs/pip.build.log" "$L" 2> /dev/null | cut -c1-180)"
  fi
  # the other way: without the patches that write the size and the switch, and that tell the player, and those on them
  rg_le_tree "$RG_W/le-list" $P/patches
  skip=$(grep -l -E 'the size of the secondary video: 0xf|native void setPiPClipN|native void controlPiPN|BLURAY_PIP_PG_TEXTST_STREAM' "$RG_W/le-list/$P/patches"/*.patch |
    xargs -r -n 1 basename | sed 's/[.]/[.]/g' | paste -sd'|')
  rg_rm "$RG_W/le-list"
  if [ -z "$skip" ]; then rg_item pip.without FAILED "no patch of $P is of the picture-in-picture"; return 1; fi
  L=$RG_W/logs/pip-tree-without.log
  if ! rg_log "$L" jartree "$B/pip-without" "^($skip)\$"; then
    rg_item pip.without FAILED "no jar without $skip: $(rg_last "$L")"; return 1
  fi
  L=$RG_W/logs/pip-without.log
  pip_run "$B/pip-without" "$L" > "$RG_W/logs/pip-without.build.log" 2>&1
  n=$(grep -a -c '^FAIL' "$L")
  [ "$(rg_exit "$L")" = 1 ] && [ "$n" -gt 15 ] && grep -aEq "^PIP [0-9]+ checks, $n failed\$" "$L" &&
    rg_item pip.without PASSED "without the patches the test fails, as it must: $n checks" ||
    rg_item pip.without FAILED "without the patches: $n failed checks, exit $(rg_exit "$L")"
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
    v=$(rg_pass "$L" '^ALL PASSED: [1-9][0-9]* of [1-9][0-9]*$' '^FAIL')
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
      v=$(bdj_rejection "$L" "$want" 26)
      rg_item imagecache.mut.$name "$(rg_say "$v")" "$(rg_rest "$v")"
    fi
    rg_rm "$M"
  done < "$RG_W/logs/imagecache-mutants.txt"
  rg_rm "$IC"
}

# BD-Live's table of the addresses that are not the Internet, in its three places: the rule of bdlive_net.c (C side,
# built for the host with the sanitizers), org.videolan.NetAddress of the jar, and the IPAddressDeny= of
# hades-bdj-net@.service; and the addresses that hades-bdj-netwall sends to, one in each range and one of the Internet
BN_CF="-std=gnu99 -O2 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -Wextra -Werror"
# bn_run <folder with bdlive_net.c and bdlive_net.h> <unit> <classes before the jar's, or ""> <prefix>: both sides
# built and run, then bdlivenet_check.py
bn_run() {
  local S=$1 U=$2 X=$3 o=$4 jar addrs
  jar=$(ls "$BN.build"/libbluray-j2se-*.jar | head -n 1)
  # shellcheck disable=SC2086
  gcc $BN_CF -I "$S" -I "$BN/src" "$HERE/bdlivenet_test.c" "$S/bdlive_net.c" -o "$o.c.bin" > "$o.c.build.log" 2>&1 ||
    { echo "the C side was not built: $(grep -a -m1 -E 'error|warning' "$o.c.build.log" | cut -c1-160)"; return 1; }
  timeout 600 "$o.c.bin" > "$o.c.log" 2>&1
  addrs=$(sed -n 's/^C-\(PROBE [0-9]*\|INTERNET\) \([0-9.]*\) .*/\2/p' "$o.c.log")
  # shellcheck disable=SC2086
  timeout 600 "$JRE/bin/java" -cp "${X:+$X:}$BN.classes:$jar" BdliveNetSweep $addrs > "$o.j.log" 2>&1
  $RG_PY "$HERE/bdlivenet_check.py" "$o.c.log" "$o.j.log" "$U"
}
stage_bdlivenet() {
  local BN=$B/net L v jar unit name target want M f
  L=$RG_W/logs/bdlivenet-tree.log
  if ! rg_log "$L" jartree "$BN" '^$'; then rg_item bdlivenet FAILED "no jar with the patches: $(rg_last "$L")"; return 1; fi
  grep -a '^PKGTREE' "$L"
  jar=$(ls "$BN.build"/libbluray-j2se-*.jar | head -n 1)
  rg_le_tree "$BN.unit" packages/mediacenter/hades-bdj/system.d
  unit=$BN.unit/packages/mediacenter/hades-bdj/system.d/hades-bdj-net@.service
  [ -f "$unit" ] || { rg_item bdlivenet FAILED "no hades-bdj-net@.service at $REGRESS_LE_REF"; return 1; }
  rg_fresh "$BN.classes" "$BN.out"
  if ! "$K/bin/javac" -nowarn -source 8 -target 8 -Xlint:-options -bootclasspath "$CP" -cp "$jar" -d "$BN.classes" \
      "$HERE/BdliveNetSweep.java" > "$RG_W/logs/bdlivenet.javac.log" 2>&1; then
    rg_item bdlivenet FAILED "BdliveNetSweep.java: $(grep -a -m1 error "$RG_W/logs/bdlivenet.javac.log" | cut -c1-160)"
    return 1
  fi
  L=$RG_W/logs/bdlivenet.log
  rg_log "$L" bn_run "$BN/src/libbluray/bdj" "$unit" "" "$BN.out/all"
  cp "$BN.out/all.c.log" "$RG_W/logs/bdlivenet-c.log"
  cp "$BN.out/all.j.log" "$RG_W/logs/bdlivenet-java.log"
  v=$(rg_pass "$L" '^ALL PASSED: [1-9][0-9]* of [1-9][0-9]*$')
  rg_item bdlivenet "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -m1 '^ok the probes' "$L" | cut -c4-)"
  # the mutants, each a place of the table changed in a copy
  $RG_PY "$HERE/bdlivenet_mutants.py" list > "$RG_W/logs/bdlivenet-mutants.txt" || {
    rg_item bdlivenet.mutants FAILED "bdlivenet_mutants.py list failed"; return 1; }
  while read -r name target want; do
    M=$BN.mut/$name
    rg_fresh "$M"
    cp "$BN/src/libbluray/bdj/bdlive_net.c" "$BN/src/libbluray/bdj/bdlive_net.h" "$unit" "$M/"
    case $target in
      unit) f=$M/hades-bdj-net@.service ;;
      c) f=$M/bdlive_net.c ;;
      h) f=$M/bdlive_net.h ;;
      java) cp "$BN/src/libbluray/bdj/java/org/videolan/NetAddress.java" "$M/"; f=$M/NetAddress.java ;;
      *) rg_item bdlivenet.mut.$name FAILED "no place $target"; continue ;;
    esac
    L=$RG_W/logs/bdlivenet-mut-$name.log
    if ! $RG_PY "$HERE/bdlivenet_mutants.py" apply "$name" "$f" > "$M.apply.log" 2>&1; then
      rg_item bdlivenet.mut.$name FAILED "the mutant no longer applies: $(tail -n 1 "$M.apply.log" | cut -c1-160)"
    elif [ "$target" = java ] && ! "$K/bin/javac" -nowarn -source 8 -target 8 -Xlint:-options -bootclasspath "$CP" \
        -cp "$jar" -d "$M/classes" "$f" > "$M.javac.log" 2>&1; then
      rg_item bdlivenet.mut.$name FAILED "NetAddress.java of the mutant not built: $(grep -a -m1 error "$M.javac.log" | cut -c1-160)"
    else
      rg_log "$L" bn_run "$M" "$M/hades-bdj-net@.service" "$([ "$target" = java ] && echo "$M/classes")" "$M/run"
      v=$(bdj_rejection "$L" "$want" 39 "$name")
      rg_item bdlivenet.mut.$name "$(rg_say "$v")" "$(rg_rest "$v")"
    fi
    rg_rm "$M" "$M.apply.log" "$M.javac.log"
  done < "$RG_W/logs/bdlivenet-mutants.txt"
  rg_rm "$BN" "$BN.build" "$BN.sources" "$BN.javac.log" "$BN.classes" "$BN.out" "$BN.mut" "$BN.unit" "$JRE"
}

# padding <m2ts_filter.c> <tree> <log>: padding_test against that filter
padding() {
  gcc -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -I "$2/src" \
    -I "$2/src/libbluray/decoders" "$HERE/padding_test.c" "$1" -o "$2/padding" > "$3.build" 2>&1 || return 1
  rg_log "$3" timeout 60 "$2/padding"
  return 0
}

# clipname <disc.c> <tree> <log>: clipname_test with disc_open_stream() of that file
clipname() {
  sed -n '/^\/\* An AACS 2.1 clip is/,/^BD_FILE_H \*disc_open_path_dec/p' "$1" | sed '$d' > "$2/clipname.inc"
  gcc -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -I "$2" \
    "$HERE/clipname_test.c" -o "$2/clipname" > "$3.build" 2>&1 || return 1
  rg_log "$3" timeout 60 "$2/clipname"
  return 0
}

# pgforced <bluray.c> <tree> <log>: pgforced_test with what selects the streams of a play item in that file
pgforced() {
  sed -n '/^static void _update_stream_psr_by_lang(/,/^static void _update_playlist_psrs(/p' "$1" | sed '$d' \
    > "$2/pgforced.inc"
  gcc -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -I "$2" \
    "$HERE/pgforced_test.c" -o "$2/pgforced" > "$3.build" 2>&1 || return 1
  rg_log "$3" timeout 60 "$2/pgforced"
  return 0
}

stage_marks() {
  local D=$B/marks L=$RG_W/logs/marks-tree.log v
  if ! rg_log "$L" pkgtree "$P" "$D" '^$'; then
    rg_item marks FAILED "no patched reader: $(rg_last "$L")"
    return 1
  fi
  grep -a '^PKGTREE' "$L"
  L=$RG_W/logs/marks.log
  rg_log "$L" timeout 180 $RG_PY "$HERE/marks_test.py" "$D/src/libbluray" "$D"
  v=$(rg_pass "$L" '^ALL PASSED: menu, a player ahead, a jump near the end, a stop and 14 negative controls$')
  rg_item marks "$(rg_say "$v")" "$(rg_rest "$v")"
  L=$RG_W/logs/locator.log
  if [ -n "$K" ] && [ -x "$K/bin/java" ] && [ -x "$K/bin/javac" ]; then
    rg_log "$L" timeout 165 $RG_PY "$HERE/locator_test.py" "$D/src/libbluray/bdj/java" "$D" "$K"
    v=$(rg_pass "$L" '^ALL PASSED: 54 locator checks and 2 negative controls$')
    rg_item locator "$(rg_say "$v")" "$(rg_rest "$v")"
  else
    rg_item locator FAILED "no build JDK for the playlist locator test"
  fi
  L=$RG_W/logs/callbacks.log
  if [ -n "$K" ] && [ -x "$K/bin/java" ] && [ -x "$K/bin/javac" ]; then
    rg_log "$L" timeout 400 $RG_PY "$HERE/callbacks_test.py" "$D/src/libbluray/bdj/java" "$D/callbacks" "$K" "$CP"
    v=$(rg_pass "$L" '^ALL PASSED: the end of callbacks and 7 negative controls$')
    rg_item callbacks "$(rg_say "$v")" "$(rg_rest "$v")"
  else
    rg_item callbacks FAILED "no build JDK for the test of the callbacks"
  fi
  L=$RG_W/logs/padding.log
  if padding "$D/src/libbluray/decoders/m2ts_filter.c" "$D" "$L"; then
    v=$(rg_pass "$L" '^PADDING PASSED: 593 checks, 0 failed$')
    rg_item padding "$(rg_say "$v")" "$(rg_rest "$v")"
  else
    rg_item padding FAILED "not built: $(grep -a -m1 error "$L.build" | cut -c1-160)"
  fi
  # the other way: the flags left as they were, or the bits of scrambling and of an adaptation field
  local what edit bad
  while IFS='|' read -r what bad edit; do
    L=$RG_W/logs/padding-$what.log
    sed "$edit" "$D/src/libbluray/decoders/m2ts_filter.c" > "$D/$what.c"
    if ! cmp -s "$D/$what.c" "$D/src/libbluray/decoders/m2ts_filter.c" && padding "$D/$what.c" "$D" "$L" &&
      [ "$(rg_exit "$L")" = 1 ] && grep -aq "^PADDING FAILED: 593 checks, $bad failed\$" "$L"; then
      rg_item "padding.$what" PASSED "with the $what left the test fails, as it must"
    else
      rg_item "padding.$what" FAILED "with the $what left: $(rg_last "$L")"
    fi
  done << 'EDITS'
flags|479|s/^    p\[4 + 1\] = 0x1f;$/    p[4 + 1] = p[4 + 1] \| 0x1f;/
bits|469|/^    p\[4 + 3\] = /d
EDITS
  L=$RG_W/logs/clipname.log
  if clipname "$D/src/libbluray/disc/disc.c" "$D" "$L"; then
    v=$(rg_pass "$L" '^CLIPNAME PASSED: 30 checks, 0 failed$')
    rg_item clipname "$(rg_say "$v")" "$(rg_rest "$v")"
  else
    rg_item clipname FAILED "not built: $(grep -a -m1 error "$L.build" | cut -c1-160)"
  fi
  while IFS='|' read -r what bad edit; do
    L=$RG_W/logs/clipname-$what.log
    sed "$edit" "$D/src/libbluray/disc/disc.c" > "$D/$what.c"
    if ! cmp -s "$D/$what.c" "$D/src/libbluray/disc/disc.c" && clipname "$D/$what.c" "$D" "$L" &&
      [ "$(rg_exit "$L")" = 1 ] && grep -aq "^CLIPNAME FAILED: 30 checks, $bad failed\$" "$L"; then
      rg_item "clipname.$what" PASSED "the test fails, as it must"
    else
      rg_item "clipname.$what" FAILED "$(rg_last "$L")"
    fi
  done << 'EDITS'
only-its-name|4|s|^        fp = _open_fmts_as_m2ts(disc, file);$|        fp = 0 ? _open_fmts_as_m2ts(disc, file) : NULL;|
any-name|4|s/ || strcmp(file + 5, ".fmts")//
the-other-first|15|s/^    BD_FILE_H \*fp = disc_open_file(disc, "BDMV" DIR_SEP "STREAM", file);$/    BD_FILE_H *fp = _open_fmts_as_m2ts(disc, file);/
EDITS
  L=$RG_W/logs/pgforced.log
  if pgforced "$D/src/libbluray/bluray.c" "$D" "$L"; then
    v=$(rg_pass "$L" '^PGFORCED PASSED: 19 checks, 0 failed$')
    rg_item pgforced "$(rg_say "$v")" "$(rg_rest "$v")"
  else
    rg_item pgforced FAILED "not built: $(grep -a -m1 error "$L.build" | cut -c1-160)"
  fi
  while IFS='|' read -r what bad edit; do
    L=$RG_W/logs/pgforced-$what.log
    sed "$edit" "$D/src/libbluray/bluray.c" > "$D/$what.c"
    if ! cmp -s "$D/$what.c" "$D/src/libbluray/bluray.c" && pgforced "$D/$what.c" "$D" "$L" &&
      [ "$(rg_exit "$L")" = 1 ] && grep -aq "^PGFORCED FAILED: 19 checks, $bad failed\$" "$L"; then
      rg_item "pgforced.$what" PASSED "the test fails, as it must"
    else
      rg_item "pgforced.$what" FAILED "$(rg_last "$L")"
    fi
  done << 'EDITS'
shown|5|s/^    _update_stream_psr_by_lang(regs, PSR_PG_AND_SUB_LANG, PSR_PG_STREAM, 0,$/    _update_stream_psr_by_lang(regs, PSR_PG_AND_SUB_LANG, PSR_PG_STREAM, 0x80000000,/
not-by-audio|4|s/^            if (audio_lang == str_to_uint32((const char \*)streams\[ii\].lang, 3)) {$/            if (0 \&\& audio_lang == 0) {/
unknown-too|3|s/^    if (audio_lang && audio_lang != str_to_uint32("und", 3)) {$/    if (1) {/
always|2|s/^            if (bd->pg_forced_only) {$/            if (1) {/
EDITS
  rg_rm "$D"
}

stage_menutiming() {
  local D=$B/menutiming L=$RG_W/logs/menutiming-tree.log v
  if ! rg_log "$L" pkgtree "$P" "$D/bluray" '^$' || ! rg_log "$L" pkgtree packages/multimedia/libudfread "$D/udf" '^$'; then
    rg_item menutiming FAILED "no patched reader: $(rg_last "$L")"
    return 1
  fi
  L=$RG_W/logs/menutiming.log
  rg_log "$L" timeout 900 $RG_PY "$HERE/menutiming_test.py" "$D/bluray" "$D/udf" "$D/work"
  v=$(rg_pass "$L" '^ALL PASSED: menu timing and [1-9][0-9]* negative controls$' '^(FAIL|WRONG)')
  rg_item menutiming "$(rg_say "$v")" "$(rg_rest "$v")"
  rg_rm "$D"
}

stage_joins() {
  local D=$B/joins L=$RG_W/logs/joins-tree.log v
  if ! rg_log "$L" pkgtree "$P" "$D/bluray" '^$' || ! rg_log "$L" pkgtree packages/multimedia/libudfread "$D/udf" '^$'; then
    rg_item joins FAILED "no patched reader: $(rg_last "$L")"
    return 1
  fi
  L=$RG_W/logs/joins.log
  rg_log "$L" timeout 600 $RG_PY "$HERE/joins_test.py" "$D/bluray" "$D/udf" "$D/work"
  v=$(rg_pass "$L" '^ALL PASSED: joins and [1-9][0-9]* negative controls$' '^(FAIL|WRONG)')
  rg_item joins "$(rg_say "$v")" "$(rg_rest "$v")"
  rg_rm "$D"
}

rg_main "havi pip imagecache bdlivenet marks menutiming joins" "$@"
