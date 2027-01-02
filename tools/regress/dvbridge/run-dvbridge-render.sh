#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# run-dvbridge-render.sh: what Kodi's Dolby Vision bridge (tools/dvbridge) draws, byte for byte, on a software
# OpenGL ES (zink on lavapipe), with the libplacebo and the FFmpeg of the LibreELEC recipes: the fidelity bench in
# its configurations against the reference sums, the measured test with the CCM 001 reader, the render test with
# its checks and the mutations it must catch, the step-down of a scaled picture, the gamut table, the GUI step, the
# geometry of a view, the composed planes in 16 bits, the composer with a base layer in BT.1886, HDR mapped to SDR in
# BT.2020 and DCI-P3, the step-down levels of Dolby Vision rebuilt as HDR10 and SDR, the 3D LUT of a display (in the
# bridge, and in the video shaders of Kodi's own renderer: stage lutsdr), the picture by hand: the colour, the fine
# adjustment of a display, its greys, a .clf and the curve of the mapping (stage hand), the colour that a
# colour meter reads, which goes out as a film does (stage meter), a 3D picture drawn a view at a time (stage
# stereo3d) and the refreshes that show it again, which draw each view once a picture (stage stereo3drepeat), an
# 8-bit HLG picture sent as Dolby Vision the same bytes as the same picture in 10 bits (stage hlg8), a picture drawn
# again with the GUI over it, which takes what its frame before made of it (stage reuse), HDR over the tunnel packed as
# it is drawn (stage tunnelpack), the trim block taken for a
# display, what its codes mean, the pass against a licensed decoder's tables and its GLSL (stage trims), the curve
# that Low-Latency takes from its setting (stage llcurve), the defaults of the mappings of Dolby Vision decided by
# measurement and the choices around them (stage dvdefaults), the response of Dolby Vision mapped to SDR to the
# scene's minimum (stage l1min), its curve that keeps the shadows, of an SDR display of 100 cd/m2 (stage sdrshadows), a
# level 1 that contradicts itself (stage l1order), how far the spline takes a bright
# scene (stage scenebright),
# the clip trim of level 8 in the mapping to a display (stage cliptrim), the HDR10
# metadata told of Dolby Vision for each kind of level 6 block (stage
# l6static), where brighter than mastered starts and how much of its rise it gives where Hades maps Dolby Vision to the
# display (stage expandshape), what the luma hook of an upscaler's shader sees in a
# picture of Dolby Vision and the upscalers with Dolby Vision rebuilt as HDR10 or SDR (stage upscaledv), the upscalers
# with Dolby Vision that goes out natively, in the source transport (stage upscalesrc), the upscaler ACNet f8b8 read
# strictly as text and drawn against its reference (stage acnet), what the bridge says of an
# HDR10+ scene that the display holds (stage hdr10plusfits), neutral grey out of every way that the player makes the
# output picture (stage greyramp), Low-Latency as the plain RGB that a display converter takes (stage llrgb), the black lifted in the pixels of standard output (stage blacklift), what SDR and HLG
# have above white and below black with an upscaler (stage headroom), brighter than
# mastered in standard output, its pixels and its level 1 block (stage brighter), HDR10 mapped scene by scene and the
# trades a viewer can ask for (stage dtm), the picture drawn aside for Kodi's video analyser (stage scopeaside), a look
# at the picture of a frame that goes out natively, composed or drawn aside (stage preview), how many passes draw a
# frame of Dolby Vision, and that those left out change no byte (stage passes), a picture for output as HDR10 or SDR
# drawn at once into the window (stage atonce), the mapping to a display against the same mapping in double precision
# (stage tonelight), Dolby Vision at 1920x1080 for an output that has no 3840x2160 (stage raster1080), a GPU that
# refuses a pass of the renderer (stage refused), and a picture shown at half its size, halved as it is read, against the
# same picture in double precision (stage halving).
# Host test only.
#
# usage: run-dvbridge-render.sh all | verdict [<log>] | <stage>...
# Inputs (inputs-dvbridge-render.tsv, by SHA256): the FEL stream the pictures are taken from, an HDR10 stream, the
# profile 5 and PQ/HLG charts, an SDR clip of H.264. The pictures of the fidelity bench are decoded again from the
# stream by ref_dump (src/ref_dump.c) and checked against ref/render/fidelity-data.sha256 before anything draws them.
# Stage trims reads one more, private: the tables of a licensed decoder (inputs-dvbridge-trims.tsv).
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../lib/regress.sh"
. "$HERE/lib-dvbridge-render.sh"
rg_init dvbridge-render
SRC=$HERE/src
TS=$HERE/tests/render
REF=$HERE/ref/render
LIST=$HERE/inputs-dvbridge-render.tsv
IN=$RG_W/in
BIN=$RG_W/bin
DATA=$RG_W/data
export LP_NUM_THREADS=${LP_NUM_THREADS:-4}
# the pictures of the stream that the fidelity bench draws
PICS="3 27 51 240 480 720 960 1200 1440 1680 1920 2160 2400 2640"
STAGES="build data fid measured rt r56 rscale gamut sdrgamut convstep gui geom r8 p82 fidx mmr hdr10area startsignal padding wextra p84 hostpol ipt p5gui sent p84gpu lut3d lutsdr hand meter stereo3d stereo3drepeat hlg8 reuse tunnelpack llnits darkbars llcurve dvdefaults l1min sdrshadows l1order scenebright cliptrim l6static expandshape upscaledv upscalesrc acnet hdr10plusfits greyramp llrgb llhdr10plus trims p5cover guifold guisource blacklift headroom brighter dtm scopeaside preview passes atonce plainchroma plainstep tonelight raster1080 inshape refused halving"

# --------------------------------------------------------------------------------------------------- helpers
lp() { rg_lp_shared; }
ff() { rg_ff_bridge; }
gpu() { env $RG_GPU_ENV "$@"; }
# bin <name>: a binary of the stage build, or status 1
bin() { [ -x "$BIN/$1" ] && echo "$BIN/$1"; }
# fid_run <binary> <out folder> <tag> <log> <env...> -- <pictures>: fidbench into <out folder>, then the SHA256 of
# every file it wrote (the info.txt without its line of samples not on a whole code, which counts floats) into
# <log>.sums, and the outputs deleted
fid_run() {
  local b=$1 O=$2 tag=$3 L=$4 f
  shift 4
  local envs=()
  while [ $# -gt 0 ] && [ "$1" != -- ]; do envs+=("$1"); shift; done
  shift
  rg_fresh "$O"
  rg_log "$L" gpu "${envs[@]}" nice -n 19 timeout 3000 "$b" "$DATA" "$O" "$tag" "$@"
  for f in "$O"/*info.txt; do [ -e "$f" ] && sed -i '/samples not on a whole code/d' "$f"; done
  ( cd "$O" && sha256sum * 2> /dev/null ) > "$L.sums"
  rg_rm "$O"
}
# same <file> <reference>: "the same as <ref> (N lines)" (status 0), or what differs (status 1)
same() {
  if [ ! -s "$2" ]; then echo "no reference $2"; return 1; fi
  if [ ! -s "$1" ]; then echo "nothing to compare (empty $(basename "$1"))"; return 1; fi
  if cmp -s "$1" "$2"; then echo "the same as ref/render/$(basename "$2") ($(wc -l < "$1") lines)"; return 0; fi
  echo "DIFFERS from ref/render/$(basename "$2"): $(diff "$2" "$1" | grep -c '^>') of $(wc -l < "$1") lines"
  return 1
}
# kodi_copy <dest>: a copy of the tree under test's tools/dvbridge in <dest>/tools/dvbridge (for a mutant)
kodi_copy() {
  local K
  K=$(rg_kodi) || return 1
  rg_fresh "$1/tools"
  cp -a "$K/tools/dvbridge" "$1/tools/"
}
# mutant <name> <python edit file> <file under tools/dvbridge>: a copy of the bridge with that exact edit, in
# $RG_W/mut/<name> (status 3 when the edit does not apply any more: the mutant must be brought up to date)
# turn: waits until fewer than $REGRESS_EACH (2 without it) of what this shell has in the background are running
turn() { while [ "$(jobs -rp | wc -l)" -ge "${REGRESS_EACH:-2}" ]; do wait -n; done; }
mutant() {
  kodi_copy "$RG_W/mut/$1" || return 1
  rg_edit "$RG_W/mut/$1/tools/dvbridge/$3" "$2" > "$RG_W/mut/$1.edit.log" 2>&1 || return 3
}

# --------------------------------------------------------------------------------------------------- stages
stage_build() {
  local L K F b bad=0 built=""
  L=$(lp) || rg_fail "libplacebo"
  F=$(ff) || rg_fail "FFmpeg"
  K=$(rg_kodi) || rg_fail "Kodi tree"
  mkdir -p "$BIN"
  echo "libplacebo: $(tail -n 1 "$RG_SHARED/lp.log")"
  echo "FFmpeg: $(tail -n 1 "$RG_SHARED/ff-bridge.log")"
  echo "Kodi: $(rg_kodi_commit) (tools/dvbridge)"
  # ref_dump: the decoder threads lowered to 8 for a shared machine (the pictures do not depend on it)
  sed 's/thread_count = 16;/thread_count = 8;/' "$SRC/ref_dump.c" > "$BIN/ref_dump.c"
  if CPATH=$(rg_vastub) gcc -std=gnu11 -O2 -g -Wall -Wno-unused-function -I"$F/include" -I"$K/tools/dvbridge" \
       -o "$BIN/ref_dump" "$BIN/ref_dump.c" -L"$F/lib" -lavformat -lavcodec -lavutil -lm -latomic -pthread -ldl \
       > "$BIN/ref_dump.build.log" 2>&1; then built="$built ref_dump"; else cat "$BIN/ref_dump.build.log"; bad=$((bad + 1)); fi
  for b in "fidbench $SRC/fidbench.c $SRC" "measured $SRC/measured_oracle.c $SRC" "render_test $TS/render_test.c -"; do
    set -- $b
    if rg_bridge "$K" "$L" "$F" "$2" "$BIN/$1" "$([ "$3" = - ] || echo "$3")"; then
      built="$built $1"
      grep -q -i 'warning' "$BIN/$1.build.log" && { echo "warnings building $1:"; grep -i -A3 'warning' "$BIN/$1.build.log" | head -n 20; }
    else
      tail -n 20 "$BIN/$1.build.log"; bad=$((bad + 1))
    fi
  done
  rg_item build "$([ $bad = 0 ] && echo PASSED || echo FAILED)" "built:$built; $bad failed"
}

stage_data() {
  local out n bad
  rg_inputs "$LIST" "$IN" || rg_fail "inputs"
  [ -x "$BIN/ref_dump" ] || { rg_item data FAILED "no ref_dump (stage build)"; return 1; }
  rg_fresh "$DATA"
  rg_log "$RG_W/logs/ref_dump.log" nice -n 19 "$BIN/ref_dump" "$IN/bl_el.mkv" "$DATA" $PICS
  out=$( cd "$DATA" && sha256sum -c "$REF/fidelity-data.sha256" 2>&1 )
  n=$(echo "$out" | grep -c ': OK$'); bad=$(echo "$out" | grep -c -v ': OK$')
  echo "$out" | grep -v ': OK$' | head -n 5
  if [ "$(rg_exit "$RG_W/logs/ref_dump.log")" = 0 ] && [ "$bad" = 0 ] && [ "$n" = 112 ]; then
    rg_item data PASSED "the 14 pictures decoded and paired again from the FEL stream: the 112 files (layers, meta.txt, meta.bin) as ref/render/fidelity-data.sha256"
  else
    rg_item data FAILED "ref_dump exit $(rg_exit "$RG_W/logs/ref_dump.log"), $n files as the reference, $bad not: $(rg_last "$RG_W/logs/ref_dump.log")"
  fi
}

# the configurations of the fidelity bench: tag and settings (FB_*), as Kodi's switches set them
FID_CFGS="src0:FB_SOURCE=1,FB_STEP=0 src1:FB_SOURCE=1,FB_STEP=1 src2:FB_SOURCE=1,FB_STEP=2 cnv0:FB_SOURCE=0 gui:FB_SOURCE=1,FB_GUI=1 resh:FB_CCM=0"
stage_fid() {
  local f c tag envs L v
  f=$(bin fidbench) || { rg_item fid FAILED "no fidbench (stage build)"; return 1; }
  [ -f "$DATA/p3/meta.bin" ] || { rg_item fid FAILED "no pictures (stage data)"; return 1; }
  for c in $FID_CFGS; do
    tag=${c%%:*}; envs=${c#*:}; L=$RG_W/logs/fid-$tag
    # shellcheck disable=SC2086
    fid_run "$f" "$RG_W/tmp/fid-$tag" "$tag" "$L.log" ${envs//,/ } -- $PICS
    v=$(same "$L.log.sums" "$REF/f-$tag.sums")
    if grep -q '^FIDBENCH-OK: 14 of 14 pictures drawn, 0 failures' "$L.log" && [ "$(rg_exit "$L.log")" = 0 ] && cmp -s "$L.log.sums" "$REF/f-$tag.sums"; then
      rg_item fid-$tag PASSED "FIDBENCH-OK 14 of 14 (${envs//,/ }); $(wc -l < "$L.log.sums") files, $v"
    else
      rg_item fid-$tag FAILED "$(grep -a -E '^(FIDBENCH|FAIL)' "$L.log" | head -n 2 | tr '\n' ' ' | cut -c1-160); exit $(rg_exit "$L.log"); files: $v"
    fi
  done
}

stage_measured() {
  local m L s ap orc
  m=$(bin measured) || { rg_item measured-oracle FAILED "no measured test (stage build)"; return 1; }
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  L=$RG_W/logs/measured.log
  rg_log "$L" gpu nice -n 19 timeout 1800 "$m" "$IN/hdr10_240.mkv" 12 20
  grep -a -E '^picture [0-9]+: ' "$L" > "$RG_W/logs/m.draw"
  s=$(same "$RG_W/logs/m.draw" "$REF/m.draw"); ap=$(grep -a -c '^ALL PASSED' "$L"); orc=$(grep -a -c 'reads as ETSI' "$L")
  if [ "$ap" -ge 1 ] && [ "$orc" -ge 1 ] && cmp -s "$RG_W/logs/m.draw" "$REF/m.draw"; then
    rg_item measured-oracle PASSED "ALL PASSED, the CCM 001 reader's line $orc time(s), drawings $s"
  else
    rg_item measured-oracle FAILED "$(grep -a -E '^(ALL PASSED|FAILED|FAIL)' "$L" | head -n 3 | tr '\n' ' ' | cut -c1-200); reader lines $orc; drawings $s"
  fi
}

# rt_lines <log> <lines>: the drawing lines of a render test run that do not depend on the run (no times, no checks)
rt_lines() { grep -a -E '^picture' "$1" | grep -a -v -E ': R2 |R1[35]|EARLY|early hook|plain float' > "$2"; }
stage_rt() {
  local rt L v r2 r13 r15 rc ref c n
  rt=$(bin render_test) || { rg_item rt FAILED "no render test (stage build)"; return 1; }
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  for v in "ccm:X=1" "resh:DV_CCM=0"; do
    c=${v%%:*}; L=$RG_W/logs/rt-$c.log; ref=$REF/rt-$c.lines
    rg_log "$L" gpu "${v#*:}" nice -n 19 timeout 2400 "$rt" "$IN/bl_el.mkv" 3 24 6
    rt_lines "$L" "$RG_W/logs/rt-$c.lines"
    r2=$(grep -a -E '^R2:' "$L" | grep -c '248832000 words compared, 0 differ, 0 in a wrong form')
    r13=$(grep -a -E '^R13:' "$L" | grep -c '1 time(s) by the first picture, 0 after two recoveries, 1 after a reset')
    r15=$(grep -a -E '^R15:' "$L" | grep -c '36 composed pictures checked, 0 composed otherwise than asked')
    n=$(same "$RG_W/logs/rt-$c.lines" "$ref")
    if grep -a -q '^ALL PASSED' "$L" && [ "$r2" = 1 ] && [ "$r13" = 1 ] && [ "$r15" = 1 ] && cmp -s "$RG_W/logs/rt-$c.lines" "$ref"; then
      rg_item rt-$c PASSED "ALL PASSED, R2/R13/R15 as expected, drawing lines $n"
    else
      rg_item rt-$c FAILED "$(grep -a -E '^(ALL PASSED|FAILED|FAIL)' "$L" | head -n 3 | tr '\n' ' ' | cut -c1-200); R2 ok $r2, R13 ok $r13, R15 ok $r15; drawing lines $n"
    fi
  done
  # the half raster: every second sample of the layers, a 1920x1080 picture that the renderer scales
  L=$RG_W/logs/rt-half.log
  rg_log "$L" gpu nice -n 19 timeout 2400 "$rt" "$IN/bl_el.mkv" 3 24 6 half
  if grep -a -q '^ALL PASSED' "$L" && grep -a -q '^R2: 30 pictures drawn both ways (0 not), 248832000 words compared, 0 differ, 0 in a wrong form' "$L"; then
    rg_item rt-half PASSED "ALL PASSED; $(grep -a '^R2:' "$L" | cut -c1-110)"
  else
    rg_item rt-half FAILED "$(grep -a -E '^(FAILED|FAIL|R2:)' "$L" | head -n 3 | tr '\n' ' ' | cut -c1-220)"
  fi
  # mutations of the bridge that the render test must catch
  rt_mutant r2-mutation "$TS/mut-r2-truncate.py" dvbridge_render.c X=1
  L=$RG_W/logs/r2-mutation.log; rc=$(cat "$L.rc" 2> /dev/null)
  if [ "$rc" = 3 ]; then rg_item r2-mutation FAILED "the mutant no longer applies to dvbridge_render.c: bring tests/render/mut-r2-truncate.py up to date"
  elif grep -a -q '^FAILED' "$L" && grep -a -E '^R2:' "$L" | grep -q -v ' 0 differ'; then rg_item r2-mutation PASSED "caught: $(grep -a '^R2:' "$L" | cut -c1-120)"
  else rg_item r2-mutation FAILED "not caught: $(grep -a -E '^(ALL PASSED|FAILED|R2:|BUILD)' "$L" | head -n 2 | tr '\n' ' ' | cut -c1-200)"; fi
  rt_mutant r15-mutation "$TS/mut-r15-always-ccm.py" dvbridge_render.c DV_CCM=0
  L=$RG_W/logs/r15-mutation.log; rc=$(cat "$L.rc" 2> /dev/null)
  if [ "$rc" = 3 ]; then rg_item r15-mutation FAILED "the mutant no longer applies to dvbridge_render.c: bring tests/render/mut-r15-always-ccm.py up to date"
  elif grep -a -q '^FAILED' "$L" && grep -a -E '^R15:' "$L" | grep -q -v ', 0 composed otherwise'; then rg_item r15-mutation PASSED "caught: $(grep -a '^R15:' "$L" | cut -c1-110)"
  else rg_item r15-mutation FAILED "not caught: $(grep -a -E '^(ALL PASSED|FAILED|R15:|BUILD)' "$L" | head -n 2 | tr '\n' ' ' | cut -c1-200)"; fi
  # the strict packer is made from the tree's shader: without its line, or with it twice, the test stops (abort)
  for c in none twice; do
    rt_mutant strict-$c "$TS/mut-strict-$c.py" pack_gles300.frag X=1 stdbuf
  done
  v=PASSED; n=""
  for c in none twice; do
    L=$RG_W/logs/strict-$c.log; want=$([ $c = none ] && echo 0 || echo 2)
    if grep -a -q "^FAIL: the pack shader has '            e = clamp(picture_alone(pe), 0.0, 1.0);' $want times, not 1" "$L" && [ "$(rg_exit "$L")" = 134 ]; then
      n="$n $c: stops ($want times, exit 134);"
    else v=FAILED; n="$n $c: exit $(rg_exit "$L"), $(grep -a -m1 -E '^(FAIL|BUILD|ALL)' "$L" | cut -c1-100);"; fi
  done
  rg_item strict-neither $v "the render test's strict packer needs the fallback fetch of pack_gles300.frag exactly once:$n"
}
# rt_mutant <item> <edit file> <file under tools/dvbridge> <env> [stdbuf]: the render test built on a mutant of the
# bridge and run, into logs/<item>.log (and its status of the edit in .rc: 3 when it no longer applies)
rt_mutant() {
  local n=$1 e=$2 f=$3 env=$4 sb=${5:-} L=$RG_W/logs/$1.log K M
  M=$RG_W/mut/$n
  mutant "$n" "$e" "$f"; echo $? > "$L.rc"
  [ "$(cat "$L.rc")" = 0 ] || { echo "== the edit did not apply" > "$L"; cat "$RG_W/mut/$n.edit.log" >> "$L"; return; }
  if ! rg_bridge "$M" "$(lp)" "$(ff)" "$TS/render_test.c" "$M/rt"; then
    { echo "BUILD FAILED"; tail -n 20 "$M/rt.build.log"; } > "$L"; return
  fi
  if [ -n "$sb" ]; then rg_log "$L" gpu "$env" nice -n 19 timeout 600 stdbuf -oL "$M/rt" "$IN/bl_el.mkv" 3 24 6
  else rg_log "$L" gpu "$env" nice -n 19 timeout 2400 "$M/rt" "$IN/bl_el.mkv" 3 24 6; fi
  rg_rm "$M"
}

# --------------------------------------------------------------------------------------------------- libplacebo variants
# lpvar <name> <edit file or -> [<ERE of patches to leave out>]: libplacebo of the recipe changed so, built into
# $RG_W/lp-<name>: echoes its prefix (status 3: the edit no longer applies; else 1 when it does not build)
lpvar() {
  local rc
  rg_libplacebo "$RG_W/lp-$1" "$2" "${3:-^$}" > "$RG_W/logs/lp-$1.log" 2>&1; rc=$?
  [ $rc = 0 ] || { tail -n 5 "$RG_W/logs/lp-$1.log"; return $rc; }
  echo "$RG_W/lp-$1/prefix"
}
# fid_count <sums> <reference>: how many files of a run differ from the reference (by name)
fid_count() { diff "$2" "$1" | grep -c '^>'; }

# R5/R6 (libplacebo-9970, 9971: the rows of the enhancement layer read once, kept in half floats): that they change no
# byte is shown by fid-src0/src1/src2/cnv0/gui, whose references were made before them. Here: what the bench sees
# when they are wrong (two mutants), and the control that tells the half floats from the rest. The rows have two readers,
# libplacebo's horizontal pass and the packing that makes the luma of a native picture: what is added to them is taken
# away in both.
stage_r56() {
  local K R F n e c lp rc v ok=1 detail="" want
  R=$(rg_kodi) || rg_fail "Kodi tree"; F=$(ff) || rg_fail "FFmpeg"
  mutant r56-rows "$TS/mut-rows-4096.py" dvbridge_source.c || { rg_item r56 FAILED "the edit mut-rows-4096.py no longer applies"; return 1; }
  [ -f "$DATA/p3/meta.bin" ] || { rg_item r56 FAILED "no pictures (stage data)"; return 1; }
  for v in "weight:lp-mut-weight.py:56" "4096:lp-mut-4096.py:65" "float4096:lp-rows-float-4096.py:0"; do
    IFS=: read -r n e want <<< "$v"
    K=$R; [ "$n" = weight ] || K=$RG_W/mut/r56-rows
    lp=$(lpvar "r56-$n" "$TS/$e"); rc=$?
    if [ $rc != 0 ]; then
      ok=0; detail="$detail $n: $([ $rc = 3 ] && echo "the edit $e no longer applies" || echo "libplacebo did not build");"; continue
    fi
    if ! rg_bridge "$K" "$lp" "$F" "$SRC/fidbench.c" "$RG_W/bin-r56-$n" "$SRC"; then
      ok=0; detail="$detail $n: fidbench did not build;"; continue
    fi
    fid_run "$RG_W/bin-r56-$n" "$RG_W/tmp/r56-$n" src0 "$RG_W/logs/r56-$n.log" FB_SOURCE=1 FB_STEP=0 -- $PICS
    c=$(fid_count "$RG_W/logs/r56-$n.log.sums" "$REF/f-src0.sums")
    grep -q '^FIDBENCH-OK: 14 of 14' "$RG_W/logs/r56-$n.log" || { ok=0; detail="$detail $n: not drawn ($(rg_last "$RG_W/logs/r56-$n.log"));"; continue; }
    [ "$c" = "$want" ] || ok=0
    detail="$detail $n: $c of $(wc -l < "$RG_W/logs/r56-$n.log.sums") files differ from f-src0.sums ($want expected);"
    rg_rm "$RG_W/bin-r56-$n" "$RG_W/lp-r56-$n"
  done
  rg_rm "$RG_W/mut/r56-rows"
  rg_item r56 "$([ $ok = 1 ] && echo PASSED || echo FAILED)" "libplacebo mutants, fidbench src0:$detail"
}

# the step-down of a picture scaled to the raster (FB_HALF=1: the layers at half size), at every level
stage_rscale() {
  local f O el e ee L eq=0 nc=0 dz=0 fr=0 detail
  f=$(bin fidbench) || { rg_item rscale FAILED "no fidbench (stage build)"; return 1; }
  [ -f "$DATA/p3/meta.bin" ] || { rg_item rscale FAILED "no pictures (stage data)"; return 1; }
  O=$RG_W/rscale; rg_fresh "$O"
  fidh() { # <tag of the sums> <env...>: the 4 pictures at half size; short sums of every output but info.txt
    local tag=$1 x
    shift
    rg_fresh "$O/out"
    rg_log "$O/$tag.log" gpu FB_HALF=1 "$@" nice -n 19 timeout 2400 "$f" "$DATA" "$O/out" h 3 51 960 1440
    ( cd "$O/out" && for x in *; do case $x in *info.txt) continue ;; esac; echo "$(sha256sum < "$x" | cut -c1-16) $x"; done ) > "$O/$tag.sums"
  }
  sameh() { cmp -s "$O/$1.sums" "$O/$2.sums" && [ -s "$O/$1.sums" ]; }
  for el in "el X=1" "noel FB_NOEL=1"; do
    set -- $el; e=$1; ee=$2
    fidh "$e-s0" "$ee" FB_SOURCE=1 FB_STEP=0
    cmp -s "$O/$e-s0.sums" "$REF/rscale-$e-s0.sums" && fr=$((fr + 1))
    for L in 1 2 3; do
      fidh "$e-s$L" "$ee" FB_SOURCE=1 FB_STEP=$L; fidh "$e-c$L" "$ee" FB_SOURCE=0 FB_STEP=$L
      sameh "$e-s$L" "$e-c$L" && eq=$((eq + 1))
    done
    fidh "$e-c0" "$ee" FB_SOURCE=0 FB_STEP=0
    sameh "$e-s0" "$e-c0" || dz=$((dz + 1))
    [ "$e" = noel ] && sameh noel-c1 noel-c0 && nc=1
  done
  rg_rm "$O/out"
  detail="levels 1-3 = the converted transport at that level: $eq of 6; without the layer level 1 = converted level 0: $nc of 1; level 0 as ref/render/rscale-{el,noel}-s0.sums: $fr of 2; level 0 not the converted transport: $dz of 2"
  rg_item rscale "$([ $eq = 6 ] && [ $nc = 1 ] && [ $fr = 2 ] && [ $dz = 2 ] && echo PASSED || echo FAILED)" "$detail"
}

# the gamut table of the mapping to a display (dvbridge_render_set_gamut_table()), gamut_half() of libplacebo-9950,
# and the pictures that the gamut changes leave as they were
stage_gamut() {
  local K L F O m rc v n nm=0 good=1 detail="" a b
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  O=$RG_W/gamut; rg_fresh "$O"
  if $RG_PY "$TS/gamut_queue/queue.py" "$K/tools/dvbridge/dvbridge_render.c" "$O" > "$O/queue.log" 2>&1 &&
     [ "$(tail -n 1 "$O/queue.log")" = "GAMUT QUEUE PASSED" ]; then
    rg_item gamut-queue PASSED "79 checks and six negative controls, including concurrent readers"
  else
    rg_item gamut-queue FAILED "see $O/queue.log"
  fi
  # --- gamut-table: the test made from hdrsdr_test.c; the bridge as it is, with a finer table it cannot make, mutants
  if ! $RG_PY "$TS/gamut_table_mktest.py" "$TS/hdrsdr_test.c" "$O/gamut_table_test.c" > "$O/mktest.log" 2>&1; then
    rg_item gamut-table FAILED "gamut_table_mktest.py no longer applies to hdrsdr_test.c: $(tail -n 1 "$O/mktest.log")"
  else
    gt() { # <name> <edit file or -> <env...>: the test built on that bridge and run, its verdict line
      local n=$1 e=$2 T=$K
      shift 2
      if [ "$e" != - ]; then
        $RG_PY "$TS/gamut-mutants.py" "$n" "$O/e-$n.py" || return 4
        mutant "gamut-$n" "$O/e-$n.py" "$($RG_PY -c 'import runpy, sys; print(runpy.run_path(sys.argv[1])["FILE"])' "$O/e-$n.py")" || { echo "$n: THE MUTANT NO LONGER APPLIES"; return 3; }
        T=$RG_W/mut/gamut-$n
      fi
      rg_bridge "$T" "$L" "$F" "$O/gamut_table_test.c" "$O/gt-$n" || { echo "$n: BUILD FAILED $(tail -n 2 "$O/gt-$n.build.log" | tr '\n' ' ')"; return 4; }
      rg_log "$O/run-$n.log" gpu "$@" nice -n 19 timeout 1200 "$O/gt-$n" "$IN/chart-pq.yuv" 1 pq 4000 0.005 4000 400 p3 "$O/out-$n/$n-"
      echo "$n: exit $(rg_exit "$O/run-$n.log"), $(grep -a -E '^(PASSED|FAILED)' "$O/run-$n.log" | head -n 1)"
      rg_rm "$O/out-$n" "$RG_W/mut/gamut-$n"
    }
    # (at the same time, each with a folder of its own, and read in this order)
    for a in "new - GT_FINE=256,192,512" "fail fail GT_FAIL=1" "m1 m1 GT_FAIL=1" "m2 m2 GT_FAIL=1" "m3 m3 GT_FAIL=1" \
             "m4 m4 GT_FINE=256,192,512" "m0 m0 X=1"; do
      turn
      rg_fresh "$O/out-${a%% *}"
      # shellcheck disable=SC2086
      gt $a > "$O/${a%% *}.line" 2>&1 &
    done
    wait
    for m in new fail m1 m2 m3 m4 m0; do cat "$O/$m.line"; done > "$O/gamut-table.log" 2>&1
    cat "$O/gamut-table.log"
    # each mutant with the number of checks it fails
    nm=0
    for m in m1:5 m2:5 m3:2 m4:2 m0:1; do grep -q "^${m%%:*}: exit [1-9], FAILED: ${m#*:} failed\$" "$O/gamut-table.log" && nm=$((nm + 1)); done
    v=$(grep -a -m1 "^values that differ from the standard table's picture: " "$O/run-new.log" 2> /dev/null | grep -o '[0-9]*$')
    if grep -q '^new: exit 0, PASSED' "$O/gamut-table.log" && grep -q '^fail: exit 0, PASSED' "$O/gamut-table.log" && [ "$nm" = 5 ]; then
      rg_item gamut-table PASSED "the standard and the finer table as reported; a finer table that cannot be made: the standard one in its place, fail-closed; 5 of 5 mutants caught with the checks expected ($(grep -E '^m[0-4]:' "$O/gamut-table.log" | sed 's/: exit [0-9]*, FAILED: / /' | tr '\n' ';')); informative: ${v:-?} values differ from the standard table's picture"
    else
      rg_item gamut-table FAILED "$(grep -E '^(new|fail|m[0-4]):' "$O/gamut-table.log" | cut -c1-60 | tr '\n' ';')"
    fi
  fi
  # --- gamut-half: gamut_half() of libplacebo-9950 against _Float16, and the copy is the function of the source
  { gcc -O2 -std=gnu11 -Wall -Wextra "$TS/half.c" -o "$O/half" -lm && nice -n 19 "$O/half"; echo "exit $?"
    $RG_PY - "$TS/half.c" "$RG_SHARED/lp/src/src/shaders/colorspace.c" <<'PY'
import re, sys
def body(path):
    t = open(path).read()
    m = re.search(r'static uint16_t gamut_half\(float f\)\n\{\n(.*?)\n\}\n', t, re.S)
    return None if not m else [l.split('//')[0].strip() for l in m.group(1).split('\n') if l.split('//')[0].strip()]
a, b = body(sys.argv[1]), body(sys.argv[2])
print("gamut_half of the recipe's libplacebo is the one tested: " + ("yes" if a and a == b else "NO"))
PY
  } > "$O/gamut-half.log" 2>&1
  if grep -q '^HALF-OK' "$O/gamut-half.log" && grep -q 'is the one tested: yes' "$O/gamut-half.log"; then
    rg_item gamut-half PASSED "$(grep '^half:' "$O/gamut-half.log" | cut -c1-140); the function is the patched source's"
  else
    rg_item gamut-half FAILED "$(grep -E '^(half|HALF|gamut_half)' "$O/gamut-half.log" | tr '\n' ' ' | cut -c1-200)"
  fi
  # --- gamut-ident: the pictures of hdrsdr_test, p5sdr_test and the fidelity bench's HDR10 ones (as they are, to
  # SDR, to a projector), and the drawing lines of dvrender_test, against the references; A: libplacebo without
  # 9950 and 9951 (where the GPU filters 16-bit unorm), the same pictures
  cp "$SRC/fidbench.c" "$O/fidbench-mapping.c"
  if ! rg_edit "$O/fidbench-mapping.c" "$TS/fidbench-mapping.py" > "$O/fidmap.log" 2>&1; then
    rg_item gamut-ident FAILED "fidbench-mapping.py no longer applies to src/fidbench.c: $(tail -n 1 "$O/fidmap.log")"; return
  fi
  progs() { # <bin folder> <libplacebo prefix>
    local D=$1 P=$2
    mkdir -p "$D"
    rg_bridge "$K" "$P" "$F" "$TS/hdrsdr_test.c" "$D/hs" && rg_bridge "$K" "$P" "$F" "$TS/p5sdr_test.c" "$D/p5" &&
      rg_bridge "$K" "$P" "$F" "$O/fidbench-mapping.c" "$D/fb" "$SRC" && rg_bridge "$K" "$P" "$F" "$TS/dvrender_test.c" "$D/rt"
  }
  pics() { # <bin folder> <out folder>: every picture; their SHA256 into <out folder>.sha256
    local B=$1 D=$2 n k e
    rg_fresh "$D"
    # (at the same time: each has files of its own)
    for n in chart 51; do turn; rg_log "$D/p5-$n.log" gpu P5SDR_TIMES=1 nice -n 19 "$B/p5" "$IN/p5-$n.meta" "$IN/p5-$n-bl.yuv" 1 "$D/p5-$n-" & done
    turn; rg_log "$D/hs-pq.log" gpu nice -n 19 "$B/hs" "$IN/chart-pq.yuv" 1 pq 4000 0.005 4000 400 p3 "$D/hs-pq-" &
    turn; rg_log "$D/hs-hlg.log" gpu nice -n 19 "$B/hs" "$IN/chart-hlg.yuv" 1 hlg 0 0 0 0 none "$D/hs-hlg-" &
    for k in asis sdr proj; do
      mkdir -p "$D/fb-$k"
      case $k in asis) e="FB_HDR10=1" ;; sdr) e="FB_HDR10=1 FB_SDR=1" ;; proj) e="FB_HDR10=1 FB_PROJ=150" ;; esac
      turn
      # shellcheck disable=SC2086
      rg_log "$D/fb-$k/run.log" gpu $e nice -n 19 "$B/fb" "$DATA" "$D/fb-$k" "$k" 3 1440 &
    done
    wait
    ( cd "$D" && find . -name '*.f32' | sort | xargs sha256sum ) > "$D.sha256"
    echo "$(basename "$D"): $(wc -l < "$D.sha256") pictures; FAIL lines $(cat "$D"/*.log "$D"/fb-*/run.log | grep -c '^FAIL')"
    rg_rm "$D"
  }
  { if progs "$O/bin" "$L"; then
      rg_log "$O/rt.log" gpu nice -n 19 timeout 2400 "$O/bin/rt" "$IN/bl_el.mkv" 3 24 6 &
      pics "$O/bin" "$O/B"
      wait
      same "$O/B.sha256" "$REF/gamut-ident-B.sha256"
      echo "rt: exit $(rg_exit "$O/rt.log"), $(grep -a -E '^(ALL PASSED|FAILED)' "$O/rt.log")"
      grep -a -E '^picture' "$O/rt.log" | grep -a -v -E ' in [0-9.]+ ?ms' > "$O/rt.lines"
      echo "rt lines: $(same "$O/rt.lines" "$REF/dvrender-test.lines")"
    else echo "B: BUILD FAILED"; fi
    # the mutant: the standard table of another size; the PQ chart mapped to SDR must change, as it is must not
    $RG_PY "$TS/gamut-mutants.py" size "$O/e-size.py" && mutant gamut-size "$O/e-size.py" dvbridge_render.c &&
      rg_bridge "$RG_W/mut/gamut-size" "$L" "$F" "$TS/hdrsdr_test.c" "$O/hs-size" || echo "MUTANT: no longer applies or does not build"
    if [ -x "$O/hs-size" ]; then
      rg_fresh "$O/size"
      rg_log "$O/size/hs.log" gpu nice -n 19 "$O/hs-size" "$IN/chart-pq.yuv" 1 pq 4000 0.005 4000 400 p3 "$O/size/hs-pq-"
      ( cd "$O/size" && sha256sum hs-pq-*.f32 | sed 's|  |  ./|' ) > "$O/size.sha256"
      echo "MUTANT size: $(grep -c -F -x -f "$O/size.sha256" "$REF/gamut-ident-B.sha256") of $(wc -l < "$O/size.sha256") PQ chart pictures as the reference (1 expected: the one drawn as it is)"
      rg_rm "$O/size"
    fi
    rg_rm "$O/bin" "$O/hs-size" "$RG_W/mut/gamut-size"; } > "$O/gamut-ident.log" 2>&1
  cat "$O/gamut-ident.log"
  if cmp -s "$O/B.sha256" "$REF/gamut-ident-B.sha256" && grep -q '^B: 16 pictures; FAIL lines 0$' "$O/gamut-ident.log" &&
     grep -q '^rt: exit 0, ALL PASSED' "$O/gamut-ident.log" &&
     cmp -s "$O/rt.lines" "$REF/dvrender-test.lines" && grep -q '^MUTANT size: 1 of 2 PQ chart pictures' "$O/gamut-ident.log"; then
    rg_item gamut-ident PASSED "the 16 pictures (as they are, to SDR, to a projector) as ref/render/gamut-ident-B.sha256, dvrender_test ALL PASSED and its $(wc -l < "$O/rt.lines") drawing lines as ref/render/dvrender-test.lines; a standard table of another size (mutant) changes the mapped picture and not the other"
  else
    rg_item gamut-ident FAILED "$(grep -E '^(B|rt|the same|DIFFERS|no ref|nothing|MUTANT)' "$O/gamut-ident.log" | cut -c1-90 | tr '\n' ';')"
  fi
}

# HDR mapped to SDR in a wide container (videoscreen.hadessdrhdrgamut: BT.2020 or DCI-P3 (D65), as well as BT.709):
# sdrgamut_test.c on the PQ chart (its mastering display DCI-P3) and the HLG one (BT.2020), and two mutants: mapped into
# BT.709 and put in the container (as a "BT.709 in BT.2020" output), and the signal written in BT.709 whatever the
# container. What BT.709 draws is that of gamut-ident (stage gamut), unchanged.
stage_sdrgamut() {
  local K L F O v t want got n=0 ok=0
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  O=$RG_W/sdrgamut; rg_fresh "$O"
  # sg <tree> <tag>: the test of that tree on both charts, into $O/<tag>-pq.log and $O/<tag>-hlg.log
  sg() {
    rg_bridge "$1" "$L" "$F" "$TS/sdrgamut_test.c" "$O/t-$2" || { echo "$2: BUILD FAILED"; return 1; }
    rg_log "$O/$2-pq.log" gpu nice -n 19 timeout 1800 "$O/t-$2" "$IN/chart-pq.yuv" 1 pq 4000 0.005 4000 400 p3
    rg_log "$O/$2-hlg.log" gpu nice -n 19 timeout 1800 "$O/t-$2" "$IN/chart-hlg.yuv" 1 hlg 0 0 0 0 none
    rg_rm "$O/t-$2"
  }
  sg "$K" tree
  for t in pq hlg; do
    v=$(rg_pass "$O/tree-$t.log" '^PASSED: 0 failed$')
    rg_item "sdr-gamut-$t" "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -m1 '^inside BT.709, saturation below 0.20' "$O/tree-$t.log" | cut -c1-230); $(grep -a -m1 '^pixels outside' "$O/tree-$t.log" | cut -c1-170)"
  done
  # the mutants, each with the checks it must fail on the PQ chart and on the HLG one (measured when written)
  # (the file each one edits: dvbridge_display_mapping() is in dvbridge_placebo.c)
  for t in "into-bt709 mut-sdr-into-bt709.py 2 3 dvbridge_placebo.c" "bt709-signal mut-sdr-bt709-signal.py 2 1 dvbridge_placebo.c" \
    "sdr-container mut-sdr-container-ignored.py 1 1 dvbridge_render.c"; do
    set -- $t
    n=$((n + 1))
    if mutant "sdrgamut-$1" "$TS/$2" "$5" && sg "$RG_W/mut/sdrgamut-$1" "m-$1" > "$O/m-$1.build" 2>&1; then
      got="$(grep -a -c '^FAIL:' "$O/m-$1-pq.log") $(grep -a -c '^FAIL:' "$O/m-$1-hlg.log")"
      if [ "$got" = "$3 $4" ]; then ok=$((ok + 1)); else echo "mutant $1: failed $got checks, $3 $4 expected"; fi
    else echo "mutant $1: no longer applies or does not build"; fi
    rg_rm "$RG_W/mut/sdrgamut-$1"
  done
  rg_item sdr-gamut-mutants "$([ $ok = $n ] && echo PASSED || echo FAILED)" "$ok of $n mutants failed the checks expected (mapped into BT.709 and put in the container: 2 on the PQ chart, 3 on the HLG one; the signal in BT.709 whatever the container: 2 and 1; an SDR picture of BT.2020 drawn in BT.709 whatever container the display is told: 1 and 1)"
}

# A 3D picture drawn by the bridge a view at a time (KODI::UTILS::STEREO3D in Kodi): two pictures side by side (as Kodi
# puts the two views of MV-HEVC) or one above the other, each view copied out of the textures of Kodi's renderer
# (dvbridge_gl_part_copy()) and drawn into its eye: value for value the same picture in 2D at that place, rebuilt from
# profile 5 as HDR10 (side by side (half) at 2160p, frame packing at 1080p, a cropped picture), mapped to SDR in
# BT.2020, and HDR10 mapped to SDR in BT.709; each eye its own view; and the rule before (a crop of the picture of two),
# which draws the other view's samples at the seam. A mutant of the copy: every part from the corner of the picture (the
# right eyes show the left view).
stage_stereo3d() {
  local K L F O v t got n=0 ok=0
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  O=$RG_W/stereo3d; rg_fresh "$O"
  s3() { # <tree> <tag>
    local glinc EXTRA_CF=${EXTRA_CF:-} LDEXTRA=${LDEXTRA:-}
    if [ "$2" = tree ]; then
      glinc=$(rg_glinc) || return 1
      g++ -std=c++20 -O1 -Wall -Wextra -Wno-unused-parameter -Werror -DTARGET_POSIX -DTARGET_LINUX -DHAS_GLES=3 \
        -DGL_GLEXT_PROTOTYPES -DEGL_EGLEXT_PROTOTYPES -DEGL_NO_X11 -DMESA_EGL_NO_X11_HEADERS -isystem "$glinc" \
        -I"$1/xbmc" -I"$1/tools/dvbridge" -I"$F/include" -I"$L/include" \
        -c "$TS/stereo3d_upload.cpp" -o "$O/eyes.o" || return 1
      EXTRA_CF="$EXTRA_CF -DHADES_TEST_EYE_UPLOAD"
      LDEXTRA="$O/eyes.o $LDEXTRA"
    fi
    rg_bridge "$1" "$L" "$F" "$TS/stereo3d_test.c" "$O/t-$2" || { echo "$2: BUILD FAILED"; tail -n 5 "$O/t-$2.build.log"; return 1; }
    rg_log "$O/$2.log" gpu nice -n 19 timeout 2400 "$O/t-$2" "$IN/p5-51.meta" "$IN/p5-51-bl.yuv" "$IN/p5-96-bl.yuv"       "$IN/chart-pq.yuv" "$IN/hdr10bl-96.yuv"
    rg_rm "$O/t-$2"
  }
  s3 "$K" tree
  v=$(rg_pass "$O/tree.log" '^PASSED: 0 failed$')
  rg_item stereo3d "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/tree.log") checks; $(grep -a -m1 'the rule before' "$O/tree.log" | cut -c7-190)"
  for t in "at-origin mut-part-at-origin.py 5"; do
    set -- $t
    n=$((n + 1))
    if mutant "stereo3d-$1" "$TS/$2" dvbridge_gl_part.c && s3 "$RG_W/mut/stereo3d-$1" "m-$1" > "$O/m-$1.build" 2>&1; then
      got=$(grep -a -c '^FAIL:' "$O/m-$1.log")
      if [ "$got" = "$3" ]; then ok=$((ok + 1)); else echo "mutant $1: failed $got checks, $3 expected"; fi
    else echo "mutant $1: no longer applies or does not build"; fi
    rg_rm "$RG_W/mut/stereo3d-$1"
  done
  rg_item stereo3d-mutants "$([ $ok = $n ] && echo PASSED || echo FAILED)" "$ok of $n mutants failed the checks expected (every part copied from the corner of the picture: 5, the right eyes)"
}

# The refreshes of a 3D video drawn by the bridge a view at a time (stereo3d_repeat_test.c): every refresh drawn as
# before (each eye drawn at every refresh) and as Kodi draws it now (each picture named by its serial: a view drawn
# before from the same inputs taken from the texture of the renderer that holds it, dvbridge_render_set_picture(), and
# copied out once a picture, dvbridge_gl_part_copy_of()), the two windows compared byte for byte at every refresh:
# MV-HEVC, MVC, side by side (half) and top and bottom (half) at 24, 25, 30, 48 and 60 fps on 60 Hz (and each view
# drawn and copied out once a picture), and two sequences in which the mapping, the step-down level, the 3D mode and
# the size of the window change while a picture is shown again, with a pause and seeks. Four mutants: the mapping left
# out of the key, the eyes not told apart, the picture not named in the key (a stale picture), a part copied out for
# another picture taken as held (a stale view).
stage_stereo3drepeat() {
  local K L F O v t got n=0 ok=0
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  O=$RG_W/stereo3drepeat; rg_fresh "$O"
  s3r() { # <tree> <tag>
    rg_bridge "$1" "$L" "$F" "$TS/stereo3d_repeat_test.c" "$O/t-$2" || { echo "$2: BUILD FAILED"; tail -n 5 "$O/t-$2.build.log"; return 1; }
    rg_log "$O/$2.log" gpu nice -n 19 timeout 2400 "$O/t-$2" "$IN/p5-51.meta" "$IN/p5-51-bl.yuv" "$IN/p5-96-bl.yuv" "$IN/chart-pq.yuv" "$IN/hdr10bl-96.yuv"
    rg_rm "$O/t-$2"
  }
  s3r "$K" tree
  v=$(rg_pass "$O/tree.log" '^PASSED: 0 failed$')
  rg_item stereo3d-repeat "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/tree.log") checks, $(grep -a -c '^sum:' "$O/tree.log") refreshes the same bytes both ways"
  for t in "no-mapping mut-held-no-mapping.py dvbridge_render.c 2" "eyes mut-held-eyes.py dvbridge_render.c 42" \
    "unnamed mut-held-unnamed.py dvbridge_render.c 20" "part-unnamed mut-part-unnamed.py dvbridge_gl_part.c 8"; do
    set -- $t
    n=$((n + 1))
    if mutant "stereo3drepeat-$1" "$TS/$2" "$3" && s3r "$RG_W/mut/stereo3drepeat-$1" "m-$1" > "$O/m-$1.build" 2>&1; then
      got=$(grep -a -c '^FAIL:' "$O/m-$1.log")
      if [ "$got" = "$4" ]; then ok=$((ok + 1)); else echo "mutant $1: failed $got checks, $4 expected"; fi
    else echo "mutant $1: no longer applies or does not build"; fi
    rg_rm "$RG_W/mut/stereo3drepeat-$1"
  done
  rg_item stereo3d-repeat-mutants "$([ $ok = $n ] && echo PASSED || echo FAILED)" "$ok of $n mutants failed the checks expected (the mapping left out of the key: 2, the sequences; the eyes not told apart: 42, every case; the picture not named in the key: 20, the HDR10 ones, which have no time; a part taken as held for another picture: 8, where the textures of a buffer come round with another one)"
}

# The fidelity step-down levels of Dolby Vision rebuilt for output as HDR10 and as SDR (CDVConvertStep in Kodi): the
# fidelity bench with fidbench-mapping.py and fidbench-convtime.py on the two pictures of the FEL stream with the most
# of its layer (51) and a late one (1440), at each level: the enhancement layer is drawn at every level, every level
# below 0 changes the picture, level 0 is the picture of gamut-ident (as before), and the GPU time of each level on the
# software renderer (informative: what a level saves on a graphics chip is measured there, by Kodi).
stage_convstep() {
  local K L F O m lvl tag e same0 res diff n=0 bad=0 detail=""
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  [ -f "$DATA/p51/meta.bin" ] && [ -f "$DATA/p1440/meta.bin" ] || { rg_item conv-step FAILED "no pictures (stage data)"; return 1; }
  O=$RG_W/convstep; rg_fresh "$O"
  cp "$SRC/fidbench.c" "$O/fb.c"
  if ! rg_edit "$O/fb.c" "$TS/fidbench-mapping.py" > "$O/edit.log" 2>&1 || ! rg_edit "$O/fb.c" "$TS/fidbench-convtime.py" >> "$O/edit.log" 2>&1; then
    rg_item conv-step FAILED "the edits no longer apply to src/fidbench.c: $(tail -n 1 "$O/edit.log")"; return 1
  fi
  rg_bridge "$K" "$L" "$F" "$O/fb.c" "$O/fb" "$SRC" || { rg_item conv-step FAILED "did not build: $(tail -n 3 "$O/fb.build.log" | tr '\n' ' ')"; return 1; }
  for m in hdr10 sdr; do
    e="FB_HDR10=1"; [ $m = sdr ] && e="FB_HDR10=1 FB_SDR=1"
    for lvl in 0 1 2 3; do
      tag=$m-$lvl
      mkdir -p "$O/$tag"
      # shellcheck disable=SC2086
      rg_log "$O/$tag.log" gpu $e FB_STEP=$lvl FB_TIMES=5 nice -n 19 timeout 2400 "$O/fb" "$DATA" "$O/$tag" "$tag" 51 1440
      ( cd "$O/$tag" && sha256sum *.f32 ) | sed "s/$tag/L/g" > "$O/$tag.sums"
    done
  done
  for m in hdr10 sdr; do
    # the reference of level 0: gamut-ident's pictures of picture 1440 as they are and to SDR
    res=$(grep -c 'residual drawn 1' "$O"/$m-*.log | awk -F: '{s += $2} END {print s}')
    diff=0
    for lvl in 1 2 3; do cmp -s "$O/$m-0.sums" "$O/$m-$lvl.sums" || diff=$((diff + 1)); done
    same0=no
    case $m in hdr10) e=asis ;; sdr) e=sdr ;; esac
    if grep -q " ./fb-$e/$e-p1440-hdr10.f32\$" "$REF/gamut-ident-B.sha256" &&
       [ "$(grep " ./fb-$e/$e-p1440-hdr10.f32\$" "$REF/gamut-ident-B.sha256" | cut -c1-64)" = "$(grep 'L-p1440-hdr10.f32' "$O/$m-0.sums" | cut -c1-64)" ]; then
      same0=yes
    fi
    detail="$detail $m: residual drawn in $res of 8 pictures, levels 1-3 other pictures than level 0 in $diff of 3, level 0 of picture 1440 as gamut-ident: $same0; times $(for lvl in 0 1 2 3; do grep -a -h 'picture 51 tag' "$O/$m-$lvl.log" | grep -o 'median [0-9.]* ms' | sed "s/median/$lvl:/"; done | tr '\n' ' ');"
    [ "$res" = 8 ] && [ $diff = 3 ] && [ $same0 = yes ] || bad=$((bad + 1))
    n=$((n + 1))
  done
  echo "$detail"
  rg_item conv-step "$([ $bad = 0 ] && echo PASSED || echo FAILED)" "the step-down levels of the conversion, pictures 51 and 1440 of the FEL stream:$detail"
  rg_rm "$O"
}

# CDVGuiStep (xbmc/windowing/gbm/DVGuiStep.h): the fidelity step-down of frames with GUI elements, and its mutants
stage_gui() {
  local K O GB names n caught=0 total=0 L
  K=$(rg_kodi) || rg_fail "Kodi tree"
  O=$RG_W/gui; rg_fresh "$O" "$O/mut"; GB=$K/xbmc/windowing/gbm; L=$O/gui-step.log
  { g++ -std=c++17 -O1 -Wall -Wextra -Werror -I"$GB" "$TS/dvguistep_test.cpp" -o "$O/dvguistep_test" 2>&1 && "$O/dvguistep_test" | tail -n 40; echo "exit ${PIPESTATUS[0]}"
    if names=$($RG_PY "$TS/guistep_mut.py" "$GB" "$O/mut"); then
      for n in $names; do
        total=$((total + 1))
        if ! g++ -std=c++17 -O1 -w -I"$O/mut/$n" "$TS/dvguistep_test.cpp" -o "$O/mut/$n/t" 2> "$O/mut/$n/build.err"; then echo "$n: does not build (counts as not caught)"; continue; fi
        if "$O/mut/$n/t" > "$O/mut/$n/out.txt"; then echo "$n: NOT CAUGHT"; else caught=$((caught + 1)); echo "$n: caught ($(grep -c '^FAIL' "$O/mut/$n/out.txt") failing checks)"; fi
      done
      echo "MUTATIONS: $caught of $total caught"
    else echo "$names"; fi; } > "$L" 2>&1
  rg_rm "$O/mut"
  if grep -q '^ALL PASSED: 6215919 of 6215919 checks' "$L" && grep -q '^MUTATIONS: 23 of 23 caught' "$L"; then
    rg_item gui-step PASSED "6215919 of 6215919 checks, those of scenes that change also for the frames without GUI elements; mutants 23 of 23 caught"
  else
    rg_item gui-step FAILED "$(grep -E '^(ALL PASSED|FAIL|MUTANTS|MUTATIONS|M[0-9]+-.*NOT CAUGHT)' "$L" | head -n 4 | tr '\n' ' ' | cut -c1-200)"
  fi
}

# the geometry of a part of the picture drawn natively (zoom, shifts): the level 5 margins through the view, Kodi's
# ViewGeometry, and the bridge's transports against the CPU reference and the CCM 001 reader
stage_geom() {
  local K L F O G gc rd wh c1 x m e
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  O=$RG_W/geom; rg_fresh "$O" "$O/out"
  # --- geom-margins, and the same without the view's code (mutant): 5 of the 12 cases fail
  { gcc -std=gnu11 -O1 -Wall -Wextra -Wdouble-promotion -I"$K/tools/dvbridge" -I"$F/include" "$TS/margins_test.c" -o "$O/margins" -lm 2>&1 && "$O/margins"; echo "margins: exit $?"
    if mutant margins "$TS/mut-margins-no-view.py" dvbridge_metadata.h; then
      gcc -std=gnu11 -O1 -I"$RG_W/mut/margins/tools/dvbridge" -I"$F/include" "$TS/margins_test.c" -o "$O/margins-mut" -lm &&
        { "$O/margins-mut" > "$O/margins-mut.log"; echo "margins without the view's code: exit $? (must be 1): $(tail -n 1 "$O/margins-mut.log")"; }
    else echo "margins without the view's code: THE MUTANT NO LONGER APPLIES"; fi
    rg_rm "$RG_W/mut/margins"; } > "$O/geom-margins.log" 2>&1
  if grep -q '^ALL PASSED: 0 failed' "$O/geom-margins.log" && grep -q "margins without the view's code: exit 1 (must be 1): FAILED: 5 failed" "$O/geom-margins.log"; then
    rg_item geom-margins PASSED "12 cases of the level 5 area through a view, by hand; without the view's code (mutant) 5 fail"
  else rg_item geom-margins FAILED "$(grep -E '^(ALL|FAIL|margins)' "$O/geom-margins.log" | head -n 4 | tr '\n' ' ' | cut -c1-200)"; fi
  # --- geom-viewgeom: Kodi's DVBRIDGE::ViewGeometry() and SameGeometry()
  { g++ -std=c++17 -O1 -Wall -Wextra -Wdouble-promotion -I"$K/tools/dvbridge" -I"$K/xbmc/cores/VideoPlayer/VideoRenderers/HwDecRender" "$TS/viewgeom_test.cpp" -o "$O/viewgeom" 2>&1 && "$O/viewgeom"; echo "viewgeom: exit $?"; } > "$O/geom-viewgeom.log" 2>&1
  if [ "$(grep -c '^ok:' "$O/geom-viewgeom.log")" = 9 ] && grep -q '^ALL PASSED: 0 failed' "$O/geom-viewgeom.log"; then rg_item geom-viewgeom PASSED "9 of 9 checks of ViewGeometry/SameGeometry"
  else rg_item geom-viewgeom FAILED "$(grep -c '^ok:' "$O/geom-viewgeom.log") ok; $(grep -E '^(FAIL|ALL|viewgeom)' "$O/geom-viewgeom.log" | head -n 3 | tr '\n' ' ')"; fi
  # --- geom-bench: the bridge's two transports against the CPU reference and the CCM 001 reader
  G=$O/gb.log
  { nice -n 19 $RG_PY "$TS/geom_prep.py" "$O/chart-1080.yuv" 1 "$IN/p5-chart-bl.yuv" || echo "geom_prep chart failed"
    nice -n 19 $RG_PY "$TS/geom_prep.py" "$O/f960-1080.yuv" 3 "$DATA/p960" || echo "geom_prep f960 failed"
    EXTRA_CF=-DGB_ORACLE=1 rg_bridge "$K" "$L" "$F" "$SRC/geom_bench.c" "$O/gbo" "$SRC" || { echo "BUILD FAILED"; tail -n 10 "$O/gbo.build.log"; }
    if mutant noview "$TS/mut-geometry-no-view.py" dvbridge_core.h; then
      EXTRA_CF=-DGB_ORACLE=1 rg_bridge "$RG_W/mut/noview" "$L" "$F" "$SRC/geom_bench.c" "$O/gbo-noview" "$SRC" || { echo "BUILD FAILED noview"; tail -n 10 "$O/gbo-noview.build.log"; }
    else echo "noview: THE MUTANT NO LONGER APPLIES"; fi
    rg_rm "$RG_W/mut/noview"
    gb() { # <binary> <tag> <env> <picture>
      env $RG_GPU_ENV $3 nice -n 19 timeout 1200 "$O/$1" "$O/out" "$2" "$4" > "$O/$2.log" 2> "$O/$2.err" < /dev/null
      echo "$2: exit $?; $(grep -a -E 'FAIL|reader: (as|FAIL)|GB_CHECK:|GEOMBENCH' "$O/$2.log" | cut -c1-160 | tr '\n' ' ')"
      case $2 in *whole*) ;; *) for x in "$O/out/$2"-*; do [ -e "$x" ] && rg_rm "$x"; done ;; esac
    }
    CHART="raw:$IN/p5-chart.meta:$O/chart-1080.yuv:1920:1080:1"
    gb gbo chart-scaled "GB_CHECK=1" "$CHART"
    gb gbo f960-scaled "GB_CHECK=1" "raw:$DATA/p960/meta.bin:$O/f960-1080.yuv:1920:1080:3"
    gb gbo chart-zoom "GB_CHECK=1 GB_VIEW=240,135,1680,945" "$CHART"
    gb gbo chart-zoom-off "GB_CHECK=1 GB_VIEW=240.5,135.25,1680.5,945.25" "$CHART"
    gb gbo f3-zoom "GB_CHECK=1 GB_VIEW=480,270,3360,1890" "fid:$DATA/p3"
    gb gbo f3-up "GB_CHECK=1 GB_VIEW=0,540,3840,2160 GB_RECT=0,0,3840,1620" "fid:$DATA/p3"
    gb gbo f3-down "GB_CHECK=1 GB_VIEW=0,0,3840,1620 GB_RECT=0,540,3840,1620" "fid:$DATA/p3"
    gb gbo f960-zoom-half "GB_CHECK=1 GB_STEP=2 GB_VIEW=240,135,1680,945" "fid:$DATA/p960"
    gb gbo f3-zoom-converted "GB_SOURCE=0 GB_VIEW=480,270,3360,1890" "fid:$DATA/p3"
    gb gbo f3-whole-view "GB_VIEW=0,0,3840,2160" "fid:$DATA/p3"
    gb gbo f3-whole "X=1" "fid:$DATA/p3"
    for x in direct.rgba composed.rgba; do cmp -s "$O/out/f3-whole-$x" "$O/out/f3-whole-view-$x" && echo "WHOLE $x: the same bytes as without a view" || echo "WHOLE $x: DIFFERS"; done
    [ -x "$O/gbo-noview" ] && { gb gbo-noview noview-chart-zoom "GB_CHECK=1 GB_VIEW=240,135,1680,945" "$CHART"; gb gbo-noview noview-f3-zoom "GB_CHECK=1 GB_VIEW=480,270,3360,1890" "fid:$DATA/p3"; }
    # the passes of a picture made larger that fetch less, and the rows of the chroma (pass 2), each with an error
    while read -r m e; do
      if mutant "$m" "$TS/mut-geom-$m.py" dvbridge_source.c; then
        EXTRA_CF=-DGB_ORACLE=1 rg_bridge "$RG_W/mut/$m" "$L" "$F" "$SRC/geom_bench.c" "$O/gbo-$m" "$SRC" || { echo "BUILD FAILED $m"; tail -n 10 "$O/gbo-$m.build.log"; }
      else echo "$m: THE MUTANT NO LONGER APPLIES"; fi
      rg_rm "$RG_W/mut/$m"
      [ -x "$O/gbo-$m" ] || continue
      if [ "$m" = rows-weight ]; then
        gb "gbo-$m" "$m-whole" "$e" "fid:$DATA/p3"
        [ -s "$O/out/$m-whole-direct.rgba" ] && ! cmp -s "$O/out/f3-whole-direct.rgba" "$O/out/$m-whole-direct.rgba" && echo "mutant $m: caught"
      else
        gb "gbo-$m" "$m-scaled" "$e" "$CHART"
        grep -a -q 'FAIL: GB_CHECK: the transport is not the reference' "$O/$m-scaled.log" && echo "mutant $m: caught"
      fi
    done <<'M'
few-edge GB_CHECK=1
few-luma GB_CHECK=1
few-chroma GB_CHECK=1 GB_VIEW=240.5,135.25,1680.5,945.25
rows-weight X=1
M
    rg_rm "$O/out" "$O/chart-1080.yuv" "$O/f960-1080.yuv"; } > "$G" 2>&1
  gc=$(grep -E '^(chart-scaled|f960-scaled|chart-zoom|chart-zoom-off|f3-zoom|f3-up|f3-down|f960-zoom-half):' "$G" | grep -c 'exit 0.*both transports are the CPU reference')
  rd=$(grep -E '^(chart-zoom|chart-zoom-off|f3-zoom|f3-up|f3-down|f960-zoom-half|f3-zoom-converted|f3-whole-view|f3-whole):' "$G" | grep -c 'reader: as the clause says.*reader: as the clause says')
  wh=$(grep -c '^WHOLE .*: the same bytes' "$G")
  if [ "$gc" = 8 ] && [ "$rd" = 9 ] && [ "$wh" = 2 ]; then rg_item geom-bench PASSED "both transports the CPU reference in 8 of 8 (scaled, zoomed, off the grid, shifted, at level 2), the CCM 001 reader as the clause in 9 of 9, the whole picture as its view = no view"
  else rg_item geom-bench FAILED "reference $gc of 8, reader $rd of 9, whole view $wh of 2: $(grep -E 'BUILD|failed' "$G" | head -n 2 | tr '\n' ' ')"; fi
  c1=$(grep -E '^noview-(chart|f3)-zoom:' "$G" | grep -c 'exit [1-9].*FAIL: GB_CHECK')
  if [ "$c1" = 2 ]; then rg_item geom-bench-before PASSED "the bridge whose geometries never have a view (mutant) fails the view's reference in 2 of 2"
  else rg_item geom-bench-before FAILED "the mutant failed the reference in $c1 of 2: $(grep -E '^noview|MUTANT' "$G" | cut -c1-100 | tr '\n' ';')"; fi
  c1=$(grep -c -E '^mutant (few-edge|few-luma|few-chroma|rows-weight): caught$' "$G")
  if [ "$c1" = 4 ]; then rg_item geom-passes-mutants PASSED "caught: weights past the edge left out, the luma's and the chroma's rows read from another one (a picture made larger), the odd rows of the chroma likewise (pass 2)"
  else rg_item geom-passes-mutants FAILED "$c1 of 4 caught: $(grep -E '^(few|rows)-|BUILD' "$G" | cut -c1-120 | tr '\n' ';')"; fi
}

# R8 (libplacebo-9960): the composed planes in R16/RG16 give the same bytes as in R32F/RG32F, in the fidelity bench
# (6 configurations), geom_bench (10 files) and the measured test; a reader that cuts the codes off must see a
# difference on the 16-bit side
stage_r8() {
  local K L F O s side tree n cfg same=0 differ=0 t x
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  [ -f "$DATA/p3/meta.bin" ] || { rg_item r8-planes FAILED "no pictures (stage data)"; return 1; }
  O=$RG_W/r8; rg_fresh "$O" "$O/out"
  { mutant r32 "$TS/mut-planes-r32f.py" dvbridge_render.c || echo "r32: THE EDIT NO LONGER APPLIES"
    mutant trunc "$TS/mut-read-truncate.py" dvbridge_source.c || echo "trunc: THE MUTANT NO LONGER APPLIES"
    $RG_PY "$TS/geom_prep.py" "$O/chart-1080.yuv" 1 "$IN/p5-chart-bl.yuv" > /dev/null
    for s in "r16 $K" "r32 $RG_W/mut/r32" "trunc $RG_W/mut/trunc"; do
      set -- $s
      rg_bridge "$2" "$L" "$F" "$SRC/fidbench.c" "$O/fid-$1" "$SRC" || echo "BUILD FAILED fidbench $1"
      [ "$1" = trunc ] && continue
      EXTRA_CF=-DGB_ORACLE=1 rg_bridge "$2" "$L" "$F" "$SRC/geom_bench.c" "$O/gb-$1" "$SRC" || echo "BUILD FAILED geom_bench $1"
      rg_bridge "$2" "$L" "$F" "$SRC/measured_oracle.c" "$O/meas-$1" "$SRC" || echo "BUILD FAILED measured $1"
    done
    rg_rm "$RG_W/mut/r32" "$RG_W/mut/trunc"
    fid8() { # <side> <config> <env...>: the 14 pictures, the sums without the tag
      local side=$1 n=$2
      shift 2
      rg_fresh "$O/out"
      rg_log "$O/fid-$side-$n.log" gpu "$@" nice -n 19 timeout 2400 "$O/fid-$side" "$DATA" "$O/out" "$n" $PICS
      for x in "$O"/out/*info.txt; do [ -e "$x" ] && sed -i '/samples not on a whole code/d' "$x"; done
      ( cd "$O/out" && sha256sum * | sed "s/ \*\?$n-/ /" ) > "$O/fid-$side-$n.sums"
      echo "fid $side $n: exit $(rg_exit "$O/fid-$side-$n.log"); $(wc -l < "$O/fid-$side-$n.sums") files; $(rg_last "$O/fid-$side-$n.log")"
    }
    for cfg in "src0 FB_SOURCE=1 FB_STEP=0" "src1 FB_SOURCE=1 FB_STEP=1" "src2 FB_SOURCE=1 FB_STEP=2" "src3 FB_SOURCE=1 FB_STEP=3" "gui FB_SOURCE=1 FB_GUI=1" "half FB_SOURCE=1 FB_HALF=1"; do
      set -- $cfg; n=$1; shift
      fid8 r16 "$n" "$@"; fid8 r32 "$n" "$@"
      cmp -s "$O/fid-r32-$n.sums" "$O/fid-r16-$n.sums" && [ -s "$O/fid-r16-$n.sums" ] && echo "R8 $n: all $(wc -l < "$O/fid-r16-$n.sums") files the same bytes ($(grep -c ccm_ "$O/fid-r16-$n.sums") composed planes)" || { echo "R8 $n: DIFFER"; diff "$O/fid-r32-$n.sums" "$O/fid-r16-$n.sums" | head -n 4; }
    done
    fid8 trunc src0 FB_SOURCE=1 FB_STEP=0
    echo "MUTANT trunc src0: $(diff "$O/fid-r16-src0.sums" "$O/fid-trunc-src0.sums" | grep -c '^>') of $(wc -l < "$O/fid-trunc-src0.sums") files differ from the 16-bit side"
    rg_fresh "$O/out"
    for s in r32 r16; do
      rg_log "$O/gb-$s-chart.log" gpu GB_CHECK=1 nice -n 19 timeout 1200 "$O/gb-$s" "$O/out" "$s-chart-scaled" "raw:$IN/p5-chart.meta:$O/chart-1080.yuv:1920:1080:1"
      rg_log "$O/gb-$s-f3.log" gpu GB_CHECK=1 GB_VIEW=480,270,3360,1890 nice -n 19 timeout 1200 "$O/gb-$s" "$O/out" "$s-f3-zoom" "fid:$DATA/p3"
      echo "gb $s: chart exit $(rg_exit "$O/gb-$s-chart.log"), f3 exit $(rg_exit "$O/gb-$s-f3.log")"
    done
    for t in chart-scaled f3-zoom; do for x in direct.rgba composed.rgba ccm_y.u16 ccm_cb.u16 ccm_cr.u16; do
      cmp -s "$O/out/r32-$t-$x" "$O/out/r16-$t-$x" && [ -s "$O/out/r16-$t-$x" ] && echo "R8 $t $x: the same bytes" || echo "R8 $t $x: DIFFERS"; done; done
    for s in r32 r16; do
      rg_log "$O/meas-$s.log" gpu nice -n 19 timeout 1800 "$O/meas-$s" "$IN/hdr10_240.mkv" 12 20
      echo "measured $s: exit $(rg_exit "$O/meas-$s.log"); $(grep -a -E '^(ALL PASSED|FAILED)' "$O/meas-$s.log" | head -n 1)"
      grep -a -E '^picture [0-9]+: ' "$O/meas-$s.log" > "$O/meas-$s.draw"
    done
    cmp -s "$O/meas-r32.draw" "$O/meas-r16.draw" && [ -s "$O/meas-r16.draw" ] && echo "R8 measured: IDENTICAL ($(wc -l < "$O/meas-r16.draw") lines)" || echo "R8 measured: DIFFER"
    rg_rm "$O/out" "$O/chart-1080.yuv"; } > "$O/r8.log" 2>&1
  same=$(grep -c -E '^R8 .*(the same bytes|IDENTICAL)' "$O/r8.log"); differ=$(grep -c -E '^R8 .*DIFFER' "$O/r8.log")
  x=$(sed -n 's/^MUTANT trunc src0: \([0-9]*\) of .*/\1/p' "$O/r8.log")
  if [ "$same" = 17 ] && [ "$differ" = 0 ] && [ "${x:-0}" -gt 0 ]; then
    rg_item r8-planes PASSED "R16 = R32F in the 6 fidbench configurations, the 10 planes and pictures of geom_bench, the measured test; a reader cutting the luma codes off (mutant) changes $x files on the 16-bit side"
  else
    rg_item r8-planes FAILED "$same of 17 the same, $differ differ; the mutant changed ${x:-?} files: $(grep -E 'BUILD|NO LONGER' "$O/r8.log" | head -n 2 | tr '\n' ' ')"
  fi
}

# the composer of CCM 001 with a base layer in BT.1886 (libplacebo-9955: out_bit_depth 14 of 5.4.3.3 and the
# conversion of clause 5.5 by its annex C), drawn by libplacebo alone (ccm_gpu_test.c) against the 64-bit reference
# (src/ccm_ref.c made into ccm_ref_1886.c by p82_mkref.py), with "before" a mutant that composes BT.1886 as ST 2084
stage_p82() {
  local F GL VK T n lpb lpa def fail=0 cse d k r e1 dd e0 why rc same c
  F=$(ff) || rg_fail "FFmpeg"; GL=$(rg_glinc) || rg_fail "GL headers"; VK=$(rg_vkinc)
  [ -f "$DATA/p1200/meta.bin" ] || { rg_item p82-run FAILED "no pictures (stage data)"; rg_item p82-run2 FAILED "no pictures"; return 1; }
  T=$RG_W/p82; rg_fresh "$T" "$T/bin" "$T/ref" "$T/gout" "$T/data"
  check() { if [ "$1" = 1 ]; then echo "ok:   $2"; else echo "FAIL: $2"; fail=1; fi; }
  gpu82() { # <name> <lp: base|p82> <dir> <env...>
    local n=$1 l=$2 dd=$3 x
    shift 3
    for x in "$T/gout/$n"-*; do [ -e "$x" ] && rg_rm "$x"; done
    env $RG_GPU_ENV "$@" DV_CCM_DUMP="$T/gout/$n" nice -n 19 timeout 1200 "$T/bin/t-$l" "$T/data/$dd" "$T/gout/$n.rgb16" planar > "$T/gout/$n.log" 2>&1 < /dev/null
    local rc=$?
    echo "$n: exit $rc; $(grep -a -E 'render errors|FAIL|not composed|composed as|not drawn' "$T/gout/$n.log" | sed 's/\x1b\[[0-9;]*m//g' | tr '\n' ' ' | cut -c1-300)"
    return $rc
  }
  cmpd() { $RG_PY "$TS/p82_cmp_dump.py" "$T/gout/$1-0" "$T/ref/$2" "$T/data/$3" "  $4"; }
  within1() { $RG_PY - "$1" <<'PY'
import re, sys
t = open(sys.argv[1]).read()
big = sum(int(a) + int(b) for a, b in re.findall(r'2-15: (\d+), 16\+: (\d+)', t))
print('  largest differences: %s; samples off by more than 1 code: %d' % (re.findall(r'largest (\d+)', t), big))
sys.exit(0 if big == 0 and 'Y ' in t else 1)
PY
  }
  {
    $RG_PY "$TS/p82_mkdata.py" "$DATA/p1200" "$T/data" || echo "FAIL: p82_mkdata.py"
    $RG_PY "$TS/p82_mkref.py" "$SRC/ccm_ref.c" "$T/ccm_ref_1886.c" && gcc -O2 -Wall -o "$T/bin/ccm_ref_1886" "$T/ccm_ref_1886.c" -lm || echo "FAIL: ccm_ref_1886"
    for r in "pq-p1200 p1200 -" "pqn-p1200 p1200 -n" "s-p1200 p1200 -s" "sn-p1200 p1200 -s,-n" "sn-rand rand -s,-n" "sn-ramp ramp -s,-n" "s-rand rand -s"; do
      set -- $r; o=${3//,/ }; [ "$o" = - ] && o=
      # shellcheck disable=SC2086
      "$T/bin/ccm_ref_1886" $o "$T/data/$2" "$T/ref/$1" > "$T/ref/$1.log" 2>&1 || echo "FAIL: reference $1: $(cat "$T/ref/$1.log")"
    done
    gcc -O2 -Wall -o "$T/bin/ccm_ref_orig" "$SRC/ccm_ref.c" && "$T/bin/ccm_ref_orig" "$T/data/p1200" "$T/ref/orig-p1200" > /dev/null
    same=1; for c in y cb cr; do cmp -s "$T/ref/orig-p1200_$c.u16" "$T/ref/pq-p1200_$c.u16" || same=0; done
    check $same "ccm_ref_1886 without -s gives the planes of ccm_ref.c (p1200, with its residual)"
    lpb=$(lpvar p82-base "$TS/lp-dump-hook-no-bt1886.py") || echo "FAIL: libplacebo before (the edit or the build): $lpb"
    lpa=$(lpvar p82-after "$TS/lp-dump-hook.py") || echo "FAIL: libplacebo after (the edit or the build): $lpa"
    for n in base p82; do
      l=$([ $n = base ] && echo "$lpb" || echo "$lpa")
      gcc -std=gnu11 -O1 -g -Wall -DP82_BL_TRC -I"$l/include" -I"$F/include" -I"$GL" -I"$VK" -c -o "$T/bin/t-$n.o" "$TS/ccm_gpu_test.c" &&
        g++ -o "$T/bin/t-$n" "$T/bin/t-$n.o" "$l/lib/libplacebo.a" -L"$F/lib" -lavformat -lavcodec -lavutil -lm -latomic -pthread -ldl \
          /usr/lib/x86_64-linux-gnu/libEGL.so.1 || echo "FAIL: build of ccm_gpu_test against $n"
    done
    echo "== 1. a base layer in PQ (every stream but 8.2): the same composed planes with and without BT.1886 handled"
    for e in "el:X=1" "noel:DV_NOEL=1"; do
      k=${e%%:*}
      gpu82 "base-pq-$k" base p1200 "${e#*:}"; gpu82 "p82-pq-$k" p82 p1200 "${e#*:}"
      same=1; for c in y c; do cmp -s "$T/gout/base-pq-$k-0_$c.f32" "$T/gout/p82-pq-$k-0_$c.f32" || same=0; done
      check $same "p1200 ($k): the composed planes the same with BT.1886 composed as ST 2084, byte for byte"
      r=pq-p1200; [ $k = noel ] && r=pqn-p1200
      cmpd "p82-pq-$k" $r p1200 "p1200 ($k), against the reference of clause 5.4" > "$T/c.txt"; rc=$?; cat "$T/c.txt"
      check $([ $rc = 0 ] && echo 1 || echo 0) "p1200 ($k): bit-exact to the reference of clause 5.4"
      cmp -s "$T/gout/base-pq-$k.rgb16" "$T/gout/p82-pq-$k.rgb16"; check $([ $? = 0 ] && echo 1 || echo 0) "p1200 ($k): the same picture (12-bit RGB of the render)"
    done
    gpu82 p82-pq-explicit p82 p1200 DV_BL_TRC=pq
    same=1; for c in y c; do cmp -s "$T/gout/base-pq-el-0_$c.f32" "$T/gout/p82-pq-explicit-0_$c.f32" || same=0; done
    check $same "p1200: PL_COLOR_TRC_PQ given explicitly composes as the default"
    echo "== 2. a base layer in BT.1886: with the mutant composed as if ST 2084 (wrong); as it is, clauses 5.4.3.3 (14 bits) and 5.5"
    gpu82 base-1886-noel base p1200 DV_NOEL=1 DV_BL_TRC=bt1886
    cmpd base-1886-noel sn-p1200 p1200 "p1200 BT.1886 (no EL), MUTANT, against the reference of 5.5" > "$T/c.txt"; rc=$?; cat "$T/c.txt"
    check $([ $rc != 0 ] && echo 1 || echo 0) "mutant: the composer does not give the planes of clause 5.5 (the test fails without 9955's code)"
    for cse in "p1200:el:s-p1200:X=1" "p1200:noel:sn-p1200:DV_NOEL=1" "rand:noel:sn-rand:DV_NOEL=1" "rand:el:s-rand:X=1" "ramp:noel:sn-ramp:DV_NOEL=1"; do
      IFS=: read -r d k r e1 <<< "$cse"
      gpu82 "p82-1886-$d-$k" p82 "$d" "$e1" DV_BL_TRC=bt1886 || { check 0 "$d ($k): drawn"; continue; }
      cmpd "p82-1886-$d-$k" "$r" "$d" "$d BT.1886 ($k), against the reference of 5.4.3.3 + 5.5" > "$T/c.txt"; cat "$T/c.txt"
      within1 "$T/c.txt"
      check $([ $? = 0 ] && echo 1 || echo 0) "$d ($k): every sample within 1 code of the reference (32-bit floating point between the filters)"
      grep -q 'clauses 5.4 and 5.5' "$T/gout/p82-1886-$d-$k.log"; check $([ $? = 0 ] && echo 1 || echo 0) "$d ($k): libplacebo says it composed with clause 5.5"
    done
    echo "== 3. fail-closed: what clause 5.5 cannot take is not drawn, and the log says why"
    for cse in "rgb709:DV_BL_TRC=bt1886:YCbCr of BT.2020" "nomaster:DV_BL_TRC=bt1886:luminances of the mastering display" "p1200:DV_BL_TRC=hlg:does not declare its HDR picture in SMPTE" "p1200 DV_CCM=0:DV_BL_TRC=bt1886:composer of CCM 001 is off"; do
      IFS=: read -r dd e1 why <<< "$cse"; d=${dd%% *}; e0=${dd#* }; [ "$e0" = "$dd" ] && e0=X=1
      n=p82-refuse-$d-${e1#*=}-${e0%%=*}
      gpu82 "$n" p82 "$d" "$e0" "$e1" DV_NOEL=1; rc=$?
      check $([ $rc != 0 ] && grep -q 'FAIL: render' "$T/gout/$n.log" && echo 1 || echo 0) "$d ($e0 $e1): the render fails (nothing drawn)"
      grep -q "$why" "$T/gout/$n.log"; check $([ $? = 0 ] && echo 1 || echo 0) "$d ($e0 $e1): the log says why ($why)"
      grep -q 'composed by the reshaping of libplacebo' "$T/gout/$n.log"; check $([ $? != 0 ] && echo 1 || echo 0) "$d ($e0 $e1): never composed by libplacebo's reshaping"
    done
    gpu82 base-refuse-rgb709 base rgb709 DV_NOEL=1 DV_BL_TRC=bt1886; check $([ $? = 0 ] && echo 1 || echo 0) "mutant: rgb709 is drawn (as if ST 2084): the refusal comes from 9955's code"
    gpu82 p82-rgb709-pq p82 rgb709 DV_NOEL=1; check $([ $? = 0 ] && echo 1 || echo 0) "rgb709 with a base layer in ST 2084: composed (the check is only for BT.1886)"
    echo "fail=$fail"
  } > "$T/p82-run.log" 2>&1
  cat "$T/p82-run.log"
  if [ "$(grep -c '^fail=0$' "$T/p82-run.log")" = 1 ]; then rg_item p82-run PASSED "fail=0, $(grep -c '^ok:' "$T/p82-run.log") checks: ST 2084 planes bit-exact to clause 5.4 and unchanged; BT.1886 within 1 code of 5.4.3.3 + 5.5; refusals with their reasons; the mutant fails what it must"
  else rg_item p82-run FAILED "$(grep -c '^FAIL' "$T/p82-run.log") failing: $(grep '^FAIL' "$T/p82-run.log" | head -n 3 | cut -c1-80 | tr '\n' ';')"; fi
  # p82-run2: rows of the bars left out, hdr_bit_depth 10, 1919x1079
  fail=0
  {
    if [ -x "$T/bin/t-p82" ]; then
      gpu82 p82-1886-rows p82 p1200 DV_NOEL=1 DV_ROWS=1 DV_BL_TRC=bt1886
      same=1; for c in y c; do cmp -s "$T/gout/p82-1886-rows-0_$c.f32" "$T/gout/p82-1886-p1200-noel-0_$c.f32" || same=0; done
      check $same "rows: with the rows of the bars left out, the planes of clause 5.5 are those composed with every row"
      $RG_PY - "$T/data" <<'PY'
import os, sys
import numpy as np
root = sys.argv[1]
lines = open(os.path.join(root, 'rand', 'meta.txt')).read().split('\n')
def write(d, ch):
    out = []
    for l in lines:
        k = l.split(' ', 1)[0]
        out.append(k + ' ' + ch[k] if k in ch else l)
    open(os.path.join(d, 'meta.txt'), 'w').write('\n'.join(out))
d = os.path.join(root, 'rand10'); os.makedirs(d)
for f in os.listdir(os.path.join(root, 'rand')):
    if f.endswith('.u16'):
        os.symlink(os.path.join(root, 'rand', f), os.path.join(d, f))
write(d, {'hdr.vdr_bit_depth': '10'})
rng = np.random.default_rng(2084)
d = os.path.join(root, 'odd'); os.makedirs(d)
w, h = 1919, 1079; wc, hc = (w + 1) // 2, (h + 1) // 2; ew, eh = 960, 540
for n, s in (('bl_y', (h, w)), ('bl_u', (hc, wc)), ('bl_v', (hc, wc)), ('el_y', (eh, ew)), ('el_u', (eh // 2, ew // 2)), ('el_v', (eh // 2, ew // 2))):
    rng.integers(0, 1024, size=s).astype('<u2').tofile(os.path.join(d, n + '.u16'))
write(d, {'bl.width': str(w), 'bl.height': str(h), 'el.width': str(ew), 'el.height': str(eh)})
print('run2 data: rand10 odd')
PY
      for d in rand10 odd; do
        "$T/bin/ccm_ref_1886" -s -n "$T/data/$d" "$T/ref/sn-$d" > "$T/ref/sn-$d.log" 2>&1 || { echo "FAIL: reference $d"; fail=1; continue; }
        gpu82 "p82-1886-$d" p82 "$d" DV_NOEL=1 DV_BL_TRC=bt1886
        cmpd "p82-1886-$d" "sn-$d" "$d" "$d BT.1886, against the reference" > "$T/c2.txt"; cat "$T/c2.txt"
        within1 "$T/c2.txt"
        check $([ $? = 0 ] && echo 1 || echo 0) "$d: every sample within 1 code of the reference"
      done
    else echo "FAIL: no ccm_gpu_test of p82-run"; fail=1; fi
    echo "fail=$fail"
  } > "$T/p82-run2.log" 2>&1
  cat "$T/p82-run2.log"
  if [ "$(grep -c '^fail=0$' "$T/p82-run2.log")" = 1 ]; then rg_item p82-run2 PASSED "fail=0, $(grep -c '^ok:' "$T/p82-run2.log") checks: rows left out = every row; hdr_bit_depth 10 and 1919x1079 within 1 code"
  else rg_item p82-run2 FAILED "$(grep '^FAIL' "$T/p82-run2.log" | head -n 3 | cut -c1-80 | tr '\n' ';')"; fi
  rg_rm "$T/gout" "$T/data" "$T/ref" "$RG_W/lp-p82-base" "$RG_W/lp-p82-after"
}

# the fidelity bench with the GUI cache as Kodi uses it (on, with the composite's key), in the configurations the
# other stages do not draw: against the reference sums of each (the cache must give the bytes of the bridge
# without it), its own check of the copied tiles, and a cache that copies the tiles of the metadata rows (mutant)
FIDX_CFGS="gui:FB_SOURCE=1,FB_GUI=1 noel:FB_SOURCE=1,FB_NOEL=1 src3:FB_SOURCE=1,FB_STEP=3 half:FB_SOURCE=1,FB_HALF=1
  gui1:FB_SOURCE=1,FB_GUI=1,FB_STEP=1 gui2:FB_SOURCE=1,FB_GUI=1,FB_STEP=2 gui3:FB_SOURCE=1,FB_GUI=1,FB_STEP=3
  guis:FB_SOURCE=1,FB_GUI=2 guinoel:FB_SOURCE=1,FB_GUI=1,FB_NOEL=1 guiresh:FB_CCM=0,FB_GUI=1 guicnv:FB_SOURCE=0,FB_GUI=1
  guihalf:FB_SOURCE=1,FB_GUI=1,FB_HALF=1 guioff:FB_SOURCE=1,FB_GUI=1,FB_GCACHE=0 guichk:FB_SOURCE=1,FB_GUI=1,FB_GCHECK=1"
stage_fidx() {
  local K L F O c tag envs Lg v n name
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  [ -f "$DATA/p3/meta.bin" ] || { rg_item fidx FAILED "no pictures (stage data)"; return 1; }
  O=$RG_W/fidx; rg_fresh "$O"
  cp "$SRC/fidbench.c" "$O/fidbench-gc.c"
  rg_edit "$O/fidbench-gc.c" "$TS/fidbench-guicache.py" > "$O/edit.log" 2>&1 || { rg_item fidx FAILED "fidbench-guicache.py no longer applies to src/fidbench.c: $(tail -n 1 "$O/edit.log")"; return 1; }
  rg_bridge "$K" "$L" "$F" "$O/fidbench-gc.c" "$O/fb" "$SRC" || { rg_item fidx FAILED "fidbench with the GUI cache did not build: $(tail -n 3 "$O/fb.build.log" | tr '\n' ' ')"; return 1; }
  for c in $FIDX_CFGS; do
    tag=${c%%:*}; envs=${c#*:}; Lg=$O/fid-$tag; name=fid-$tag; [ "$tag" = gui ] && name=fid-gui-cache
    # shellcheck disable=SC2086
    fid_run "$O/fb" "$RG_W/tmp/fidx-$tag" "$tag" "$Lg.log" ${envs//,/ } -- $PICS
    v=$(same "$Lg.log.sums" "$REF/f-$tag.sums")
    n=$(grep -a -c '^gcheck picture' "$Lg.log")
    if grep -q '^FIDBENCH-OK: 14 of 14 pictures drawn, 0 failures' "$Lg.log" && cmp -s "$Lg.log.sums" "$REF/f-$tag.sums" &&
       { [ "$tag" != guichk ] || [ "$n" -gt 0 ]; }; then
      rg_item "$name" PASSED "FIDBENCH-OK 14 of 14 (${envs//,/ }, GUI cache $(grep -a -m1 '^GUI cache:' "$Lg.log" | cut -d' ' -f3)); $(wc -l < "$Lg.log.sums") files, $v$([ "$tag" = guichk ] && echo "; the copied tiles checked in $n pictures, none differing")"
    else
      rg_item "$name" FAILED "$(grep -a -E '^(FIDBENCH|FAIL|gcheck)' "$Lg.log" | head -n 2 | tr '\n' ' ' | cut -c1-160); files: $v"
    fi
  done
  # the mutant: the tiles of the first row copied; the check of the cache must see tiles that differ
  if mutant guicache "$TS/mut-guicache-first-row.py" dvbridge_source.c && rg_bridge "$RG_W/mut/guicache" "$L" "$F" "$O/fidbench-gc.c" "$O/fb-mut" "$SRC"; then
    fid_run "$O/fb-mut" "$RG_W/tmp/fidx-mut" guichk "$O/mut.log" FB_SOURCE=1 FB_GUI=1 FB_GCHECK=1 -- $PICS
    n=$(grep -a 'gcheck picture' "$O/mut.log" | grep -c -v 'differ 0$')
    if [ "$n" -gt 0 ] && grep -q '^FIDBENCH-FAILED' "$O/mut.log"; then rg_item fid-guicache-mutant PASSED "caught: tiles that differ in $n pictures, FIDBENCH-FAILED; $(diff "$REF/f-guichk.sums" "$O/mut.log.sums" | grep -c '^>') files differ from f-guichk.sums"
    else rg_item fid-guicache-mutant FAILED "not caught: $(grep -a -E '^(FIDBENCH|gcheck)' "$O/mut.log" | head -n 3 | tr '\n' ' ' | cut -c1-200)"; fi
  else rg_item fid-guicache-mutant FAILED "the mutant no longer applies or does not build: bring tests/render/mut-guicache-first-row.py up to date"; fi
  rg_rm "$RG_W/mut/guicache" "$O/fb" "$O/fb-mut"
}

# Dolby Vision for output as HDR10 copied into a 1920x1080 window within the area of the frame (Kodi's
# CopyConversion(), dvbridge_gl_copy_area()), in full and limited range; MUT=1 copies at the place instead
stage_hdr10area() {
  local K L F O p ok=0 m
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  [ -f "$DATA/p1200/meta.bin" ] || { rg_item hdr10-area FAILED "no pictures (stage data)"; return 1; }
  O=$RG_W/hdr10area; rg_fresh "$O"
  rg_bridge "$K" "$L" "$F" "$TS/hdr10area.c" "$O/hdr10area" "$SRC" || { rg_item hdr10-area FAILED "did not build: $(tail -n 3 "$O/hdr10area.build.log" | tr '\n' ' ')"; return 1; }
  for p in 1200 240; do
    rg_log "$O/p$p.log" gpu nice -n 19 timeout 900 "$O/hdr10area" "$DATA" "$p"
    [ "$(rg_exit "$O/p$p.log")" = 0 ] && [ "$(grep -a -c '^FAIL' "$O/p$p.log")" = 0 ] && grep -a -q '^HDR10AREA-PASSED' "$O/p$p.log" && ok=$((ok + 1))
  done
  rg_log "$O/mut.log" gpu MUT=1 nice -n 19 timeout 900 "$O/hdr10area" "$DATA" 1200
  m=$(grep -a -c '^FAIL:' "$O/mut.log")
  if [ $ok = 2 ] && [ "$m" -gt 0 ] && grep -a -q '^HDR10AREA-FAILED' "$O/mut.log"; then
    rg_item hdr10-area PASSED "pictures 1200 and 240: nothing outside the area written, inside the words of a renderer of its own, black where a repeated picture does not cover, in full and limited range; copied at the place (MUT=1): $m checks fail"
  else
    rg_item hdr10-area FAILED "$ok of 2 pictures passed ($(grep -a -h -m1 -E '^(FAIL|HDR10AREA)' "$O"/p*.log | tr '\n' ' ' | cut -c1-120)); MUT=1: $m failing"
  fi
}

# the frame that sets the Dolby Vision signal up when a video opens (CDVBridgeGLES::DrawStartSignal()), read by the
# CCM 001 reader; fresh and after a session; and a renderer that does not commit (mutant)
stage_startsignal() {
  local K L F O M v
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  O=$RG_W/startsignal; rg_fresh "$O"
  rg_bridge "$K" "$L" "$F" "$TS/start_signal_test.c" "$O/t" "$SRC" || { rg_item start-signal FAILED "did not build: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ')"; return 1; }
  rg_log "$O/fresh.log" gpu nice -n 19 timeout 600 "$O/t"
  rg_log "$O/session.log" gpu TEST_AFTER_SESSION=1 nice -n 19 timeout 600 "$O/t"
  for v in "start-signal fresh" "start-signal-session session"; do
    set -- $v
    v=$(rg_pass "$O/$2.log" '^START-SIGNAL-OK: [1-9][0-9]* checks, 0 failed$')
    rg_item "$1" "$(rg_say "$v")" "$(rg_rest "$v")$([ "$2" = session ] && echo " (after a native output before it)")"
  done
  if mutant nocommit "$TS/mut-no-commit.py" dvbridge_render.c && rg_bridge "$RG_W/mut/nocommit" "$L" "$F" "$TS/start_signal_test.c" "$O/t-mut" "$SRC"; then
    rg_log "$O/mut.log" gpu TEST_AFTER_SESSION=1 nice -n 19 timeout 600 "$O/t-mut"
    v=$(rg_fails "$O/mut.log" -)
    rg_item start-signal-no-commit "$(rg_say "$v")" "a renderer that does not commit the frame (mutant), after a session: $(rg_rest "$v")"
  else rg_item start-signal-no-commit FAILED "the mutant no longer applies or does not build: bring tests/render/mut-no-commit.py up to date"; fi
  rg_rm "$RG_W/mut/nocommit"
}

# layers in textures larger than their pictures (a decoder's surface): refused, never drawn (fail-closed); the same
# bench unpadded gives the bytes of the plain one; the import that takes them (mutant) draws them
stage_padding() {
  local K L F O c tag envs pad ni=0 un=0 detail="" m
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  [ -f "$DATA/p3/meta.bin" ] || { rg_item padded-layers FAILED "no pictures (stage data)"; return 1; }
  O=$RG_W/padding; rg_fresh "$O" "$O/inc"
  $RG_PY "$TS/mkpad.py" "$SRC/fidbench.c" "$SRC/upload.h" "$O/inc" > "$O/mkpad.log" 2>&1 || { rg_item padded-layers FAILED "mkpad.py no longer applies to src/fidbench.c or src/upload.h: $(tail -n 1 "$O/mkpad.log")"; return 1; }
  rg_bridge "$K" "$L" "$F" "$O/inc/fidbench_pad.c" "$O/fp" "$O/inc:$SRC" || { rg_item padded-layers FAILED "did not build: $(tail -n 3 "$O/fp.build.log" | tr '\n' ' ')"; return 1; }
  for c in src0:FB_SOURCE=1 cnv0:FB_SOURCE=0 resh:FB_CCM=0 half:FB_SOURCE=1,FB_HALF=1 halfc:FB_SOURCE=0,FB_HALF=1; do
    tag=${c%%:*}; envs=${c#*:}
    for pad in 0 1; do
      # shellcheck disable=SC2086
      fid_run "$O/fp" "$RG_W/tmp/pad-$tag-$pad" "$tag" "$O/$tag-$pad.log" ${envs//,/ } FB_PADW=$((pad * 64)) FB_PADH=$((pad * 8)) -- 3 240 1200 2160
    done
    # unpadded: the files of the plain bench (src0, cnv0, resh: the lines of the reference sums of these pictures;
    # half, halfc: the plain bench run the same way)
    case $tag in
      half|halfc)
        # shellcheck disable=SC2086
        fid_run "$(bin fidbench)" "$RG_W/tmp/pad-$tag-plain" "$tag" "$O/$tag-plain.log" ${envs//,/ } -- 3 240 1200 2160
        cp "$O/$tag-plain.log.sums" "$O/$tag-want.sums" ;;
      *) grep -E -- "-p(3|240|1200|2160)-" "$REF/f-$tag.sums" > "$O/$tag-want.sums" ;;
    esac
    cmp -s "$O/$tag-0.log.sums" "$O/$tag-want.sums" && [ -s "$O/$tag-want.sums" ] && un=$((un + 1))
    [ "$(grep -a -c 'not imported' "$O/$tag-1.log")" = 4 ] && ni=$((ni + 1))
    detail="$detail $tag: unpadded $(cmp -s "$O/$tag-0.log.sums" "$O/$tag-want.sums" && echo same || echo DIFFERS), padded refused $(grep -a -c 'not imported' "$O/$tag-1.log") of 4;"
  done
  if mutant padded "$TS/mut-padded-import.py" dvbridge_gl_frame.c && rg_bridge "$RG_W/mut/padded" "$L" "$F" "$O/inc/fidbench_pad.c" "$O/fp-mut" "$O/inc:$SRC"; then
    fid_run "$O/fp-mut" "$RG_W/tmp/pad-mut" src0 "$O/mut.log" FB_SOURCE=1 FB_PADW=64 FB_PADH=8 -- 3 240 1200 2160
    m=$(grep -a -c 'not imported' "$O/mut.log")
  else m=mutant-not-applied; fi
  rg_rm "$RG_W/mut/padded" "$O/fp" "$O/fp-mut"
  if [ $un = 5 ] && [ $ni = 5 ] && [ "$m" = 0 ]; then
    rg_item padded-layers PASSED "layers 64x8 samples larger than their pictures refused in the 4 pictures of the 5 configurations, unpadded the plain bench's bytes; an import that takes them (mutant) draws them:$detail"
  else
    rg_item padded-layers FAILED "unpadded the same in $un of 5, padded refused in $ni of 5, the mutant refused $m:$detail"
  fi
}

# every C file of tools/dvbridge compiles without a warning with -Wall -Wextra (as the bridge's own check of new
# code did); an unused variable put in on purpose must be seen
stage_wextra() {
  local K L F O GL VK f n=0 bad=0 w list="" CF
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  GL=$(rg_glinc) || rg_fail "GL headers"; VK=$(rg_vkinc)
  O=$RG_W/wextra; rg_fresh "$O" "$O/inc"
  # dvbridge_dmabuf.c includes <libdrm/drm_fourcc.h>: the build folder's libdrm headers, and only them
  ln -sfn "$REGRESS_LE_BUILD/toolchain/x86_64-libreelec-linux-gnu/sysroot/usr/include/libdrm" "$O/inc/libdrm"
  $RG_PY "$RG_REGRESS/oracle/pack_sources.py" "$K/tools/dvbridge" "$O/inc" > /dev/null || rg_fail "pack_sources.h"
  CF="-std=gnu11 -O1 -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -Wno-missing-field-initializers -fsyntax-only"
  cc1() { # <file> <log>
    # shellcheck disable=SC2086
    CPATH=$(rg_vastub) gcc $CF -I"$L/include" -I"$F/include" -I"$GL" -I"$VK" -I"$K/tools/dvbridge" -I"$O/inc" "$1" > "$2" 2>&1
  }
  for f in "$K"/tools/dvbridge/*.c; do
    n=$((n + 1))
    cc1 "$f" "$O/$(basename "$f").log"; rc=$?; w=$(grep -c 'warning:' "$O/$(basename "$f").log")
    if [ $rc != 0 ]; then bad=$((bad + 1)); list="$list $(basename "$f") (errors)"
    elif [ "$w" != 0 ]; then bad=$((bad + 1)); list="$list $(basename "$f") ($w warnings)"; fi
  done
  cp "$K/tools/dvbridge/dvbridge_render.c" "$O/inc/mut_render.c"
  printf '\nvoid dvbridge_test_probe(void);\nvoid dvbridge_test_probe(void)\n{\n  int unused_probe;\n}\n' >> "$O/inc/mut_render.c"
  cc1 "$O/inc/mut_render.c" "$O/mut.log"; w=$(grep -c 'warning:' "$O/mut.log")
  if [ $bad = 0 ] && [ "$w" -ge 1 ]; then rg_item cc-wextra PASSED "$n files of tools/dvbridge without a warning under -Wall -Wextra; an unused variable put in on purpose: $w warning(s)"
  else rg_item cc-wextra FAILED "$bad of $n files with warnings or errors:$list; the probe gave $w warning(s) (see logs in $O)"; fi
}

# profile 8.4 (a base layer in HLG) through the bridge's render test: an RPU that declares ST 2084 composed as the
# render test's own runs; one that declares a gamma signal refused natively and for output as HDR10 (transfer 2),
# never by libplacebo's reshaping; a base layer in BT.1886 composed by clause 5.5; and the bridge that does not
# tell libplacebo the transfer (mutant) composes the gamma one as if ST 2084
P84_GAMMA="39322 15867 228 1383604"
stage_p84() {
  local K L F O fail=0
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  O=$RG_W/p84; rg_fresh "$O"
  check() { if [ "$1" = 1 ]; then echo "ok:   $2"; else echo "FAIL: $2"; fail=1; fi; }
  yes() { "$@" > /dev/null && echo 1 || echo 0; }
  run84() { # <name> <binary> <first step pictures> <env...>
    local n=$1 b=$2 a=$3
    shift 3
    # shellcheck disable=SC2086
    env $RG_GPU_ENV "$@" nice -n 19 timeout 2400 "$b" "$IN/bl_el.mkv" $a > "$O/$n.log" 2> "$O/$n.err" < /dev/null
    echo "$n: exit $?; $(grep -a -E '^(ALL PASSED|FAILED)' "$O/$n.log" | head -n 1); refused $(grep -a -c 'P84: refused' "$O/$n.log")"
    rt_lines "$O/$n.log" "$O/$n.lines.all"; grep -a -v 'P84' "$O/$n.lines.all" > "$O/$n.lines"
  }
  drawn_none() { ! grep -a -E '^picture [0-9]+[^:]*: margins' "$O/$1.log" | grep -a -v -q 'composed -- [0-9a-f]* early [0-9] | direct -- '; }
  {
    $RG_PY "$TS/p84_mkrt.py" "$TS/render_test.c" "$O/rt84.c" || echo "FAIL: p84_mkrt.py no longer applies to render_test.c"
    rg_bridge "$K" "$L" "$F" "$O/rt84.c" "$O/rt84" || { echo "FAIL: build"; tail -n 10 "$O/rt84.build.log"; }
    if mutant basehlg "$TS/mut-base-hlg-unknown.py" dvbridge_render.c; then
      rg_bridge "$RG_W/mut/basehlg" "$L" "$F" "$O/rt84.c" "$O/rt84-mut" || echo "FAIL: build of the mutant"
    else echo "FAIL: the mutant mut-base-hlg-unknown.py no longer applies"; fi
    rg_rm "$RG_W/mut/basehlg"
    run84 A "$O/rt84" "3 24 6" DV_BASE_TRC=hlg
    check $(yes cmp -s "$O/A.lines" "$REF/rt-ccm.lines") "A: HLG with an RPU that declares PQ: every line as ref/render/rt-ccm.lines ($(wc -l < "$O/A.lines") lines)"
    check $(yes grep -a -q '^ALL PASSED' "$O/A.log") "A: every check of the render test passed"
    check $([ "$(grep -a -c 'P84: refused' "$O/A.log")" = 0 ] && echo 1 || echo 0) "A: nothing refused"
    check $(yes grep -a -q 'a base layer in HLG, whose RPU declares its HDR picture in ST 2084' "$O/A.err") "A: libplacebo says how it composed it"
    run84 B "$O/rt84" "3 24 2" DV_BASE_TRC=hlg DV_SIGNAL_EOTF="$P84_GAMMA"
    check $(yes drawn_none B) "B: HLG, the RPU declaring a gamma signal: no picture drawn natively"
    check $(yes grep -a -q 'P84: the transport refuses the metadata: the colour metadata do not have the signal of the tunnel' "$O/B.log") "B: natively, the transport refuses its metadata"
    check $(yes grep -a -q 'for output as HDR10: not drawn, refused transfer 2' "$O/B.log") "B: for output as HDR10 refused, transfer 2 (HLG)"
    check $(yes grep -a -q 'does not declare its HDR picture in SMPTE ST 2084' "$O/B.err") "B: libplacebo says why"
    check $(yes bash -c "! grep -a -q 'composed by the reshaping of libplacebo' '$O/B.err'") "B: never composed by libplacebo's reshaping"
    run84 C "$O/rt84" "3 24 6" DV_BASE_TRC=hlg DV_CCM=0
    check $(yes cmp -s "$O/C.lines" "$REF/rt-resh.lines") "C: HLG, reshaping, an RPU that declares PQ: every line as ref/render/rt-resh.lines ($(wc -l < "$O/C.lines") lines)"
    check $([ "$(grep -a -c 'P84: refused' "$O/C.log")" = 0 ] && echo 1 || echo 0) "C: nothing refused"
    run84 D "$O/rt84" "3 24 2" DV_BASE_TRC=hlg DV_CCM=0 DV_SIGNAL_EOTF="$P84_GAMMA"
    check $(yes grep -a -q 'for output as HDR10: not drawn, refused transfer 2' "$O/D.log") "D: for output as HDR10 refused (transfer 2)"
    check $(yes grep -a -q 'composer of CCM 001 is off' "$O/D.err") "D: libplacebo says the composer is off"
    run84 E "$O/rt84" "3 24 2" DV_BASE_TRC=sdr
    check $(yes grep -a -q 'clauses 5.4 and 5.5 do' "$O/E.err") "E: SDR (BT.1886): composed with clause 5.5"
    check $([ "$(grep -a -c 'P84: refused' "$O/E.log")" = 0 ] && echo 1 || echo 0) "E: nothing refused"
    if [ -x "$O/rt84-mut" ]; then
      run84 F "$O/rt84-mut" "3 24 2" DV_BASE_TRC=hlg DV_SIGNAL_EOTF="$P84_GAMMA"
      check $(yes grep -a -q 'for output as HDR10: drawn, refused transfer 0, composed 1' "$O/F.log") "F: the bridge that does not tell libplacebo the transfer (mutant): the gamma one drawn for output as HDR10, composed as if PQ, nothing refused (B refuses it)"
    else echo "FAIL: F not run (the mutant did not build)"; fail=1; fi
    echo "fail=$fail"
  } > "$O/p84.log" 2>&1
  cat "$O/p84.log"
  if [ "$(grep -c '^fail=0$' "$O/p84.log")" = 1 ]; then rg_item p84-hlg-render PASSED "fail=0, $(grep -c '^ok:' "$O/p84.log") checks (A, C as the render test's own lines; B, D refused with transfer 2; E composed by clause 5.5; F the mutant composes as if PQ)"
  else rg_item p84-hlg-render FAILED "$(grep -c '^FAIL' "$O/p84.log") failing: $(grep '^FAIL' "$O/p84.log" | head -n 3 | cut -c1-80 | tr '\n' ';')"; fi
  rg_rm "$O/rt84" "$O/rt84-mut"
}

# Kodi's decisions around the bridge, pure host tests with their mutants: a dual-mode DisplayPort connector of
# nvidia-drm (NvidiaDualMode.h, ModeChangeHold.h, DRMCommittedMode.h), the start signal of a video
# (DVStartSignal.h), the rules for a base layer in HLG (DVPlaybackPolicy.h)
stage_hostpol() {
  local K GB O t v
  K=$(rg_kodi) || rg_fail "Kodi tree"; GB=$K/xbmc/windowing/gbm
  O=$RG_W/hostpol; rg_fresh "$O"
  hostrun() { # <item> <std> <test> <ERE of the line that says it passed> <include folders...>
    local n=$1 std=$2 t=$3 re=$4 inc="" d
    shift 4
    for d in "$@"; do inc="$inc -I$d"; done
    # shellcheck disable=SC2086
    rg_log "$O/$n.log" bash -c "g++ -std=$std -Wall -Wextra -Werror $inc '$t' -o '$O/$n' && '$O/$n'"
    v=$(rg_pass "$O/$n.log" "$re" '^(FAIL|BAD)')
    rg_item "$n" "$(rg_say "$v")" "$(rg_rest "$v")"
  }
  mutrun() { # <item> <mutation script> <test>
    rg_log "$O/$1.log" $RG_PY "$2" "$K" "$3" "$O/work-$1"
    local c a
    c=$(grep -a -m1 '^MUTATIONS:' "$O/$1.log")
    a=$(grep -a -c -E '^(MUTATION NOT APPLIED|NOT CAUGHT)' "$O/$1.log")
    if [ "$a" = 0 ] && echo "$c" | grep -q -E '^MUTATIONS: ([0-9]+) of \1 caught$'; then rg_item "$1" PASSED "$c"
    else rg_item "$1" FAILED "${c:-no MUTATIONS line}; $(grep -a -E '^(MUTATION NOT APPLIED|NOT CAUGHT)' "$O/$1.log" | head -n 3 | tr '\n' ';' | cut -c1-200)"; fi
  }
  hostrun dpdual c++20 "$TS/dpdual_test.cpp" '^DPDUAL-OK: [1-9][0-9]* checks, 0 failed$' "$GB" "$GB/drm" "$K/xbmc"
  mutrun dpdual-mutants "$TS/dpdual_mut.py" "$TS/dpdual_test.cpp"
  hostrun dvstartsignal c++17 "$TS/dvstartsignal_test.cpp" '^DVSTARTSIGNAL-OK: [1-9][0-9]* checks, 0 failed$' "$GB" "$GB/drm" "$K/xbmc"
  mutrun dvstartsignal-mutants "$TS/dvstartsignal_mut.py" "$TS/dvstartsignal_test.cpp"
  hostrun policy84 c++20 "$TS/policy84_test.cpp" '^ALL PASSED \(0 failed\)$' "$K/xbmc/cores/VideoPlayer/DVDCodecs/Video" "$K/xbmc"
  mutrun policy84-mutants "$TS/policy84_mut.py" "$TS/policy84_test.cpp"
}

# the IPT tunnel (dvbridge_ipt.h, the IPT pass of dvbridge_source.c): the 14 pictures against an IPT conversion in
# float64 and float32 of the exact composed planes (src/ccm_ref.c; ipt_check.py, ipt_eval.py); the direct and the
# composed way the same bytes; the compute pass of the tunnel (9c, as Kodi asks for it by default) and its fragment
# passes (9a and 9b) the same bytes, each saying which made the pictures; the GUI over it; a profile 5 picture taken
# from the matrices of its RPU to those of the tunnel (a licensed core's), the direct and the composed way the same
# bytes, and decoded as the picture as composed is; every picture of these byte for byte as ref/render/ipt-bytes.sha256
# (ipt-bytes: the bytes of the tunnel, which a change that makes its passes lighter keeps); nine mutants that these
# must see
# (PQ from the tables of pass 9, 2026-11; with PQ computed in the shader, "I 0.043% off max 1 | P 0.029% max 1 | T
# 0.036% max 1", and with the matrices of the RPUs of profile 5 in the tunnel before that, "I 0.036% off max 1 | P
# 0.034% max 1 | T 0.041% max 1": the shares move with the rounding of the matrices and of PQ, the maximum of one code
# is the target, and a change of the shares is a change of the tunnel's arithmetic that is explained before this is)
IPT_F64="I 0.008% off max 1 | P 0.007% max 1 | T 0.005% max 1"
stage_ipt() {
  local K L F O p v n m d5 bad
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  [ -f "$DATA/p3/meta.bin" ] || { rg_item ipt-oracle FAILED "no pictures (stage data)"; return 1; }
  O=$RG_W/ipt; rg_fresh "$O"
  # the exact composed planes of clause 5.4 (ccm_ref.c), checked against ref/render/ccm-ref.sha256
  gcc -O2 -Wall -o "$O/ccm_ref" "$SRC/ccm_ref.c" || rg_fail "ccm_ref"
  for p in $PICS; do
    [ -f "$DATA/p$p/ccmC_cr.u16" ] || "$O/ccm_ref" "$DATA/p$p" "$DATA/p$p/ccmC" > "$O/ccm_ref-p$p.log" 2>&1 || echo "FAIL: ccm_ref p$p"
  done
  v=$( cd "$DATA" && sha256sum -c "$REF/ccm-ref.sha256" 2>&1 | grep -c ': OK$' )
  cp "$SRC/fidbench.c" "$O/fidbench-ipt.c"
  rg_edit "$O/fidbench-ipt.c" "$TS/fidbench-ipt.py" > "$O/edit.log" 2>&1 || { rg_item ipt-oracle FAILED "fidbench-ipt.py no longer applies: $(tail -n 1 "$O/edit.log")"; return 1; }
  rg_bridge "$K" "$L" "$F" "$O/fidbench-ipt.c" "$O/fb" "$SRC" || { rg_item ipt-oracle FAILED "did not build: $(tail -n 3 "$O/fb.build.log" | tr '\n' ' ')"; return 1; }
  ipt_run() { # <tag> <binary> <pictures> <env...>
    local tag=$1 b=$2 pics=$3
    shift 3
    rg_fresh "$O/$tag"
    # shellcheck disable=SC2086
    rg_log "$O/$tag.log" gpu "$@" nice -n 19 timeout 3000 "$b" "$DATA" "$O/$tag" "$tag" $pics
  }
  # computed <log> <0|1>: how many pictures of a run say that the compute pass did (1) or did not (0) convert them
  computed() { grep -a -c -E "^picture [0-9]+: IPT 1, computed $2\$" "$1"; }
  # ipt_sums <folder> <tag> <label>: the SHA256 of every picture that a run wrote, each named <label>:p<N>-<way>.rgba,
  # into $O/bytes.sums (ipt-bytes)
  ipt_sums() { ( cd "$O/$1" && sha256sum "$2"-p*.rgba ) | sed "s/ \*\?$2-/ $3:/" >> "$O/bytes.sums"; }
  : > "$O/bytes.sums"
  # --- ipt-oracle and ipt-ways: the 14 pictures, with the compute pass of the tunnel as Kodi asks for it
  ipt_run ipt "$O/fb" "$PICS" FB_SOURCE=1 FB_IPT=1 FB_COMPUTE=1
  # shellcheck disable=SC2086
  rg_log "$O/check.log" nice -n 19 $RG_PY "$TS/ipt_check.py" bridge "$DATA" "$O/ipt" ipt $PICS
  n=$(sed -n 's/^ALL vs float64 oracle: //p' "$O/check.log")
  if [ "$v" = 42 ] && grep -a -q '^FIDBENCH-OK: 14 of 14' "$O/ipt.log" && grep -a -q '^BRIDGE-IPT PASSED$' "$O/check.log" && [ "$n" = "$IPT_F64" ]; then
    rg_item ipt-oracle PASSED "14 pictures, the header of the licensed core's IPT; against the float64 oracle: $n; float32: $(sed -n 's/^ALL vs float32 oracle: //p' "$O/check.log"); ideal (reported): $(sed -n 's/^ALL vs ideal: //p' "$O/check.log"); the composed planes of ccm_ref.c as ref/render/ccm-ref.sha256 (42 files)"
  else
    rg_item ipt-oracle FAILED "ccm_ref planes $v of 42 as the reference; $(grep -a -E '^(FIDBENCH|BRIDGE-IPT)' "$O/ipt.log" "$O/check.log" | cut -d: -f2- | tr '\n' ' '); float64: ${n:-none} (want $IPT_F64); $(rg_last "$O/check.log")"
  fi
  # shellcheck disable=SC2086
  bad=$($RG_PY - "$O/ipt" $PICS <<'PY'
import sys
d, pics = sys.argv[1], sys.argv[2:]
bad = 0
for n in pics:
    a = open('%s/ipt-p%s-direct.rgba' % (d, n), 'rb').read()
    b = open('%s/ipt-p%s-composed.rgba' % (d, n), 'rb').read()
    bad += a != b or not a
print(bad)
PY
)
  [ "$bad" = 0 ] && rg_item ipt-ways PASSED "the IPT tunnel of the direct and the composed way the same bytes in all 14 pictures" \
    || rg_item ipt-ways FAILED "${bad:-?} of 14 pictures differ between the direct and the composed way"
  # --- ipt-forms: the 14 pictures by the fragment passes of the tunnel (compute forms not asked for, as on a GPU
  # without OpenGL ES 3.1): the same bytes as by its compute pass, and each run made by the pass it says
  ipt_run frag "$O/fb" "$PICS" FB_SOURCE=1 FB_IPT=1 FB_COMPUTE=0
  # shellcheck disable=SC2086
  rg_log "$O/forms.log" nice -n 19 $RG_PY "$TS/ipt_check.py" same "$O/ipt" ipt "$O/frag" frag direct.rgba $PICS
  local c1 c0
  c1=$(computed "$O/ipt.log" 1); c0=$(computed "$O/frag.log" 0)
  if [ "$c1" = 14 ] && [ "$c0" = 14 ] && grep -a -q '^SAME PASSED$' "$O/forms.log"; then
    rg_item ipt-forms PASSED "the compute pass made the 14 pictures with the compute forms asked for, the fragment passes without; the same bytes"
  else
    rg_item ipt-forms FAILED "by the compute pass: $c1 of 14 (asked), by the fragment passes: $c0 of 14 (not asked); $(grep -a -m1 '^SAME' "$O/forms.log")"
  fi
  ipt_sums ipt ipt ipt; ipt_sums frag frag frag
  rg_rm "$O/ipt" "$O/frag"
  # --- ipt-gui: the GUI over the IPT tunnel; every pixel not drawn over as the direct way
  ipt_run gui "$O/fb" "51 960 2640" FB_SOURCE=1 FB_IPT=1 FB_COMPUTE=1 FB_GUI=2
  rg_log "$O/gui-check.log" nice -n 19 $RG_PY "$TS/ipt_check.py" gui "$O/gui" gui 51 960 2640
  v=$(rg_pass "$O/gui-check.log" '^GUI PASSED$')
  rg_item ipt-gui "$(rg_say "$v")" "the pixels the GUI does not reach as the direct way, pictures 51 960 2640: $(rg_rest "$v")"
  ipt_sums gui gui gui
  rg_rm "$O/gui"
  # --- ipt-p5: a profile 5 picture (its base layer is IPT-PQ-c2 in the matrices of its RPU): with the tunnel asked,
  # in the matrices of the tunnel, the direct and the composed way the same bytes, and decoded from its header as the
  # picture as composed is decoded from its own
  d5=$O/data5/p1; mkdir -p "$d5"
  $RG_PY - "$IN/p5-chart-bl.yuv" "$d5" <<'PY'
import sys
W, H = 3840, 2160
raw = open(sys.argv[1], 'rb').read()
y, u = raw[:W * H * 2], raw[W * H * 2:W * H * 2 + W * H // 2]
v = raw[W * H * 2 + W * H // 2:]
d = sys.argv[2]
for layer in ('bl', 'el'):
    for name, p in zip('yuv', (y, u, v)):
        open('%s/%s_%s.u16' % (d, layer, name), 'wb').write(p)
open(d + '/meta.txt', 'w').write('bl.width 3840\nbl.height 2160\nel.width 3840\nel.height 2160\n'
                                 'bl.chroma_location 1\nel.chroma_location 1\nbl.pts 0\nel.pts 0\n')
PY
  cp "$IN/p5-chart.meta" "$d5/meta.bin"
  for m in 0 1; do
    rg_fresh "$O/p5-$m"
    rg_log "$O/p5-$m.log" gpu FB_SOURCE=1 FB_NOEL=1 FB_IPT=$m FB_COMPUTE=1 nice -n 19 timeout 1800 "$O/fb" "$O/data5" "$O/p5-$m" p5 1
  done
  n=0; for m in 0 1; do cmp -s "$O/p5-$m/p5-p1-direct.rgba" "$O/p5-$m/p5-p1-composed.rgba" && [ -s "$O/p5-$m/p5-p1-direct.rgba" ] && n=$((n + 1)); done
  rg_log "$O/p5-check.log" nice -n 19 $RG_PY "$TS/ipt_check.py" p5 "$O/p5-0" p5 "$O/p5-1" p5 1
  [ "$n" = 2 ] && grep -a -q '^FIDBENCH-OK' "$O/p5-1.log" && grep -a -q '^P5-IPT PASSED$' "$O/p5-check.log" &&
    rg_item ipt-p5 PASSED "the profile 5 chart: the direct and the composed way the same bytes, asked or not; $(grep -a -m1 '^p1 ' "$O/p5-check.log" | sed 's/^p1 *//')" \
    || rg_item ipt-p5 FAILED "$n of 2 ways the same; $(grep -a -m1 -E '^(p1 |P5-IPT|Traceback)' "$O/p5-check.log"); $(rg_last "$O/p5-1.log")"
  # ... and the conversion of profile 5 through the RGBtoLMS of BT.2020 in place of its RPU's (a mutant): caught
  if mutant ipt-p5lms "$TS/mut-ipt-p5lms.py" dvbridge_source.c &&
     rg_bridge "$RG_W/mut/ipt-p5lms" "$L" "$F" "$O/fidbench-ipt.c" "$O/fb-p5lms" "$SRC"; then
    rg_fresh "$O/p5-m"
    rg_log "$O/p5-m.log" gpu FB_SOURCE=1 FB_NOEL=1 FB_IPT=1 FB_COMPUTE=1 nice -n 19 timeout 1800 "$O/fb-p5lms" "$O/data5" "$O/p5-m" p5 1
    rg_log "$O/p5-m-check.log" nice -n 19 $RG_PY "$TS/ipt_check.py" p5 "$O/p5-0" p5 "$O/p5-m" p5 1
    grep -a -q '^P5-IPT FAILED$' "$O/p5-m-check.log" &&
      rg_item ipt-p5-mutant PASSED "profile 5 converted through the RGBtoLMS of BT.2020: caught, $(grep -a -m1 '^p1 ' "$O/p5-m-check.log" | sed 's/^p1 *//' | cut -c1-150)" ||
      rg_item ipt-p5-mutant FAILED "profile 5 converted through the RGBtoLMS of BT.2020: not caught; $(grep -a -m1 -E '^(p1 |P5-IPT|Traceback)' "$O/p5-m-check.log")"
  else rg_item ipt-p5-mutant FAILED "the mutant no longer applies or does not build"; fi
  ipt_sums p5-1 p5 p5
  rg_rm "$O/p5-0" "$O/p5-1" "$O/p5-m" "$O/data5" "$O/fb-p5lms" "$RG_W/mut/ipt-p5lms"
  # --- ipt-bytes: the pictures of the tunnel above (the 14 by its compute and by its fragment passes, the three with
  # the GUI over them, the profile 5 chart), byte for byte as ref/render/ipt-bytes.sha256. The oracle counts the codes
  # off as shares rounded to a thousandth of a percent, which a change of a few codes of a picture can leave as they
  # were; this sees every byte. Made from the tunnel of 1.2.3 before its passes were made lighter (the same bytes);
  # a change of its arithmetic changes the file, and says why.
  sort -k 2 "$O/bytes.sums" > "$O/bytes.sorted"
  v=$(same "$O/bytes.sorted" "$REF/ipt-bytes.sha256") &&
    rg_item ipt-bytes PASSED "every picture of the tunnel above $v" || rg_item ipt-bytes FAILED "$v"
  # --- ipt-mutants, each run on pictures 51 and 960 by both forms of the tunnel, and caught by the check it is
  # written for: "oracle" where the checker fails, or where those pictures are not as far from the float64 oracle as
  # the bridge as it is puts them (the lines of check.log: ipt-oracle); "forms" where the two forms differ, or a run
  # was not made by the pass it asked for (ipt-forms). A coefficient of the matrix of the tunnel and Cb and Cr swapped
  # (oracle), the EOTF table read one cell off (oracle), the OETF table without the low part of its values (oracle:
  # every code within one, the shares of codes off grown), the compute pass rounding the chroma of the odd pixels down
  # (forms), the compute pass never used (forms), the I of a pixel rounded up from 0.49999 of a code in place of 0.5
  # (bytes: a few codes of each picture; on pictures 51 and 960 the shares of the oracle move too), the cell of the
  # OETF table for 0 and below and the cell of the EOTF table below 2^-22 with a quadratic that is not 0 (bytes: the
  # lookups take t from the bits of any value, and count on those cells to make it count for nothing)
  v=""; n=0
  f64() { grep -a -E "^p(51|960) " "$1" | sed 's/.*| vs float64 oracle: \([^|]*\) | vs ideal.*/\1/'; }
  # (at the same time, and what is said of each in this order)
  one_ipt_mutant() { # <name> <its edit> <file> <the check it is written for>
    local t=$1 m=$3 w=$4 v="" caught
    if mutant "ipt-$t" "$2" "$m" && rg_bridge "$RG_W/mut/ipt-$t" "$L" "$F" "$O/fidbench-ipt.c" "$O/fb-$t" "$SRC"; then
      ipt_run "mut-$t" "$O/fb-$t" "51 960" FB_SOURCE=1 FB_IPT=1 FB_COMPUTE=1
      ipt_run "mutf-$t" "$O/fb-$t" "51 960" FB_SOURCE=1 FB_IPT=1 FB_COMPUTE=0
      rg_log "$O/mut-$t-check.log" nice -n 19 $RG_PY "$TS/ipt_check.py" bridge "$DATA" "$O/mut-$t" "mut-$t" 51 960
      rg_log "$O/mut-$t-forms.log" nice -n 19 $RG_PY "$TS/ipt_check.py" same "$O/mut-$t" "mut-$t" "$O/mutf-$t" "mutf-$t" direct.rgba 51 960
      caught=""
      if grep -a -q '^BRIDGE-IPT FAILED$' "$O/mut-$t-check.log" ||
         { [ -n "$(f64 "$O/check.log")" ] && [ "$(f64 "$O/mut-$t-check.log")" != "$(f64 "$O/check.log")" ]; }; then caught="oracle"; fi
      if ! grep -a -q '^SAME PASSED$' "$O/mut-$t-forms.log" || [ "$(computed "$O/mut-$t.log" 1)" != 2 ] ||
         [ "$(computed "$O/mutf-$t.log" 0)" != 2 ]; then caught="${caught:+$caught }forms"; fi
      # (bytes: a picture of either form that is not as ref/render/ipt-bytes.sha256 has it)
      { ( cd "$O/mut-$t" && sha256sum "mut-$t"-p*.rgba ) | sed "s/ \*\?mut-$t-/ ipt:/"
        ( cd "$O/mutf-$t" && sha256sum "mutf-$t"-p*.rgba ) | sed "s/ \*\?mutf-$t-/ frag:/"; } > "$O/mut-$t.sums"
      if [ -s "$REF/ipt-bytes.sha256" ] && [ -s "$O/mut-$t.sums" ] &&
         grep -F -x -v -q -f "$REF/ipt-bytes.sha256" "$O/mut-$t.sums"; then caught="${caught:+$caught }bytes"; fi
      case " $caught " in *" $w "*) : > "$O/mut-$t.caught" ;; esac
      v=" $t (by $w): caught by ${caught:-nothing}, $(grep -a -m1 '^ALL vs float64' "$O/mut-$t-check.log" | cut -c1-90), $(grep -a -m1 '^BRIDGE-IPT' "$O/mut-$t-check.log"), $(grep -a -m1 '^SAME' "$O/mut-$t-forms.log"), computed $(computed "$O/mut-$t.log" 1) of 2;"
    else v=" $t: THE MUTANT NO LONGER APPLIES OR DOES NOT BUILD;"; fi
    printf '%s' "$v" > "$O/mut-$t.said"
    rg_rm "$O/mut-$t" "$O/mutf-$t" "$O/fb-$t" "$RG_W/mut/ipt-$t"
  }
  local m t w all=()
  for m in matrix:dvbridge_ipt.h:oracle swap:dvbridge_source.c:oracle eotfcell:dvbridge_source.c:oracle \
           oetflo:dvbridge_source.c:oracle computeodd:dvbridge_source.c:forms nocompute:dvbridge_source.c:forms \
           round:dvbridge_source.c:bytes oetfzero:dvbridge_source.c:bytes eotfzero:dvbridge_source.c:bytes; do
    t=${m%%:*}; w=${m##*:}; m=${m#*:}; m=${m%%:*}
    turn
    all+=("$t")
    one_ipt_mutant "$t" "$TS/mut-ipt-$t.py" "$m" "$w" &
  done
  wait
  for t in "${all[@]}"; do
    v="$v$(cat "$O/mut-$t.said" 2>&1)"
    [ ! -e "$O/mut-$t.caught" ] || n=$((n + 1))
  done
  [ "$n" = 9 ] && rg_item ipt-mutants PASSED "9 of 9 caught by the check each is written for:$v" || rg_item ipt-mutants FAILED "$n of 9 caught by their check:$v"
  rg_rm "$O/fb"
}

# profile 5, profile 7 FEL and profile 8.1 pictures with Kodi's GUI composited over them (the tree's shaders), packed
# as Kodi packs a frame with GUI elements, in seven modes (p5gui_test.c: its own checks): the frame hashes against
# ref/render/p5gui-<mode>.frames; with the GUI cache on, off, checked and at GUI level 1 the same frames; and a cache
# that copies the tiles of the metadata rows (mutant) caught by its check
P5GUI_MODES="bytes:bytes cache:cache cachemix:cachemix cache:cache-l1:P5GUI_LEVEL=1 cache:cache-l2:P5GUI_LEVEL=2 cache:cache-chk:P5GUI_GCHECK=1 cache:cache-off:P5GUI_GCACHE=0"
stage_p5gui() {
  local K L F O x m t e ok=0 same=0 detail="" n
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  O=$RG_W/p5gui; rg_fresh "$O"
  rg_bridge "$K" "$L" "$F" "$TS/p5gui_test.c" "$O/p" || { rg_item p5gui FAILED "did not build: $(tail -n 3 "$O/p.build.log" | tr '\n' ' ')"; return 1; }
  p5mode() { # <binary> <mode> <tag> <env or ->
    local e=$4
    [ "$e" = - ] && e=X=1
    rg_log "$O/p5-$3.log" gpu "$e" nice -n 19 timeout 3600 "$1" "$IN/bl_el.mkv" "$2" "$K/system/shaders/GLES/2.0" "$IN" "$IN"
    grep -a -E '^frame:' "$O/p5-$3.log" > "$O/p5-$3.frames"
  }
  for x in $P5GUI_MODES; do
    m=${x%%:*}; t=${x#*:}; e=-; case $t in *:*) e=${t#*:}; t=${t%%:*} ;; esac
    p5mode "$O/p" "$m" "$t" "$e"
    if [ "$(rg_exit "$O/p5-$t.log")" = 0 ] && [ "$(grep -a -c '^FAIL' "$O/p5-$t.log")" = 0 ] && grep -a -q '^ALL PASSED$' "$O/p5-$t.log"; then ok=$((ok + 1)); fi
    cmp -s "$O/p5-$t.frames" "$REF/p5gui-$t.frames" && [ -s "$O/p5-$t.frames" ] && same=$((same + 1))
    detail="$detail $t: $(wc -l < "$O/p5-$t.frames") frames;"
  done
  n=0; for t in cache-off cache-chk; do cmp -s "$O/p5-cache.frames" "$O/p5-$t.frames" && [ -s "$O/p5-$t.frames" ] && n=$((n + 1)); done
  # at GUI level 1 the frames over the profile 8.1 picture (no enhancement layer) go out converted, by design; the
  # others are the frames of level 0
  grep -v ' p8.1-' "$O/p5-cache.frames" > "$O/l0.frames"; grep -v ' p8.1-' "$O/p5-cache-l1.frames" > "$O/l1.frames"
  cmp -s "$O/l0.frames" "$O/l1.frames" && [ -s "$O/l1.frames" ] && n=$((n + 1))
  if [ $ok = 7 ] && [ $same = 7 ] && [ $n = 3 ]; then
    rg_item p5gui PASSED "7 of 7 modes ALL PASSED, 0 FAIL;$detail every frame list as ref/render/p5gui-*.frames; the cache off and checked the frames of the cache on, at GUI level 1 too but over the picture without an enhancement layer (converted by design)"
  else
    rg_item p5gui FAILED "$ok of 7 modes passed, $same of 7 frame lists as the references, $n of 3 invariants with the cache on held:$detail"
  fi
  if mutant p5cache "$TS/mut-guicache-first-row.py" dvbridge_source.c && rg_bridge "$RG_W/mut/p5cache" "$L" "$F" "$TS/p5gui_test.c" "$O/p-mut"; then
    p5mode "$O/p-mut" cache cache-chk-mut P5GUI_GCHECK=1
    n=$(grep -a 'cachecheck:' "$O/p5-cache-chk-mut.log" | grep -c -v 'differ 0$')
    if [ "$n" -gt 0 ] && grep -a -q '^FAILED' "$O/p5-cache-chk-mut.log"; then rg_item p5gui-cache-mutant PASSED "caught by the cache's check: $n frames with tiles that differ"
    else rg_item p5gui-cache-mutant FAILED "not caught: $(grep -a -E '^(ALL PASSED|FAILED|cachecheck)' "$O/p5-cache-chk-mut.log" | head -n 2 | tr '\n' ' ')"; fi
  else rg_item p5gui-cache-mutant FAILED "the mutant no longer applies or does not build"; fi
  rg_rm "$RG_W/mut/p5cache" "$O/p" "$O/p-mut"
}

# (3.0.1) what goes out read as dvbridge_render_sent() says, for who measures it (the video analyser): the planes against
# the bytes that are packed from them, code by code, and those of a frame drawn at once against the picture (p5gui_test.c,
# mode sent). Mutants: the lift that is packed after the planes not told, and the matrix of the metadata taken for one of
# R'G'B'
stage_sent() {
  local K L F O m text want n
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  O=$RG_W/sent; rg_fresh "$O"
  sent() { rg_log "$O/$2.log" gpu nice -n 19 timeout 1800 "$1" "$IN/bl_el.mkv" sent "$K/system/shaders/GLES/2.0" "$IN" "$IN"; }
  rg_bridge "$K" "$L" "$F" "$TS/p5gui_test.c" "$O/t" || { rg_item sent FAILED "did not build: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ')"; return 1; }
  sent "$O/t" sent; rg_rm "$O/t"
  if [ "$(rg_exit "$O/sent.log")" = 0 ] && [ "$(grep -a -c '^FAIL' "$O/sent.log")" = 0 ] && grep -a -q '^ALL PASSED$' "$O/sent.log"; then
    rg_item sent PASSED "$(grep -a -c '^ok: ' "$O/sent.log") checks; $(grep -a '^sent: ' "$O/sent.log")"
  else rg_item sent FAILED "$(grep -a -E '^(FAIL|FAILED|error)' "$O/sent.log" | head -n 3 | tr '\n' ' ')"; fi
  while IFS=';' read -r m want text; do
    if mutant "sent-$m" "$TS/mut-sent-$m.py" dvbridge_render.c && rg_bridge "$RG_W/mut/sent-$m" "$L" "$F" "$TS/p5gui_test.c" "$O/$m"; then
      sent "$O/$m" "$m"
      n=$(grep -a '^FAIL' "$O/$m.log" | grep -a -c "$want")
      if [ "$n" -gt 0 ] && [ "$n" = "$(grep -a -c '^FAIL:' "$O/$m.log")" ] && grep -a -q '^FAILED$' "$O/$m.log"; then
        rg_item "sent-mutant-$m" PASSED "$text: caught, $n checks, and no other"
      else rg_item "sent-mutant-$m" FAILED "$text: $n of the $(grep -a -c '^FAIL:' "$O/$m.log") that fail"; fi
    else rg_item "sent-mutant-$m" FAILED "the mutant no longer applies or does not build"; fi
    rg_rm "$O/$m" "$RG_W/mut/sent-$m"
  done <<'M'
lift;: lifted;the lift that is packed after the planes, not told
matrix;drawn at once;the matrix of the metadata taken for one of R'G'B'
M
}

# profile 8.4 composed by libplacebo alone (p84_gpu.c) on real RPUs of profile 8.4 (dovi_tool's test assets, parsed by
# FFmpeg's own RPU parser: p84_rpuinfo.c) over an HLG chart (p84_mkdata.py): an RPU that declares ST 2084 at 12 bits
# composed byte for byte as clause 5.4 (src/ccm_ref.c); one that declares a gamma signal, or 10 bits, refused with the
# reason, never by libplacebo's reshaping; with libplacebo that refuses HLG outright (mutant, the composer before
# libplacebo-9975) what tells HLG apart fails, and every other base layer is as with it
stage_p84gpu() {
  local F GL VK FS T n l fail=0 d s c
  F=$(ff) || rg_fail "FFmpeg"; GL=$(rg_glinc) || rg_fail "GL headers"; VK=$(rg_vkinc)
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  T=$RG_W/p84gpu; rg_fresh "$T" "$T/bin" "$T/data" "$T/ref" "$T/gout"
  check() { if [ "$1" = 1 ]; then echo "ok:   $2"; else echo "FAIL: $2"; fail=1; fi; }
  run() { # <name> <lp: base|p84> <dir> <env...>
    local n=$1 l=$2 dd=$3
    shift 3
    env $RG_GPU_ENV "$@" nice -n 19 timeout 1200 "$T/bin/g-$l" "$T/data/$dd" > "$T/gout/$n.log" 2>&1 < /dev/null
    echo "$n: exit $?; $(grep -a -E 'render |not composed|composed as|not drawn' "$T/gout/$n.log" | tr '\n' ' ' | cut -c1-300)"
  }
  same_ref() { local s=1 c; for c in y cb cr; do cmp -s "$T/gout/$1_$c.u16" "$T/ref/$2_$c.u16" || s=0; done; echo $s; }
  {
    FS=$(ff_internal) || echo "FAIL: FFmpeg's source tree for its RPU parser"
    gcc -O1 -I"$FS" -o "$T/bin/rpuinfo" "$TS/p84_rpuinfo.c" "$FS/libavcodec/libavcodec.a" "$FS/libavutil/libavutil.a" -lm -lpthread \
      > "$T/bin/rpuinfo.build.log" 2>&1 || { head -n 20 "$T/bin/rpuinfo.build.log"; echo "FAIL: p84_rpuinfo"; }
    "$T/bin/rpuinfo" "$IN/profile84.bin" "$T/data/iphone.meta" 1920 1080 > "$T/data/iphone.rpu.txt" || echo "FAIL: rpuinfo iphone"
    "$T/bin/rpuinfo" "$IN/p84-01-ref.bin" "$T/data/dolby.meta" 1920 1080 > "$T/data/dolby.rpu.txt" || echo "FAIL: rpuinfo dolby"
    for n in iphone dolby; do echo "$n: $(grep -E '^(color.signal_eotf|color.signal_bit_depth|hdr.vdr_bit_depth|hdr.disable_residual_flag) ' "$T/data/$n.meta" | tr '\n' ';')"; done
    for n in iphone dolby; do $RG_PY "$TS/p84_mkdata.py" "$T/data/$n.meta" "$T/data/$n" > /dev/null || echo "FAIL: p84_mkdata.py $n"; done
    $RG_PY "$TS/p84_mkdata.py" "$T/data/iphone.meta" "$T/data/gamma" "39322 15867 228 1383604" > /dev/null || echo "FAIL: p84_mkdata.py gamma"
    $RG_PY "$TS/p84_mkdata.py" "$T/data/iphone.meta" "$T/data/bits" > /dev/null || echo "FAIL: p84_mkdata.py bits"
    sed -i 's/^color.signal_bit_depth .*/color.signal_bit_depth 10/' "$T/data/bits/meta.txt"
    gcc -O2 -Wall -o "$T/bin/ccm_ref" "$SRC/ccm_ref.c" -lm || echo "FAIL: ccm_ref"
    for n in iphone dolby; do "$T/bin/ccm_ref" -n "$T/data/$n" "$T/ref/$n" > "$T/ref/$n.log" 2>&1 || echo "FAIL: reference $n"; done
    for n in base p84; do
      if [ $n = base ]; then l=$(lpvar p84-nohlg "$TS/lp-no-hlg.py") || { echo "FAIL: libplacebo without HLG (the edit or the build)"; continue; }
      else l=$(lp) || { echo "FAIL: libplacebo"; continue; }; fi
      gcc -std=gnu11 -O1 -g -Wall -I"$l/include" -I"$F/include" -I"$GL" -I"$VK" -c -o "$T/bin/g-$n.o" "$TS/p84_gpu.c" &&
        g++ -o "$T/bin/g-$n" "$T/bin/g-$n.o" "$l/lib/libplacebo.a" -L"$F/lib" -lavformat -lavcodec -lavutil -lm -latomic -pthread -ldl \
          /usr/lib/x86_64-linux-gnu/libEGL.so.1 || echo "FAIL: build of p84_gpu against $n"
    done
    echo "== the mutant (libplacebo that refuses HLG outright), the transfer not given"
    for d in iphone dolby gamma bits; do
      run b-$d base $d DV_ONLY="$T/gout/b-$d"
      grep -q 'composed 1' "$T/gout/b-$d.log"; check $([ $? = 0 ] && echo 1 || echo 0) "mutant, $d: composed (as if its base layer were in PQ, whatever its RPU declares)"
    done
    check $(same_ref b-iphone iphone) "mutant, iphone: the composed planes are ccm_ref's (clause 5.4), byte for byte"
    check $(same_ref b-dolby dolby) "mutant, dolby: the composed planes are ccm_ref's (clause 5.4), byte for byte"
    run b-hlg base iphone DV_ONLY="$T/gout/b-hlg" DV_BL_TRC=hlg
    grep -q 'render FAILED' "$T/gout/b-hlg.log"; check $([ $? = 0 ] && echo 1 || echo 0) "mutant, PL_COLOR_TRC_HLG: refused whatever the RPU says"
    echo "== libplacebo of the recipe (libplacebo-9975), PL_COLOR_TRC_HLG"
    for d in iphone dolby; do
      run a-$d p84 $d DV_ONLY="$T/gout/a-$d" DV_BL_TRC=hlg
      grep -q 'composed 1' "$T/gout/a-$d.log"; check $([ $? = 0 ] && echo 1 || echo 0) "$d (its RPU declares PQ at 12 bits): composed"
      check $(same_ref a-$d $d) "$d: the composed planes are ccm_ref's (clause 5.4), byte for byte"
      s=1; for c in y cb cr; do cmp -s "$T/gout/a-${d}_$c.u16" "$T/gout/b-${d}_$c.u16" || s=0; done
      check $s "$d: the same planes as composed as PQ"
      grep -q 'a base layer in HLG, whose RPU declares' "$T/gout/a-$d.log"; check $([ $? = 0 ] && echo 1 || echo 0) "$d: libplacebo says how it composed it"
    done
    for d in gamma bits; do
      run a-$d p84 $d DV_ONLY="$T/gout/a-$d" DV_BL_TRC=hlg
      grep -q 'render FAILED' "$T/gout/a-$d.log" && grep -q 'composed 0' "$T/gout/a-$d.log"; check $([ $? = 0 ] && echo 1 || echo 0) "$d: refused, nothing drawn"
      grep -q 'does not declare its HDR picture in SMPTE ST 2084' "$T/gout/a-$d.log"; check $([ $? = 0 ] && echo 1 || echo 0) "$d: the log says why"
      grep -q 'composed by the reshaping of libplacebo' "$T/gout/a-$d.log"; check $([ $? != 0 ] && echo 1 || echo 0) "$d: never composed by libplacebo's reshaping"
    done
    echo "== the whole render (the converted transport's), and libplacebo's own reshaping"
    run w-iphone p84 iphone DV_BL_TRC=hlg
    grep -q 'render ok, composed 1' "$T/gout/w-iphone.log"; check $([ $? = 0 ] && echo 1 || echo 0) "iphone, composer on: drawn, composed by the clause"
    run r-iphone p84 iphone DV_BL_TRC=hlg DV_CCM=0
    grep -q 'render ok, composed 0' "$T/gout/r-iphone.log"; check $([ $? = 0 ] && echo 1 || echo 0) "iphone, composer off: drawn by libplacebo's reshaping (its RPU declares PQ, which the reshaping gives)"
    run r-gamma p84 gamma DV_BL_TRC=hlg DV_CCM=0
    grep -q 'render FAILED' "$T/gout/r-gamma.log"; check $([ $? = 0 ] && echo 1 || echo 0) "gamma, composer off: never drawn by libplacebo's reshaping"
    grep -q 'composer of CCM 001 is off' "$T/gout/r-gamma.log"; check $([ $? = 0 ] && echo 1 || echo 0) "gamma, composer off: the log says why"
    echo "== every other base layer as with the mutant"
    for d in iphone gamma; do
      run u-$d p84 $d DV_ONLY="$T/gout/u-$d"
      s=1; for c in y cb cr; do cmp -s "$T/gout/u-${d}_$c.u16" "$T/gout/b-${d}_$c.u16" || s=0; done
      check $s "$d, the transfer not given: the same planes as with the mutant"
    done
    echo "fail=$fail"
  } > "$T/p84gpu.log" 2>&1
  cat "$T/p84gpu.log"
  if [ "$(grep -c '^fail=0$' "$T/p84gpu.log")" = 1 ] && [ "$(grep -c '^FAIL' "$T/p84gpu.log")" = 0 ]; then
    rg_item p84-hlg-compose PASSED "fail=0, $(grep -c '^ok:' "$T/p84gpu.log") checks: real profile 8.4 RPUs composed byte for byte as clause 5.4, the gamma and 10-bit ones refused with the reason, never by the reshaping; the mutant refuses HLG"
  else
    rg_item p84-hlg-compose FAILED "$(grep -c '^FAIL' "$T/p84gpu.log") failing: $(grep '^FAIL' "$T/p84gpu.log" | head -n 3 | cut -c1-80 | tr '\n' ';')"
  fi
  rg_rm "$T/gout" "$T/data" "$T/ref" "$RG_W/lp-p84-nohlg"
}

# the MMR table of the composer (libplacebo-9977 and 9994, dvbridge_render_use_mmr_table(), off by default): with it on,
# in floats or in integers, the same bytes as without it (source and converted transports), the rows of 4:2:2 by the
# compute pass and by the fragment one; a table one step off (mutant) changes the composed chroma with it on and nothing
# with it off. And every shape of an MMR mapping composed with it (mmr_shapes_test.c, libplacebo-9993), with its two
# mutants.
stage_mmr() {
  local K L F O c w lm rows n m v=""
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  [ -f "$DATA/p3/meta.bin" ] || { rg_item mmr-table FAILED "no pictures (stage data)"; return 1; }
  O=$RG_W/mmr; rg_fresh "$O"
  cp "$SRC/fidbench.c" "$O/fidbench-mmr.c"
  rg_edit "$O/fidbench-mmr.c" "$TS/fidbench-mmr.py" > "$O/edit.log" 2>&1 || { rg_item mmr-table FAILED "fidbench-mmr.py no longer applies: $(tail -n 1 "$O/edit.log")"; return 1; }
  rg_bridge "$K" "$L" "$F" "$O/fidbench-mmr.c" "$O/fb" "$SRC" || { rg_item mmr-table FAILED "did not build: $(tail -n 3 "$O/fb.build.log" | tr '\n' ' ')"; return 1; }
  n=0
  # (w: FB_MMRT, FB_ROWS and how many of the 14 native pictures have their rows made by the compute pass)
  for c in src0:FB_SOURCE=1 cnv0:FB_SOURCE=0; do
    for w in floats:1:2:0 integers:2:1:14; do
      IFS=: read -r w m lm rows <<< "$w"
      fid_run "$O/fb" "$RG_W/tmp/mmr-${c%%:*}" "${c%%:*}" "$O/$w-${c%%:*}.log" "${c#*:}" FB_MMRT="$m" FB_ROWS="$lm" -- $PICS
      [ "${c%%:*}" = src0 ] || rows=0
      grep -a -q '^MMR table: on' "$O/$w-${c%%:*}.log" && grep -a -q '^FIDBENCH-OK: 14 of 14' "$O/$w-${c%%:*}.log" &&
        [ "$(grep -a -c '^picture [0-9]*: rows computed 1$' "$O/$w-${c%%:*}.log")" = "$rows" ] &&
        cmp -s "$O/$w-${c%%:*}.log.sums" "$REF/f-${c%%:*}.sums" && n=$((n + 1))
      v="$v $w ${c%%:*}: $(same "$O/$w-${c%%:*}.log.sums" "$REF/f-${c%%:*}.sums"), $(grep -a -c '^picture [0-9]*: rows computed 1$' "$O/$w-${c%%:*}.log") with rows by compute;"
    done
  done
  [ "$n" = 4 ] && rg_item mmr-table PASSED "the MMR table on, 14 pictures:$v" || rg_item mmr-table FAILED "$n of 4 as the references with the table on:$v"
  if lm=$(lpvar mmrmut "$TS/lp-mut-mmr-table.py") && rg_bridge "$K" "$lm" "$F" "$O/fidbench-mmr.c" "$O/fb-mut" "$SRC"; then
    fid_run "$O/fb-mut" "$RG_W/tmp/mmr-mut-on" src0 "$O/mut-on.log" FB_SOURCE=1 FB_MMRT=1 -- $PICS
    fid_run "$O/fb-mut" "$RG_W/tmp/mmr-mut-off" src0 "$O/mut-off.log" FB_SOURCE=1 -- $PICS
    m=$(fid_count "$O/mut-on.log.sums" "$REF/f-src0.sums")
    if [ "$m" -gt 0 ] && cmp -s "$O/mut-off.log.sums" "$REF/f-src0.sums"; then
      rg_item mmr-table-mutant PASSED "a table one step off: $m of 98 files of src0 differ with the table on, none with it off"
    else
      rg_item mmr-table-mutant FAILED "with the table on $m files differ; with it off: $(same "$O/mut-off.log.sums" "$REF/f-src0.sums")"
    fi
  else rg_item mmr-table-mutant FAILED "the mutant lp-mut-mmr-table.py no longer applies or does not build"; fi
  rg_rm "$O/fb" "$O/fb-mut" "$RG_W/lp-mmrmut"
  if rg_bridge "$K" "$L" "$F" "$TS/mmr_shapes_test.c" "$O/shapes"; then
    rg_log "$O/shapes.log" gpu nice -n 19 timeout 900 "$O/shapes"
    v=$(rg_pass "$O/shapes.log" '^PASSED: 0 failed$')
    rg_item mmr-shapes "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -m1 '^shapes:' "$O/shapes.log")"
  else rg_item mmr-shapes FAILED "not built: $(tail -n 3 "$O/shapes.build.log" | tr '\n' ' ' | cut -c1-200)"; fi
  while IFS=';' read -r m n c v; do
    if ! { lm=$(lpvar "mmr-$m" "$TS/lp-mut-mmr-$m.py") && rg_bridge "$K" "$lm" "$F" "$TS/mmr_shapes_test.c" "$O/$m"; }; then
      rg_item "mmr-shapes-mutant-$m" FAILED "the mutant no longer applies or does not build"; continue; fi
    rg_log "$O/$m.log" gpu nice -n 19 timeout 900 "$O/$m"
    if [ "$(grep -a -c "^FAIL: .*: $c\$" "$O/$m.log")" = "$n" ]; then rg_item "mmr-shapes-mutant-$m" PASSED "$v: caught, $n shapes $c"
    else rg_item "mmr-shapes-mutant-$m" FAILED "$v: $(grep -a -c "^FAIL: .*: $c\$" "$O/$m.log") shapes $c, not $n: $(rg_last "$O/$m.log")"; fi
    rg_rm "$O/$m" "$RG_W/lp-mmr-$m"
  done <<'M'
one-piece;5;not composed;an array of one element for a component of one piece of order 1
orders;69;not the same chroma;the digits of the terms of the first order alone corrected
M
  rg_rm "$O/shapes"
}

# The 3D LUT of a display (dvbridge_lut.h, dvbridge_render_set_lut()): lut3d_test.c on the PQ chart (mapped to SDR, to
# a projector with and without its black, as it is, kept as 10-bit codes) and on picture 3 of the FEL stream (native and
# Low-Latency, with the bars written first and not), with the LUT files of lut3d_check.py (.cube, .3dl, madVR's, and the
# 1D LUTs: ArgyllCMS's .cal, a .cube of LUT_1D_SIZE alone and as Resolve's shaper before a 3D LUT), whose
# check applies each LUT to the picture drawn without it with arithmetic of its own; and the mutants it must catch, each
# with the lines "FAIL..." of the test and of the check that it makes (measured when written): a .3dl in the order of its
# file, the video levels of a LUT's input left out, the bars of Low-Latency left to the LUT, 10-bit codes made before
# the LUT, the LUT applied to HDR over the tunnel, a LUT that fails not drawn again without it, the 1D LUT left out, its
# green read from the curve of red, the red of a .cal read from another column, and libplacebo without libplacebo-9983
# (its tetrahedra summed as weights: the identities of the 3D tables no longer to the bit).
stage_lut3d() {
  local K L F O v m got n=0 ok=0
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  [ -f "$DATA/p3/meta.bin" ] || { rg_item lut3d FAILED "no pictures (stage data)"; return 1; }
  O=$RG_W/lut3d; rg_fresh "$O" "$O/luts"
  $RG_PY "$TS/lut3d_check.py" make "$O/luts" > "$O/make.log" 2>&1 || { rg_item lut3d FAILED "the LUT files: $(tail -n 1 "$O/make.log")"; return 1; }
  # lt <tree> <tag>: the test of that tree into $O/<tag>.log, checked into $O/<tag>.check
  lt() {
    rg_bridge "$1" "$L" "$F" "$TS/lut3d_test.c" "$O/t-$2" "$SRC" || { echo "$2: BUILD FAILED"; tail -n 5 "$O/t-$2.build.log"; return 1; }
    rg_fresh "$O/out-$2"
    rg_log "$O/$2.log" gpu nice -n 19 timeout 2400 "$O/t-$2" "$IN/chart-pq.yuv" 1 "$O/luts" "$O/out-$2" "$DATA/p3"
    rg_log "$O/$2.check" $RG_PY "$TS/lut3d_check.py" check "$O/luts" "$O/out-$2" "$O/$2.log"
    rg_rm "$O/t-$2" "$O/out-$2"
  }
  lt "$K" tree
  v=$(rg_pass "$O/tree.log" '^PASSED: 0 failed$')
  rg_item lut3d-render "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/tree.log") checks; $(grep -a -m1 '^identity sdr ' "$O/tree.log" | cut -c1-120); $(grep -a -m1 '^identity ll ' "$O/tree.log" | cut -c1-120); $(grep -a -m1 '^time sdr' "$O/tree.log" | cut -c1-120); $(grep -a -m1 '^time ll' "$O/tree.log" | cut -c1-90)"
  v=$(rg_pass "$O/tree.check" '^LUT3D-CHECK PASSED: 0 failed$')
  rg_item lut3d-reference "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/tree.check") checks against the LUT applied in Python; sdr $(grep -a -m1 'sdr (tint)' "$O/tree.check" | grep -o 'at most [^ ]* apart'); ll $(grep -a -m1 '^ok:   ll (tint)' "$O/tree.check" | grep -o 'at most [^ ]* apart')"
  # the mutants: <name> <edit file> <file under tools/dvbridge> <FAIL lines of the test> <of the check>
  # (their pictures at the same time, and then what each of them says)
  local all=("3dl-order mut-lut-3dl-order.py dvbridge_lut.c 0 3" "range mut-lut-range.py dvbridge_lut.c 3 2"            "bars mut-lut-bars.py dvbridge_render.c 2 0" "codes mut-lut-codes.py dvbridge_render.c 0 1"            "tunnel mut-lut-tunnel.py dvbridge_render.c 2 0" "retry mut-lut-retry.py dvbridge_render.c 3 0"            "curve mut-lut-curve.py dvbridge_lut.c 5 4" "curve-channel mut-lut-curve-channel.py dvbridge_lut.c 5 4"            "cal-fields mut-lut-cal-fields.py dvbridge_lut.c 2 4" \
           "half mut-lut-half.py dvbridge_render.c 2 0" "half-key mut-lut-half-key.py dvbridge_render.c 2 0" "shows mut-lut-shows.py dvbridge_lut.c 2 0" \
           "says-range mut-lut-says-range.py dvbridge_lut.c 2 0")
  for m in "${all[@]}"; do
    set -- $m
    turn
    {
      if mutant "lut3d-$1" "$TS/$2" "$3"; then
        lt "$RG_W/mut/lut3d-$1" "m-$1" > "$O/m-$1.build" 2>&1
        rg_rm "$RG_W/mut/lut3d-$1"
      else echo "mutant $1: no longer applies"; touch "$O/m-$1.old"; fi
    } &
  done
  wait
  for m in "${all[@]}"; do
    set -- $m
    n=$((n + 1))
    [ ! -e "$O/m-$1.old" ] || continue
    got="$(grep -a -c '^FAIL' "$O/m-$1.log") $(grep -a -c '^FAIL' "$O/m-$1.check")"
    if [ "$got" = "$4 $5" ]; then ok=$((ok + 1)); else echo "mutant $1: $got lines FAIL (test, check), $4 $5 expected"; fi
  done
  # libplacebo without libplacebo-9983: its tetrahedra summed as weights
  local lp9983 lpk=$L
  n=$((n + 1))
  if lp9983=$(lpvar lut3d-no9983 - '9983'); then
    L=$lp9983; lt "$K" m-no9983 > "$O/m-no9983.build" 2>&1; L=$lpk
    got="$(grep -a -c '^FAIL' "$O/m-no9983.log") $(grep -a -c '^FAIL' "$O/m-no9983.check")"
    if [ "$got" = "6 0" ]; then ok=$((ok + 1)); else echo "mutant no9983: $got lines FAIL (test, check), 6 0 expected"; fi
  else echo "mutant no9983: libplacebo did not build"; fi
  rg_item lut3d-mutants "$([ $ok = $n ] && echo PASSED || echo FAILED)" "$ok of $n mutants failed as expected (lines FAIL of the test and of the check: a .3dl in its file's order 0 and 3, video levels left out 3 and 2, the bars of Low-Latency 2 and 0, codes before the LUT 0 and 1, HDR over the tunnel 2 and 0, no retry without a LUT that fails 3 and 0, the 1D LUT left out 5 and 4, its green read from the curve of red 5 and 4, the red of a .cal from the column of RGB_G 2 and 4, the half taken from the whole output 2 and 0, a kept picture taken for its half 2 and 0, a LUT that nothing is seen through taken 2 and 0, a .cube that says its range read with the one of the caller 2 and 0, libplacebo without libplacebo-9983 6 and 0)"
}

# The picture by hand (dvbridge_colour.h, dvbridge_fine.h, dvbridge_clf.h, dvbridge_shape.h, the chain of dvbridge_lut.h,
# dvbridge_hdr10_mapping_set_own()): hand_test.c draws the chart and the cases that hand_check.py makes every way that a
# picture is mapped, and hand_check.py works every case out in double precision from the picture with nothing set, in
# Delta E ITP; and the mutants it must catch, each with the lines "FAIL..." of the test and of the check that it makes.
stage_hand() {
  local K L F O v m f got n=0 ok=0
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  [ -f "$DATA/p3/meta.bin" ] || { rg_item hand FAILED "no pictures (stage data)"; return 1; }
  O=$RG_W/hand; rg_fresh "$O" "$O/in"
  # bh <name> [<folder of an altered PictureByHand.h>]: its test, in $O
  bh() {
    g++ -std=c++20 -Wall -Wextra -Werror ${2:+-I"$2"} -I"$L/include" -I"$K/tools/dvbridge" -I"$K/xbmc" -o "$O/$1" "$TS/by_hand_test.cpp" \
      "$O"/by-hand-*.o "$L/lib/libplacebo.a" -lm -latomic -pthread -ldl
  }
  # the texts of the settings and what is said of each part (PictureByHand.h, with the bridge that it calls)
  (cd "$O" && for f in shape film_black fine colour lut clf; do
     gcc -std=gnu11 -O1 -I"$L/include" -I"$K/tools/dvbridge" -c "$K/tools/dvbridge/dvbridge_$f.c" -o "by-hand-$f.o" || exit 1
   done && bh by-hand-test) > "$O/by-hand.build.log" 2>&1
  rg_log "$O/by-hand.log" "$O/by-hand-test" "$HERE/../hades-web/tests/page/curves.txt"
  v=$(rg_pass "$O/by-hand.log" '^PASSED: 0 failed of ')
  rg_item hand-texts "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -m2 'error\|^FAIL' "$O/by-hand.build.log" "$O/by-hand.log" | cut -c1-200 | tr '\n' ' ')"
  # ... and altered: a black that is still being learned said to act, the shape of the screen, on native Dolby Vision that
  # stays where it comes, that is in it or that went back to its place, and "Brighter in 3D" that goes past the limits of the adjustment, or takes light away; each with the checks that fail
  n=0; ok=0
  for m in '1 s/? State::LEARNING$/? State::APPLIED/' '2 s/^ *: State::STAYS;$/: State::APPLIED;/' \
           '1 s/facts.fit == NativeFit::MOVED || //' '1 s/? State::STAYS_SMOOTH$/? State::SMALLER/' \
           '1 s/^  dvbridge_fine_hold(&fine);$/  (void)0;/' '4 s/fine.gamma -= RAISE_3D/fine.gamma += RAISE_3D/'; do
    v=${m%% *}; m=${m#* }; n=$((n + 1)); rg_fresh "$O/said"; mkdir -p "$O/said/windowing/gbm"
    sed "$m" "$K/xbmc/windowing/gbm/PictureByHand.h" > "$O/said/windowing/gbm/PictureByHand.h"
    cmp -s "$K/xbmc/windowing/gbm/PictureByHand.h" "$O/said/windowing/gbm/PictureByHand.h" && { echo "$m: nothing altered"; continue; }
    (cd "$O" && g++ -std=c++20 -w -I"$O/said" -I"$L/include" -I"$K/tools/dvbridge" -I"$K/xbmc" -o by-hand-altered "$TS/by_hand_test.cpp" \
       by-hand-*.o "$L/lib/libplacebo.a" -lm -latomic -pthread -ldl && ./by-hand-altered "$HERE/../hades-web/tests/page/curves.txt") > "$O/by-hand.altered-$n.log" 2>&1
    [ "$(grep -a -c '^FAIL: ' "$O/by-hand.altered-$n.log")" = "$v" ] && ok=$((ok + 1)) || echo "$m: $(tail -n 1 "$O/by-hand.altered-$n.log")"
  done
  # ... the text of a curve taken with more in it than a curve has, or written without decimals; and one that nobody saved
  # yet with the number of another, never forgotten, or another each time
  for m in draft-number draft-forever draft-each curve-whole curve-fields; do
    n=$((n + 1)); rg_fresh "$O/said"; mkdir -p "$O/said/windowing/gbm"
    cp "$K/xbmc/windowing/gbm/PictureByHand.h" "$O/said/windowing/gbm/"
    { rg_edit "$O/said/windowing/gbm/PictureByHand.h" "$TS/mut-by-hand-$m.py" && bh by-hand-altered "$O/said" &&
      "$O/by-hand-altered" "$HERE/../hades-web/tests/page/curves.txt"; } > "$O/by-hand.altered-$n.log" 2>&1
    [ "$(grep -a -c '^FAIL: ' "$O/by-hand.altered-$n.log")" = 1 ] && ok=$((ok + 1)) || echo "$m: $(tail -n 1 "$O/by-hand.altered-$n.log")"
  done
  rg_item hand-texts-mutants "$([ $ok = $n ] && echo PASSED || echo FAILED)" "$ok of $n altered variants fail as expected"
  rg_rm "$O/said"; rm -f "$O/by-hand-altered"; n=0; ok=0
  rg_rm "$O/by-hand-test"; rm -f "$O"/by-hand-*.o
  $RG_PY "$TS/hand_check.py" make "$O/in" > "$O/make.log" 2>&1 || { rg_item hand FAILED "the cases: $(tail -n 1 "$O/make.log")"; return 1; }
  # ht <tree> <tag> [<folder of the cases>]: the test of that tree into $O/<tag>.log, checked into $O/<tag>.check
  ht() {
    local in=${3:-$O/in}
    rg_bridge "$1" "$L" "$F" "$TS/hand_test.c" "$O/t-$2" "$SRC" || { echo "$2: BUILD FAILED"; tail -n 20 "$O/t-$2.build.log"; return 1; }
    rg_fresh "$O/out-$2"
    HAND_KODI="$1" rg_log "$O/$2.log" gpu nice -n 19 timeout 2400 "$O/t-$2" "$in/chart.yuv" "$in/list" "$in" "$O/out-$2" "$DATA/p3"
    rg_log "$O/$2.check" $RG_PY "$TS/hand_check.py" check "$in" "$O/out-$2" "$O/$2.log"
    [ -n "${HAND_KEEP:-}" ] || rg_rm "$O/t-$2" "$O/out-$2"
  }
  ht "$K" tree
  v=$(rg_pass "$O/tree.log" '^PASSED: 0 failed$')
  rg_item hand-render "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/tree.log") checks; $(grep -a -m1 'dvbridge_lut_chain_at() works out' "$O/tree.log" | grep -o 'at most.*'); $(grep -a -m1 '^time of a render' "$O/tree.log" | cut -c1-200)"
  v=$(rg_pass "$O/tree.check" '^HAND-CHECK PASSED: 0 failed$')
  rg_item hand-reference "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/tree.check") checks; Delta E ITP, $(grep -a -m1 '^worst: ' "$O/tree.check" | cut -c1-300)"
  # the altered variants, with a few cases of each kind (HAND_BRIEF): <name> <file under the tree> <FAIL lines of the test> <of the check>
  # [<the ways that it is seen in, where it is in none of those four>]
  export HAND_BRIEF=1
  rg_fresh "$O/brief"; $RG_PY "$TS/hand_check.py" make "$O/brief" >> "$O/make.log" 2>&1
  ht "$K" brief "$O/brief"
  got="$(grep -a -c '^FAIL' "$O/brief.log") $(grep -a -c '^FAIL' "$O/brief.check")"
  [ "$got" = "0 0" ] && grep -a -q '^PASSED: 0 failed$' "$O/brief.log" || { rg_item hand-mutants FAILED "the few cases fail without a change: $got"; unset HAND_BRIEF; return 1; }
  for m in "hue dvbridge_colour.c 4 6" "colour-past dvbridge_colour.c 4 6" "fine-gamma dvbridge_fine.c 0 6" "fine-share dvbridge_fine.c 2 6" \
           "bump dvbridge_shape.c 0 8" "whole dvbridge_shape.c 2 8" "raised dvbridge_shape.c 0 5 sdr,gainbig" "fixed-cut dvbridge_shape.c 0 3" \
           "own dvbridge_placebo.c 2 1" "order dvbridge_lut.h 0 2" "half dvbridge_lut.c 3 0" "tetra dvbridge_clf.c 0 1" \
           "kodi-cal dvbridge_lut_glsl.c 2 0" "film-black dvbridge_shape.c 2 6 s-raised,s-raisedall,c-hue,sdr,proj,big" \
           "said-exposure dvbridge_shape.c 2 0" "said-black dvbridge_shape.c 2 0 sdr,black" "said-shape dvbridge_shape.c 2 0"; do
    set -- $m
    n=$((n + 1))
    if lutsdr_copy "$RG_W/mut/hand-$1" && rg_edit "$RG_W/mut/hand-$1/tools/dvbridge/$2" "$TS/mut-hand-$1.py" > "$RG_W/mut/hand-$1.edit.log" 2>&1; then
      f=$O/brief
      [ -z "${5:-}" ] || { f=$O/brief-$1; rg_fresh "$f"; HAND_BRIEF=$5 $RG_PY "$TS/hand_check.py" make "$f" >> "$O/make.log" 2>&1; }
      HAND_BRIEF=${5:-1} ht "$RG_W/mut/hand-$1" "m-$1" "$f" > "$O/m-$1.build" 2>&1
      rg_rm "$RG_W/mut/hand-$1"; rg_rm "$O/t-m-$1" "$O/out-m-$1"
    else echo "mutant $1: no longer applies"; continue; fi
    got="$(grep -a -c '^FAIL' "$O/m-$1.log") $(grep -a -c '^FAIL' "$O/m-$1.check")"
    if [ "$got" = "$3 $4" ]; then ok=$((ok + 1)); else echo "mutant $1: $got lines FAIL (test, check), $3 $4 expected"; fi
  done
  unset HAND_BRIEF
  rg_item hand-mutants "$([ $ok = $n ] && echo PASSED || echo FAILED)" "$ok of $n mutants failed as expected"
}

# The window of one colour that a colour meter reads (Kodi: xbmc/windowing/gbm/measure/Picture.h), over a black video:
# asked for a colour of a film, it goes out as that film, bare and with the corrections of a calibration, in every
# output that Hades corrects (measured_colour_test.c, on what hand_test.c draws with). Kodi's part is in a library of its own, so that
# the altered variants change it alone.
stage_meter() {
  local K L F O v m f n=0 ok=0
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  [ -f "$DATA/p3/meta.bin" ] || { rg_item meter FAILED "no pictures (stage data)"; return 1; }
  O=$RG_W/meter; rg_fresh "$O" "$O/so"
  library() { # <Picture.cpp> <folder>
    mkdir -p "$2" && g++ -std=c++20 -O1 -g -Wall -Wextra -Werror -fPIC -shared -Wl,-soname,libmeasured.so -I"$K/xbmc/windowing/gbm/measure" \
      -I"$K/tools/dvbridge" -I"$L/include" "$1" "$TS/measured_colour.cpp" -o "$2/libmeasured.so"
  }
  library "$K/xbmc/windowing/gbm/measure/Picture.cpp" "$O/so" > "$O/so.log" 2>&1 &&
    LDEXTRA="-rdynamic $O/so/libmeasured.so" rg_bridge "$K" "$L" "$F" "$TS/measured_colour_test.c" "$O/t" "$SRC:$TS" ||
    { rg_item meter FAILED "it does not build: $(cat "$O/so.log" "$O/t.build.log" 2> /dev/null | grep -a -m1 -E 'error|FAIL' | cut -c1-200)"; return 1; }
  HAND_KODI="$K" LD_LIBRARY_PATH="$O/so" rg_log "$O/tree.log" gpu nice -n 19 timeout 2400 "$O/t" "$IN/chart-pq.yuv" "$DATA/p3"
  v=$(rg_pass "$O/tree.log" '^PASSED: 0 failed$')
  rg_item meter "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/tree.log") checks; $(grep -a -m1 -E '^FAIL' "$O/tree.log" | cut -c1-200)"
  # the variants: what is changed in Picture.cpp
  while IFS='|' read -r m f; do
    n=$((n + 1)); mkdir -p "$O/$m"
    sed "$f" "$K/xbmc/windowing/gbm/measure/Picture.cpp" > "$O/$m/Picture.cpp"
    cmp -s "$K/xbmc/windowing/gbm/measure/Picture.cpp" "$O/$m/Picture.cpp" && { echo "$m: nothing altered"; continue; }
    library "$O/$m/Picture.cpp" "$O/$m" > "$O/$m.log" 2>&1 || { echo "$m: does not build"; continue; }
    METER_BRIEF=1 HAND_KODI="$K" LD_LIBRARY_PATH="$O/$m" rg_log "$O/$m.log" gpu nice -n 19 timeout 1200 "$O/t" "$IN/chart-pq.yuv" "$DATA/p3" < /dev/null
    if grep -a -q '^FAILED: ' "$O/$m.log"; then ok=$((ok + 1)); else echo "$m: $(tail -n 1 "$O/$m.log")"; fi
  done <<'X'
bare|s/if (picture.patch.with != With::NOTHING)/if (false)/
levels|s/static_cast<float>(std::clamp(patch.signal\[i\], 0.0, 1.0))/static_cast<float>(std::clamp(patch.signal[i], 0.0, 1.0) * 219.0 \/ 255.0)/
share|s/std::sqrt(std::clamp(patch.window, 0.0, 1.0)) \/ 2.0/std::clamp(patch.window, 0.0, 1.0) \/ 2.0/
after|s/chain.part\[DVBRIDGE_LUT_PART_GREYS\] = picture.greys.get();/chain.part[DVBRIDGE_LUT_PART_GREYS] = \&window;/
X
  rg_item meter-mutants "$([ $ok = $n ] && [ $n = 4 ] && echo PASSED || echo FAILED)" "$ok of $n altered variants fail as they should (the corrections left out, video levels, the side of the window for its area, the window over the corrections)"
  rm -f "$O/t"; rg_rm "$O/so"
}

# The 3D LUT of a display in the video shaders of Kodi's own renderer, the way SDR videos that Kodi draws itself take it
# (system/shaders/GLES/2.0/gles_lut3d.frag and gles_lut3d_body.frag, put in by VideoShaders/Lut3dGLES.h; the table laid
# out by tools/dvbridge/dvbridge_lut_atlas.c): lutsdr_test.c draws a picture of an SDR clip (bd1080.264, its base view)
# the ways Kodi draws one (the YUV shader of GLES 2.0 in one pass, of a software and of a VAAPI picture, to an output
# of full and of limited range; the filter shader of GLES 3.1; a field; HDR tone mapped by Kodi; two passes with Kodi's
# scalers), without a LUT, with identity LUTs (every byte and 10-bit code of the picture without it) and with the LUT
# files of lut3d_check.py (.cube, .3dl, madVR's), which lutsdr_check.py checks against the LUT applied in Python to the
# picture drawn without it; and the mutants it must catch, each with the lines "FAIL..." of the test and of the check
# that it makes (measured when written).
# lutsdr_copy <dest>: a copy of the tree under test's tools/dvbridge and system/shaders/GLES (for a mutant)
lutsdr_copy() {
  local K
  K=$(rg_kodi) || return 1
  rg_fresh "$1/tools" "$1/system/shaders"
  cp -a "$K/tools/dvbridge" "$1/tools/" && cp -a "$K/system/shaders/GLES" "$1/system/shaders/"
}
stage_lutsdr() {
  local K L F O v m got n=0 ok=0
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  O=$RG_W/lutsdr; rg_fresh "$O" "$O/luts"
  $RG_PY "$TS/lut3d_check.py" make "$O/luts" > "$O/make.log" 2>&1 || { rg_item lutsdr FAILED "the LUT files: $(tail -n 1 "$O/make.log")"; return 1; }
  # lt <tree> <tag>: the test of that tree into $O/<tag>.log, checked into $O/<tag>.check
  lt() {
    rg_bridge "$1" "$L" "$F" "$TS/lutsdr_test.c" "$O/t-$2" "$SRC" || { echo "$2: BUILD FAILED"; tail -n 5 "$O/t-$2.build.log"; return 1; }
    rg_fresh "$O/out-$2"
    rg_log "$O/$2.log" gpu nice -n 19 timeout 1800 "$O/t-$2" "$1" "$IN/bd1080.264" "$O/luts" "$O/out-$2"
    rg_log "$O/$2.check" $RG_PY "$TS/lutsdr_check.py" "$O/luts" "$O/out-$2" "$O/$2.log"
    rg_rm "$O/t-$2" "$O/out-$2"
  }
  lt "$K" tree
  v=$(rg_pass "$O/tree.log" '^PASSED: 0 failed$')
  rg_item lutsdr-render "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/tree.log") checks; $(grep -a -m1 '^identity basic-yv12 id65' "$O/tree.log" | cut -c1-140); $(grep -a -m1 '^identity conv4 ' "$O/tree.log" | cut -c1-140); $(grep -a -m1 '^time ' "$O/tree.log" | cut -c1-140)"
  v=$(rg_pass "$O/tree.check" '^LUTSDR-CHECK PASSED: 0 failed$')
  rg_item lutsdr-reference "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/tree.check") checks against the LUT applied in Python; $(grep -a -o 'at most [^ ]* apart' "$O/tree.check" | sort -k3 -g | tail -n 1) at worst"
  # the mutants: <name> <edit file> <file under the tree> <FAIL lines of the test> <of the check>
  for m in "range mut-lutsdr-range.py system/shaders/GLES/2.0/gles_lut3d.frag 0 2" \
           "tetra mut-lutsdr-tetra.py system/shaders/GLES/2.0/gles_lut3d.frag 11 15" \
           "atlas mut-lutsdr-atlas.py tools/dvbridge/dvbridge_lut_atlas.c 12 15" \
           "shaper mut-lutsdr-shaper.py system/shaders/GLES/2.0/gles_lut3d.frag 0 1" \
           "apply mut-lutsdr-apply.py system/shaders/GLES/2.0/gles_lut3d.frag 8 0" \
           "beyond mut-lutsdr-beyond.py system/shaders/GLES/2.0/gles_lut3d.frag 3 2"            "curve mut-lutsdr-curve.py system/shaders/GLES/2.0/gles_lut3d.frag 0 4"            "curve-row mut-lutsdr-curve-row.py system/shaders/GLES/2.0/gles_lut3d_curve.frag 0 1" \
           "half mut-lutsdr-half.py system/shaders/GLES/2.0/gles_lut3d.frag 8 0"; do
    set -- $m
    n=$((n + 1))
    if lutsdr_copy "$RG_W/mut/lutsdr-$1" && rg_edit "$RG_W/mut/lutsdr-$1/$3" "$TS/$2" > "$RG_W/mut/lutsdr-$1.edit.log" 2>&1; then
      lt "$RG_W/mut/lutsdr-$1" "m-$1" > "$O/m-$1.build" 2>&1
      rg_rm "$RG_W/mut/lutsdr-$1"
    else echo "mutant $1: no longer applies"; continue; fi
    got="$(grep -a -c '^FAIL' "$O/m-$1.log") $(grep -a -c '^FAIL' "$O/m-$1.check")"
    echo "mutant $1: $got lines FAIL (test, check), $4 $5 expected"
    if [ "$got" = "$4 $5" ]; then ok=$((ok + 1)); fi
  done
  rg_item lutsdr-mutants "$([ $ok = $n ] && echo PASSED || echo FAILED)" "$ok of $n mutants failed as expected (lines FAIL of the test and of the check: the input range of a LUT left out 0 and 2, a tetrahedron of other corners 11 and 15, the slices of the table out of place 12 and 15, Nuke's shaper left out 0 and 1, a shader told not to apply the LUT applying it 8 and 0, what is beyond black and white of a limited output lost 3 and 2, the 1D LUT left out 0 and 4, its points read from the first row of their texture 0 and 1, the comparison left out of the shader 8 and 0)"
}

# An 8-bit HLG picture sent as Dolby Vision (dvbridge_gl_widen.c; Kodi's VAAPI renderer, WidenForBridge()): the HLG
# chart brought to 8 bits and a picture with every code in each plane, given as NV12 planes and widened, against the
# same pictures given as P010 planes of (v << 2) << 6: every widened sample, the picture drawn (floats), the transport
# packed with its metadata (bytes) and the measurement, the same; the GL state kept; the planes given as they are
# refused (hlg8_test.c). Three mutants of the pass (the 10 bits at the bottom of 16, the chroma not widened, the GL
# state not put back), and in the source the rule, the probe and the three ways of the renderer (hlg8_src_check.py),
# with a copy of the renderer without the widening on the native output, which it must find.
# The luminance of a grey ramp through the bridge, native and Low-Latency (llnits_test.c, 1.3, point 99): a profile 8.1
# picture made of grey bands and of every 10-bit code, its RPU that of profile8.meta with an identity composer and the
# level 1 of each case (a scene of 381 cd/m2 in a source of 1001 to a display of 2485, 1000 and 600 cd/m2; scenes of
# 1000 and 4000 cd/m2), against the composition of ETSI GS CCM 001 and the EETF of ITU-R BT.2390 computed apart: every
# sample within one 12-bit code; the samples that differ, where, and their mean error, said for each case. Low-Latency
# with the curve of SMPTE ST 2094-10 Annex B.2 too (issue #54), against that curve computed apart: every sample within
# one code, and the top 1000 cd/m2 of a 4000 cd/m2 scene kept apart where BT.2390 flattens them (the "spread" lines).
# Low-Latency brighter than mastered (videoscreen.hadesdvexpand, a choice that is not the most faithful), against its
# curve computed apart: the scenes it takes up, over either curve, and those it leaves to the curve (under 100 cd/m2,
# above the peak); every code in order along the fine ramp. Low-Latency with libplacebo's spline, its curve by default
# (issue #54), against that curve computed apart from its definition in libplacebo: every sample within one code, and
# the same "spread" check against BT.2390. Three mutants: the curve of SMPTE ST 2094-10 drawn as BT.2390, the spline
# drawn as BT.2390, and brighter than mastered without its gate.
stage_llnits() {
  local K L F O v
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  O=$RG_W/llnits; rg_fresh "$O"
  rg_bridge "$K" "$L" "$F" "$TS/llnits_test.c" "$O/t" ||
    { rg_item llnits FAILED "not built: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  rg_log "$O/llnits.log" gpu nice -n 19 timeout 1800 "$O/t" "$IN/profile8.meta"
  rg_rm "$O/t"
  v=$(rg_pass "$O/llnits.log" '^PASSED: 0 failed$')
  rg_item llnits "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/llnits.log") checks; $(grep -a -m1 '^summary ll2485-levi' "$O/llnits.log" | cut -c9-170); $(grep -a '^spread ll1000-4000' "$O/llnits.log" | sed 's/^spread //; s/ cd\/m2: / /; s/ (reference.*//' | tr '\n' ';' | sed 's/;$//')"
  # the other direction: the curve of SMPTE ST 2094-10 drawn as BT.2390 (a mutant) fails the checks of its cases and
  # no other
  local n o
  if mutant llnits-st2094 "$TS/mut-llnits-st2094-as-bt2390.py" dvbridge_placebo.c &&
    rg_bridge "$RG_W/mut/llnits-st2094" "$L" "$F" "$TS/llnits_test.c" "$O/m"; then
    rg_log "$O/m.log" gpu nice -n 19 timeout 1800 "$O/m" "$IN/profile8.meta"
    n=$(grep -a '^FAIL:' "$O/m.log" | grep -a -c -- '-st2094')
    o=$(grep -a '^FAIL:' "$O/m.log" | grep -a -c -v -- '-st2094')
    if [ "$n" -gt 0 ] && [ "$o" = 0 ]; then
      rg_item llnits-mutant-st2094 PASSED "the curve drawn as BT.2390: caught, $n checks of its cases fail and no other"
    else rg_item llnits-mutant-st2094 FAILED "the curve drawn as BT.2390: $n checks of its cases fail, $o others"; fi
  else rg_item llnits-mutant-st2094 FAILED "the mutant no longer applies or does not build"; fi
  rg_rm "$RG_W/mut/llnits-st2094" "$O/m"
  # ... the spline drawn as BT.2390 (a mutant): the checks of its cases fail and no other
  if mutant llnits-spline "$TS/mut-llnits-spline-as-bt2390.py" dvbridge_placebo.c &&
    rg_bridge "$RG_W/mut/llnits-spline" "$L" "$F" "$TS/llnits_test.c" "$O/ms"; then
    rg_log "$O/ms.log" gpu nice -n 19 timeout 1800 "$O/ms" "$IN/profile8.meta"
    n=$(grep -a '^FAIL:' "$O/ms.log" | grep -a -c -- '-spline')
    o=$(grep -a '^FAIL:' "$O/ms.log" | grep -a -c -v -- '-spline')
    if [ "$n" -gt 0 ] && [ "$o" = 0 ]; then
      rg_item llnits-mutant-spline PASSED "the spline drawn as BT.2390: caught, $n checks of its cases fail and no other"
    else rg_item llnits-mutant-spline FAILED "the spline drawn as BT.2390: $n checks of its cases fail, $o others"; fi
  else rg_item llnits-mutant-spline FAILED "the mutant no longer applies or does not build"; fi
  rg_rm "$RG_W/mut/llnits-spline" "$O/ms"
  # ... and brighter than mastered without its gate (every scene taken all the way to the peak): the scene under
  # 100 cd/m2 is taken up, and only checks of its cases fail
  if mutant llnits-expand "$TS/mut-llnits-expand-ungated.py" dvbridge_placebo.c &&
    rg_bridge "$RG_W/mut/llnits-expand" "$L" "$F" "$TS/llnits_test.c" "$O/me"; then
    rg_log "$O/me.log" gpu nice -n 19 timeout 1800 "$O/me" "$IN/profile8.meta"
    n=$(grep -a '^FAIL:' "$O/me.log" | grep -a -c -- '-expand')
    o=$(grep -a '^FAIL:' "$O/me.log" | grep -a -c -v -- '-expand')
    if grep -a -q '^FAIL: ll1000-dim-st2094-expand2: every sample' "$O/me.log" && [ "$o" = 0 ]; then
      rg_item llnits-mutant-expand PASSED "brighter than mastered without its gate: caught, $n checks of its cases fail (the scene under 100 cd/m2 among them) and no other"
    else rg_item llnits-mutant-expand FAILED "brighter than mastered without its gate: $n checks of its cases fail, $o others; the scene under 100 cd/m2 $(grep -a -c '^FAIL: ll1000-dim-st2094-expand2: every sample' "$O/me.log")"; fi
  else rg_item llnits-mutant-expand FAILED "the mutant no longer applies or does not build"; fi
  rg_rm "$RG_W/mut/llnits-expand" "$O/me"
}

# The black bars inside a picture whose metadata do not say them, on a display with a black of its own
# (darkbars_test.c, dvbridge_darkbars.h): Low-Latency and HDR10 mapped to the display, their bars at the display's black
# without the answer and at code 256 with it, the film the same to the bit, scaled, through a view, after a 3D LUT and in
# a picture drawn again; and the bars found on the GPU from a few pictures, or not. In standard output, the bars sent as
# the active area of a film that has none: the picture the same to the bit, and an edge that is drawn over taken out.
# Thirteen mutants, each caught by the checks that name it.
stage_darkbars() {
  local K L F O v name file want what log
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  O=$RG_W/darkbars; rg_fresh "$O"
  rg_bridge "$K" "$L" "$F" "$TS/darkbars_test.c" "$O/t" ||
    { rg_item darkbars FAILED "not built: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  rg_log "$O/darkbars.log" gpu nice -n 19 timeout 1800 "$O/t" "$IN/profile8.meta"
  rg_rm "$O/t"
  v=$(rg_pass "$O/darkbars.log" '^PASSED: 0 failed$')
  rg_item darkbars "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/darkbars.log") checks; $(grep -a -m1 '^bars without' "$O/darkbars.log")"
  while IFS='|' read -r name file want what; do
    [ -n "$name" ] || continue
    if mutant "darkbars-$name" "$TS/mut-darkbars-$name.py" "$file" &&
      rg_bridge "$RG_W/mut/darkbars-$name" "$L" "$F" "$TS/darkbars_test.c" "$O/m"; then
      log=$O/m-$name.log
      rg_log "$log" gpu nice -n 19 timeout 1800 "$O/m" "$IN/profile8.meta"
      if grep -a -q "^FAIL: .*$want" "$log"; then
        rg_item "darkbars-mutant-$name" PASSED "$what: caught, $(grep -a -c '^FAIL:' "$log") checks fail"
      else rg_item "darkbars-mutant-$name" FAILED "$what: not caught ($(grep -a -c '^FAIL:' "$log") other checks fail)"; fi
    else rg_item "darkbars-mutant-$name" FAILED "the mutant no longer applies or does not build"; fi
    rg_rm "$RG_W/mut/darkbars-$name" "$O/m"
  done << 'MUTANTS'
lifted|dvbridge_render.c|bars told: black, also in a picture drawn again|the black of the bars lifted
painted|dvbridge_render.c|nothing of its picture is lost|everything in the bars painted black
lut|dvbridge_render.c|told, black after it|the bars lit by a 3D LUT
paused|dvbridge_render.c|drawn again for them|a paused picture keeps its bars
flipped|dvbridge_render.c|from the bottom up|a target written from the bottom up
hdr10|dvbridge_render.c|bars told: black, the film the same|HDR10 lifts the black of the bars
view|dvbridge_render.c|through a view|the bars of a zoomed picture out of place
kept|dvbridge_darkbars.h|over the whole frame takes them back|bars kept in a scene of the whole frame
dark|dvbridge_darkbars.h|not lit across|bars taken from a dark scene
middle|dvbridge_darkbars.h|a line of text and black say nothing|bars taken from a line of text
again|dvbridge_darkbars.h|do not widen them|bars that flicker with the format
often|dvbridge_darkbars.h|film without bars|measured every second
edge|dvbridge_render.c|takes its edge out|text over measured bars left outside the area
MUTANTS
}

# The tone curve that Low-Latency takes from its setting (llcurve_test.c, 2.0): the default and each option of
# videoscreen.hadesdvllcurve as the settings.xml of the Kodi tree has them (libplacebo's spline, the default, SMPTE ST
# 2094-10, BT.2390), none taking another's curve, the bridge's default for no setting the same as settings.xml's, and a
# value it does not offer taking the default's. The spline, the default, taken as SMPTE ST 2094-10 (mutant) must fail.
# What each curve draws is checked by the stages llnits and dtm.
stage_llcurve() {
  local K L F O v n
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  O=$RG_W/llcurve; rg_fresh "$O"
  rg_bridge "$K" "$L" "$F" "$TS/llcurve_test.c" "$O/t" ||
    { rg_item llcurve FAILED "not built: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  rg_log "$O/llcurve.log" nice -n 19 timeout 600 "$O/t" "$K/system/settings/settings.xml"
  rg_rm "$O/t"
  v=$(rg_pass "$O/llcurve.log" '^PASSED: 0 failed$')
  rg_item llcurve "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/llcurve.log") checks; $(grep -a -m1 '^settings.xml:' "$O/llcurve.log" | cut -c15-200)"
  if mutant llcurve-spline "$TS/mut-llcurve-spline-as-st2094.py" dvbridge_placebo.h &&
    rg_bridge "$RG_W/mut/llcurve-spline" "$L" "$F" "$TS/llcurve_test.c" "$O/m"; then
    rg_log "$O/m.log" nice -n 19 timeout 600 "$O/m" "$K/system/settings/settings.xml"
    n=$(grep -a -c '^FAIL:' "$O/m.log")
    if [ "$n" -gt 0 ]; then
      rg_item llcurve-mutant-spline PASSED "caught: $n checks fail ($(grep -a '^FAIL:' "$O/m.log" | sed 's/^FAIL: //; s/:.*//' | tr '\n' ';' | sed 's/;$//'))"
    else rg_item llcurve-mutant-spline FAILED "NOT CAUGHT"; fi
  else rg_item llcurve-mutant-spline FAILED "the mutant no longer applies or does not build"; fi
  rg_rm "$RG_W/mut/llcurve-spline" "$O/m"
}

# The defaults of the mappings of Dolby Vision decided by measurement (dvdefaults_test.c, 2.0), as the settings.xml of
# the Kodi tree and the bridge have them: the automatic curve of Dolby Vision mapped to an HDR display (libplacebo's
# spline; BT.2390 for HDR10, HDR10+ and HLG; SMPTE ST 2094-10 an option of its own), the trim pass by output (on by
# default for an HDR display, off for SDR, and why it is off where it is), and the automatic curve of Dolby Vision mapped
# to SDR (libplacebo's knee or the report's, or the spline with the shadows of BT.2390, by the white and the gamma of
# the display) at every display measured, the
# three named ones and custom ones of their values, a white between two measured, the per-video method "BT.2390,
# libplacebo's knee" first and HDR10, HDR10+ and HLG keeping their curve. Each mutant must break the check named after
# it: twelve of the bridge's header (built again) and three of settings.xml (the same test on an edited copy).
stage_dvdefaults() {
  local K L F O v m name x file want n
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  O=$RG_W/dvdefaults; rg_fresh "$O"
  rg_bridge "$K" "$L" "$F" "$TS/dvdefaults_test.c" "$O/t" ||
    { rg_item dvdefaults FAILED "not built: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  rg_log "$O/dvdefaults.log" nice -n 19 timeout 600 "$O/t" "$K/system/settings/settings.xml"
  v=$(rg_pass "$O/dvdefaults.log" '^PASSED: 0 failed$')
  rg_item dvdefaults "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/dvdefaults.log") checks"
  # <mutant>:<file it edits: under tools/dvbridge, or settings.xml>:<the check it must break>
  for m in hdr-auto-st2094:dvbridge_placebo.h:hdr-auto-dv trim-hdr-off:dvbridge_placebo.h:trim-hdr-default \
           trim-sdr-on:dvbridge_placebo.h:trim-sdr-default trim-reason:dvbridge_placebo.h:trim-reasons \
           sdr-knees-swapped:dvbridge_placebo.h:sdr-presets sdr-edges-open:dvbridge_placebo.h:sdr-measured \
           sdr-gamma-ignored:dvbridge_placebo.h:sdr-measured sdr-gamma22-ignored:dvbridge_placebo.h:sdr-gamma \
           sdr-on-plain:dvbridge_placebo.h:sdr-plain sdr-knee-ignored:dvbridge_placebo.h:sdr-knee \
           sdr-shadows-gone:dvbridge_placebo.h:sdr-presets sdr-shadows-wide:dvbridge_placebo.h:sdr-between \
           xml-trimpasshdr-off:settings.xml:trim-hdr-default xml-sdrcurve-bt2390:settings.xml:sdr-default \
           xml-hdr10curve-no-st2094:settings.xml:hdr-st2094; do
    name=${m%%:*}; x=${m#*:}; file=${x%%:*}; want=${x#*:}
    if [ "$file" = settings.xml ]; then
      cp "$K/system/settings/settings.xml" "$O/settings-$name.xml"
      if rg_edit "$O/settings-$name.xml" "$TS/mut-dvdefaults-$name.py" > "$O/m-$name.edit.log" 2>&1; then
        rg_log "$O/m-$name.log" nice -n 19 timeout 600 "$O/t" "$O/settings-$name.xml"
      else rg_item "dvdefaults-mutant-$name" FAILED "the mutant no longer applies"; continue; fi
      rg_rm "$O/settings-$name.xml"
    elif mutant "dvdefaults-$name" "$TS/mut-dvdefaults-$name.py" "$file" &&
      rg_bridge "$RG_W/mut/dvdefaults-$name" "$L" "$F" "$TS/dvdefaults_test.c" "$O/m-$name"; then
      rg_log "$O/m-$name.log" nice -n 19 timeout 600 "$O/m-$name" "$K/system/settings/settings.xml"
      rg_rm "$RG_W/mut/dvdefaults-$name" "$O/m-$name"
    else
      rg_item "dvdefaults-mutant-$name" FAILED "the mutant no longer applies or does not build"
      rg_rm "$RG_W/mut/dvdefaults-$name" "$O/m-$name"; continue
    fi
    n=$(grep -a -c '^FAIL:' "$O/m-$name.log")
    if grep -a -q "^FAIL: $want:" "$O/m-$name.log"; then
      rg_item "dvdefaults-mutant-$name" PASSED "caught by $want: $n checks fail ($(grep -a '^FAIL:' "$O/m-$name.log" | sed 's/^FAIL: //; s/:.*//' | sort | uniq -c | awk '{print $2 " " $1}' | tr '\n' ';' | sed 's/;$//'))"
    else rg_item "dvdefaults-mutant-$name" FAILED "NOT CAUGHT by $want: $n checks fail"; fi
  done
  rg_rm "$O/t"
}

# A level 1 that contradicts itself (a maximum below the average or the minimum) in the mapping to a display
# (l1order_test.c, 3.0): to HDR10, Low-Latency and SDR it draws the picture of the same metadata without level 1, byte for
# byte; one that level 3 puts right, or in order, is taken. A mutant with its scene left in the colour space must fail it
# for every output. In Low-Latency, the scene of metadata that Hades made is kept to the source display up to twice its
# peak (dvbridge_level1_bound()); a mutant without that must fail those checks and no other.
stage_l1order() {
  local K L F O v f n
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  O=$RG_W/l1order; rg_fresh "$O"
  rg_bridge "$K" "$L" "$F" "$TS/l1order_test.c" "$O/t" ||
    { rg_item l1order FAILED "not built: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  rg_log "$O/l1order.log" gpu nice -n 19 timeout 600 "$O/t"
  v=$(rg_pass "$O/l1order.log" '^PASSED: 0 failed$')
  rg_item l1order "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/l1order.log") checks"
  if mutant l1order-kept "$TS/mut-l1order-kept.py" dvbridge_placebo.c &&
    rg_bridge "$RG_W/mut/l1order-kept" "$L" "$F" "$TS/l1order_test.c" "$O/m"; then
    rg_log "$O/m.log" gpu nice -n 19 timeout 600 "$O/m"
    f=0; for n in hdr10 low-latency sdr; do grep -a -q "^FAIL: $n-max-below-avg:" "$O/m.log" || f=$((f + 1)); done
    if [ "$f" = 0 ]; then rg_item l1order-mutant-kept PASSED "caught: $(grep -a -c '^FAIL:' "$O/m.log") checks fail"
    else rg_item l1order-mutant-kept FAILED "$f of the 3 outputs that must fail pass"; fi
  else rg_item l1order-mutant-kept FAILED "the mutant no longer applies or does not build"; fi
  if mutant l1order-unbounded "$TS/mut-l1order-unbounded.py" dvbridge_render.c &&
    rg_bridge "$RG_W/mut/l1order-unbounded" "$L" "$F" "$TS/l1order_test.c" "$O/m"; then
    rg_log "$O/m2.log" gpu nice -n 19 timeout 600 "$O/m"
    f=$(grep -a '^FAIL:' "$O/m2.log" | cut -d: -f2 | tr -d ' \n')
    if [ "$f" = own-over-by-83own-over-by-a-stopown-average-over-too ]; then
      rg_item l1order-mutant-unbounded PASSED "caught: the 3 checks of a maximum up to a stop over fail, and no other"
    else rg_item l1order-mutant-unbounded FAILED "failing: ${f:-none}"; fi
  else rg_item l1order-mutant-unbounded FAILED "the mutant no longer applies or does not build"; fi
  rg_rm "$RG_W/mut/l1order-kept" "$RG_W/mut/l1order-unbounded" "$O/m" "$O/t"
}

# How far the spline takes the average of a scene towards its place in the display's range (scenebright_test.c, 3.0:
# scene_adaptation() of dvbridge_placebo.c), on libplacebo's own table of the tone curve: SDR, the other curves, a
# display under 1000 cd/m2, a picture without level 1 and one brighter than mastered keep libplacebo's value; a scene of
# level 1 takes 0.4, and up to 0.8 where it is bright; every curve rises and ends at the peak, and a brighter average
# never comes out lower. Two mutants: libplacebo's value for every scene (the checks of the averages must fail and no
# other), and the scene's given to SDR too (its check and no other).
stage_scenebright() {
  local K L F O v n f
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  O=$RG_W/scenebright; rg_fresh "$O"
  rg_bridge "$K" "$L" "$F" "$TS/scenebright_test.c" "$O/t" ||
    { rg_item scenebright FAILED "not built: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  rg_log "$O/scenebright.log" nice -n 19 timeout 600 "$O/t"
  v=$(rg_pass "$O/scenebright.log" '^PASSED: 0 failed, [0-9]+ checks$')
  rg_item scenebright "$(rg_say "$v")" "$(rg_rest "$v")"
  for n in off sdr; do
    if mutant "scenebright-$n" "$TS/mut-scenebright-$n.py" dvbridge_placebo.c &&
      rg_bridge "$RG_W/mut/scenebright-$n" "$L" "$F" "$TS/scenebright_test.c" "$O/m"; then
      rg_log "$O/m-$n.log" nice -n 19 timeout 600 "$O/m"
      f=$(grep -a '^FAIL:' "$O/m-$n.log" | cut -d: -f2 | tr -d ' ' | tr '\n' ' ')
      case "$n:$f" in
        "off:average-1 average-819 average-1227 average-1600 average-2081 average-2500 average-3600 " | "sdr:sdr ")
          rg_item "scenebright-mutant-$n" PASSED "caught: ${f% }" ;;
        *) rg_item "scenebright-mutant-$n" FAILED "failing: ${f:-none}" ;;
      esac
    else rg_item "scenebright-mutant-$n" FAILED "the mutant no longer applies or does not build"; fi
    rg_rm "$RG_W/mut/scenebright-$n" "$O/m"
  done
  rg_rm "$O/t"
}

# The response of Dolby Vision mapped to SDR to the scene's minimum (l1min_test.c, 2.0: minimum_map() of
# dvbridge_placebo.c), on libplacebo's own table of the tone curve: in one direction a minimum of 0, no level 1, and
# every mapping but BT.2390 to SDR keep libplacebo's function and its table bit for bit (and BT.2390's values from the
# scene's average up); in the other, the tables of BT.2390 to SDR with a minimum, both knees and the automatic curve
# at 203 cd/m2, against the response computed apart in double precision (l1min_ref.py). Two mutants: the response
# given to every curve to SDR (the test must fail it in the checks of the spline, of ST 2094-10 and of the automatic
# curve at 100 cd/m2 and no other), and the
# input read along a line instead of a square between the minimum and the average (the reference must fail it in the
# tables with a response, the test pass).
stage_l1min() {
  local K L F O v r n o
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  O=$RG_W/l1min; rg_fresh "$O"
  rg_bridge "$K" "$L" "$F" "$TS/l1min_test.c" "$O/t" ||
    { rg_item l1min FAILED "not built: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  rg_log "$O/l1min.log" nice -n 19 timeout 600 "$O/t"
  rg_log "$O/ref.log" $RG_PY "$TS/l1min_ref.py" "$O/l1min.log"
  v=$(rg_pass "$O/l1min.log" '^PASSED: 0 failed$')
  r=$(rg_pass "$O/ref.log" '^PASSED: 0 failed$')
  if [ "$(rg_say "$v")" = PASSED ] && [ "$(rg_say "$r")" = PASSED ]; then
    rg_item l1min PASSED "$(grep -a -c '^ok:' "$O/l1min.log") checks of the bridge ($(grep -a -c '^ok:   zero-' "$O/l1min.log") with minimum 0, $(grep -a -c '^ok:   same-' "$O/l1min.log") of the other mappings, $(grep -a -c '^ok:   responds-' "$O/l1min.log") of BT.2390 to SDR); reference: $(grep -a -m1 '^ok:   cases:' "$O/ref.log" | cut -c14-); $(grep -a -m1 '^REF ' "$O/ref.log" | cut -c5-)"
  else rg_item l1min FAILED "bridge: $(rg_rest "$v"); reference: $(rg_rest "$r")"; fi
  # the response given to every curve to SDR: the spline's and ST 2094-10's checks, and no other
  if mutant l1min-any-curve "$TS/mut-l1min-any-curve.py" dvbridge_placebo.c &&
    rg_bridge "$RG_W/mut/l1min-any-curve" "$L" "$F" "$TS/l1min_test.c" "$O/ma"; then
    rg_log "$O/ma.log" nice -n 19 timeout 600 "$O/ma"
    n=$(grep -a -c -E '^FAIL: same-sdr100-(spline|st2094|auto)-' "$O/ma.log"); o=$(grep -a '^FAIL:' "$O/ma.log" | grep -a -c -v -E '^FAIL: same-sdr100-(spline|st2094|auto)-')
    if [ "$n" -gt 0 ] && [ "$o" = 0 ]; then rg_item l1min-mutant-any-curve PASSED "the response on every curve to SDR: caught, $n checks of the spline, ST 2094-10 and the automatic curve at 100 cd/m2 fail and no other"
    else rg_item l1min-mutant-any-curve FAILED "the response on every curve to SDR: $n checks of the spline, ST 2094-10 and the automatic curve at 100 cd/m2 fail, $o others"; fi
  else rg_item l1min-mutant-any-curve FAILED "the mutant no longer applies or does not build"; fi
  rg_rm "$RG_W/mut/l1min-any-curve" "$O/ma"
  # the input read along a line: the test passes, the reference fails the tables with a response
  if mutant l1min-phi-linear "$TS/mut-l1min-phi-linear.py" dvbridge_placebo.c &&
    rg_bridge "$RG_W/mut/l1min-phi-linear" "$L" "$F" "$TS/l1min_test.c" "$O/mp"; then
    rg_log "$O/mp.log" nice -n 19 timeout 600 "$O/mp"
    rg_log "$O/mp-ref.log" $RG_PY "$TS/l1min_ref.py" "$O/mp.log"
    n=$(grep -a -c '^FAIL: sdr' "$O/mp-ref.log")
    if grep -a -q '^PASSED: 0 failed$' "$O/mp.log" && [ "$n" -gt 0 ]; then
      rg_item l1min-mutant-phi-linear PASSED "the input read along a line: caught by the reference in $n tables ($(grep -a -c '^ok:   sdr' "$O/mp-ref.log") as they were: no response there), the test of the bridge passes"
    else rg_item l1min-mutant-phi-linear FAILED "the input read along a line: $n tables fail the reference; the test: $(grep -a -m1 -E '^(PASSED|FAILED)' "$O/mp.log")"; fi
  else rg_item l1min-mutant-phi-linear FAILED "the mutant no longer applies or does not build"; fi
  rg_rm "$RG_W/mut/l1min-phi-linear" "$O/mp"
  rg_rm "$O/t"
}

# The curve of Dolby Vision mapped to SDR that keeps the shadows (sdrshadows_test.c, 3.0: shadows_map() of
# dvbridge_placebo.c), on libplacebo's own table of the tone curve: the tables of 63 scenes and displays against the
# curve computed apart in double precision (sdrshadows_ref.py), a grid of scenes whose tables never go down, go from
# black to the white and bring a higher average out higher, and what does not take it (a scene without an average, one that
# the display holds, an HDR display, the scene's minimum, the other curves). Five mutants: the shadows, a bright scene
# or the pivot left to the spline, which the reference must fail in the scenes of each, a scene without an average taken
# and an HDR display taken, which the test must fail in that check and no other.
stage_sdrshadows() {
  local K L F O v r m n f want
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  O=$RG_W/sdrshadows; rg_fresh "$O"
  rg_bridge "$K" "$L" "$F" "$TS/sdrshadows_test.c" "$O/t" ||
    { rg_item sdrshadows FAILED "not built: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  rg_log "$O/sdrshadows.log" nice -n 19 timeout 600 "$O/t"
  rg_log "$O/ref.log" $RG_PY "$TS/sdrshadows_ref.py" "$O/sdrshadows.log"
  v=$(rg_pass "$O/sdrshadows.log" '^PASSED: 0 failed$')
  r=$(rg_pass "$O/ref.log" '^PASSED: 0 failed$')
  if [ "$(rg_say "$v")" = PASSED ] && [ "$(rg_say "$r")" = PASSED ]; then
    rg_item sdrshadows PASSED "$(grep -a -c '^ok:' "$O/sdrshadows.log") checks of the bridge; reference: $(grep -a -m1 '^REF ' "$O/ref.log" | cut -c5-)"
  else rg_item sdrshadows FAILED "bridge: $(rg_rest "$v"); reference: $(rg_rest "$r")"; fi
  # <mutant>:<what must fail: a check of the test, or the tables of the reference with an average in this range>
  for m in toe:0-2199 whole:2001-4095 adapt:1-4095 average:no-average hdr:sdr-only; do
    n=${m%%:*}; want=${m#*:}
    if mutant "sdrshadows-$n" "$TS/mut-sdrshadows-$n.py" dvbridge_placebo.c &&
      rg_bridge "$RG_W/mut/sdrshadows-$n" "$L" "$F" "$TS/sdrshadows_test.c" "$O/m"; then
      rg_log "$O/m-$n.log" nice -n 19 timeout 600 "$O/m"
      rg_log "$O/m-$n-ref.log" $RG_PY "$TS/sdrshadows_ref.py" "$O/m-$n.log"
      case $want in
        [0-9]*)
          f=$(grep -a '^FAIL: [0-9]' "$O/m-$n-ref.log" | awk -v lo="${want%-*}" -v hi="${want#*-}" \
            '{ sub(":", "", $2); split($2, s, "-"); if (s[3] >= lo && s[3] <= hi) i++; else o++ } END { print i + 0, o + 0 }')
          if [ "${f% *}" -ge 9 ] && [ "${f#* }" = 0 ]; then
            rg_item "sdrshadows-mutant-$n" PASSED "caught by the reference in ${f% *} tables of averages $want and no other"
          else rg_item "sdrshadows-mutant-$n" FAILED "tables of averages $want and others that fail the reference: $f"; fi ;;
        *)
          f=$(grep -a '^FAIL:' "$O/m-$n.log" | cut -d' ' -f2 | tr -d ':' | tr '\n' ' ')
          if [ "${f% }" = "$want" ]; then rg_item "sdrshadows-mutant-$n" PASSED "caught: ${f% }"
          else rg_item "sdrshadows-mutant-$n" FAILED "failing: ${f:-none}"; fi ;;
      esac
    else rg_item "sdrshadows-mutant-$n" FAILED "the mutant no longer applies or does not build"; fi
    rg_rm "$RG_W/mut/sdrshadows-$n" "$O/m"
  done
  rg_rm "$O/t"
}

# The clip trim of level 8 in the mapping of Dolby Vision to a display (cliptrim_test.c, 2.0: dvbridge_level1_clip()
# of dvbridge_placebo.c, what dvbridge_trims.h says is taken), against the rule computed apart: in one direction
# nothing is taken (no clip trim, 2048, a code below 2048 also in one block of a blend, the trims of the mapping off,
# metadata without a level 254 block, the block for the target at 2048 among others, the nearest block below at 2048,
# a block whose target is not known, two blocks of the nearest target, a source no brighter than the display or than
# the block above, a scene at 4095) and the tone table is that without it, bit for bit; in the other, one code of
# the scene's brightest for each code above 2048 from a block for the target, else the blend of the nearest block
# below and the nearest above ((Tu - T) / (Tu - Tb) and (T - Tb) / (Tu - Tb) of the code of each; the source's peak
# as the top where none
# is above; the block above whole where none is below), never past 4095, and the table is that of a scene whose
# brightest is there. Fifteen mutants, each caught by its own checks and no other: codes below 2048 taken, twice the
# scale, the block below taken whole, the trims' switch ignored, the mapping not given the clip, the last of two
# blocks for the target taken, no ceiling, the shares of the blend swapped, the farthest block below or above looked
# for, a block of a target not known passed over, the first of two blocks of one target taken, the source's peak not
# compared, the last block with a code of a blend taken alone, or an ambiguous tie depending on block order.
stage_cliptrim() {
  local K L F O v n o m name ere what
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  O=$RG_W/cliptrim; rg_fresh "$O"
  rg_bridge "$K" "$L" "$F" "$TS/cliptrim_test.c" "$O/t" ||
    { rg_item cliptrim FAILED "not built: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  rg_log "$O/cliptrim.log" nice -n 19 timeout 600 "$O/t"
  rg_rm "$O/t"
  v=$(rg_pass "$O/cliptrim.log" '^PASSED: 0 failed$')
  rg_item cliptrim "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/cliptrim.log") checks, $(grep -a -c '^ok:   clip-' "$O/cliptrim.log") clips as the rule gives them, $(grep -a -c '^ok:   same-' "$O/cliptrim.log") cases with none"
  local M=(
    "sign;^FAIL: (table-)?same-hdr1000-none-(negative|negative-below|absent|blend-negative|blend-absent):;codes below 2048 (and 0) taken"
    "scale;^FAIL: clip-;two codes for each code"
    "whole;^FAIL: clip-(hdr1000|ll1202)-below;the block below the target taken whole"
    "trims-off;^FAIL: (table-)?same-(hdr1000|sdr100)-trims-off-none-trims-off;taken with the trims off"
    "unmapped;^FAIL: (map|table|moves)-(hdr1000|ll1202|sdr100)-;the mapping not given the clip"
    "last-own;^FAIL: clip-hdr1000-own-first-of-two:;the last of two blocks for the target taken"
    "ceiling;^FAIL: clip-hdr1000-own48-clamp:;no ceiling at 4095"
    "blend-swap;^FAIL: clip-(hdr1000|ll1202)-blend-;the shares of the blend swapped"
    "farthest-below;^FAIL: ((clip|moves)-(hdr1000|ll1202)-below-nearest-|((table-)?same-hdr1000-none-(below-farther|tie-below-order-[0-5]):));the farthest block below looked for"
    "farthest-above;^FAIL: ((clip|moves)-(hdr1000|sdr100)-above-nearest-|(table-)?same-hdr1000-none-tie-above-order-[0-5]:);the farthest block above looked for"
    "unknown-ignored;^FAIL: (table-)?same-hdr1000-none-unknown-with-known:;a block of a target not known passed over"
    "tie-taken;^FAIL: (table-)?same-(hdr1000-none-tie-(above|below)(-order-[0-5])?|ll1202-none-tie-below):;the first of two blocks of one target taken"
    "order;^FAIL: (table-)?same-hdr1000-none-tie-(above|below)-order-[0-5]:;ties depending on the order of the blocks"
    "blend-one-code;^FAIL: clip-(hdr1000-blend-27-37-both|ll1202-blend-1-37-both):;the last block with a code of a blend taken alone"
    "source-ignored;^FAIL: (table-)?same-(hdr1000-none-(above-at-source|blend-above-source)|ll1202-none-source-1000):;the source's peak not compared"
  )
  for m in "${M[@]}"; do
    IFS=';' read -r name ere what <<< "$m"
    if mutant "cliptrim-$name" "$TS/mut-cliptrim-$name.py" dvbridge_placebo.c &&
      rg_bridge "$RG_W/mut/cliptrim-$name" "$L" "$F" "$TS/cliptrim_test.c" "$O/m-$name"; then
      rg_log "$O/m-$name.log" nice -n 19 timeout 600 "$O/m-$name" < /dev/null
      n=$(grep -a -c -E "$ere" "$O/m-$name.log"); o=$(grep -a '^FAIL:' "$O/m-$name.log" | grep -a -c -v -E "$ere")
      if [ "$n" -gt 0 ] && [ "$o" = 0 ]; then rg_item "cliptrim-mutant-$name" PASSED "$what: caught, $n checks of it fail and no other"
      else rg_item "cliptrim-mutant-$name" FAILED "$what: $n checks of it fail, $o others"; fi
    else rg_item "cliptrim-mutant-$name" FAILED "the mutant no longer applies or does not build"; fi
    rg_rm "$RG_W/mut/cliptrim-$name" "$O/m-$name"
  done
}

# The HDR10 metadata an output is told of a picture of Dolby Vision (l6static_test.c, 2.0: dvbridge_hdr10_static()) for
# each kind of level 6 block, against what a licensed decoder sent for the same metadata: in one direction no block,
# one of all four 0, a whole block, one that cannot be a mastering display and one of a black level alone as before;
# in the other a block of light levels alone ({0, 0, MaxCLL, MaxFALL}) gives the range of the source with its light
# levels, as the decoder sent them. Two mutants: those light levels left out (the rule until 2.0: the checks of that
# block must fail and no other) and taken with a black level alone too (the check of that block must fail, no other).
stage_l6static() {
  local K L F O v n o m name want
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  O=$RG_W/l6static; rg_fresh "$O"
  rg_bridge "$K" "$L" "$F" "$TS/l6static_test.c" "$O/t" ||
    { rg_item l6static FAILED "not built: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  rg_log "$O/l6static.log" nice -n 19 timeout 600 "$O/t"
  v=$(rg_pass "$O/l6static.log" '^PASSED: 0 failed$')
  rg_item l6static "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/l6static.log") checks; $(grep -a -m1 '^CASES ' "$O/l6static.log" | cut -c7-)"
  # <mutant>:<ERE of the ids of the checks that must fail, and of no other>
  for m in 'light-dropped:(decoder-)?light-only' 'black-ignored:black-only'; do
    name=${m%%:*}; want=${m#*:}
    if mutant "l6static-$name" "$TS/mut-l6static-$name.py" dvbridge_placebo.c &&
      rg_bridge "$RG_W/mut/l6static-$name" "$L" "$F" "$TS/l6static_test.c" "$O/m-$name"; then
      rg_log "$O/m-$name.log" nice -n 19 timeout 600 "$O/m-$name"
      n=$(grep -a -c -E "^FAIL: $want" "$O/m-$name.log"); o=$(grep -a '^FAIL:' "$O/m-$name.log" | grep -a -c -v -E "^FAIL: $want")
      if [ "$n" -gt 0 ] && [ "$o" = 0 ]; then
        rg_item "l6static-mutant-$name" PASSED "caught: $n checks fail ($(grep -a '^FAIL:' "$O/m-$name.log" | sed 's/^FAIL: //; s/:.*//' | tr '\n' ' ' | sed 's/ $//')), no other"
      else rg_item "l6static-mutant-$name" FAILED "$n checks of $want fail, $o others"; fi
    else rg_item "l6static-mutant-$name" FAILED "the mutant no longer applies or does not build"; fi
    rg_rm "$RG_W/mut/l6static-$name" "$O/m-$name"
  done
  rg_rm "$O/t"
}

# Where brighter than mastered starts and how much of its rise it gives (expandshape_test.c, 2.0:
# dvbridge_hdr10_mapping::expand_start and expand_held, videoscreen.hadesdvbrighterstart and
# videoscreen.hadesdvbrighteramount) where Hades maps Dolby Vision to the display (Low-Latency, Dolby Vision as HDR10
# mapped to it), through libplacebo's own table of the tone curve: in one direction the shape at its default keeps the
# function of before and its table bit for bit; in the other every start and share held back takes the scene's
# brightest where its definition says, no table above the default's nor below the scene as mastered, one function a
# step. A mutant gives more than the default's rise where some of it is held back: the checks of the definition and of
# the ceiling must fail, and no other.
stage_expandshape() {
  local K L F O v n o m name want
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  O=$RG_W/expandshape; rg_fresh "$O"
  rg_bridge "$K" "$L" "$F" "$TS/expandshape_test.c" "$O/t" ||
    { rg_item expandshape FAILED "not built: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  rg_log "$O/expandshape.log" nice -n 19 timeout 600 "$O/t"
  v=$(rg_pass "$O/expandshape.log" '^PASSED: 0 failed$')
  rg_item expandshape "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/expandshape.log") checks; $(grep -a -m1 '^ok:   definition: ' "$O/expandshape.log" | cut -c19-200)"
  # <mutant>:<ERE of the ids of the checks that must fail, and of no other>
  for m in 'above:(definition|ceiling)'; do
    name=${m%%:*}; want=${m#*:}
    if mutant "expandshape-$name" "$TS/mut-expandshape-$name.py" dvbridge_placebo.c &&
      rg_bridge "$RG_W/mut/expandshape-$name" "$L" "$F" "$TS/expandshape_test.c" "$O/m-$name"; then
      rg_log "$O/m-$name.log" nice -n 19 timeout 600 "$O/m-$name"
      n=$(grep -a -c -E "^FAIL: $want" "$O/m-$name.log"); o=$(grep -a '^FAIL:' "$O/m-$name.log" | grep -a -c -v -E "^FAIL: $want")
      if [ "$n" -gt 0 ] && [ "$o" = 0 ]; then
        rg_item "expandshape-mutant-$name" PASSED "caught: $n checks fail ($(grep -a '^FAIL:' "$O/m-$name.log" | sed 's/^FAIL: //; s/:.*//' | tr '\n' ' ' | sed 's/ $//')), no other"
      else rg_item "expandshape-mutant-$name" FAILED "$n checks of $want fail, $o others"; fi
    else rg_item "expandshape-mutant-$name" FAILED "the mutant no longer applies or does not build"; fi
    rg_rm "$RG_W/mut/expandshape-$name" "$O/m-$name"
  done
  rg_rm "$O/t"
}

# What the luma hook of an upscaler's shader (an mpv user shader that hooks LUMA: PL_HOOK_LUMA_INPUT) sees in a picture
# of Dolby Vision drawn by libplacebo (upscale_hook_test.c, 2.0): with the composer of CCM 001, the composed luma, texel
# for texel the same floats as the composer writes when it only composes; with libplacebo's own reshaping, the base
# layer's luma as it was uploaded, not composed. A picture of the FEL stream (p1200) with its enhancement layer and
# without it (as profile 8.1 is composed). The bridge gives the upscaler a picture of Dolby Vision only where it is
# composed as CCM 001 composes it. Then the bridge of the tree under test draws Dolby Vision rebuilt as HDR10 or SDR
# with the upscalers (upscaledv_test.c): a picture of profiles 7 FEL, 8.1 and 5 at its own size, the same bytes with
# an upscaler as without; its layers made half as large, drawn by each upscaler that the bridge takes for Dolby
# Vision, no further from the picture drawn from the whole layers than Lanczos 3 in Delta E ITP (the rule of the
# test), and by each of the others not at all; with libplacebo's reshaping, not at all; a picture that the composer
# refuses drawn again without it. Five mutants of the bridge (Dolby Vision never upscaled, upscaled with the
# reshaping, every upscaler taken, a picture that the composer refused shown as the upscaler drew it, not drawn again
# without it) must each fail the check named for it.
stage_upscaledv() {
  local L F GL VK O d e v K U c n m
  L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"; GL=$(rg_glinc) || rg_fail "GL headers"; VK=$(rg_vkinc)
  [ -f "$DATA/p1200/meta.bin" ] || { rg_item upscaledv-hook FAILED "no pictures (stage data)"; return 1; }
  O=$RG_W/upscaledv; rg_fresh "$O"
  if ! { gcc -std=gnu11 -O1 -g -Wall -Wno-unused-function -I"$L/include" -I"$F/include" -I"$GL" -I"$VK" -I"$TS" \
           -c -o "$O/t.o" "$TS/upscale_hook_test.c" &&
         g++ -o "$O/t" "$O/t.o" "$L/lib/libplacebo.a" -L"$F/lib" -lavformat -lavcodec -lavutil -lm -latomic -pthread \
           -ldl /usr/lib/x86_64-linux-gnu/libEGL.so.1; } > "$O/t.build.log" 2>&1; then
    rg_item upscaledv-hook FAILED "not built: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1
  fi
  for e in el:X=1 noel:DV_NOEL=1; do
    d=${e%%:*}
    rg_log "$O/hook-$d.log" gpu "${e#*:}" nice -n 19 timeout 1200 "$O/t" "$DATA/p1200"
    v=$(rg_pass "$O/hook-$d.log" '^PASSED: 0 failed$')
    rg_item "upscaledv-hook-$d" "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/hook-$d.log") checks; $(grep -a -m1 'ccm-hook-composed:' "$O/hook-$d.log" | sed 's/^[a-zA-Z: ]*ccm-hook-composed: //' | cut -c1-160)"
  done
  rg_rm "$O/t" "$O/t.o"
  K=$(rg_kodi) || rg_fail "Kodi tree"
  U=$K/system/hades/upscalers
  [ -f "$IN/p5-51.meta" ] && [ -f "$IN/profile8.meta" ] || { rg_item upscaledv-render FAILED "no inputs (stage data)"; return 1; }
  if ! rg_bridge "$K" "$L" "$F" "$TS/upscaledv_test.c" "$O/u" "$SRC"; then
    rg_item upscaledv-render FAILED "not built: $(tail -n 3 "$O/u.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1
  fi
  for c in "fel fid:$DATA/p1200" "p81 raw:$IN/profile8.meta:$IN/hdr10bl-96.yuv:3840:2160:1" \
           "p5 raw:$IN/p5-51.meta:$IN/p5-51-bl.yuv:3840:2160:1"; do
    set -- $c
    rg_log "$O/render-$1.log" gpu nice -n 19 timeout 2400 "$O/u" "$U" "$1" "$2"
    v=$(rg_pass "$O/render-$1.log" '^PASSED: 0 failed$')
    rg_item "upscaledv-render-$1" "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/render-$1.log") checks; Delta E ITP mean/edges from the whole picture, mapped to 1000 cd/m2:$(awk '/^deitp: .* map 1 / {n = $0; sub(/^deitp: [^ ]+ map 1 +/, "", n); sub(/ +mean /, " ", n); sub(/ edges /, "/", n); sub(/ p95.*/, "", n); printf " %s;", n}' "$O/render-$1.log")"
  done
  for m in "dv-off half 1 half-upscaled" "legacy legacy 1 legacy-not-upscaled" "all-methods half 1,2 half-refused" \
           "uncomposed uncomposed 1 uncomposed-redrawn" "no-retry uncomposed 1 uncomposed-redrawn"; do
    set -- $m
    n=$1
    if ! { mutant "upscaledv-$n" "$TS/mut-upscaledv-$n.py" dvbridge_render.c &&
           rg_bridge "$RG_W/mut/upscaledv-$n" "$L" "$F" "$TS/upscaledv_test.c" "$O/m-$n" "$SRC"; }; then
      rg_item "upscaledv-mutant-$n" FAILED "not applied or not built: $(cat "$RG_W/mut/upscaledv-$n.edit.log" "$O/m-$n.build.log" 2> /dev/null | tail -n 2 | tr '\n' ' ' | cut -c1-200)"
      continue
    fi
    rg_log "$O/m-$n.log" gpu UD_MAPS=0 "UD_CHECKS=$2" "UD_METHODS=$3" nice -n 19 timeout 1200 "$O/m-$n" "$U" fel "fid:$DATA/p1200"
    if grep -a -q "^FAIL: $4:" "$O/m-$n.log"; then
      rg_item "upscaledv-mutant-$n" PASSED "caught by $4: $(grep -a -m1 "^FAIL: $4:" "$O/m-$n.log" | sed 's/^FAIL: //' | cut -c1-200)"
    else
      rg_item "upscaledv-mutant-$n" FAILED "NOT CAUGHT by $4: $(grep -a -c '^FAIL' "$O/m-$n.log") lines FAIL; $(rg_last "$O/m-$n.log")"
    fi
    rg_rm "$O/m-$n" "$RG_W/mut/upscaledv-$n"
  done
  rg_rm "$O/u"
}

# The upscalers with a picture of Dolby Vision that goes out natively, in the source transport (upscalesrc_test.c): the
# packer's passes from a luma that the upscaler's shaders drew against the same passes on the CPU; a picture at its own
# size the same bytes with an upscaler set; the layers made smaller (3/2, 2, 3) drawn with each upscaler and measured
# against the whole picture on the transport as the display decodes it (both layers of profile 7, profile 8.1,
# profile 5 as composed and in the IPT tunnel); the direct way against the reference of the check of the bytes; (2.0)
# the upscaler handed over while the video plays, as Kodi hands it over, on one renderer: the pause under the GUI drawn
# again and the next picture drawn directly, each as a renderer that had that upscaler from the start draws it. Four
# mutants must each fail a check: the values of the drawn luma not held to the codes, the filter not widened where the
# drawn luma is larger than the picture's place (the packer), the reference without the upscaler (the check of the
# bytes), what the render before left for a frame with something drawn over it still taken after a hand-over (switch).
stage_upscalesrc() {
  local L F K U O c v m n P81 P5
  L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  K=$(rg_kodi) || rg_fail "Kodi tree"
  U=$K/system/hades/upscalers
  [ -f "$DATA/p1200/meta.bin" ] || { rg_item upscalesrc FAILED "no pictures (stage data)"; return 1; }
  [ -f "$IN/p5-51.meta" ] && [ -f "$IN/profile8.meta" ] || { rg_item upscalesrc FAILED "no inputs (stage data)"; return 1; }
  O=$RG_W/upscalesrc; rg_fresh "$O"
  if ! rg_bridge "$K" "$L" "$F" "$TS/upscalesrc_test.c" "$O/u" "$SRC"; then
    rg_item upscalesrc FAILED "not built: $(tail -n 3 "$O/u.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1
  fi
  P81="raw:$IN/profile8.meta:$IN/hdr10bl-96.yuv:3840:2160:1"
  P5="raw:$IN/p5-51.meta:$IN/p5-51-bl.yuv:3840:2160:1"
  for c in "packer packer $P81 X=1" "fel own,scaled,verify,switch fid:$DATA/p1200 X=1" \
           "p81 own,scaled,verify,switch $P81 X=1" "p5 own,scaled,verify,switch $P5 X=1" \
           "p5-ipt own,scaled,verify,switch $P5 US_IPT=1"; do
    set -- $c
    rg_log "$O/$1.log" gpu "US_CHECKS=$2" "$4" nice -n 19 timeout 5400 "$O/u" "$U" "$1" "$3"
    v=$(rg_pass "$O/$1.log" '^PASSED: 0 failed$')
    rg_item "upscalesrc-$1" "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/$1.log") checks$(awk '/^deitp: / {printf "%s %s", (n++ ? ";" : "; Delta E ITP mean/edges from the whole picture:"), $3; for (i = 4; $i != "mean"; i++) printf " %s", $i; printf " %s/%s", $(i + 1), $(i + 3)}' "$O/$1.log")"
  done
  for m in "guard dvbridge_source.c packer packer-model" "widen dvbridge_source.c packer packer-table" \
           "reference dvbridge_render.c verify verify" "reuse dvbridge_render.c switch switch-paused 1,3"; do
    set -- $m
    n=$1
    if ! { mutant "upscalesrc-$n" "$TS/mut-upscalesrc-$n.py" "$2" &&
           rg_bridge "$RG_W/mut/upscalesrc-$n" "$L" "$F" "$TS/upscalesrc_test.c" "$O/m-$n" "$SRC"; }; then
      rg_item "upscalesrc-mutant-$n" FAILED "not applied or not built: $(cat "$RG_W/mut/upscalesrc-$n.edit.log" "$O/m-$n.build.log" 2> /dev/null | tail -n 2 | tr '\n' ' ' | cut -c1-200)"
      continue
    fi
    # (the upscalers: RAVU lite, or for the switch two, handed over one after the other into the same place)
    rg_log "$O/m-$n.log" gpu "US_CHECKS=$3" "US_METHODS=${5:-1}" US_SHRINKS=2 nice -n 19 timeout 2400 "$O/m-$n" "$U" p81 \
      "$P81"
    if grep -a -q "^FAIL: $4:" "$O/m-$n.log"; then
      rg_item "upscalesrc-mutant-$n" PASSED "caught by $4: $(grep -a -m1 "^FAIL: $4:" "$O/m-$n.log" | sed 's/^FAIL: //' | cut -c1-200)"
    else
      rg_item "upscalesrc-mutant-$n" FAILED "NOT CAUGHT by $4: $(grep -a -c '^FAIL' "$O/m-$n.log") lines FAIL; $(rg_last "$O/m-$n.log")"
    fi
    rg_rm "$O/m-$n" "$RG_W/mut/upscalesrc-$n"
  done
  rg_rm "$O/u"
}

# ACNet f8b8, the upscaler for animation (2.0). The file that Kodi carries is read strictly as text (acnet_strict.py):
# every line of a form that the reader knows, every texture bound in its pass and saved before it is read, the pixel
# shuffle last, and 5116 parameters, as its author publishes; five broken copies must each stop the reader. The
# reference (ref/render/acnet-f8b8.ref, made once by acnet_ref.py) must have been made from this file. The shader is
# loaded and drawn by the bridge (upscale_acnet_test.c) against the reference, and two mutants must fail it: the
# bridge giving the file of another upscaler, and a copy of the shader with one weight changed by 1 %.
stage_acnet() {
  local L F K U O v n edit sha
  L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"; K=$(rg_kodi) || rg_fail "Kodi tree"
  U=$K/system/hades/upscalers
  O=$RG_W/acnet; rg_fresh "$O"
  v=$($RG_PY "$TS/acnet_strict.py" "$U/acnet_f8b8.glsl" 2>&1 | head -n 1)
  case $v in
    "OK   acnet_f8b8.glsl ACNet F8B8 passes=20 params=5116 "*) rg_item acnet-strict PASSED "$v" ;;
    *) rg_item acnet-strict FAILED "$v" ;;
  esac
  # (each a copy with one fault: a line of a form the reader does not know, a texture bound before it is saved, the
  # pixel shuffle not clamped, a number that is not finite, a pass after the pixel shuffle)
  for edit in "unknown|t.replace(');\n    result += vec4(', ');\n    result *= 2.0;\n    result += vec4(', 1)" \
              "unsaved|t.replace('//!BIND LUMA\n', '//!BIND TMP2_TEX_0\n//!BIND LUMA\n', 1)" \
              "unclamped|t.replace('return vec4(clamp(c0, 0.0, 1.0), 0.0, 0.0, 1.0);', 'return vec4(c0, 0.0, 0.0, 1.0);', 1)" \
              "infinite|t.replace('0.48467752', '1e999', 1)" \
              "after|t + '\n' + t[:t.index('\n\n')] + '\n'"; do
    n=${edit%%|*}
    $RG_PY -c "import sys; t = open(sys.argv[1]).read(); u = ${edit#*|}; assert u != t; open(sys.argv[2], 'w').write(u)" \
      "$U/acnet_f8b8.glsl" "$O/strict-$n.glsl" > "$O/strict-$n.log" 2>&1 &&
      $RG_PY "$TS/acnet_strict.py" "$O/strict-$n.glsl" >> "$O/strict-$n.log" 2>&1
    v=$(grep -a -m1 '^STOP \|^OK \|Error' "$O/strict-$n.log" | cut -c1-200)
    case $v in "STOP "*) rg_item "acnet-strict-mutant-$n" PASSED "stopped: $v" ;; *) rg_item "acnet-strict-mutant-$n" FAILED "not stopped: $v" ;; esac
  done
  sha=$(sha256sum "$U/acnet_f8b8.glsl" | cut -d' ' -f1)
  if grep -q "^shader-sha256 $sha\$" "$REF/acnet-f8b8.ref"; then
    rg_item acnet-reference PASSED "made from this file (SHA256 ${sha:0:12}...)"
  else rg_item acnet-reference FAILED "not made from this file (SHA256 ${sha:0:12}...): make it again with acnet_ref.py"; fi
  if ! rg_bridge "$K" "$L" "$F" "$TS/upscale_acnet_test.c" "$O/u"; then
    rg_item acnet-draw FAILED "not built: $(tail -n 3 "$O/u.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1
  fi
  grep -q -i 'warning' "$O/u.build.log" && { echo "warnings building upscale_acnet_test:"; grep -i -A3 'warning' "$O/u.build.log" | head -n 20; }
  rg_log "$O/draw.log" gpu nice -n 19 timeout 1200 "$O/u" "$U" "$REF/acnet-f8b8.ref"
  v=$(rg_pass "$O/draw.log" '^PASSED: 0 failed$')
  rg_item acnet-draw "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/draw.log") checks; $(grep -a '^diff: ' "$O/draw.log" | sed 's/^diff: //' | tr '\n' ';' | cut -c1-300)"
  # the mutants: a copy of the shader with one weight of its first convolution 1 % off; the bridge giving ACNet the
  # file of ArtCNN
  mkdir -p "$O/w"
  cp "$U/FSRCNNX_x2_16-0-4-1.glsl" "$O/w/"
  $RG_PY -c "import sys; t = open(sys.argv[1]).read(); u = t.replace('vec4(-6.2188444, 1.0127466,', 'vec4(-6.2810328, 1.0127466,', 1); assert u != t; open(sys.argv[2], 'w').write(u)" \
    "$U/acnet_f8b8.glsl" "$O/w/acnet_f8b8.glsl" > "$O/m-weight.log" 2>&1 &&
    rg_log "$O/m-weight.log" gpu nice -n 19 timeout 1200 "$O/u" "$O/w" "$REF/acnet-f8b8.ref"
  if grep -a -q '^FAIL: reference:' "$O/m-weight.log"; then
    rg_item acnet-mutant-weight PASSED "caught by reference: $(grep -a -m1 '^FAIL: reference:' "$O/m-weight.log" | sed 's/^FAIL: //' | cut -c1-200)"
  else rg_item acnet-mutant-weight FAILED "NOT CAUGHT by reference: $(rg_last "$O/m-weight.log")"; fi
  if mutant acnet-file "$TS/mut-acnet-file.py" dvbridge_upscale.c &&
     rg_bridge "$RG_W/mut/acnet-file" "$L" "$F" "$TS/upscale_acnet_test.c" "$O/m-file"; then
    rg_log "$O/m-file.log" gpu nice -n 19 timeout 1200 "$O/m-file" "$U" "$REF/acnet-f8b8.ref"
    if grep -a -q '^FAIL: reference:' "$O/m-file.log"; then
      rg_item acnet-mutant-file PASSED "caught by reference: $(grep -a -m1 '^FAIL: reference:' "$O/m-file.log" | sed 's/^FAIL: //' | cut -c1-200)"
    else rg_item acnet-mutant-file FAILED "NOT CAUGHT by reference: $(rg_last "$O/m-file.log")"; fi
  else rg_item acnet-mutant-file FAILED "not applied or not built: $(cat "$RG_W/mut/acnet-file.edit.log" "$O/m-file.build.log" 2> /dev/null | tail -n 2 | tr '\n' ' ' | cut -c1-200)"; fi
  rg_rm "$O/u" "$O/m-file" "$O/w" "$RG_W/mut/acnet-file"
}

# An HDR10+ picture sent as Dolby Vision Low-Latency with the tone curve of its HDR10+ metadata, whose scene the display
# holds (hdr10plusfits_test.c, 2.0): libplacebo maps nothing (every band of the scene within one code of the picture as
# mastered), and the render says that the curve mapped nothing (dvbridge_render_hdr10plus_fits(), read from the steps
# of libplacebo's passes), as the note of the stream's first picture does, while it still says that the curve was
# given; a scene brighter than the display is mapped and not said to fit; Standard, and statistics alone, say nothing
# of it; picture after picture, each says its own. Three mutants must each fail their check: the passes never read as
# mapping (a mapped scene said to fit), always read as mapping (nothing ever said to fit), what the render before read
# kept (a scene that fits after one that was mapped).
stage_hdr10plusfits() {
  local K L F O v m n want
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  O=$RG_W/hdr10plusfits; rg_fresh "$O"
  rg_bridge "$K" "$L" "$F" "$TS/hdr10plusfits_test.c" "$O/t" ||
    { rg_item hdr10plusfits FAILED "not built: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  rg_log "$O/hdr10plusfits.log" gpu nice -n 19 timeout 1800 "$O/t" "$IN/profile8.meta"
  rg_rm "$O/t"
  v=$(rg_pass "$O/hdr10plusfits.log" '^PASSED: 0 failed$')
  rg_item hdr10plusfits "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/hdr10plusfits.log") checks; $(grep -a -m1 '^as mastered ll-fits:' "$O/hdr10plusfits.log" | cut -c13-120)"
  for m in "never-mapped ll-maps: not said to fit" "always-mapped ll-fits: said to fit" \
           "kept sequence: the third picture said to fit again"; do
    n=${m%% *}; want=${m#* }
    if mutant "hdr10plusfits-$n" "$TS/mut-hdr10plusfits-$n.py" dvbridge_render.c &&
      rg_bridge "$RG_W/mut/hdr10plusfits-$n" "$L" "$F" "$TS/hdr10plusfits_test.c" "$O/m-$n"; then
      rg_log "$O/m-$n.log" gpu nice -n 19 timeout 1800 "$O/m-$n" "$IN/profile8.meta"
      if grep -a -q "^FAIL: $want" "$O/m-$n.log"; then
        rg_item "hdr10plusfits-mutant-$n" PASSED "caught by \"$want\": $(grep -a -c '^FAIL:' "$O/m-$n.log") checks fail"
      else
        rg_item "hdr10plusfits-mutant-$n" FAILED "NOT CAUGHT by \"$want\": $(grep -a -c '^FAIL:' "$O/m-$n.log") checks fail"
      fi
    else rg_item "hdr10plusfits-mutant-$n" FAILED "the mutant no longer applies or does not build"; fi
    rg_rm "$RG_W/mut/hdr10plusfits-$n" "$O/m-$n"
  done
}

# Neutral grey out of every way that the player makes the output picture itself (greyramp_test.c, 2.0; an outside
# report on another player: most greys of a ramp came out with R, G and B apart in its RGB output). The bridge's own
# steps, exactly: a picture of floats that is exactly grey copied as Kodi copies it into 10 bits (full and limited
# range), 8 bits (dithered) and half floats (the finest target the copy takes), every pixel R = G = B. A grey ramp of
# profile 8.1 and of profile 5, each with an identity composer, drawn as HDR10 (as mastered and adjusted to a display
# of 1000 cd/m2) into the same targets: in half floats the components of every pixel within half a 10-bit code (the
# same ramp with its chroma a code off grey must be seen past that), in 10 and 8 bits no pixel more than a code apart
# (libplacebo's 32-bit floats and the fixed-point matrices of a profile 5 RPU round apart only where a grey falls
# between two levels); and packed as Dolby Vision Low-Latency and as native Dolby Vision (YCbCr 4:2:2 at 12 bits),
# every chroma sample 2048, exactly. The ramp for displays of 40 to 1000 cd/m2 with a black of their own, in Low-Latency
# and adjusted as HDR10: a brighter code of the source never darker, and every code on the lift of BT.2390. Four
# mutants must each fail their check: the dither of 8 bits with another threshold for blue, the limited range of 10
# bits with blue's black a code higher, the Cb of the transport from a luma 0.1 % off, and the lift with one power for
# every black.
stage_greyramp() {
  local K L F O v m n want file
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  O=$RG_W/greyramp; rg_fresh "$O"
  rg_bridge "$K" "$L" "$F" "$TS/greyramp_test.c" "$O/t" ||
    { rg_item greyramp FAILED "not built: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  rg_log "$O/greyramp.log" gpu nice -n 19 timeout 3600 "$O/t" "$IN/profile8.meta" "$IN/p5-96.meta"
  rg_rm "$O/t"
  v=$(rg_pass "$O/greyramp.log" '^PASSED: 0 failed$')
  rg_item greyramp "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/greyramp.log") checks, $(grep -a -c '^grey ' "$O/greyramp.log") ways"
  for m in "dither-channels:dvbridge_gl_pack.h synthetic grey, 8-bit full range, dithered: every pixel grey" \
           "limited-blue:dvbridge_gl_pack.h synthetic grey, 10-bit limited range: every pixel grey" \
           "cb:pack_gles300.frag profile 8.1 as Dolby Vision Low-Latency to 1000 cd/m2, YCbCr 4:2:2 12 bits: every pixel grey" \
           "lift-power:dvbridge_render.c Low-Latency to 40 cd/m2, black 0.5000: a brighter code is never darker"; do
    n=${m%%:*}; want=${m#*:}; file=${want%% *}; want=${want#* }
    if mutant "greyramp-$n" "$TS/mut-greyramp-$n.py" "$file" &&
      rg_bridge "$RG_W/mut/greyramp-$n" "$L" "$F" "$TS/greyramp_test.c" "$O/m-$n"; then
      rg_log "$O/m-$n.log" gpu nice -n 19 timeout 3600 "$O/m-$n" "$IN/profile8.meta" "$IN/p5-96.meta"
      if grep -a -q "^FAIL: $want" "$O/m-$n.log"; then
        rg_item "greyramp-mutant-$n" PASSED "caught by \"$want\": $(grep -a -c '^FAIL:' "$O/m-$n.log") checks fail"
      else
        rg_item "greyramp-mutant-$n" FAILED "NOT CAUGHT by \"$want\": $(grep -a -c '^FAIL:' "$O/m-$n.log") checks fail"
      fi
    else rg_item "greyramp-mutant-$n" FAILED "the mutant no longer applies or does not build"; fi
    rg_rm "$RG_W/mut/greyramp-$n" "$O/m-$n"
  done
}

# Dolby Vision Low-Latency through a DisplayPort to HDMI converter, which goes out as plain RGB of 8 bits (llrgb_test.c,
# 3.1): every pixel a level beside the picture's own value, no colour moved, the same picture as the bytes of the other
# form, and nothing else changed by it; fail closed. Seven mutants, each caught by the check that it is about.
stage_llrgb() {
  local K L F O v m n want text file
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  O=$RG_W/llrgb; rg_fresh "$O"
  rg_bridge "$K" "$L" "$F" "$TS/llrgb_test.c" "$O/t" ||
    { rg_item llrgb FAILED "not built: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  rg_log "$O/llrgb.log" gpu nice -n 19 timeout 1200 "$O/t" "$IN/profile8.meta"
  rg_rm "$O/t"
  v=$(rg_pass "$O/llrgb.log" '^PASSED: 0 failed$')
  rg_item llrgb "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/llrgb.log") checks; $(grep -a -m1 'both forms are the same picture' "$O/llrgb.log" | cut -c7-)"
  while IFS=';' read -r m want text; do
    if ! { mutant "llrgb-$m" "$TS/mut-llrgb-$m.py" dvbridge_render.c &&
           rg_bridge "$RG_W/mut/llrgb-$m" "$L" "$F" "$TS/llrgb_test.c" "$O/$m"; }; then
      rg_item "llrgb-mutant-$m" FAILED "the mutant no longer applies or does not build"; continue; fi
    rg_log "$O/$m.log" gpu nice -n 19 timeout 1200 "$O/$m" "$IN/profile8.meta"
    if grep -a -q "^FAIL: $want" "$O/$m.log"; then
      rg_item "llrgb-mutant-$m" PASSED "$text: caught by \"$want\", $(grep -a -c '^FAIL:' "$O/$m.log") checks fail"
    else rg_item "llrgb-mutant-$m" FAILED "$text: NOT CAUGHT by \"$want\": $(rg_last "$O/$m.log")"; fi
    rg_rm "$O/$m" "$RG_W/mut/llrgb-$m"
  done <<'M'
bytes;every pixel the level below or above;the bytes of the other form
limited;every pixel the level below or above;RGB in limited range
upside-down;every pixel the level below or above;the first row at the bottom
any-depth;a framebuffer of 10 bits refused;a framebuffer of any depth
stale;the frame prepared as RGB is not packed as the bytes;a frame of the form before
gui;as RGB the GUI is left to the caller;the GUI left to the packer
at-once;no way that draws into the framebuffer at once;the way that draws into the framebuffer at once
M
}

# HDR10+ sent as Dolby Vision Low-Latency, mapped by the tone curve of its metadata (llhdr10plus_test.c): HDR10+
# metadata made as FFmpeg gives them and taken by the bridge's own readers (what the mapping takes,
# dvbridge_hdr10plus_plain(); the profile 8.1 metadata made from them, dvbridge_hdr10plus_metadata()), over the grey
# ramp of llnits, against the curve of SMPTE ST 2094-40 8.7.4 computed apart in double precision: a scene of
# 4000 cd/m2 with a curve for 1000 cd/m2 on displays of 1000 (the curve as the studio made it), 600 and 2000 (adapted as
# libplacebo adapts it), a curve without a knee point, and a scene that the display holds (as mastered): every sample
# within one 12-bit code, the curve said and noted. Fail closed, byte for byte: statistics without a curve, and a curve
# that goes down, draw as without HDR10+; Dolby Vision Standard draws the same with HDR10+ given, also on the renderer
# that has just drawn Low-Latency with the curve, and says no curve. Two mutants: the curve never tried (checks of the
# cases with a curve fail, and no other), and the curve applied outside Low-Latency (checks of the cases of Dolby
# Vision Standard fail, and no other).
stage_llhdr10plus() {
  local K L F O v n o
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  O=$RG_W/llhdr10plus; rg_fresh "$O"
  rg_bridge "$K" "$L" "$F" "$TS/llhdr10plus_test.c" "$O/t" ||
    { rg_item llhdr10plus FAILED "not built: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  rg_log "$O/llhdr10plus.log" gpu nice -n 19 timeout 1800 "$O/t"
  rg_rm "$O/t"
  v=$(rg_pass "$O/llhdr10plus.log" '^PASSED: 0 failed$')
  rg_item llhdr10plus "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/llhdr10plus.log") checks; the most a sample is off, by case: $(grep -a '^summary curve-' "$O/llhdr10plus.log" | sed 's/^summary curve-//; s/: .* most \([0-9]*\) .*/ \1/' | tr '\n' ';' | sed 's/;$//')"
  if mutant llhdr10plus-untried "$TS/mut-llhdr10plus-untried.py" dvbridge_render.c &&
    rg_bridge "$RG_W/mut/llhdr10plus-untried" "$L" "$F" "$TS/llhdr10plus_test.c" "$O/m"; then
    rg_log "$O/m.log" gpu nice -n 19 timeout 1800 "$O/m"
    n=$(grep -a '^FAIL:' "$O/m.log" | grep -a -c '^FAIL: curve-')
    o=$(grep -a '^FAIL:' "$O/m.log" | grep -a -c -v '^FAIL: curve-')
    if [ "$n" -gt 0 ] && [ "$o" = 0 ]; then
      rg_item llhdr10plus-mutant-untried PASSED "the curve never tried: caught, $n checks of the cases with a curve fail and no other"
    else rg_item llhdr10plus-mutant-untried FAILED "the curve never tried: $n checks of the cases with a curve fail, $o others"; fi
  else rg_item llhdr10plus-mutant-untried FAILED "the mutant no longer applies or does not build"; fi
  rg_rm "$RG_W/mut/llhdr10plus-untried" "$O/m"
  if mutant llhdr10plus-outside "$TS/mut-llhdr10plus-outside.py" dvbridge_render.c &&
    rg_bridge "$RG_W/mut/llhdr10plus-outside" "$L" "$F" "$TS/llhdr10plus_test.c" "$O/mo"; then
    rg_log "$O/mo.log" gpu nice -n 19 timeout 1800 "$O/mo"
    n=$(grep -a '^FAIL:' "$O/mo.log" | grep -a -c '^FAIL: native-')
    o=$(grep -a '^FAIL:' "$O/mo.log" | grep -a -c -v '^FAIL: native-')
    if [ "$n" -gt 0 ] && [ "$o" = 0 ]; then
      rg_item llhdr10plus-mutant-outside PASSED "the curve applied outside Low-Latency: caught, $n checks of the cases of Dolby Vision Standard fail ($(grep -a '^FAIL: native-' "$O/mo.log" | sed 's/^FAIL: //; s/ (.*//' | tr '\n' ';' | sed 's/;$//')) and no other"
    else rg_item llhdr10plus-mutant-outside FAILED "the curve applied outside Low-Latency: $n checks of the cases of Dolby Vision Standard fail, $o others"; fi
  else rg_item llhdr10plus-mutant-outside FAILED "the mutant no longer applies or does not build"; fi
  rg_rm "$RG_W/mut/llhdr10plus-outside" "$O/mo"
}

# Which trim block of the Dolby Vision metadata the trim pass takes for a display (trims_test.c, issue #54): a level 2
# block for the display's peak first; else a level 8 block (content mapping v4.0) for it, its target from the level 10
# block of its index or from the published predefined targets; a target known neither way, two level 2 blocks either
# side of the display's peak and another display's block taken by none; of two level 2 blocks for one target and of
# several level 8 blocks for the display the first, whatever their primaries (as a licensed decoder, 2.0); no level 2
# block in metadata of content mapping v4.0; level 1 with level
# 3 as the mapping takes it, a minimum below 0 taken as 0 (dvbridge_level1_effective()). What the codes of a
# block mean (level 2 over the whole of PQ, level 8 with twice the range over black to the target), and the reference
# of the pass against what a licensed decoder made of the same blocks at 100, 1000 and 1202 cd/m2
# (trims_core_points.h). Mutants of dvbridge_trim_select() (level 8 never taken, level 8 before level 2, level 10 not
# read, level 2 taken in content mapping v4.0, two level 8 blocks for the display taken as none, the nearest of them
# taken, two level 2 blocks for one target taken as none, the last of them taken), of dvbridge_level1_effective() (a
# minimum below 0 refusing the block) and of dvbridge_trims.h (level 8 read as
# level 2, the reference in linear light) must each fail some check. Then the GLSL of the pass drawn by libplacebo on
# zink (trims_gpu_test.c)
# against that reference, HDR10, Low-Latency and SDR, levels 2 and 8; two mutants of the GLSL (the range of level 8
# left out, chroma weight and saturation gain on an HDR10 output) and one of its variables (chroma weight and
# saturation gain not on a Low-Latency output) must fail it. The colour of an SDR output, against IPT-PQ computed in
# the test: the chroma weight as a share of the intensity, its way out of the gamut or over the peak clipped a channel
# at a time, on a Low-Latency output too, left out of the GLSL and kept in its saturation gain must fail as well. The decoder's tables are a private input found by their
# SHA256 (inputs-dvbridge-trims.tsv): missing or different, the stage fails before it builds anything.
stage_trims() {
  local K L F O v m n name file test g
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  O=$RG_W/trims; rg_fresh "$O"
  rg_inputs "$HERE/inputs-dvbridge-trims.tsv" "$O/in" > "$O/inputs.log" ||
    { rg_item trims FAILED "inputs: $(tr '\n' ' ' < "$O/inputs.log" | cut -c1-200)"; return 1; }
  rg_bridge "$K" "$L" "$F" "$TS/trims_test.c" "$O/t" "$TS:$O/in" ||
    { rg_item trims FAILED "not built: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  rg_log "$O/trims.log" nice -n 19 timeout 600 "$O/t"
  rg_rm "$O/t"
  v=$(rg_pass "$O/trims.log" '^PASSED: 0 failed$')
  rg_item trims "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/trims.log") checks"
  if rg_bridge "$K" "$L" "$F" "$TS/trims_gpu_test.c" "$O/g"; then
    rg_log "$O/trims-gpu.log" gpu nice -n 19 timeout 600 "$O/g"
    rg_rm "$O/g"
    v=$(rg_pass "$O/trims-gpu.log" '^PASSED: 0 failed$')
    rg_item trims-gpu "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/trims-gpu.log") checks"
  else rg_item trims-gpu FAILED "not built: $(tail -n 3 "$O/g.build.log" | tr '\n' ' ' | cut -c1-200)"; fi
  # (3.1) a trim made from those either side of the display's peak: which ones and how much of each, and drawn or not
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  if rg_bridge "$K" "$L" "$F" "$TS/trimbetween_test.c" "$O/b"; then
    rg_log "$O/trims-between.log" gpu nice -n 19 timeout 600 "$O/b" "$IN/profile8.meta"
    rg_rm "$O/b"
    v=$(rg_pass "$O/trims-between.log" '^PASSED: 0 failed$')
    rg_item trims-between "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/trims-between.log") checks"
  else rg_item trims-between FAILED "not built: $(tail -n 3 "$O/b.build.log" | tr '\n' ' ' | cut -c1-200)"; fi
  # <mutant>;<file under tools/dvbridge>;<the checks that must fail, and no other>;<what>
  while IFS=';' read -r name file test g; do
    if mutant "trimbetween-$name" "$TS/mut-trimbetween-$name.py" "$file" &&
      rg_bridge "$RG_W/mut/trimbetween-$name" "$L" "$F" "$TS/trimbetween_test.c" "$O/m-b$name"; then
      rg_log "$O/m-b$name.log" gpu nice -n 19 timeout 600 "$O/m-b$name" "$IN/profile8.meta"
      n=$(grep -a '^FAIL:' "$O/m-b$name.log" | grep -a -c -E "^FAIL: ($test):")
      m=$(grep -a -c '^FAIL:' "$O/m-b$name.log")
      if [ "$n" -gt 0 ] && [ "$n" = "$m" ]; then rg_item "trims-between-mutant-$name" PASSED "$g: caught, $n checks of it fail and no other"
      else rg_item "trims-between-mutant-$name" FAILED "$g: $n checks of it fail, of $m"; fi
    else rg_item "trims-between-mutant-$name" FAILED "the mutant no longer applies or does not build"; fi
    rg_rm "$RG_W/mut/trimbetween-$name" "$O/m-b$name"
  done <<'M'
always;dvbridge_render.c;drawn-off|ll-off;the setting not asked
never;dvbridge_render.c;drawn-between|ll-between;the trim made and not drawn
nearest;dvbridge_placebo.c;both|both-l8|three|three-turned|below|below-sdr|l8-l10|at-source|first-of-two|cm40-l2-too|drawn-between|ll-between;the nearest block taken whole
level;dvbridge_placebo.c;cm40-l2-too|cm40-only-l2;level 2 taken in content mapping v4.0
range;dvbridge_placebo.c;both|both-l8|three|three-turned|below|below-sdr|above|l8-l10|at-source|over-source|first-of-two|cm40-l2-too|drawn-between|ll-between;read over the range of the nearest block and not the display's
M
  # <mutant>:<file under tools/dvbridge>:<test (t: trims_test, g: trims_gpu_test)>
  for m in no-l8:dvbridge_placebo.c:t l8-first:dvbridge_placebo.c:t no-l10:dvbridge_placebo.c:t \
           cm40-l2:dvbridge_placebo.c:t l8-tie-none:dvbridge_placebo.c:t l8-nearest:dvbridge_placebo.c:t \
           l2-tie-none:dvbridge_placebo.c:t l2-tie-last:dvbridge_placebo.c:t \
           l3-min-refused:dvbridge_placebo.c:t l8-as-l2:dvbridge_trims.h:t linear:dvbridge_trims.h:t \
           glsl-range:dvbridge_trims.h:g glsl-chroma-pq:dvbridge_trims.h:g chroma-sdr-only:dvbridge_trims.h:g \
           cw-times-i:dvbridge_trims.h:t cw-clipped:dvbridge_trims.h:t cw-peak-clipped:dvbridge_trims.h:t \
           cw-low-latency:dvbridge_trims.h:t glsl-cw-unused:dvbridge_trims.h:g glsl-cw-twice:dvbridge_trims.h:g; do
    name=${m%%:*}; file=${m#*:}; test=${file#*:}; file=${file%%:*}
    g=""; [ "$test" = g ] && g=gpu
    if mutant "trims-$name" "$TS/mut-trims-$name.py" "$file" &&
      rg_bridge "$RG_W/mut/trims-$name" "$L" "$F" "$TS/$([ "$test" = g ] && echo trims_gpu_test.c || echo trims_test.c)" \
        "$O/m-$name" "$TS:$O/in"; then
      rg_log "$O/m-$name.log" $g nice -n 19 timeout 600 "$O/m-$name"
      n=$(grep -a -c '^FAIL:' "$O/m-$name.log")
      if [ "$n" -gt 0 ]; then
        rg_item "trims-mutant-$name" PASSED "caught: $n checks fail ($(grep -a '^FAIL:' "$O/m-$name.log" | sed 's/^FAIL: //; s/:.*//' | tr '\n' ' ' | sed 's/ $//'))"
      else rg_item "trims-mutant-$name" FAILED "NOT CAUGHT"; fi
    else rg_item "trims-mutant-$name" FAILED "the mutant no longer applies or does not build"; fi
    rg_rm "$RG_W/mut/trims-$name" "$O/m-$name"
  done
}

# What is drawn over the picture of a frame presented a frame ahead (1.3, point 31, issue #40): a GUI composited as Kodi
# composites it over a scope picture of profile 8.1 and of profile 7 FEL, the box of the raster from the tile mask of
# the GUI texture against what the composite drew and the edges measured on the picture (which row of the raster each
# row of the mask is), and the frames packed with that box the bytes of the frames measured (p5gui_test.c, cover). The
# mask's rows taken the way the texture has them (mutant) must fail.
stage_p5cover() {
  local K L F O v
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  O=$RG_W/p5cover; rg_fresh "$O"
  rg_bridge "$K" "$L" "$F" "$TS/p5gui_test.c" "$O/p" ||
    { rg_item p5cover FAILED "not built: $(tail -n 3 "$O/p.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  rg_log "$O/cover.log" gpu X=1 nice -n 19 timeout 3600 "$O/p" "$IN/bl_el.mkv" cover "$K/system/shaders/GLES/2.0" "$IN" "$IN"
  v=$(rg_pass "$O/cover.log" '^ALL PASSED$')
  rg_item p5cover "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:   cover' "$O/cover.log") checks of the box of what is drawn, $(grep -a -c '^FAIL' "$O/cover.log") failed"
  if mutant p5cover "$TS/mut-guimask-rows.py" dvbridge_guimask.h && rg_bridge "$RG_W/mut/p5cover" "$L" "$F" "$TS/p5gui_test.c" "$O/p-mut"; then
    rg_log "$O/cover-mut.log" gpu X=1 nice -n 19 timeout 3600 "$O/p-mut" "$IN/bl_el.mkv" cover "$K/system/shaders/GLES/2.0" "$IN" "$IN"
    if grep -a -q '^FAILED' "$O/cover-mut.log"; then rg_item p5cover-rows-mutant PASSED "fails as it must: $(grep -a -c '^FAIL:' "$O/cover-mut.log") checks"
    else rg_item p5cover-rows-mutant FAILED "not caught"; fi
  else rg_item p5cover-rows-mutant FAILED "the mutant no longer applies or does not build"; fi
  rg_rm "$RG_W/mut/p5cover" "$O/p" "$O/p-mut"
}

# The GUI over a frame of standard Dolby Vision that goes out converted composited by the packer of the converted
# transport as it packs (dvbridge_render_set_gui_in_place_standard(); p5gui_test.c, fold): two renderers draw the same
# frames, one with Kodi's composite of the tree's shaders into the picture as before, the other with the packer's. Every
# pixel that the GUI covers neither at itself nor at the even pixel of its pair the same bytes; under the GUI at most a
# code apart (the largest difference said); the metadata and the level 5 block measured the same, with GUIs over and
# beside the bars of a scope picture, an OSD coming in and going out (measured, and with the box of a frame presented a
# frame ahead), menus over the whole screen, and alphas around the bounds at which the blend leaves the picture's alpha
# of 2; a picture drawn again under the GUI taken again without a copy; dvguilevel; the black lifted and another GUI
# white. Then the times (llvmpipe: said, not judged), and six mutants that must each fail: the edges measured on the
# picture alone, any alpha of the GUI over a bar drawn over, the copy kept, the black not lifted, the alpha not squared,
# and the check of the GPU's blend that supposes every alpha draws.
FOLD_MUTANTS="cover-picture:mut-fold-cover-picture.py:dvbridge_render.c:l5 cover-any:mut-fold-cover-any.py:dvbridge_source.c:threshold kept:mut-fold-kept.py:dvbridge_render.c:reuse lift:mut-fold-lift.py:dvbridge_gl_pack.c:lift alpha:mut-fold-alpha.py:pack_gles300.frag:lift blend:mut-fold-blend.py:dvbridge_source.c:threshold"
stage_guifold() {
  local K L F O v m name edit file parts caught=0 total=0 detail=""
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  O=$RG_W/guifold; rg_fresh "$O"
  if ! grep -q 'DVBRIDGE_RENDER_GUI_IN_PLACE_STANDARD' "$K/tools/dvbridge/dvbridge_render.h"; then
    rg_item guifold FAILED "the tree has no dvbridge_render_set_gui_in_place_standard()"; return 1
  fi
  rg_bridge "$K" "$L" "$F" "$TS/p5gui_test.c" "$O/p" ||
    { rg_item guifold FAILED "not built: $(tail -n 3 "$O/p.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  rg_log "$O/fold.log" gpu nice -n 19 timeout 7200 "$O/p" "$IN/bl_el.mkv" fold "$K/system/shaders/GLES/2.0" "$IN" "$IN"
  v=$(rg_pass "$O/fold.log" '^ALL PASSED$')
  rg_item guifold "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:   fold' "$O/fold.log") checks, $(grep -a -c '^FAIL' "$O/fold.log") failed; $(grep -a -m1 '^fold: [0-9]* frames compared' "$O/fold.log" | cut -c7-)"
  rg_log "$O/time.log" gpu P5GUI_FOLD_PARTS=time nice -n 19 timeout 3600 "$O/p" "$IN/bl_el.mkv" fold "$K/system/shaders/GLES/2.0" "$IN" "$IN"
  for m in $FOLD_MUTANTS; do
    IFS=: read -r name edit file parts <<< "$m"
    total=$((total + 1))
    if mutant "fold-$name" "$TS/$edit" "$file" && rg_bridge "$RG_W/mut/fold-$name" "$L" "$F" "$TS/p5gui_test.c" "$O/p-$name"; then
      rg_log "$O/mut-$name.log" gpu P5GUI_FOLD_PARTS="$parts" nice -n 19 timeout 3600 "$O/p-$name" "$IN/bl_el.mkv" fold "$K/system/shaders/GLES/2.0" "$IN" "$IN"
      if grep -a -q '^FAILED' "$O/mut-$name.log"; then
        caught=$((caught + 1)); detail="$detail $name: $(grep -a -c '^FAIL:' "$O/mut-$name.log") checks fail;"
      else detail="$detail $name: NOT CAUGHT;"; fi
    else detail="$detail $name: does not apply or build;"; fi
    rg_rm "$RG_W/mut/fold-$name" "$O/p-$name"
  done
  if [ "$caught" = "$total" ]; then rg_item guifold-mutants PASSED "$caught of $total fail as they must:$detail"
  else rg_item guifold-mutants FAILED "$caught of $total caught:$detail"; fi
  rg_rm "$O/p"
}

# (3.0.1) The same in the source transport, whose packer composites the GUI without the picture of pass 3 and measures what
# it draws over the bars from its texture (p5gui_test.c, foldsource): every byte of the frame as with Kodi's composite,
# under the GUI too, the metadata and the level 5 block. Its parts at the same time. Mutants: the edges taken from a picture
# that was not made, and the GUI of the frame before measured.
# Count each path separately. Threshold and reuse check their own pixels
# and level 5, without sending frames through the main comparison loop.
source_fold_counts() {
  local part=$1 log=$2 frames packed count id summary
  case $part in
    bytes) frames=102; packed=54; count=104 ;;
    l5)    frames=45;  packed=45; count=47 ;;
    seq)   frames=28;  packed=28; count=36 ;;
    lift)  frames=6;   packed=6;  count=8 ;;
    threshold)
      frames=0; packed=0; count=4
      for id in 0 1; do
        grep -aEq "^ok:   fold: threshold $id: [1-9][0-9]* blocks; .*; 0 where the composite and the bounds differ; level 5 measured .* [(]the same[)], packer's composite 1$" "$log" || return 1
      done ;;
    reuse)
      frames=0; packed=0; count=5
      for id in "the packer's composite in every frame" "the packer's composite, PQ subtitles in the second frame" "Kodi's composite (as before: a copy kept)"; do
        grep -aFq "ok:   fold: reuse, $id: the same bytes and level 5 as with the reuse off 1;" "$log" || return 1
      done ;;
    *) return 1 ;;
  esac
  [ "$(grep -ac '^ok:   fold:' "$log")" = "$count" ] || return 1
  [ "$(grep -ac '^fold: ' "$log")" = 1 ] || return 1
  summary="^fold: $frames frames compared, $packed with the packer's composite; not under the GUI ([0-9]+) pixels, 0 differ; under it ([0-9]+), 0 differ, luma 0 and chroma 0 codes apart at most$"
  [[ $(grep -a '^fold: ' "$log") =~ $summary ]] || return 1
  (( BASH_REMATCH[1] + BASH_REMATCH[2] == frames * 3840 * 2160 ))
}

stage_guisource() {
  local K L F O p v n=0 ok=0 checks=0 bad="" m edit part
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  O=$RG_W/guisource; rg_fresh "$O"
  rg_bridge "$K" "$L" "$F" "$TS/p5gui_test.c" "$O/p" ||
    { rg_item guisource FAILED "not built: $(tail -n 3 "$O/p.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  # Each renderer keeps both pictures and the GUI. Six at once exceed a 6 GiB test scope.
  local pending=0
  for p in bytes l5 seq threshold reuse lift; do
    rg_log "$O/$p.log" gpu P5GUI_FOLD_PARTS=$p nice -n 19 timeout 3600 "$O/p" "$IN/bl_el.mkv" foldsource "$K/system/shaders/GLES/2.0" "$IN" "$IN" &
    pending=$((pending + 1))
    if [ "$pending" -ge 2 ] || [ "$pending" -ge "$RG_JOBS" ]; then wait; pending=0; fi
  done
  wait
  for p in bytes l5 seq threshold reuse lift; do
    n=$((n + 1)); v=$(rg_pass "$O/$p.log" '^ALL PASSED$'); checks=$((checks + $(grep -a -c '^ok:   fold' "$O/$p.log")))
    # (not only within a code: no byte apart)
    if [ "$(rg_say "$v")" = PASSED ] && source_fold_counts "$p" "$O/$p.log"; then ok=$((ok + 1))
    else bad="$bad $p: $(grep -a -m1 -E '^(FAIL|fold: [0-9]* frames)' "$O/$p.log" | cut -c1-200);"; fi
  done
  if [ $ok = $n ]; then rg_item guisource PASSED "$n of $n parts, $checks checks; $(grep -a -m1 '^fold: [0-9]* frames compared' "$O/bytes.log" | cut -c7-)"
  else rg_item guisource FAILED "$ok of $n parts:$bad"; fi
  rg_rm "$O/p"
  for m in alone:mut-guisource-alone.py:l5 before:mut-guisource-before.py:bytes; do
    IFS=: read -r p edit part <<< "$m"
    if mutant "guisource-$p" "$TS/$edit" dvbridge_source.c && rg_bridge "$RG_W/mut/guisource-$p" "$L" "$F" "$TS/p5gui_test.c" "$O/p-$p"; then
      rg_log "$O/mut-$p.log" gpu P5GUI_FOLD_PARTS="$part" nice -n 19 timeout 3600 "$O/p-$p" "$IN/bl_el.mkv" foldsource "$K/system/shaders/GLES/2.0" "$IN" "$IN"
      if grep -a -q '^FAILED' "$O/mut-$p.log"; then rg_item "guisource-mutant-$p" PASSED "fails as it must: $(grep -a -c '^FAIL:' "$O/mut-$p.log") checks"
      else rg_item "guisource-mutant-$p" FAILED "not caught"; fi
    else rg_item "guisource-mutant-$p" FAILED "the mutant no longer applies or does not build"; fi
    rg_rm "$RG_W/mut/guisource-$p" "$O/p-$p"
  done
}

# (3.1: on each of its two curves, 65568 being a lift of 32 in a straight line: DVBRIDGE_BLACK_LIFT_EVEN)
# The black lifted in the pixels of standard output (issue #37; a choice that is not the most faithful,
# dvbridge_render_set_black_lift()): the fidelity bench draws two pictures in the source transport, in the converted
# one (its packer, and the direct way with the bars written first) and in the source transport with a GUI over the
# picture, without the lift and with a lift of 32 codes (one that changes the parity of the luma of black). Without
# it, every file as the reference sums have it (the same bytes); with it, every luma on the curve of
# dvbridge_black_lift_code(), the chroma as it was and the metadata bits read as without it (blacklift_check.py). The
# lift made after the metadata bit (mutant) must fail that check.
# Black itself stays as it is (3.0.1), and with it the bars of the film: both pictures have lumas just above black, and
# the second one is drawn once more without its bars (FB_NOBARS), which puts them in the pixels that carry the metadata.
BL_PICS="3 27"
stage_blacklift() {
  local f K L F O c tag envs v p ok=1 detail="" args n early lift
  f=$(bin fidbench) || { rg_item blacklift FAILED "no fidbench (stage build)"; return 1; }
  [ -f "$DATA/p3/meta.bin" ] || { rg_item blacklift FAILED "no pictures (stage data)"; return 1; }
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  O=$RG_W/blacklift; rg_fresh "$O"
  for c in src0:FB_SOURCE=1,FB_STEP=0 cnv0:FB_SOURCE=0 gui:FB_SOURCE=1,FB_GUI=1; do
    tag=${c%%:*}; envs=${c#*:}
    for v in 0 32 65568; do
      rg_fresh "$O/$tag-$v"
      # A fallback can produce the right bytes even if compilation of the first shader failed.
      early=0
      if [ "$tag" = cnv0 ]; then early=1; fi
      # shellcheck disable=SC2086
      rg_log "$O/$tag-$v.log" gpu ${envs//,/ } FB_REQUIRE_EARLY_PACK=$early FB_LIFT=$v nice -n 19 timeout 3000 "$f" "$DATA" "$O/$tag-$v" "$tag" $BL_PICS
      if [ "$early" = 1 ]; then
        for p in $BL_PICS; do
          if ! grep -Fqx "picture $p: direct conversion wrote bars first" "$O/$tag-$v.log"; then
            ok=0; detail="$detail $tag lift $v: no direct conversion with bars first for picture $p;"
          fi
        done
        if grep -aEq '^libplacebo\[[12]\]:' "$O/$tag-$v.log"; then
          ok=0; detail="$detail $tag lift $v: renderer error;"
        fi
      fi
      rg_fresh "$O/$tag-w$v"
      # shellcheck disable=SC2086
      rg_log "$O/$tag-w$v.log" gpu ${envs//,/ } FB_NOBARS=1 FB_LIFT=$v nice -n 19 timeout 3000 "$f" "$DATA" "$O/$tag-w$v" whole 27
    done
    # without the lift: the bytes of the reference
    for p in "$O/$tag-0"/*info.txt; do [ -e "$p" ] && sed -i '/samples not on a whole code/d' "$p"; done
    ( cd "$O/$tag-0" && sha256sum * ) > "$O/$tag-0.sums"
    n=$(grep -c -x -F -f "$O/$tag-0.sums" "$REF/f-$tag.sums")
    if grep -q "^FIDBENCH-OK: 2 of 2 pictures drawn, 0 failures" "$O/$tag-0.log" && [ "$n" = "$(wc -l < "$O/$tag-0.sums")" ]; then
      detail="$detail $tag: without the lift $n files as the reference;"
    else ok=0; detail="$detail $tag: without the lift $n of $(wc -l < "$O/$tag-0.sums") files as the reference, $(grep -a -m1 -E '^(FIDBENCH|FAIL)' "$O/$tag-0.log" | cut -c1-80);"; fi
    # with it: the check of every pixel, on each curve
    for lift in 32 65568; do
      args=""
      for p in $BL_PICS; do
        for v in direct composed; do args="$args $O/$tag-0/$tag-p$p-$v.rgba $O/$tag-$lift/$tag-p$p-$v.rgba"; done
      done
      for v in direct composed; do args="$args $O/$tag-w0/whole-p27-$v.rgba $O/$tag-w$lift/whole-p27-$v.rgba"; done
      # shellcheck disable=SC2086
      $RG_PY "$TS/blacklift_check.py" $lift 256 $args > "$O/$tag-check-$lift.log" 2>&1
      if grep -q "^FIDBENCH-OK: 2 of 2 pictures drawn, 0 failures" "$O/$tag-$lift.log" &&
         [ "$(cat "$O/$tag-w0.log" "$O/$tag-w$lift.log" | grep -c "^FIDBENCH-OK: 1 of 1 pictures drawn, 0 failures")" = 2 ] && grep -a -q '^PASSED: 0 failed$' "$O/$tag-check-$lift.log"; then
        detail="$detail with $lift $(grep -a -c ' with the luma lifted' "$O/$tag-check-$lift.log") transports on the curve, metadata as without;"
      else ok=0; detail="$detail with $lift: $(grep -a -m2 -E '^(FAIL|FIDBENCH)' "$O/$tag-check-$lift.log" "$O/$tag-$lift.log" | cut -c1-160 | tr '\n' ' ');"; fi
      rg_rm "$O/$tag-$lift" "$O/$tag-w$lift"
    done
    [ "$tag" = gui ] && rg_rm "$O/$tag-w0"
    rg_rm "$O/$tag-0"
  done
  rg_item blacklift "$([ $ok = 1 ] && echo PASSED || echo FAILED)" "pictures $BL_PICS, lift 32 on each curve:$detail"
  # the other direction: the lift after the metadata bit (mutant of dvbridge_source.c)
  if mutant blacklift "$TS/mut-blacklift-after-bit.py" dvbridge_source.c && rg_bridge "$RG_W/mut/blacklift" "$L" "$F" "$SRC/fidbench.c" "$O/fb-mut" "$SRC"; then
    rg_fresh "$O/mut"
    rg_log "$O/mut.log" gpu FB_SOURCE=1 FB_STEP=0 FB_NOBARS=1 FB_LIFT=32 nice -n 19 timeout 3000 "$O/fb-mut" "$DATA" "$O/mut" whole 27
    $RG_PY "$TS/blacklift_check.py" 32 256 "$O/src0-w0/whole-p27-direct.rgba" "$O/mut/whole-p27-direct.rgba" \
      "$O/src0-w0/whole-p27-composed.rgba" "$O/mut/whole-p27-composed.rgba" > "$O/mut-check.log" 2>&1
    n=$(grep -a -c '^FAIL: .*no end of whole packets' "$O/mut-check.log")
    if [ "$n" = 2 ] && grep -a -q '^FAILED' "$O/mut-check.log" && [ "$(grep -a -c '^FAIL:' "$O/mut-check.log")" = 2 ]; then
      rg_item blacklift-mutant PASSED "the lift after the metadata bit: caught in both transports (metadata bits not those without the lift), no other check failed"
    else rg_item blacklift-mutant FAILED "not caught as it must be: $(grep -a -E '^(FAIL|PASSED)' "$O/mut-check.log" | head -n 3 | tr '\n' ' ' | cut -c1-240)"; fi
  else rg_item blacklift-mutant FAILED "the mutant no longer applies or does not build: bring tests/render/mut-blacklift-after-bit.py up to date"; fi
  rg_rm "$RG_W/mut/blacklift" "$O/fb-mut" "$O/mut"
  # (3.1) and the straight line not read by the three shaders that lift (mutant): each transport on the other curve
  if mutant blacklift-curve "$TS/mut-blacklift-curve.py" dvbridge_source.c &&
     rg_edit "$RG_W/mut/blacklift-curve/tools/dvbridge/dvbridge_render.c" "$TS/mut-blacklift-curve.py" > /dev/null 2>&1 &&
     rg_edit "$RG_W/mut/blacklift-curve/tools/dvbridge/pack_gles300.frag" "$TS/mut-blacklift-curve.py" > /dev/null 2>&1 &&
     rg_bridge "$RG_W/mut/blacklift-curve" "$L" "$F" "$SRC/fidbench.c" "$O/fb-mut" "$SRC"; then
    n=0; args=""
    for c in src0:FB_SOURCE=1,FB_STEP=0 cnv0:FB_SOURCE=0; do
      tag=${c%%:*}; envs=${c#*:}
      rg_fresh "$O/mut"
      # shellcheck disable=SC2086
      rg_log "$O/mut-curve-$tag.log" gpu ${envs//,/ } FB_NOBARS=1 FB_LIFT=65568 nice -n 19 timeout 3000 "$O/fb-mut" "$DATA" "$O/mut" whole 27
      for v in direct composed; do
        $RG_PY "$TS/blacklift_check.py" 65568 256 "$O/$tag-w0/whole-p27-$v.rgba" "$O/mut/whole-p27-$v.rgba" > "$O/mut-curve-$tag-$v.log" 2>&1
        if grep -a -q '^FAIL: .* lumas off the curve$' "$O/mut-curve-$tag-$v.log" && [ "$(grep -a -c '^FAIL:' "$O/mut-curve-$tag-$v.log")" = 1 ]; then n=$((n + 1))
        else args="$args $tag $v: $(grep -a -m1 -E '^(FAIL|PASSED)' "$O/mut-curve-$tag-$v.log" | cut -c1-120);"; fi
      done
    done
    if [ "$n" = 4 ]; then rg_item blacklift-mutant-curve PASSED "the straight line taken for the other curve: caught in the 4 transports, no other check failed"
    else rg_item blacklift-mutant-curve FAILED "caught in $n of 4 transports:$args"; fi
  else rg_item blacklift-mutant-curve FAILED "the mutant no longer applies or does not build: bring tests/render/mut-blacklift-curve.py up to date"; fi
  rg_rm "$RG_W/mut/blacklift-curve" "$O/fb-mut" "$O/mut" "$O/src0-w0" "$O/cnv0-w0"
}

# What an SDR or HLG picture has above its white and below its black (the codes of 10 bits over 940 and under 64), drawn
# with an upscaler for an output of limited range, which has a place for them (dvbridge_render_set_headroom(), 3.0.1;
# headroom_test.c): patches of the codes 4 to 1019 and of colours outside the range come out as they went in, into a
# framebuffer of 10 bits, 8 bits and floats, with nothing left to scale after the upscaler and with it, larger and
# smaller, of BT.601, with a 3D LUT and sharpened; what is within the range, HDR10 and full range as without it, byte for
# byte; and black and white and nothing beyond them stay so beside their edges, where the upscaler's shaders alone go
# down to 0 and up to 1023. Four mutants of the bridge must fail it, each by the check it is about.
stage_headroom() {
  local L F K U O v m n
  L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"; K=$(rg_kodi) || rg_fail "Kodi tree"
  U=$K/system/hades/upscalers; O=$RG_W/headroom; rg_fresh "$O"
  if ! rg_bridge "$K" "$L" "$F" "$TS/headroom_test.c" "$O/t" ""; then
    rg_item headroom FAILED "not built: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1
  fi
  rg_log "$O/t.log" gpu nice -n 19 timeout 1800 "$O/t" "$U"
  v=$(rg_pass "$O/t.log" '^PASSED: 0 failed$')
  rg_item headroom "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/t.log") checks"
  for m in "cut dvbridge_render.c grey" "halo dvbridge_render.c edges" "scaled dvbridge_render.c grey" \
           "copy dvbridge_gl_pack.c grey"; do
    set -- $m
    n=$1
    if ! { mutant "headroom-$n" "$TS/mut-headroom-$n.py" "$2" &&
           rg_bridge "$RG_W/mut/headroom-$n" "$L" "$F" "$TS/headroom_test.c" "$O/m-$n" ""; }; then
      rg_item "headroom-mutant-$n" FAILED "not applied or not built: $(cat "$RG_W/mut/headroom-$n.edit.log" "$O/m-$n.build.log" 2> /dev/null | tail -n 2 | tr '\n' ' ' | cut -c1-200)"
      continue
    fi
    rg_log "$O/m-$n.log" gpu nice -n 19 timeout 1800 "$O/m-$n" "$U"
    if grep -a -q "^FAIL: $3:" "$O/m-$n.log"; then
      rg_item "headroom-mutant-$n" PASSED "caught by $3: $(grep -a -m1 "^FAIL: $3:" "$O/m-$n.log" | sed 's/^FAIL: //' | cut -c1-200)"
    else
      rg_item "headroom-mutant-$n" FAILED "NOT CAUGHT by $3: $(grep -a -c '^FAIL' "$O/m-$n.log") lines FAIL; $(rg_last "$O/m-$n.log")"
    fi
    rg_rm "$O/m-$n" "$RG_W/mut/headroom-$n"
  done
  rg_rm "$O/t"
}

# Brighter than mastered in standard output (a choice that is not the most faithful, dvbridge_render_set_brighter(),
# videoscreen.hadesdvbrighter), for a display whose peak is BR_PEAK (12-bit PQ, about 1530 cd/m2): the fidelity bench
# draws the pictures of BL_PICS without it and with it, in the source transport (highlights), in the converted one
# (highlights: its packer, and the direct way) and in the source transport with a GUI over the top of the picture
# (highlights and mid-tones, which take that GUI up: the only pixels among those of the metadata that the curve
# moves, so that its order with the metadata bit is tested there). Without it, every file as the reference sums have
# it (the same bytes); with it, every block and every pixel against the curve of the scene, written again from its
# definition and made from the metadata without it (brighter_check.py): the level 1 block sent and the pixels agree
# with each other both ways. Three mutants of the bridge must fail that check, each in the transport it is about: the
# curve after the metadata bit (the source transport with the GUI), the pixels taken up and the level 1 block as
# mastered (the converted transport), the level 1 block taken up and the pixels as they were (the source transport).
# Never in Low-Latency, whose picture is mapped to the display and sends no metadata: the same pictures in Low-Latency
# (the converted transport), with brighter than mastered set after Low-Latency and before it, give the bytes of
# Low-Latency with it off (FB_BRIGHT=3, no mode: the display's peak set, nothing taken up), and the serializer is told
# nothing of it (no scene said to be taken up, which the player information would show), where standard output took
# some of them up. Two mutants must fail that: the serializer told of it in Low-Latency (as before it was kept to
# standard output), and Low-Latency set after it without telling the serializer again.
BR_PEAK=3250
# <name>:<spec>:<file of tools/dvbridge>:<tag>:<mode>:<bench settings>:<failure it must give>:<how many>:<failures in all>
BR_MUTS="after-bit:mut-brighter-after-bit.py:dvbridge_source.c:gui:2:FB_SOURCE=1,FB_GUI=1:the metadata with it cannot be read:1:1
pixels-only:mut-brighter-pixels-only.py:dvbridge_metadata.h:cnv0:1:FB_SOURCE=0:the blocks sent are:2:2
l1-only:mut-brighter-l1-only.py:dvbridge_render.c:src0:1:FB_SOURCE=1,FB_STEP=0:lumas off the curve:2:4"
# <name>:<spec>:<FB_LL>: the Low-Latency mutants (dvbridge_render.c), each run on picture 3 with brighter than mastered 2
BR_LL_MUTS="ll-told:mut-brighter-ll-told.py:2
ll-set-after:mut-brighter-ll-set-after.py:1"
stage_brighter() {
  local f K L F O c tag mode envs v p ok=1 detail="" args n m name spec file pat want total got all
  f=$(bin fidbench) || { rg_item brighter FAILED "no fidbench (stage build)"; return 1; }
  [ -f "$DATA/p3/meta.bin" ] || { rg_item brighter FAILED "no pictures (stage data)"; return 1; }
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  O=$RG_W/brighter; rg_fresh "$O"
  for c in src0:1:FB_SOURCE=1,FB_STEP=0 cnv0:1:FB_SOURCE=0 gui:2:FB_SOURCE=1,FB_GUI=1; do
    tag=${c%%:*}; mode=${c#*:}; envs=${mode#*:}; mode=${mode%%:*}
    for v in 0 "$mode"; do
      rg_fresh "$O/$tag-$v"
      # shellcheck disable=SC2086
      rg_log "$O/$tag-$v.log" gpu ${envs//,/ } FB_BRIGHT=$v FB_PEAK=$BR_PEAK nice -n 19 timeout 3000 "$f" "$DATA" "$O/$tag-$v" "$tag" $BL_PICS
    done
    # without it: the bytes of the reference
    for p in "$O/$tag-0"/*info.txt; do [ -e "$p" ] && sed -i '/samples not on a whole code/d' "$p"; done
    ( cd "$O/$tag-0" && sha256sum * ) > "$O/$tag-0.sums"
    n=$(grep -c -x -F -f "$O/$tag-0.sums" "$REF/f-$tag.sums")
    if grep -q "^FIDBENCH-OK: 2 of 2 pictures drawn, 0 failures" "$O/$tag-0.log" && [ "$n" = "$(wc -l < "$O/$tag-0.sums")" ]; then
      detail="$detail $tag: without it $n files as the reference;"
    else ok=0; detail="$detail $tag: without it $n of $(wc -l < "$O/$tag-0.sums") files as the reference, $(grep -a -m1 -E '^(FIDBENCH|FAIL)' "$O/$tag-0.log" | cut -c1-80);"; fi
    # with it: every block and every pixel
    args=""
    for p in $BL_PICS; do
      for v in direct composed; do args="$args $O/$tag-0/$tag-p$p-$v.rgba $O/$tag-$mode/$tag-p$p-$v.rgba"; done
    done
    # shellcheck disable=SC2046,SC2086
    $RG_PY "$TS/brighter_check.py" $([ "$tag" = gui ] && echo --order) "$BR_PEAK" "$mode" $args > "$O/$tag-check.log" 2>&1
    if grep -q "^FIDBENCH-OK: 2 of 2 pictures drawn, 0 failures" "$O/$tag-$mode.log" && grep -a -q '^PASSED: 0 failed$' "$O/$tag-check.log"; then
      detail="$detail with it (mode $mode) $(grep -a -c ', 0 off the curve' "$O/$tag-check.log") transports and their level 1 on the curve, $(grep -a -m1 '^order:' "$O/$tag-check.log" | cut -d' ' -f2-4) with the order tested;"
    else ok=0; detail="$detail with it: $(grep -a -m2 -E '^(FAIL|FIDBENCH)' "$O/$tag-check.log" "$O/$tag-$mode.log" | cut -c1-200 | tr '\n' ' ');"; fi
    rg_rm "$O/$tag-$mode"
  done
  rg_item brighter "$([ $ok = 1 ] && echo PASSED || echo FAILED)" "pictures $BL_PICS, peak $BR_PEAK:$detail"
  # Low-Latency: ll0 with it off (FB_BRIGHT=3), ll1 with it set before Low-Latency, ll2 after
  local ll t up said same files okll=1 dll=""
  for ll in ll0:1:3 ll1:1:2 ll2:2:2; do
    t=${ll%%:*}; v=${ll#*:}; mode=${v#*:}; v=${v%%:*}
    rg_fresh "$O/$t"
    # shellcheck disable=SC2086
    rg_log "$O/$t.log" gpu FB_SOURCE=0 FB_LL=$v FB_BRIGHT=$mode FB_PEAK=$BR_PEAK nice -n 19 timeout 3000 "$f" "$DATA" "$O/$t" cnv0 $BL_PICS
    n=$(echo $BL_PICS | wc -w)
    said=$(grep -a -c -E '^picture [0-9]+ brighter: low-latency 1, the setting 0, scene 0 0 0$' "$O/$t.log")
    if grep -q "^FIDBENCH-OK: $n of $n pictures drawn, 0 failures" "$O/$t.log" && grep -a -q '^settings: Low-Latency on' "$O/$t.log" && [ "$said" = "$n" ]; then
      dll="$dll $t: $said of $n pictures with nothing told or taken up;"
    else okll=0; dll="$dll $t: $said of $n pictures with nothing told or taken up, $(grep -a -m2 -E '^(FIDBENCH|FAIL|settings: Low-Latency|picture [0-9]+ brighter)' "$O/$t.log" | grep -v 'scene 0 0 0$' | cut -c1-100 | tr '\n' ' ');"; fi
  done
  for t in ll1 ll2; do
    files=$(cd "$O/ll0" && ls | wc -l); same=0
    for p in "$O/ll0"/*; do cmp -s "$p" "$O/$t/$(basename "$p")" && same=$((same + 1)); done
    if [ "$files" -gt 0 ] && [ "$same" = "$files" ] && [ "$(ls "$O/$t" | wc -l)" = "$files" ]; then dll="$dll $t: the same bytes as ll0, $same files;"
    else okll=0; dll="$dll $t: $same of $files files as ll0 ($(ls "$O/$t" | wc -l) files);"; fi
  done
  # (standard output took some of the same pictures up: the check above is not empty)
  up=$(awk '/^picture [0-9]+ brighter: low-latency 0, the setting 1, scene / && $NF > $(NF-1) {n++} END {print n+0}' "$O/cnv0-1.log")
  [ "$up" -ge 1 ] || okll=0
  rg_item brighter-ll "$([ $okll = 1 ] && echo PASSED || echo FAILED)" "Low-Latency, pictures $BL_PICS:$dll standard output took $up of them up"
  rg_rm "$O/ll0" "$O/ll1" "$O/ll2"
  # the other direction (the list read on its own descriptor: nothing in the loop takes it from stdin)
  while IFS=: read -r -u 3 name spec file tag mode envs pat want total; do
    m=$RG_W/mut/brighter-$name
    if mutant "brighter-$name" "$TS/$spec" "$file" && rg_bridge "$m" "$L" "$F" "$SRC/fidbench.c" "$O/fb-$name" "$SRC"; then
      rg_fresh "$O/mut-$name"
      # shellcheck disable=SC2086
      rg_log "$O/mut-$name.log" gpu ${envs//,/ } FB_BRIGHT=$mode FB_PEAK=$BR_PEAK nice -n 19 timeout 3000 "$O/fb-$name" "$DATA" "$O/mut-$name" "$tag" 3
      args=""
      for v in direct composed; do args="$args $O/$tag-0/$tag-p3-$v.rgba $O/mut-$name/$tag-p3-$v.rgba"; done
      # shellcheck disable=SC2086
      $RG_PY "$TS/brighter_check.py" "$BR_PEAK" "$mode" $args > "$O/mut-$name-check.log" 2>&1
      got=$(grep -a -c "^FAIL: .*$pat" "$O/mut-$name-check.log"); all=$(grep -a -c '^FAIL:' "$O/mut-$name-check.log")
      if grep -q "^FIDBENCH-OK: 1 of 1 pictures drawn, 0 failures" "$O/mut-$name.log" && [ "$got" = "$want" ] && [ "$all" = "$total" ]; then
        rg_item "brighter-mutant-$name" PASSED "$(sed -n 's/^# mutant: //p' "$TS/$spec"): caught as it must be, $got checks ($pat), $all in all"
      else
        rg_item "brighter-mutant-$name" FAILED "not caught as it must be ($want of \"$pat\", $total in all): $got of them, $all in all; $(grep -a -m2 -E '^(FAIL|FIDBENCH)' "$O/mut-$name-check.log" "$O/mut-$name.log" | cut -c1-160 | tr '\n' ' ')"
      fi
    else rg_item "brighter-mutant-$name" FAILED "the mutant no longer applies or does not build: bring tests/render/$spec up to date"; fi
    rg_rm "$m" "$O/fb-$name" "$O/mut-$name"
  done 3<<< "$BR_MUTS"
  # Low-Latency, the other direction: each mutant must give picture 3 said to be taken up in Low-Latency
  while IFS=: read -r -u 3 name spec v; do
    m=$RG_W/mut/brighter-$name
    if mutant "brighter-$name" "$TS/$spec" dvbridge_render.c && rg_bridge "$m" "$L" "$F" "$SRC/fidbench.c" "$O/fb-$name" "$SRC"; then
      rg_fresh "$O/mut-$name"
      rg_log "$O/mut-$name.log" gpu FB_SOURCE=0 FB_LL=$v FB_BRIGHT=2 FB_PEAK=$BR_PEAK nice -n 19 timeout 3000 "$O/fb-$name" "$DATA" "$O/mut-$name" cnv0 3
      got=$(awk '/^picture 3 brighter: low-latency 1, the setting 2, scene / && $NF > $(NF-1) {n++} END {print n+0}' "$O/mut-$name.log")
      if grep -q "^FIDBENCH-OK: 1 of 1 pictures drawn, 0 failures" "$O/mut-$name.log" && grep -a -q '^settings: Low-Latency on' "$O/mut-$name.log" && [ "$got" = 1 ]; then
        rg_item "brighter-mutant-$name" PASSED "$(sed -n 's/^# mutant: //p' "$TS/$spec"): caught as it must be, picture 3 said to be taken up in Low-Latency"
      else
        rg_item "brighter-mutant-$name" FAILED "not caught as it must be: $got pictures said to be taken up; $(grep -a -m3 -E '^(FAIL|FIDBENCH|settings: Low|picture 3 brighter)' "$O/mut-$name.log" | cut -c1-120 | tr '\n' ' ')"
      fi
    else rg_item "brighter-mutant-$name" FAILED "the mutant no longer applies or does not build: bring tests/render/$spec up to date"; fi
    rg_rm "$m" "$O/fb-$name" "$O/mut-$name"
  done 3<<< "$BR_LL_MUTS"
  rg_rm "$O/src0-0" "$O/cnv0-0" "$O/gui-0"
}

stage_hlg8() {
  local K L F O v t got n=0 ok=0 C
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  O=$RG_W/hlg8; rg_fresh "$O"
  h8() { # <tree> <tag>
    rg_bridge "$1" "$L" "$F" "$TS/hlg8_test.c" "$O/t-$2" || { echo "$2: BUILD FAILED"; tail -n 5 "$O/t-$2.build.log"; return 1; }
    rg_log "$O/$2.log" gpu nice -n 19 timeout 2400 "$O/t-$2" "$IN/chart-hlg.yuv"
    rg_rm "$O/t-$2"
  }
  h8 "$K" tree
  v=$(rg_pass "$O/tree.log" '^PASSED: 0 failed$')
  rg_item hlg8 "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/tree.log") checks; $(grep -a -m1 'converted to ST 2084 differ' "$O/tree.log" | cut -c7-200)"
  for t in "p010-shift mut-widen-p010-shift.py 8" "luma-only mut-widen-luma-only.py 8" "state mut-widen-state.py 2"; do
    set -- $t
    n=$((n + 1))
    if mutant "hlg8-$1" "$TS/$2" dvbridge_gl_widen.c && h8 "$RG_W/mut/hlg8-$1" "m-$1" > "$O/m-$1.build" 2>&1; then
      got=$(grep -a -c '^FAIL:' "$O/m-$1.log")
      if [ "$got" = "$3" ]; then ok=$((ok + 1)); else echo "mutant $1: failed $got checks, $3 expected"; fi
    else echo "mutant $1: no longer applies or does not build"; fi
    rg_rm "$RG_W/mut/hlg8-$1"
  done
  rg_item hlg8-mutants "$([ $ok = $n ] && echo PASSED || echo FAILED)" "$ok of $n mutants failed the checks expected (the 10 bits at the bottom: 8; the chroma not widened: 8; the GL state not put back: 2)"
  rg_log "$O/src.log" $RG_PY "$TS/hlg8_src_check.py" "$K"
  v=$(rg_pass "$O/src.log" '^PASSED: 0 failed$')
  rg_item hlg8-src "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/src.log") checks"
  C=$O/src-without; rg_fresh "$C"
  for t in xbmc/cores/VideoPlayer/DVDCodecs/Video/DVPlaybackPolicy.h xbmc/cores/VideoPlayer/DVDDemuxers/DVHdr10Plus.cpp \
           xbmc/cores/VideoPlayer/VideoRenderers/HwDecRender/RendererVAAPIGLES.cpp; do
    mkdir -p "$C/$(dirname "$t")" && cp "$K/$t" "$C/$t"
  done
  $RG_PY - "$C/xbmc/cores/VideoPlayer/VideoRenderers/HwDecRender/RendererVAAPIGLES.cpp" << 'PY'
import sys
p = sys.argv[1]
t = open(p).read()
old = '  if (!WidenForBridge(idx, layer))\n    return DVFrameRejected("hlg-8-bit-widening");\n'
if t.count(old) != 1:
    sys.exit(3)
open(p, 'w').write(t.replace(old, ''))
PY
  rg_log "$O/src-without.log" $RG_PY "$TS/hlg8_src_check.py" "$C"
  got=$(grep -a -c '^FAIL:' "$O/src-without.log")
  [ "$got" = 1 ] && rg_item hlg8-src.without PASSED "the renderer without the widening on the native output: 1 check fails, as it must" ||
    rg_item hlg8-src.without FAILED "the renderer without the widening on the native output: $got checks fail, not 1"
  rg_rm "$C"
}

# A frame with the GUI over it that draws the picture of the frame before it again (dvbridge_render_reused(): a pause with
# the OSD over it, a picture shown for another refresh): fidbench-reuse.py on pictures 51 and 960 of the FEL stream (the
# same GL textures, one after the other) in the four transports of native output (YCbCr as composed, IPT, converted,
# Low-Latency), each picture drawn again 3 times with the GUI over it, with the reuse on and off: every file the same
# bytes both ways; the frames drawn again that reused, 3 of 3 in the source transport and 2 of 3 converted (the first
# of them keeps the copy of the picture, which the GUI is composited into); none with it off. Four mutants, each caught
# by the bytes: the picture taken although the GUI was composited into it (drawn), the key not compared (key: picture
# 960 takes 51's), the copy not made (kept), the luma of the composer taken in place of the codes of the IPT tunnel (luma).
# And HDR over the tunnel drawn again, with and without a GUI composited into it, and its mutant (hdrsdr_test.c).
REUSE_CFGS="src:FB_SOURCE=1:3 ipt:FB_SOURCE=1,FB_IPT=1,FB_COMPUTE=1:3 cnv:FB_SOURCE=0:2 ll:FB_LL=700:2"
stage_reuse() {
  local K L F O c t e want b v n m ok=0 bad=0 detail="" times=""
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  [ -f "$DATA/p51/meta.bin" ] && [ -f "$DATA/p960/meta.bin" ] || { rg_item reuse FAILED "no pictures (stage data)"; return 1; }
  O=$RG_W/reuse; rg_fresh "$O"
  cp "$SRC/fidbench.c" "$O/fb.c"
  if ! rg_edit "$O/fb.c" "$TS/fidbench-ipt.py" > "$O/edit.log" 2>&1 || ! rg_edit "$O/fb.c" "$TS/fidbench-reuse.py" >> "$O/edit.log" 2>&1; then
    rg_item reuse FAILED "the edits no longer apply to src/fidbench.c: $(tail -n 1 "$O/edit.log")"; return 1
  fi
  rg_bridge "$K" "$L" "$F" "$O/fb.c" "$O/fb" "$SRC" || { rg_item reuse FAILED "did not build: $(tail -n 3 "$O/fb.build.log" | tr '\n' ' ')"; return 1; }
  # rr <binary> <out> <config tag> <reuse> <settings, comma separated>: the two pictures drawn, then again 3 times each
  rr() {
    rg_fresh "$2"
    # shellcheck disable=SC2086
    rg_log "$2.log" gpu ${5//,/ } FB_GUI=1 FB_AGAIN=3 FB_NODIRECT=1 FB_REUSE=$4 nice -n 19 timeout 2400 "$1" "$DATA" "$2" "$3" 51 960
  }
  # same <dir a> <dir b>: every file of a the same bytes in b (and as many files)
  same() {
    local f k=0
    [ "$(ls "$1" | wc -l)" = "$(ls "$2" | wc -l)" ] || return 1
    for f in "$1"/*; do cmp -s "$f" "$2/$(basename "$f")" || return 1; k=$((k + 1)); done
    [ $k -gt 0 ]
  }
  for c in $REUSE_CFGS; do
    t=${c%%:*}; e=${c#*:}; want=${e##*:}; e=${e%:*}
    rr "$O/fb" "$O/on-$t" "$t" 1 "$e"
    rr "$O/fb" "$O/off-$t" "$t" 0 "$e"
    n=$(grep -a -c "drawn again 3 times, $want reused" "$O/on-$t.log")
    m=$(grep -a -c 'drawn again 3 times, 0 reused' "$O/off-$t.log")
    v=no; same "$O/on-$t" "$O/off-$t" && v=yes
    b=no; for p in 51 960; do cmp -s "$O/on-$t/$t-p$p-composed.rgba" "$O/on-$t/$t-p$p-again.rgba" || b=yes; done
    detail="$detail $t: the same bytes with it off $v ($(ls "$O/on-$t" | wc -l) files), reused $want of 3 in $n of 2 pictures, none with it off in $m of 2;"
    times="$times $t $(grep -a -o 'median [0-9.]* ms (render [0-9.]* ms)' "$O/on-$t.log" | head -n 1 | tr -d '()') against $(grep -a -o 'median [0-9.]* ms (render [0-9.]* ms)' "$O/off-$t.log" | head -n 1 | tr -d '()');"
    if [ "$(rg_exit "$O/on-$t.log")" = 0 ] && [ "$(rg_exit "$O/off-$t.log")" = 0 ] && [ $v = yes ] && [ $b = no ] && [ "$n" = 2 ] && [ "$m" = 2 ]; then
      ok=$((ok + 1))
    else
      bad=$((bad + 1)); detail="$detail (FAILED: exits $(rg_exit "$O/on-$t.log") $(rg_exit "$O/off-$t.log"), again differs from the first $b);"
    fi
  done
  rg_item reuse "$([ $bad = 0 ] && echo PASSED || echo FAILED)" "$ok of 4 transports:$detail times on the software renderer, a frame drawn again (reuse on, off):$times"
  # the mutants: each must change the bytes of its transport against the outputs with the reuse off
  n=0; ok=0; detail=""
  for c in "drawn:cnv:FB_SOURCE=0" "key:src:FB_SOURCE=1" "kept:cnv:FB_SOURCE=0" "luma:ipt:FB_SOURCE=1,FB_IPT=1,FB_COMPUTE=1"; do
    m=${c%%:*}; t=${c#*:}; e=${t#*:}; t=${t%%:*}
    n=$((n + 1))
    if mutant "reuse-$m" "$TS/mut-reuse-$m.py" dvbridge_render.c && rg_bridge "$RG_W/mut/reuse-$m" "$L" "$F" "$O/fb.c" "$O/fb-$m" "$SRC"; then
      rr "$O/fb-$m" "$O/mut-$m" "$t" 1 "$e"
      if same "$O/mut-$m" "$O/off-$t"; then detail="$detail $m: NOT CAUGHT;"
      else ok=$((ok + 1)); detail="$detail $m: caught ($(for f in "$O/mut-$m"/*.rgba; do cmp -s "$f" "$O/off-$t/$(basename "$f")" || basename "$f"; done | sed "s/^$t-//" | tr '\n' ' '| sed 's/ $//') differ);"; fi
      rg_rm "$O/fb-$m" "$O/mut-$m"
    else detail="$detail $m: no longer applies or does not build;"; fi
    rg_rm "$RG_W/mut/reuse-$m"
  done
  rg_item reuse-mutants "$([ $ok = $n ] && echo PASSED || echo FAILED)" "$ok of $n mutants caught by the bytes:$detail"
  # HDR over the tunnel drawn again (hdrsdr-tunnel-reuse.py): the PQ chart drawn four times into the tunnel of a
  # transport renderer, with a GUI composited into it each time (200 pixels further right) and without one, the reuse on
  # and off: every file the same bytes; reused 2 of 4 with the GUI (the second draw keeps the copy), 3 of 4 without, none
  # with it off; and a mutant that takes the picture although the GUI was composited into it
  cp "$TS/hdrsdr_test.c" "$O/hs.c"
  if rg_edit "$O/hs.c" "$TS/hdrsdr-tunnel-reuse.py" > "$O/hs-edit.log" 2>&1 && rg_bridge "$K" "$L" "$F" "$O/hs.c" "$O/hs"; then
    tun() { # <binary> <tag> <reuse> <GUI>
      rg_fresh "$O/$2"
      rg_log "$O/$2.log" gpu TUNNEL_REUSE=$3 TUNNEL_GUI=$4 nice -n 19 timeout 2400 "$1" "$IN/chart-pq.yuv" 1 pq 4000 0.005 4000 400 p3 "$O/$2/"
    }
    ok=0; detail=""
    for gui in 1 0; do
      want=3; [ $gui = 1 ] && want=2
      tun "$O/hs" t-on-$gui 1 $gui
      tun "$O/hs" t-off-$gui 0 $gui
      v=no; same "$O/t-on-$gui" "$O/t-off-$gui" && v=yes
      n=$(grep -a -c "drawn 4 of 4 times (GUI $gui, reuse 1), $want reused" "$O/t-on-$gui.log")
      m=$(grep -a -c "drawn 4 of 4 times (GUI $gui, reuse 0), 0 reused" "$O/t-off-$gui.log")
      detail="$detail GUI $gui: the same bytes with it off $v ($(ls "$O/t-on-$gui" | wc -l) files), reused $want of 4 $n, none with it off $m;"
      [ $v = yes ] && [ "$n" = 1 ] && [ "$m" = 1 ] && [ "$(rg_exit "$O/t-on-$gui.log")" = 0 ] && ok=$((ok + 1))
    done
    rg_item reuse-tunnel "$([ $ok = 2 ] && echo PASSED || echo FAILED)" "HDR over the tunnel, the PQ chart:$detail"
    if mutant reuse-tunnel "$TS/mut-reuse-tunnel.py" dvbridge_render.c && rg_bridge "$RG_W/mut/reuse-tunnel" "$L" "$F" "$O/hs.c" "$O/hs-m"; then
      tun "$O/hs-m" t-mut 1 1
      if same "$O/t-mut" "$O/t-off-1"; then rg_item reuse-tunnel-mutant FAILED "the picture taken although the GUI was composited into it: NOT CAUGHT"
      else rg_item reuse-tunnel-mutant PASSED "the picture taken although the GUI was composited into it: caught ($(for f in "$O/t-mut"/*.rgba; do cmp -s "$f" "$O/t-off-1/$(basename "$f")" || basename "$f"; done | tr '\n' ' ' | sed 's/ $//') differ)"; fi
    else rg_item reuse-tunnel-mutant FAILED "the mutant no longer applies or does not build"; fi
    rg_rm "$RG_W/mut/reuse-tunnel" "$O/hs-m"
  else rg_item reuse-tunnel FAILED "the edit or the build: $(tail -n 2 "$O/hs-edit.log" | tr '\n' ' ')"; fi
  rg_rm "$O"
}

# HDR over the tunnel packed as it is drawn (hdrsdr-tunnel-pack.py, dvbridge_render_plain_packed()): the PQ and the HLG
# chart, whole, with bars, a part of it and with the edges of its chroma cleaned, in both orders of the rows, the same
# bytes as drawn into the picture of floats and then packed; how many draws each way takes, and its time on this
# renderer. Four mutants.
stage_tunnelpack() {
  local K L F O v t name rc n=0 ok=0 detail=""
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  O=$RG_W/tunnelpack; rg_fresh "$O"
  cp "$TS/hdrsdr_test.c" "$O/tp.c"
  if ! rg_edit "$O/tp.c" "$TS/hdrsdr-tunnel-pack.py" > "$O/edit.log" 2>&1 || ! rg_bridge "$K" "$L" "$F" "$O/tp.c" "$O/tp"; then
    rg_item tunnelpack FAILED "the edit or the build: $(tail -n 2 "$O/edit.log" | tr '\n' ' ')"; return 1
  fi
  for t in pq:4000:0.005:4000:400 hlg:0:0:0:0; do
    v=${t%%:*}; t=${t#*:}
    # shellcheck disable=SC2086
    rg_log "$RG_W/logs/tunnelpack-$v.log" gpu TUNNEL_PACK=9 nice -n 19 timeout 2400 "$O/tp" "$IN/chart-$v.yuv" 1 $v ${t//:/ } none "$O/$v-"
    n=$(grep -a -c '^tunnel pack: .*: 0 of [0-9]* bytes differ' "$RG_W/logs/tunnelpack-$v.log")
    [ "$(rg_exit "$RG_W/logs/tunnelpack-$v.log")" = 0 ] && [ "$n" = 8 ] && rc=PASSED || rc=FAILED
    rg_item tunnelpack-$v $rc "$n of 8 pictures the same bytes; $(grep -a '^tunnel pack: \(in two\|at once\)' "$RG_W/logs/tunnelpack-$v.log" | sed 's/^tunnel pack: //; s/ pictures,//' | tr '\n' ';')"
  done
  n=0
  for name in rows bars column left; do
    n=$((n + 1))
    if mutant "tunnelpack-$name" "$TS/mut-tunnelpack-$name.py" dvbridge_render.c && rg_bridge "$RG_W/mut/tunnelpack-$name" "$L" "$F" "$O/tp.c" "$O/tp-$name"; then
      rg_log "$O/mut-$name.log" gpu TUNNEL_PACK=0 nice -n 19 timeout 2400 "$O/tp-$name" "$IN/chart-pq.yuv" 1 pq 4000 0.005 4000 400 none "$O/m-"
      if [ "$(rg_exit "$O/mut-$name.log")" = 1 ] && grep -a -q '^FAIL:' "$O/mut-$name.log"; then ok=$((ok + 1)); detail="$detail $name: $(grep -a -c '^FAIL:' "$O/mut-$name.log") checks fail;"
      else detail="$detail $name: NOT CAUGHT;"; fi
      rg_rm "$O/tp-$name"
    else detail="$detail $name: no longer applies or does not build;"; fi
    rg_rm "$RG_W/mut/tunnelpack-$name"
  done
  rg_item tunnelpack-mutants "$([ $ok = $n ] && echo PASSED || echo FAILED)" "$ok of $n mutants caught:$detail"
  rg_rm "$O"
}

# HDR10 mapped scene by scene, and the trades a viewer can ask for (dtm_test.c; videoscreen.hadeshdr10scenes,
# hadeshdr10brightness, hadeshdr10highlights, hadeshdr10specks): the PQ chart and the base layer of the profile 8.1
# picture, each drawn as it is and mapped to SDR at 100 and 203 cd/m2 and to HDR10 at 150 cd/m2 with the static
# metadata, by its own scene (the scene map of the tree) and with each trade, every pixel against the picture as it is
# in Delta E ITP; a scene held at the static peak drawn as by the static metadata and a scene of half that peak as a
# film of that peak, byte for byte; the tone curves of every gain (libplacebo-9100); the brightest of a picture with
# the specks left out (dvbridge_measured.c). Seven mutants, each caught by the check named: a gain where none is asked
# for, highlight detail where none is asked for, the highlight detail not applied (dvbridge_render.c), the specks
# never left out (dvbridge_measured.c), the gain not applied after the curve (libplacebo), a scene held at the static
# peak mapped from the peak converted again, the spline's knee of a scene at the scene's own average
# (dvbridge_render.c).
DTM_MUTS="gain-leak:render:mut-dtm-gain-leak.py:with no trade, the pixels well within
detail-leak:render:mut-dtm-detail-leak.py:detail-low: the picture changed
detail-ignored:render:mut-dtm-detail-ignored.py:detail-high: the picture changed
specks-ignored:measured:mut-dtm-specks-ignored.py:specks: the specks left out
gain-no-exposure:lp:lp-mut-dtm-gain-exposure.py:brighter-1/3: brighter than the one before
peak-converted:render:mut-dtm-peak-converted.py:the scene held at the static peak drawn as with the static metadata
knee-scene-average:render:mut-dtm-knee-scene-average.py:spline: a scene below the static peak drawn as a film of that peak"
stage_dtm() {
  local K L F O v t lp rc ok=0 n=0 name kind edit want tree log pics detail
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  O=$RG_W/dtm; rg_fresh "$O"
  # dt <tree> <libplacebo prefix> <tag> <pictures: chart, bl>: built, the curves and the specks, then each picture
  dt() {
    local p
    rg_bridge "$1" "$2" "$F" "$TS/dtm_test.c" "$O/t-$3" || { echo "$3: BUILD FAILED"; tail -n 5 "$O/t-$3.build.log"; return 1; }
    rg_log "$O/$3-curves.log" nice -n 19 timeout 600 "$O/t-$3" luts
    rg_log "$O/$3-specks.log" nice -n 19 timeout 600 "$O/t-$3" specks
    for p in $4; do
      case $p in
        chart) rg_log "$O/$3-chart.log" gpu nice -n 19 timeout 2400 "$O/t-$3" "$IN/chart-pq.yuv" 1 4000 0.005 4000 400 p3 ;;
        bl) rg_log "$O/$3-bl.log" gpu nice -n 19 timeout 2400 "$O/t-$3" "$IN/hdr10bl-96.yuv" 1 1000 0.005 1000 400 p3 ;;
      esac
    done
    rg_rm "$O/t-$3"
  }
  dt "$K" "$L" tree "chart bl" > "$O/tree.build" 2>&1
  for t in curves specks chart bl; do
    v=$(rg_pass "$O/tree-$t.log" '^PASSED: 0 failed$')
    case $t in
      curves) detail=$(grep -a -m1 '^curves:' "$O/tree-$t.log" | cut -c1-200) ;;
      specks) detail="$(grep -a -c '^ok:' "$O/tree-$t.log") checks" ;;
      *) detail="$(grep -a -c '^ok:' "$O/tree-$t.log") checks; $(grep -a -E '^R .* ((sdr100|hdr150) scene-vs-static|scene-vs-film)' "$O/tree-$t.log" | sed 's/^R [^ ]* //' | cut -c1-120 | tr '\n' ';')" ;;
    esac
    rg_item "dtm-$t" "$(rg_say "$v")" "$(rg_rest "$v"): $detail"
  done
  while IFS=: read -r -u 3 name kind edit want; do
    n=$((n + 1)); tree=$K; lp=$L; log=$O/m-$name-bl.log; pics=bl
    case $kind in
      render|measured)
        if ! mutant "dtm-$name" "$TS/$edit" "dvbridge_$kind.c"; then echo "mutant $name: no longer applies"; continue; fi
        tree=$RG_W/mut/dtm-$name ;;
      lp)
        lp=$(lpvar "dtm-$name" "$TS/$edit"); rc=$?
        [ $rc = 0 ] || { echo "mutant $name: $([ $rc = 3 ] && echo "the edit no longer applies" || echo "libplacebo did not build")"; continue; } ;;
    esac
    [ "$kind" = measured ] && { log=$O/m-$name-specks.log; pics=; }
    dt "$tree" "$lp" "m-$name" "$pics" > "$O/m-$name.build" 2>&1 || { echo "mutant $name: does not build"; continue; }
    if grep -a -q -F "FAIL: " "$log" && grep -a -F "FAIL: " "$log" | grep -a -q -F "$want"; then ok=$((ok + 1))
    else echo "mutant $name: not caught by \"$want\" ($(grep -a -c '^FAIL' "$log") failed checks)"; fi
    rg_rm "$RG_W/mut/dtm-$name" "$RG_W/lp-dtm-$name"
  done 3<<< "$DTM_MUTS"
  rg_item dtm-mutants "$([ $ok = $n ] && [ $n = 7 ] && echo PASSED || echo FAILED)" "$ok of $n mutants caught by the check named (a gain where none is asked for; highlight detail where none is asked for; the highlight detail not applied; the specks never left out; the gain not applied after the curve; a scene at the static peak mapped from the peak converted again; the spline's knee at the scene's own average)"
}

# The picture that the bridge draws aside for Kodi's video analyser (scopeaside_test.c; dvbridge_render_aside(),
# CDVBridgeGLES::DrawAside()): a profile 8.1 picture with the RPU of the inputs, aside from a renderer that maps it to
# a display at the step-down level 3, with a mapping (HDR10 at 600 cd/m2, SDR) and with none, byte for byte the
# picture of a renderer made for it alone; the main renderer the same bytes after it; its first row the top, one
# texture; HDR10 adapted to a display the same; and Dolby Vision Low-Latency as the native renderer maps it against the
# picture aside with its mapping, every pixel within one code (the pixels apart said). Two mutants, each caught by the
# checks aside and no other: the step-down level of the main renderer not taken, the mapping given never set.
stage_scopeaside() {
  local K L F O v n o name edit
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  O=$RG_W/scopeaside; rg_fresh "$O"
  rg_bridge "$K" "$L" "$F" "$TS/scopeaside_test.c" "$O/t" ||
    { rg_item scopeaside FAILED "not built: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  grep -q -i 'warning' "$O/t.build.log" && { echo "warnings building scopeaside_test:"; grep -i -A3 'warning' "$O/t.build.log" | head -n 20; }
  rg_log "$O/scopeaside.log" gpu nice -n 19 timeout 2400 "$O/t" "$IN/profile8.meta"
  rg_rm "$O/t"
  v=$(rg_pass "$O/scopeaside.log" '^PASSED: 0 failed$')
  rg_item scopeaside "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/scopeaside.log") checks; $(grep -a -m1 '^level 3 against 0:' "$O/scopeaside.log"); $(grep -a -m1 '^low-latency:' "$O/scopeaside.log" | cut -c14-230)"
  for name in step mapping; do
    edit=$TS/mut-scopeaside-$name.py
    if mutant "scopeaside-$name" "$edit" dvbridge_render.c &&
      rg_bridge "$RG_W/mut/scopeaside-$name" "$L" "$F" "$TS/scopeaside_test.c" "$O/m-$name"; then
      rg_log "$O/m-$name.log" gpu nice -n 19 timeout 2400 "$O/m-$name" "$IN/profile8.meta"
      n=$(grep -a '^FAIL:' "$O/m-$name.log" | grep -a -c '^FAIL: aside-')
      o=$(grep -a '^FAIL:' "$O/m-$name.log" | grep -a -c -v '^FAIL: aside-')
      if [ "$n" -gt 0 ] && [ "$o" = 0 ]; then
        rg_item "scopeaside-mutant-$name" PASSED "$(sed -n 3p "$edit" | sed 's/^# Mutant (stage scopeaside): //'): caught, $n checks aside fail and no other"
      else rg_item "scopeaside-mutant-$name" FAILED "$n checks aside fail, $o others"; fi
    else rg_item "scopeaside-mutant-$name" FAILED "the mutant no longer applies or does not build"; fi
    rg_rm "$RG_W/mut/scopeaside-$name" "$O/m-$name"
  done
}

# A look at the picture of a frame of native Dolby Vision (a preview for a phone, a thumbnail) against the video that
# nobody looks at (preview_test.c): the frame composed for it, and the picture drawn aside, over the pictures of the
# stream one after another. Every byte of the raster, the metadata among them.
stage_preview() {
  local K L F O v m want n o text
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  [ -f "$DATA/p1200/meta.bin" ] || { rg_item preview FAILED "no pictures (stage data)"; return 1; }
  O=$RG_W/preview; rg_fresh "$O"
  rg_bridge "$K" "$L" "$F" "$TS/preview_test.c" "$O/t" "$SRC" ||
    { rg_item preview FAILED "not built: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  rg_log "$O/preview.log" gpu nice -n 19 timeout 2400 "$O/t" "$DATA"
  grep -a -E '^(ok:|FAIL:)' "$O/preview.log"
  v=$(rg_pass "$O/preview.log" '^PASSED: 0 failed$')
  rg_item preview "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/preview.log") checks"
  while IFS=';' read -r m want text; do
    if mutant "preview-$m" "$TS/mut-preview-$m.py" dvbridge_render.c &&
      rg_bridge "$RG_W/mut/preview-$m" "$L" "$F" "$TS/preview_test.c" "$O/$m" "$SRC"; then
      rg_log "$O/$m.log" gpu nice -n 19 timeout 2400 "$O/$m" "$DATA"
      n=$(grep -a -c -E "^FAIL: ($want):" "$O/$m.log")
      o=$(grep -a '^FAIL:' "$O/$m.log" | grep -a -c -v -E "^FAIL: ($want):")
      if [ "$n" = "$(echo "$want" | tr '|' '\n' | wc -l)" ] && [ "$o" = 0 ] && grep -a -q '^FAILED: ' "$O/$m.log"; then
        rg_item "preview-mutant-$m" PASSED "$text: caught, the $n checks that it must fail and no other"
      else rg_item "preview-mutant-$m" FAILED "$text: $n of the checks that it must fail, $o others"; fi
    else rg_item "preview-mutant-$m" FAILED "the mutant no longer applies or does not build"; fi
    rg_rm "$RG_W/mut/preview-$m"
  done <<'M'
cover;native-composed|native-base-composed|native-step1-composed|native-step2-composed|scaled-composed|converted-composed;a composed frame with nothing over it sent as one with something over its bars
aside;native-aside|native-step1-aside|scaled-aside|low-latency-aside|converted-aside;the picture drawn aside leaves the main renderer at its level
M
}

# How many passes draw a frame of Dolby Vision directly, and that those left out change no byte (passes_test.c): the
# luma of native output made by the packing (whole and scaled), the luma of a mapped picture made by the shader that
# reads it, and Low-Latency packed as it is drawn (with its black, its test pattern and a 3D LUT). Mutants: each pass
# put back (its count fails, no byte does), the roundings of the luma made in the packing, the rows of Low-Latency's
# last steps, and libplacebo's filter of the enhancement layer with its branch (bytes fail, no count does). And a GPU
# that fails or does not make the new shaders: the same frame with the pass, its bytes right (its count fails alone).
# passes_run <binary> <log>
passes_run() { rg_log "$2" gpu nice -n 19 timeout 1800 "$1" "$DATA/p1200"; rg_rm "$1"; }
# passes_verdict <name> <log> <text> <checks that must fail, a pattern> <how many>: those, and no other
passes_verdict() {
  local n o
  n=$(grep -a '^FAIL:' "$2" | grep -a -c -E "^FAIL: ($4): ")
  o=$(grep -a '^FAIL:' "$2" | grep -a -c -v -E "^FAIL: ($4): ")
  if [ "$n" = "$5" ] && [ "$o" = 0 ] && grep -a -q "^FAILED: $n failed$" "$2"; then
    rg_item "passes-mutant-$1" PASSED "$3: caught, the $n checks that it must fail and no other"
  else rg_item "passes-mutant-$1" FAILED "$3: $n of the $5 checks that it must fail, $o others"; fi
}
stage_passes() {
  local K L F O v m file want count text
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  [ -f "$DATA/p1200/meta.bin" ] || { rg_item passes FAILED "no pictures (stage data)"; return 1; }
  O=$RG_W/passes; rg_fresh "$O"
  rg_bridge "$K" "$L" "$F" "$TS/passes_test.c" "$O/t" "$SRC" ||
    { rg_item passes FAILED "not built: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  passes_run "$O/t" "$O/passes.log"
  v=$(rg_pass "$O/passes.log" '^PASSED: 0 failed$')
  rg_item passes "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/passes.log") checks;$(grep -a -- '-passes: ' "$O/passes.log" | sed 's/^[A-Za-z]*:  *\(.*\)-passes: \([0-9]*\) .*/ \1 \2/' | tr '\n' ',' | sed 's/,$//') passes a frame"
  while IFS=';' read -r m file want count text; do
    if mutant "passes-$m" "$TS/mut-passes-$m.py" "$file" &&
      rg_bridge "$RG_W/mut/passes-$m" "$L" "$F" "$TS/passes_test.c" "$O/$m" "$SRC"; then
      passes_run "$O/$m" "$O/$m.log"
      passes_verdict "$m" "$O/$m.log" "$text" "$want" "$count"
    else rg_item "passes-mutant-$m" FAILED "the mutant no longer applies or does not build"; fi
    rg_rm "$RG_W/mut/passes-$m"
  done <<'M'
drawn;dvbridge_render.c;(native|scaled)-passes;2;the luma of native output drawn in a pass of its own
round;dvbridge_source.c;(native|scaled)-bytes;2;the luma made in the packing rounded one short
ll-composed;dvbridge_render.c;(low-latency|pattern|lut)-(bytes|passes);6;Low-Latency never drawn directly
ll-rows;dvbridge_render.c;(pattern)-bytes;1;the rows of the target taken for those of the raster
own-fails;dvbridge_source.c;(native|scaled)-passes;2;a GPU that fails the packing that makes its own luma (the frame drawn again, the same bytes)
own-unmade;dvbridge_source.c;(native|scaled)-passes;2;a GPU that does not make one of the programs of that packing (the same bytes)
M
  while IFS=';' read -r m want count text; do
    v=$(lpvar "passes-$m" "$TS/lp-mut-passes-$m.py") &&
      rg_bridge "$K" "$v" "$F" "$TS/passes_test.c" "$O/$m" "$SRC" ||
      { rg_item "passes-mutant-$m" FAILED "the mutant no longer applies or does not build"; continue; }
    passes_run "$O/$m" "$O/$m.log"
    passes_verdict "$m" "$O/$m.log" "$text" "$want" "$count"
    rg_rm "$RG_W/lp-passes-$m"
  done <<'M'
luma-drawn;(converted|low-latency|pattern|lut)-passes;4;the luma of a mapped picture drawn in a pass of its own
reader-fails;(converted|low-latency|pattern|lut)-passes;4;a GPU that refuses the shader that makes the luma as it reads it (the frame drawn again, the same bytes)
branch;(converted|low-latency|lut)-bytes;3;the enhancement layer read in a branch in a shader that reads its neighbours
M
}

# Dolby Vision at 1920x1080 (dvbridge_render_set_raster(), dvbridge_gl_packer_create_1080()): the packer and its frame of
# black read by the independent reader of CCM 001 (raster1080_test.c), and pictures of the engine against the same
# pictures in the raster of 3840x2160 (geom_bench, GB_RASTER=1080)
raster1080_engine() { # <binary> <log>: every picture; the checks that failed are its FAIL lines
  local t
  { while IFS=';' read -r t env pic; do
      echo "== $t"; gpu $env GB_RASTER=1080 nice -n 19 timeout 1200 "$1" "$O" "$t" "$pic" < /dev/null
    done <<P
chart;GB_RECT=0,0,1920,1080;raw:$IN/p5-chart.meta:$O/chart.yuv:1920:1080:1
bars;GB_RECT=0,138,1920,804 GB_VIEW=0,138,1920,942;raw:$IN/p5-chart.meta:$O/chart.yuv:1920:1080:1
inside;GB_RECT=160,90,1600,900;raw:$IN/p5-chart.meta:$O/chart.yuv:1920:1080:1
fel;GB_RECT=0,0,1920,1080;fid:$DATA/p3
felbars;GB_RECT=0,0,1920,1080;fid:$DATA/p960
felview;GB_RECT=0,132,1920,816 GB_VIEW=0,264,3840,1896;fid:$DATA/p960
P
  } > "$2" 2>&1
}
stage_raster1080() {
  local K L F O v m want n o text b file
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  [ -f "$DATA/p960/meta.bin" ] || { rg_item raster1080 FAILED "no pictures (stage data)"; return 1; }
  O=$RG_W/raster1080; rg_fresh "$O"
  $RG_PY "$TS/geom_prep.py" "$O/chart.yuv" 1 "$IN/p5-chart-bl.yuv" > /dev/null || { rg_item raster1080 FAILED "no chart"; return 1; }
  rg_bridge "$K" "$L" "$F" "$TS/raster1080_test.c" "$O/packer" "$SRC" &&
    EXTRA_CF=-DGB_ORACLE=1 rg_bridge "$K" "$L" "$F" "$SRC/geom_bench.c" "$O/engine" "$SRC" ||
    { rg_item raster1080 FAILED "not built: $(tail -n 3 "$O"/*.build.log | tr '\n' ' ' | cut -c1-200)"; return 1; }
  rg_log "$O/packer.log" gpu nice -n 19 timeout 900 "$O/packer"
  v=$(rg_pass "$O/packer.log" '^ALL PASSED$')
  rg_item raster1080-packer "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/packer.log") checks"
  raster1080_engine "$O/engine" "$O/engine.log"
  grep -a '^FAIL:' "$O/engine.log" | head -n 5
  n=$(grep -a -c '^RASTER1080-OK' "$O/engine.log"); o=$(grep -a -c '^FAIL' "$O/engine.log")
  rg_item raster1080-engine "$([ "$n" = 6 ] && [ "$o" = 0 ] && echo PASSED || echo FAILED)" \
    "$n of 6 pictures at 1920x1080 are those of the raster of 3840x2160, code by code, and the reader of CCM 001 reads them: $(grep -a -c '^ok:' "$O/engine.log") checks, $o failed"
  while IFS=';' read -r m b file want text; do
    if mutant "raster1080-$m" "$TS/mut-raster1080-$m.py" "$file" &&
      if [ "$b" = packer ]; then rg_bridge "$RG_W/mut/raster1080-$m" "$L" "$F" "$TS/raster1080_test.c" "$O/$m" "$SRC"
      else EXTRA_CF=-DGB_ORACLE=1 rg_bridge "$RG_W/mut/raster1080-$m" "$L" "$F" "$SRC/geom_bench.c" "$O/$m" "$SRC"; fi; then
      if [ "$b" = packer ]; then rg_log "$O/$m.log" gpu nice -n 19 timeout 900 "$O/$m"; else raster1080_engine "$O/$m" "$O/$m.log"; fi
      n=$(grep -a '^FAIL' "$O/$m.log" | grep -a -c -E -- "$want")
      if [ "$n" -gt 0 ]; then rg_item "raster1080-mutant-$m" PASSED "$text: caught, $(grep -a -c '^FAIL' "$O/$m.log") checks fail"
      else rg_item "raster1080-mutant-$m" FAILED "$text: not caught: $(rg_last "$O/$m.log")"; fi
    else rg_item "raster1080-mutant-$m" FAILED "the mutant no longer applies or does not build"; fi
    rg_rm "$RG_W/mut/raster1080-$m" "$O/$m"
  done <<'M'
width;packer;pack_gles300.frag;R1;the rows of 1920x1080 numbered as those of 3840x2160
row;packer;pack_gles300.frag;R1;the raster turned over about the last row of the other
gui;packer;pack_gles300.frag;R3;the GUI read as that of 3840x2160
eos;packer;dvbridge_gl_pack.c;R4;the frame of black numbered as that of 3840x2160
area;engine;dvbridge_metadata.h;active area|raster 1920x1080;the active area sent as that of 3840x2160
place;engine;dvbridge_core.c;beyond 1920x1080;a picture placed beyond what is sent
source;engine;dvbridge_render.c;converted transport|drawn for the raster;the source transport of 3840x2160 taken
pack;engine;dvbridge_render.c;other raster;a frame packed for a raster that is not its own
form;engine;dvbridge_metadata.h;as they are given;the offsets of the RPU sent as they are
M
  rg_rm "$O/chart.yuv"
}

# A film of native Dolby Vision in the shape of the user's screen (geom_bench, GB_INSHAPE=1: InShape(), 3.0): moved, at the
# size at which it comes, every pixel has the codes that it had in its new place and black is around it, composed and drawn
# directly, and its metadata are the same, block by block, but for the active area, which goes with it (up, down, sideways,
# with and without an enhancement layer, of the width of the raster or not, and one of 1920x1080, drawn twice as large);
# made smaller, only the user's option changes how, and only then. Four mutants must each fail
inshape_pictures() { # <binary> <log>: every picture; the checks that failed are its FAIL lines
  local t
  { while IFS=';' read -r t env pic; do
      echo "== $t"; gpu $env GB_INSHAPE=1 nice -n 19 timeout 1200 "$1" "$O" "$t" "$pic" < /dev/null
    done <<P
fel-up;GB_RECT=0,0,3840,1632 GB_VIEW=0,264,3840,1896;fid:$DATA/p960
fel-down;GB_RECT=0,526,3840,1634 GB_VIEW=0,262,3840,1896;fid:$DATA/p960
fel-aside;GB_RECT=0,0,3600,2160 GB_VIEW=240,0,3840,2160;fid:$DATA/p3
nobars-up;GB_RECT=0,0,3840,1632 GB_VIEW=0,264,3840,1896;raw:$IN/p5-chart.meta:$IN/p5-chart-bl.yuv:3840:2160:1
large-up;GB_RECT=0,0,3840,1632 GB_VIEW=0,132,1920,948;raw:$IN/p5-chart.meta:$O/chart.yuv:1920:1080:1
fel-smaller;GB_RECT=468,263,2904,1634;fid:$DATA/p960
nobars-smaller;GB_RECT=498,280,2844,1600;raw:$IN/p5-chart.meta:$IN/p5-chart-bl.yuv:3840:2160:1
P
  } > "$2" 2>&1
}
stage_inshape() {
  local K L F O m want n o text file
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  [ -f "$DATA/p960/meta.bin" ] || { rg_item inshape FAILED "no pictures (stage data)"; return 1; }
  O=$RG_W/inshape; rg_fresh "$O"
  $RG_PY "$TS/geom_prep.py" "$O/chart.yuv" 1 "$IN/p5-chart-bl.yuv" > /dev/null || { rg_item inshape FAILED "no chart"; return 1; }
  EXTRA_CF=-DGB_ORACLE=1 rg_bridge "$K" "$L" "$F" "$SRC/geom_bench.c" "$O/engine" "$SRC" ||
    { rg_item inshape FAILED "not built: $(tail -n 3 "$O"/engine.build.log | tr '\n' ' ' | cut -c1-200)"; return 1; }
  inshape_pictures "$O/engine" "$O/engine.log"
  grep -a '^FAIL:' "$O/engine.log" | head -n 5
  n=$(grep -a -c '^INSHAPE-OK' "$O/engine.log"); o=$(grep -a -c '^FAIL' "$O/engine.log")
  rg_item inshape-engine "$([ "$n" = 7 ] && [ "$o" = 0 ] && echo PASSED || echo FAILED)" \
    "$n of 7 pictures in the shape of a screen: moved, each pixel and each block of metadata as it was but where it is; smaller, another filter only where it is asked for: $(grep -a -c '^ok:' "$O/engine.log") checks, $o failed"
  while IFS=';' read -r m file want text; do
    if mutant "inshape-$m" "$TS/mut-inshape-$m.py" "$file" &&
      EXTRA_CF=-DGB_ORACLE=1 rg_bridge "$RG_W/mut/inshape-$m" "$L" "$F" "$SRC/geom_bench.c" "$O/$m" "$SRC"; then
      inshape_pictures "$O/$m" "$O/$m.log"
      n=$(grep -a '^FAIL' "$O/$m.log" | grep -a -c -E -- "$want")
      if [ "$n" -gt 0 ]; then rg_item "inshape-mutant-$m" PASSED "$text: caught, $(grep -a -c '^FAIL' "$O/$m.log") checks fail"
      else rg_item "inshape-mutant-$m" FAILED "$text: not caught: $(rg_last "$O/$m.log")"; fi
    else rg_item "inshape-mutant-$m" FAILED "the mutant no longer applies or does not build"; fi
    rg_rm "$RG_W/mut/inshape-$m" "$O/$m"
  done <<'M'
place;dvbridge_render.c;the codes that it had;a part of a picture drawn as if it began with its first sample
rows;dvbridge_render.c;the codes that it had;the rows composed of a film that was moved, those of where it was
beyond;dvbridge_source.c;the composer's codes;a picture whose bars fall outside the raster refused, and so converted
filter;dvbridge_render.c;another filter;every picture made smaller with the filter of the option
M
  rg_rm "$O/chart.yuv"
}

# The chroma of the pictures that are no Dolby Vision without the halo that Lanczos 3 leaves beside an edge
# (plainchroma_test.c, 3.0): off, the bytes of before; on, nothing beyond the two colours of an edge but a code or so,
# and a fine pattern as the filter gives it (its crests are the picture's); a picture of Dolby Vision, whose chroma the
# standard scales up, the same bytes. Four mutants must each fail their check: that chroma cleaned too, a picture
# drawn again that does not know about it, and in libplacebo the crests cut and the halo measured too small.
stage_plainchroma() {
  local K L F O v m want
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  O=$RG_W/plainchroma; rg_fresh "$O"
  rg_bridge "$K" "$L" "$F" "$TS/plainchroma_test.c" "$O/t" ||
    { rg_item plainchroma FAILED "not built: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  rg_log "$O/plainchroma.log" gpu nice -n 19 timeout 1200 "$O/t" "$IN/profile8.meta"
  rg_rm "$O/t"
  v=$(rg_pass "$O/plainchroma.log" '^PASSED: 0 failed$')
  rg_item plainchroma "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/plainchroma.log") checks"
  while IFS=';' read -r m want; do
    case $m in
      lp-*) v=$(lpvar "plainchroma-${m#lp-}" "$TS/lp-mut-plainchroma-${m#lp-}.py") &&
              rg_bridge "$K" "$v" "$F" "$TS/plainchroma_test.c" "$O/$m" ;;
      *) mutant "plainchroma-$m" "$TS/mut-plainchroma-$m.py" dvbridge_render.c &&
           rg_bridge "$RG_W/mut/plainchroma-$m" "$L" "$F" "$TS/plainchroma_test.c" "$O/$m" ;;
    esac || { rg_item "plainchroma-mutant-$m" FAILED "the mutant no longer applies or does not build"; continue; }
    rg_log "$O/$m.log" gpu nice -n 19 timeout 1200 "$O/$m" "$IN/profile8.meta"
    if grep -a -q "^FAIL: $want" "$O/$m.log"; then
      rg_item "plainchroma-mutant-$m" PASSED "caught by \"$want\": $(grep -a -c '^FAIL:' "$O/$m.log") checks fail"
    else
      rg_item "plainchroma-mutant-$m" FAILED "NOT CAUGHT by \"$want\": $(grep -a -c '^FAIL:' "$O/$m.log") checks fail"
    fi
    rg_rm "$O/$m" "$RG_W/mut/plainchroma-$m" "$RG_W/lp-plainchroma-${m#lp-}"
  done <<'M'
dv;Dolby Vision: on, the same bytes
key;HDR10, upright edges
lp-crest;HDR10, a sine
lp-codes;HDR10, upright edges
M
}

# The two steps down of an HDR10 or HLG picture that the bridge draws, for a GPU that cannot keep up with it
# (plainstep_test.c, 3.1.1, dvbridge_plain::step): which there are for each way that a picture is shown; level 0 the same
# bytes after the others; each of them another picture, close to it (a film within a Delta E ITP of 0.15 on average; the
# chart, all edges, 0.15 and 0.8), with no strange sample, and its luma and its chroma in their place. Four mutants must
# each fail their check: the chroma out of its place, no step at all, steps told for SDR, and the planes made smaller by
# leaving samples out.
stage_plainstep() {
  local K L F O v m want n f args
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  rg_inputs "$LIST" "$IN" > /dev/null || rg_fail "inputs"
  O=$RG_W/plainstep; rg_fresh "$O"
  rg_bridge "$K" "$L" "$F" "$TS/plainstep_test.c" "$O/t" ||
    { rg_item plainstep FAILED "not built: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  while IFS=';' read -r n f args; do
    turn; rg_log "$O/$n.log" gpu nice -n 19 timeout 1200 "$O/t" "$IN/$f" $args &
  done <<'I'
film;hdr10bl-96.yuv;pq 1000 0 0.15 0.15
chart-pq;chart-pq.yuv;pq 1000 1000 0.15 0.8
chart-hlg;chart-hlg.yuv;hlg 0 0 0.15 0.8
I
  wait
  for n in film chart-pq chart-hlg; do
    v=$(rg_pass "$O/$n.log" '^PASSED: 0 failed$')
    rg_item "plainstep-$n" "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/$n.log") checks"
  done
  rg_rm "$O/t"
  while IFS=';' read -r m want; do
    mutant "plainstep-$m" "$TS/mut-plainstep-$m.py" dvbridge_render.c &&
      rg_bridge "$RG_W/mut/plainstep-$m" "$L" "$F" "$TS/plainstep_test.c" "$O/$m" ||
      { rg_item "plainstep-mutant-$m" FAILED "the mutant no longer applies or does not build"; continue; }
    rg_log "$O/$m.log" gpu nice -n 19 timeout 1200 "$O/$m" "$IN/hdr10bl-96.yuv" pq 1000 0 0.15 0.15
    if grep -a -q "^FAIL: .*$want" "$O/$m.log"; then
      rg_item "plainstep-mutant-$m" PASSED "caught by \"$want\": $(grep -a -c '^FAIL:' "$O/$m.log") checks fail"
    else
      rg_item "plainstep-mutant-$m" FAILED "NOT CAUGHT by \"$want\": $(grep -a -c '^FAIL:' "$O/$m.log") checks fail"
    fi
    rg_rm "$O/$m" "$RG_W/mut/plainstep-$m"
  done <<'M'
place;the chroma of level 2 in its place
none;each level another picture
sdr;as it is: level 0 alone
coarse;level 2, Delta E ITP
M
}

# A picture for output as HDR10 or SDR made as the pixels of the window, kept and put there or drawn there at once,
# against the bytes of a picture kept as values and copied (atonce_test.c, 3.0), with no number in what a texture or a
# buffer leaves unwritten (rg_unwritten). Mutants: the threshold of the dither, the range, the order of the rows, what is
# around the picture and a texture taken in another form must each fail the checks named, and no other. And the picture
# that HDR over the tunnel is drawn over, let go and made again (what the tunnel packs as it is drawn: stage
# tunnelpack). And a picture made larger after it is mapped, from level 1 of the step-down on: against the same in double
# precision; mutants: so without the step-down too, another filter, a part of it taken as the whole, the level not said.
stage_atonce() {
  local K L F O v m file want count n o text u
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  [ -f "$DATA/p1200/meta.bin" ] || { rg_item atonce FAILED "no pictures (stage data)"; return 1; }
  u=LD_PRELOAD=$(rg_unwritten) || { rg_item atonce FAILED "lib/unwritten.c does not build"; return 1; }
  O=$RG_W/atonce; rg_fresh "$O"
  rg_bridge "$K" "$L" "$F" "$TS/atonce_test.c" "$O/t" "$SRC" ||
    { rg_item atonce FAILED "not built: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  rg_log "$O/atonce.log" gpu nice -n 19 timeout 1800 env "$u" "$O/t" "$DATA/p1200"
  rg_rm "$O/t"
  v=$(rg_pass "$O/atonce.log" '^PASSED: 0 failed$')
  rg_item atonce "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/atonce.log") checks"
  while IFS=';' read -r m file want count text; do
    if mutant "atonce-$m" "$TS/mut-atonce-$m.py" "$file" &&
      rg_bridge "$RG_W/mut/atonce-$m" "$L" "$F" "$TS/atonce_test.c" "$O/$m" "$SRC"; then
      rg_log "$O/$m.log" gpu nice -n 19 timeout 1800 env "$u" "$O/$m" "$DATA/p1200"
      n=$(grep -a '^FAIL:' "$O/$m.log" | grep -a -c -E "^FAIL: ($want): ")
      o=$(grep -a '^FAIL:' "$O/$m.log" | grep -a -c -v -E "^FAIL: ($want): ")
      if [ "$n" = "$count" ] && [ "$o" = 0 ] && grep -a -q "^FAILED: $n failed$" "$O/$m.log"; then
        rg_item "atonce-mutant-$m" PASSED "$text: caught, the $n checks that it must fail and no other"
      else rg_item "atonce-mutant-$m" FAILED "$text: $n of the $count checks that it must fail, $o others"; fi
    else rg_item "atonce-mutant-$m" FAILED "the mutant no longer applies or does not build"; fi
    rg_rm "$O/$m" "$RG_W/mut/atonce-$m"
  done <<'M'
noise;dvbridge_render.c;.*eight-bits-.*;6;the threshold of the pixel beside
range;dvbridge_render.c;.*limited.*|at-its-size-(put|at-once)|another-area;9;limited range drawn as full
rows;dvbridge_render.c;.*-put|another-area|named;13;a picture kept with its rows the other way
key;dvbridge_render.c;named;1;a texture taken for a picture of another form
black;dvbridge_gl_pack.c;another-area;1;the black around it that of full range
first;dvbridge_render.c;larger-.*-usual;2;mapped before it is made larger without the step-down
filter;dvbridge_render.c;larger-.*-filter|mapped-first-lut-(put|at-once);4;made larger with another filter
part;dvbridge_render.c;larger-.*-part;2;a part of the picture drawn as the whole of it
ladder;dvbridge_render.c;larger-.*-ladder;2;the level that maps it first not said
inuse;dvbridge_render.c;let-go;1;the picture of a frame with a menu over it let go while that frame is in it
fails;dvbridge_render.c;larger-.*-filter;2;a GPU that fails at it: the usual order, in the same picture
M
}

# The mapping to a display (tone curve, film response, gamut) against the same mapping computed in double precision
# (tonelight_test.c, libplacebo-9991 and 9996: the curve read from light to light): the mean distance of each display
# within its limit; and a scene that the display holds as it went in, to the last bit (libplacebo-9992). Eight mutants
# must each fail: the curve in PQ from 256 values, as before; the cells of the table as lines; too few octaves under
# the peak; the least that a color is divided by not in the units of the table; the table of a scene kept for the next
# ones; the scene that nothing maps taken to light and back; the gamut of such a scene left out; the last entry of the
# table not written whole.
stage_tonelight() {
  local K L F O v m text
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  O=$RG_W/tonelight; rg_fresh "$O"
  rg_bridge "$K" "$L" "$F" "$TS/tonelight_test.c" "$O/t" ||
    { rg_item tonelight FAILED "not built: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  rg_log "$O/tonelight.log" gpu nice -n 19 timeout 1200 "$O/t"
  rg_rm "$O/t"
  v=$(rg_pass "$O/tonelight.log" '^PASSED: 0 failed$')
  rg_item tonelight "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -m1 '^cases:' "$O/tonelight.log"); the furthest mean $(sed -n 's/^ok: .*: \([0-9.]*\) of a 12-bit code from .*/\1/p' "$O/tonelight.log" | sort -g | tail -n 1) of a 12-bit code"
  while IFS=';' read -r m text; do
    if ! { v=$(lpvar "tonelight-$m" "$TS/lp-mut-tonelight-$m.py") && rg_bridge "$K" "$v" "$F" "$TS/tonelight_test.c" "$O/$m"; }; then
      rg_item "tonelight-mutant-$m" FAILED "the mutant no longer applies or does not build"; continue; fi
    rg_log "$O/$m.log" gpu nice -n 19 timeout 1200 "$O/$m"
    if grep -a -q '^FAIL: .*\( from the double precision\|: nothing to map\)' "$O/$m.log"; then
      rg_item "tonelight-mutant-$m" PASSED "$text: caught, $(grep -a -c '^FAIL:' "$O/$m.log") checks fail"
    else rg_item "tonelight-mutant-$m" FAILED "$text: NOT CAUGHT: $(rg_last "$O/$m.log")"; fi
    rg_rm "$O/$m" "$RG_W/lp-tonelight-$m"
  done <<'M'
pq;the curve in PQ from 256 values, as before
line;the cells of the table as lines
octaves;the table with 14 octaves under the peak, not 40
floor;the least that a color is divided by not in the units of the table
stale;the table of a scene kept for the next ones
kept;a scene that nothing maps to light and back, as before
gamut;the gamut of a scene that the display holds left out
end;the last entry of the table as the memory was found
M
}

# A GPU that refuses the passes of libplacebo's renderer (refused_pass_test.c, libplacebo-9998): it says so and goes on,
# with nothing kept of the frame. Five mutants must each fail: an image left with a texture and a shader, the shaders of
# the planes never given back, the picture between the two passes of a scaler never given back, and (libplacebo-9999) the
# chroma of a picture halved as it is read and the shader of the error diffusion never given back.
stage_refused() {
  local L O v m want text
  L=$(lp) || rg_fail "libplacebo"
  O=$RG_W/refused; rg_fresh "$O"
  refused() { gcc -std=gnu11 -O1 -Wall -Wextra -I"$1/include" "$TS/refused_pass_test.c" "$1/lib/libplacebo.a" -lstdc++ -lm -lpthread -ldl -o "$2" > "$2.build.log" 2>&1; }
  refused "$L" "$O/t" || { rg_item refused FAILED "not built: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  timeout 300 "$O/t" > "$O/refused.log" 2> /dev/null
  if grep -q '^PASSED: 0 failed$' "$O/refused.log" && [ "$(grep -c '^ok: ' "$O/refused.log")" = 7 ]; then
    rg_item refused PASSED "a picture as it is, deinterlaced, debanded, with film grain, halved as it is read (two chromas) and with error diffusion: 1100 frames of each refused, and it goes on"
  else rg_item refused FAILED "$(grep '^FAIL' "$O/refused.log" | tr '\n' ' ' | cut -c1-300)"; fi
  while IFS=';' read -r m want text; do
    if ! { v=$(lpvar "refused-$m" "$TS/lp-mut-refused-$m.py") && refused "$v" "$O/$m"; }; then
      rg_item "refused-mutant-$m" FAILED "the mutant no longer applies or does not build"; continue; fi
    timeout 300 "$O/$m" > "$O/$m.log" 2> /dev/null
    if [ "$(sed -n 's/^FAIL: \([a-z-]*\): .*/\1/p' "$O/$m.log" | tr '\n' ' ')" = "$want " ]; then
      rg_item "refused-mutant-$m" PASSED "$text: caught ($want)"
    else rg_item "refused-mutant-$m" FAILED "$text: $(grep '^FAIL' "$O/$m.log" | tr '\n' ' ' | cut -c1-200)"; fi
    rg_rm "$O/$m" "$RG_W/lp-refused-$m"
  done <<'M'
both;deinterlaced;an image left with a texture and a shader
planes;as-it-is debanded grain;the shaders of the planes never given back
between;deinterlaced;the picture between the two passes of a scaler never given back
halved;halved;the chroma of a picture that is halved as it is read never given back
diffused;diffused;the shader of the error diffusion never given back
M
}

# A picture shown at half its size (an eye of a 3D video, a 3840x2160 one at 1920x1080), halved as it is read
# (dvbridge_render_set_halving(), libplacebo-9999) and as before, each against the same picture worked out in double
# precision from the exact composed planes of ccm_ref.c (halving_test.c): with the residual and without, at the first and
# the last step-down level, and an HDR10 one. Four mutants of the shader must fail; then a GPU that refuses that shader
# and one that refuses the luma composed as it is read, where only what failed is given up, and two mutants of that.
stage_halving() {
  local K L F O v m text want
  K=$(rg_kodi) || rg_fail "Kodi tree"; L=$(lp) || rg_fail "libplacebo"; F=$(ff) || rg_fail "FFmpeg"
  [ -f "$DATA/p51/meta.bin" ] || { rg_item halving FAILED "no pictures (stage data)"; return 1; }
  O=$RG_W/halving; rg_fresh "$O"
  gcc -O2 -Wall -o "$O/ccm_ref" "$SRC/ccm_ref.c" && "$O/ccm_ref" "$DATA/p51" "$O/with" > "$O/ref.log" 2>&1 &&
    "$O/ccm_ref" -n "$DATA/p51" "$O/without" >> "$O/ref.log" 2>&1 || { rg_item halving FAILED "no reference: $(rg_last "$O/ref.log")"; return 1; }
  halving_bridge() { EXTRA_CF="-O2 -fopenmp" LDEXTRA=-fopenmp rg_bridge "$1" "$2" "$F" "$TS/halving_test.c" "$3" "$SRC"; }
  # halving_run <binary> <log> <env...>
  halving_run() {
    local b=$1 l=$2; shift 2
    rg_log "$l" gpu OMP_NUM_THREADS="$RG_JOBS" "$@" nice -n 19 timeout 1200 "$b" "$DATA/p51" "$O/with" "$O/without"
  }
  halving_bridge "$K" "$L" "$O/t" || { rg_item halving FAILED "not built: $(tail -n 3 "$O/t.build.log" | tr '\n' ' ' | cut -c1-200)"; return 1; }
  halving_run "$O/t" "$O/halving.log" HALVING_TIMES=3
  v=$(rg_pass "$O/halving.log" '^PASSED: 0 failed$')
  rg_item halving "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -c '^ok:' "$O/halving.log") checks; the furthest sample of level 0 and HDR10 $(sed -n 's/^ok: .*\(level 0\|HDR10\): .*as read, mean [0-9.]* most \([0-9.]*\) .*/\2/p' "$O/halving.log" | sort -g | tail -n 1) of a 10-bit code from double precision as it is read, $(sed -n 's/^ok: .*\(level 0\|HDR10\): .*own size, mean [0-9.]* most \([0-9.]*\) .*/\2/p' "$O/halving.log" | sort -g | tail -n 1) at its own size"
  while IFS=';' read -r m text; do
    if ! { v=$(lpvar "halving-$m" "$TS/lp-mut-halving-$m.py") && halving_bridge "$K" "$v" "$O/$m"; }; then
      rg_item "halving-mutant-$m" FAILED "the mutant no longer applies or does not build"; continue; fi
    halving_run "$O/$m" "$O/$m.log" HALVING_QUICK=1
    if grep -a -q '^FAIL: .*, level 0: in codes' "$O/$m.log"; then
      rg_item "halving-mutant-$m" PASSED "$text: caught, $(grep -a -c '^FAIL:' "$O/$m.log") checks fail"
    else rg_item "halving-mutant-$m" FAILED "$text: NOT CAUGHT: $(rg_last "$O/$m.log")"; fi
    rg_rm "$O/$m" "$RG_W/lp-halving-$m"
  done <<'M'
weights;the four samples of a pixel weighed a tenth of one aside
siting;the chroma at the top left read as if it were in the middle
edge;the first column or row of the picture not read
rows;the rows of a picture halved both ways taken one higher
M
  while IFS=';' read -r m want text; do
    if ! { v=$(lpvar "halving-$m" "$TS/lp-mut-halving-$m.py") && halving_bridge "$K" "$v" "$O/$m"; }; then
      rg_item "halving-$m" FAILED "the edit no longer applies or does not build"; continue; fi
    halving_run "$O/$m" "$O/$m.log" HALVING_FAILS="$want"
    v=$(rg_pass "$O/$m.log" '^PASSED: 0 failed$')
    rg_item "halving-$m" "$(rg_say "$v")" "$text: $(grep -a -c '^ok:' "$O/$m.log") checks; $(rg_rest "$v")"
    rg_rm "$O/$m"
  done <<'M'
fails;halving;a GPU that refuses the shader that halves the picture: drawn at its own size, its luma still as it is read
luma-fails;luma;a GPU that refuses the luma composed as it is read: still halved as it is read, from a luma drawn apart
M
  while IFS=';' read -r m text; do
    if mutant "halving-$m" "$TS/mut-halving-$m.py" dvbridge_render.c &&
       halving_bridge "$RG_W/mut/halving-$m" "$RG_W/lp-halving-fails/prefix" "$O/$m"; then
      halving_run "$O/$m" "$O/$m.log" HALVING_FAILS=halving HALVING_QUICK=1
      if grep -a -q '^FAIL: .*passes and' "$O/$m.log"; then
        rg_item "halving-mutant-$m" PASSED "$text: caught, $(grep -a -c '^FAIL:' "$O/$m.log") checks fail"
      else rg_item "halving-mutant-$m" FAILED "$text: NOT CAUGHT: $(rg_last "$O/$m.log")"; fi
    else rg_item "halving-mutant-$m" FAILED "the mutant no longer applies or does not build"; fi
    rg_rm "$RG_W/mut/halving-$m"
  done <<'M'
asked;a shader that failed asked for again at every picture
both;the luma composed as it is read given up with it
M
  rg_rm "$O" "$RG_W/lp-halving-fails" "$RG_W/lp-halving-luma-fails"
}

rg_main "$STAGES" "$@"
