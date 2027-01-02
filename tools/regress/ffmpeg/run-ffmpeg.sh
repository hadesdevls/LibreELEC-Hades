#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# run-ffmpeg.sh: the FFmpeg patches of the image that change what FFmpeg reads, checked on the host with FFmpeg of the
# recipe (lib-ffmpeg.sh):
#   fate      FATE, the test suite of FFmpeg, on what the patches change: ac3/eac3 (ffmpeg-9945, 9946, 9998-46 to 50), IMF (9934),
#             Matroska (9932-01, 9940, 9950, 9953), FLV (9932-02), Ogg (9932-03 to 05), the coded bitstreams and LCEVC
#             (9932-06 to 08), CDXL (9933-01), G2M (9933-02), Sun raster (9933-03, 06), PCX (9933-04), HuffYUV
#             (9933-05), FLAC (9995). A missing sample or a stale or mismatched report fails the group.
#             The references of ffmpeg-9946 and ffmpeg-9998-50 must give the new output (and the old
#             ones a difference), and the reference of the IMF unit test of before ffmpeg-9934 must fail.
#   hls       ffmpeg-9972 (the HLS demuxer loads one variant of a master playlist with load_all_variants=0, the one
#             that max_bandwidth selects): tools/hls_variants.sh with FFmpeg built with AddressSanitizer, with all the
#             patches, and without ffmpeg-9972, where it must fail (HLS_FAILS_WITHOUT checks)
#   playback  H.264 pictures after a gradual recovery in a transport stream,
#             ffmpeg-9930 (an enhancement track of Dolby Vision in an 'hvc1'/'hev1' sample entry of MP4 grouped) and
#             ffmpeg-9931 (an HEVC picture whose parameter sets came in a PES without a time takes the time of the PES
#             of its first slice), each against FFmpeg without it: what changes, and that nothing else does; and
#             Kodi's join of two tracks (DVLayerMerge.cpp) with the module of the layer on the 'hvc1'/'hev1' files.
# Host test only: it builds and runs everything under $REGRESS_WORK/ffmpeg.
#   mvcmkv    ffmpeg-9953 (the second view of H.264 MVC declared by a block addition mapping or only by the
#             stream of a Matroska file), against FFmpeg without it, and what Kodi's MultiviewChoice.h decides
#             of what it gives (the function mvcmkv() says what is checked)
#   slkeep    ffmpeg-9977 (the hardware decoder kept when the SPS of the base layer comes again changed only in its
#             scaling lists): FFmpeg with VA-API, with and without the patch, on a VA-API driver that decodes nothing
#             and writes what each picture is given (tools/fakeva.c, tools/slkeep.c), and the mutants of the patch
#   vp9again  ffmpeg-9954 (a VP9 frame that is shown again takes the HDR10+ metadata of the packet that shows it):
#             tools/vp9_again.c with FFmpeg built with AddressSanitizer, with 1 and 4 threads, with all the patches and
#             without ffmpeg-9954, where the pictures that have their own must fail
#   httpcred  ffmpeg-9994 (the Authorization and Cookie fields of the custom headers only to the origin they were
#             given for, as libcurl does, and what the HLS and DASH demuxers open under it): tools/httpcred.py,
#             with servers of its own on the loopback of a network namespace without network, on FFmpeg built
#             with AddressSanitizer, with all the patches and without ffmpeg-9994 (where the scenarios that
#             leave the origin must fail); the requests that get the credentials, byte for byte against those
#             without it; and the mutants of the patches
#   stillpic  ffmpeg-9963 (the option still_pictures of the MPEG-TS demuxer, for the discs of music: a picture that no
#             other follows is given half a second after its time, not when the next one begins or at the end):
#             tools/still_pictures.c, on transport streams that it makes, with FFmpeg built with AddressSanitizer; and
#             the mutants of the patch
#   mkvlang   ffmpeg-9964 (LanguageBCP47, the language of a track of Matroska with its region or its script, read and
#             written, and the extended language tag of MP4, read): tools/mkv_language.c, on files that it makes, with FFmpeg built with AddressSanitizer; and the
#             mutants of the patches
#   mkvseek   ffmpeg-9965 (a jump in a Matroska file without cues looks for the place by its time): tools/mkv_seek.c, on
#             eleven kinds of film that it makes in memory (with a CRC-32 in each cluster, live, cut short, with heads of
#             clusters inside the pictures, with two video tracks, of sound alone, damaged...): the picture that each jump
#             gives, how much it reads and how often it moves; and the mutants of the patch
#   dtsx      ffmpeg-9998-45 and -51 (the heights of the standard presentation of DTS:X): tools/dtsx.c, on streams written by
#             tools/dtsx_make.py, which knows each sample that has to come out: the twelve channels, and the bed as it
#             was before for who does not ask for them, as Kodi for speakers; and the mutants of the patches. No stream of a
#             disc is used.
#   truehdobj ffmpeg-9998-52 (the objects of TrueHD with Dolby Atmos beside each frame): tools/truehd_objects.c, on streams
#             written by tools/truehd_objects.py, which knows each sample that has to come out (objects that stand still and
#             that move, seeks, tracks one after the other and cut short, damage in each byte of some access units), and on the
#             sample of FATE; the mix is the same with them and without them; and the mutants of the patch
#   mkvkeys   ffmpeg-9999-06 (the key frames that a Matroska file does not mark): the same test on films of which only the
#             first picture is marked, of each codec (tools/mkv_keys.c), and the mutants of the patch
#   tracksapart  ffmpeg-9999-02 to 05 and 07 (the tracks that nobody plays not read where they lie apart, and played again
#             at once where the film is: AVI, HLS, DASH and MP4 in fragments; and the buffer of an application as it is):
#             tools/tracks_apart.c, on files that it makes in memory; and the mutants of the patches
#   mp4first  ffmpeg-9999-08 (the first one or two pictures of an MP4 that have lost their composition offset): each film of
#             tools/mp4_first.c, made in memory, comes out of the demuxer as the same one that has them; those where the
#             others do not say where the two go come out as they were written; and the mutants of the patch
# usage: run-ffmpeg.sh all | verdict [<log>] | <stage>...       stages: inputs build fate hls playback mvcmkv slkeep
#                                                                       vp9again httpcred stillpic mkvlang mkvseek dtsx
#                                                                       truehdobj mkvkeys tracksapart mp4first
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../lib/regress.sh"
. "$HERE/lib-ffmpeg.sh"
rg_init ffmpeg
IN=$RG_W/in
FS=$IN/fate-suite
SM=$IN/samples
F=$RG_W/fate
V=$RG_W/ff
P=$RG_W/playback
# the FATE tests of each group: name : the patches whose files they exercise : ERE of the test names
FGROUPS="ac3:9945+9946+9998-46..50:^fate-(ac3|eac3)-
imf:9934:^fate-imf
matroska:9932-01+9940+9950+9953+9964+9965+9999-06:^fate-(lavf-mkv|matroska|mkv|seek-lavf-mk[av])
flv:9932-02:^fate-(lavf-flv|flv)
ogg:9932-03+04+05:^fate-(lavf-ogg|ogg)
cbs-lcevc:9932-06+07+08:^fate-(cbs-(av1|h264|hevc|h265|h266|vvc|mpeg2|lcevc)-|lcevc)
cdxl:9933-01:^fate-cdxl
g2meet:9933-02:^fate-g2m
sunrast:9933-03+06:^fate-(lavf-sun|lavf-sunrast|sunraster)
pcx:9933-04:^fate-(lavf-pcx|pcx)
huffyuv:9933-05:(huffyuv|ffvhuff)
flac:9995:^fate-((seek-)?acodec-flac(-exact-rice)?$|flac-(16-|24-))"

stage_inputs() {
  if rg_inputs "$HERE/inputs-ffmpeg.tsv" "$IN" > "$RG_W/logs/inputs.log" 2>&1; then
    rg_item inputs PASSED "$(tail -n 1 "$RG_W/logs/inputs.log")"
  else
    rg_item inputs FAILED "$(grep -v '^INPUTS ' "$RG_W/logs/inputs.log" | head -n 3 | tr '\n' ' ')"
    return 1
  fi
}

# the builds: FFmpeg for FATE, and FFmpeg for the host as the bridge's (RG_FF_BRIDGE) without ffmpeg-9930 and 9931
# ("before"), without 9931 ("after") and with all ("after2": rg_ff_bridge itself)
dovi_l11() {
  local K S=$F/src B=$F/build mode
  K=$(rg_kodi) || return 1
  for mode in READER WRITER; do
    gcc -std=c17 -g -O1 -ffunction-sections -fdata-sections -Wl,--gc-sections \
      -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
      -D_ISOC11_SOURCE -D_FILE_OFFSET_BITS=64 -D_LARGEFILE_SOURCE -D_POSIX_C_SOURCE=200112 -D_XOPEN_SOURCE=600 \
      -DHAVE_AV_CONFIG_H -D"TEST_$mode" -I"$K/tools/dvbridge" -I"$B" -I"$S" \
      "$HERE/tools/dovi_l11.c" "$B/libavcodec/libavcodec.a" "$B/libavutil/libavutil.a" \
      -pthread -lm -latomic -L"$REGRESS_LE_BUILD/toolchain/lib" -Wl,-rpath,"$REGRESS_LE_BUILD/toolchain/lib" -lz -o "$RG_W/l11-$mode" || return 1
    "$RG_W/l11-$mode" || return 1
  done
  echo 'L11 PASSED'
}

stage_build() {
  local L=$RG_W/logs n v
  rg_log "$L/build-fate.log" ff_fate "$F" "$FS"
  v=$(rg_pass "$L/build-fate.log" '^FF: (built for FATE|.*already built)' '^FF: (PATCH FAILED|CONFIGURE FAILED|BUILD FAILED|sha256|no )')
  rg_item build-fate "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -m1 '^FFSRC' "$L/build-fate.log" | cut -c7-)"
  rg_log "$L/dovi-l11.log" dovi_l11
  v=$(rg_pass "$L/dovi-l11.log" '^L11 PASSED$' '^FAIL|^Traceback')
  if ! grep -qx 'L11 read and wire: 32768 cases, 0 errors' "$L/dovi-l11.log" ||
     ! grep -qx 'L11 write: 4096 cases, 0 errors' "$L/dovi-l11.log"; then
    v="FAILED incomplete L11 checks"
  fi
  rg_item dovi-l11 "$(rg_say "$v")" "level 11 fields, raw HDMI bytes and writer at all eight bit positions: $(rg_rest "$v")"
  n=$(find "$F/src" -newer "$F/src.mark" 2> /dev/null | wc -l)
  if [ ! -f "$F/src.mark" ]; then rg_item source-untouched FAILED "no mark of the start of the build"
  elif [ "$n" = 0 ]; then rg_item source-untouched PASSED "nothing in the source is newer than the start of the build (built out of its tree)"
  else rg_item source-untouched FAILED "$n paths of the source written by the build: $(find "$F/src" -newer "$F/src.mark" | head -n 3 | tr '\n' ' ')"; fi
  # shellcheck disable=SC2086
  rg_log "$L/build-before.log" ff_variant "$V/before" '^ffmpeg-993[01]-' $RG_FF_BRIDGE
  # shellcheck disable=SC2086
  rg_log "$L/build-after.log" ff_variant "$V/after" '^ffmpeg-9931-' $RG_FF_BRIDGE
  rg_log "$L/build-after2.log" rg_ff_bridge
  for n in before after after2; do
    v=$(rg_pass "$L/build-$n.log" '^(FF: |/)' '^FF: (PATCH FAILED|BUILD FAILED|sha256|no )')
    rg_item "build-$n" "$(rg_say "$v")" "$(rg_rest "$v")$(grep -a -m1 '^FFSRC' "$L/build-$n.log" | sed 's/^FFSRC/;/')"
  done
}
ffbin() { case $1 in after2) echo "$RG_SHARED/ff-bridge/prefix/bin" ;; *) echo "$V/$1/prefix/bin" ;; esac; }

# ------------------------------------------------------------------------------------------------- FATE
# Pin the selected names as well as their groups. make -k can run the other
# tests when one fails. Never count a partial run or a leftover .rep as a pass.
fate_catalog() {
  [ -s "$1" ] && cmp -s "$1" "$2" &&
    awk 'NF != 2 || $2 !~ /^fate-[A-Za-z0-9_.+-]+$/ || seen[$2]++ { exit 1 }' "$1"
}

fate_finished() {
  local expected=$1 log=$2
  [ -s "$expected" ] && [ -s "$log" ] && [ "$(rg_san "$log")" = 0 ] &&
    awk '
      NR == FNR { if (NF != 1 || $1 in runs) bad = 1; runs[$1] = 0; next }
      /^TEST[[:space:]]/ {
        name = "fate-" $2
        if (NF != 2 || !(name in runs) || ++runs[name] != 1) bad = 1
      }
      /^== exit / { ends++ }
      END {
        if (bad || ends != 1 || $0 !~ /^== exit 0 after [0-9]+ s$/) exit 1
        for (name in runs) if (runs[name] != 1) exit 1
      }' "$expected" "$log"
}

fate_passed() {
  local name=$1 rep=$2 marker=$3 lines
  [ -s "$marker" ] && [ -f "$rep" ] && [ ! -L "$rep" ] && [ "$rep" -nt "$marker" ] || return 1
  mapfile -t lines < "$rep" || return 1
  [ "${#lines[@]}" -eq 1 ] && [ "${lines[0]}" = "${name#fate-}:0::" ]
}

stage_fate() {
  local B=$F/build W=$RG_W/fate-run g p re ts t r pass fail nos nor tot v
  [ -x "$B/ffmpeg" ] || { for g in fate-run $(printf '%s\n' "$FGROUPS" | cut -d: -f1) ac3-new-refs ac3-old-refs-fail imf-old-ref-fails; do
    rg_item "$g" FAILED "no FFmpeg built for FATE"; done; return 1; }
  rg_fresh "$W"
  make -C "$B" fate-list < /dev/null 2> /dev/null | grep '^fate-' | sort -u > "$W/list-all.txt"
  make -C "$B" fate-list SAMPLES= < /dev/null 2> /dev/null | grep '^fate-' | sort -u > "$W/list-nosamples.txt"
  printf '%s\n' "$FGROUPS" | while IFS=: read -r g p re; do grep -E "$re" "$W/list-all.txt" | sed "s/^/$g /"; done > "$W/selected.txt"
  awk '{print $2}' "$W/selected.txt" | sort -u > "$W/tests.txt"
  echo "FATE: $(wc -l < "$W/list-all.txt") tests with the samples, $(wc -l < "$W/list-nosamples.txt") without; $(wc -l < "$W/tests.txt") selected"
  if ! fate_catalog "$HERE/ref/fate-tests.txt" "$W/selected.txt"; then
    rg_item fate-run FAILED "the selected FATE tests changed; compare selected.txt with ref/fate-tests.txt"
    return 1
  fi
  local -a jobs
  mapfile -t jobs < "$W/tests.txt"
  if [ "${#jobs[@]}" -ne "$(wc -l < "$W/selected.txt")" ]; then
    rg_item fate-run FAILED "the FATE queue is incomplete"
    return 1
  fi
  if rg_log "$RG_W/logs/fate.log" nice -n 19 make -C "$B" -k -j"$RG_JOBS" "${jobs[@]}" &&
     fate_finished "$W/tests.txt" "$RG_W/logs/fate.log"; then
    rg_item fate-run PASSED "${#jobs[@]} selected tests ran once, make succeeded"
  else
    rg_item fate-run FAILED "make failed or its test list is incomplete, repeated or unexpected (logs/fate.log)"
  fi
  # each test: its .rep (field 2: 0 = passed). One that did not pass is NOSAMPLE only when FATE itself says it needs
  # samples and a sample is not there: one that its recipe names, or one that FFmpeg itself named in the test's error
  # output as a file it could not open (the files an IMF composition playlist leads to: its ASSETMAP.xml and track files,
  # which the recipe does not name); otherwise FAIL (it ran and differs) or NORUN (no .rep)
  missing() {
    { make -C "$B" -n "$1" < /dev/null 2> /dev/null
      cat "$B/tests/data/fate/${1#fate-}.err" 2> /dev/null; } | grep -o "$FS/[^ '\",;)]*" | sed 's/[:.]*$//' | sort -u | while read -r f; do
      case $f in *%*) ls "$(dirname "$f")"/* > /dev/null 2>&1 || echo "${f#"$FS"/}" ;; *) [ -e "$f" ] || echo "${f#"$FS"/}" ;; esac
    done
  }
  failed_report() {
    local rep=$B/tests/data/fate/${1#fate-}.rep
    if ! grep -q -x "$1" "$W/list-nosamples.txt" && [ -n "$(missing "$1")" ]; then echo NOSAMPLE; return; fi
    [ -f "$rep" ] && echo FAIL || echo NORUN
  }
  local -A outcomes=()
  for t in "${jobs[@]}"; do
    if fate_passed "$t" "$B/tests/data/fate/${t#fate-}.rep" "$W/tests.txt"; then r=PASS
    else r=$(failed_report "$t"); fi
    outcomes["$t"]=$r
    echo "$t $r"
  done > "$W/results.txt"
  awk '$2 == "NOSAMPLE" {print $1}' "$W/results.txt" | while read -r t; do echo "$t: $(missing "$t" | tr '\n' ' ')"; done \
    > "$RG_W/logs/missing-samples.txt"
  cp "$W/results.txt" "$RG_W/logs/fate-results.txt"
  echo "FATE results: $(awk '{print $2}' "$W/results.txt" | sort | uniq -c | tr '\n' ' '); missing samples: $RG_W/logs/missing-samples.txt"
  while IFS=: read -r g p re; do
    ts=$(awk -v g="$g" '$1 == g {print $2}' "$W/selected.txt")
    [ -n "$ts" ] || { rg_item "$g" FAILED "no FATE test of the build matches /$re/ (the tests of what $p changes)"; continue; }
    pass=0; fail=""; nos=""; nor=""
    for t in $ts; do
      r=${outcomes[$t]:-NORUN}
      case $r in PASS) pass=$((pass + 1)) ;; FAIL) fail="$fail ${t#fate-}" ;; NOSAMPLE) nos="$nos ${t#fate-}" ;; *) nor="$nor ${t#fate-}" ;; esac
    done
    tot=$(echo $ts | wc -w)
    if [ -n "$fail" ] || [ -n "$nor" ]; then
      rg_item "$g" FAILED "$pass of $tot passed;${fail:+ failed:$fail;}${nor:+ did not run:$nor;}${nos:+ no sample:$nos} ($p)"
    elif [ -n "$nos" ] || [ "$pass" != "$tot" ]; then
      rg_item "$g" FAILED "$pass of $tot passed; missing samples:$nos (logs/missing-samples.txt) ($p)"
    else
      rg_item "$g" PASSED "$pass of $tot passed ($p)"
    fi
  done < <(printf '%s\n' "$FGROUPS")
  # ffmpeg-9946 and 9998-46 to 50: the new references (_v3 and _hades, which the tree's ac3.mak names) pass; with the old
  # ones the same tests differ in their output (FATE's MAXDIFF), so the references tell the two apart
  local nr x
  nr=""
  for t in fate-ac3-2.0 fate-ac3-4.0 fate-ac3-fixed-2.0 fate-eac3-1 fate-eac3-2 fate-eac3-3; do nr="$nr ${t#fate-}:$(awk -v t="$t" '$1 == t {print $2}' "$W/results.txt")"; done
  case "$nr" in *FAIL*|*NO*|*:\ *) v=FAILED ;; *) v=PASSED ;; esac
  [ "$(echo "$nr" | grep -o ':PASS' | wc -l)" = 6 ] || v=FAILED
  rg_item ac3-new-refs $v "$nr (with the references that the tree's tests/fate/ac3.mak names)"
  old() {
    local x
    for x in "fate-ac3-2.0 ac3/monsters_inc_2.0_192_small_v2.pcm" "fate-ac3-4.0 ac3/millers_crossing_4.0_v2.pcm" \
      "fate-ac3-fixed-2.0 ac3/monsters_inc_2.0_192_small_v2.pcm" "fate-ac3-2.0 ac3/monsters_inc_2.0_192_small_v3.pcm" \
      "fate-eac3-1 eac3/csi_miami_5.1_256_spx_small_v2.pcm" "fate-eac3-2 eac3/csi_miami_stereo_128_spx_small_v2.pcm" \
      "fate-eac3-3 eac3/matrix2_commentary1_stereo_192_small_v2.pcm"; do
      set -- $x
      [ -s "$FS/$2" ] || { echo "$1: the old reference $2 is not there"; continue; }
      make -C "$B" "$1" REF="$FS/$2" < /dev/null > "$W/old-$1.log" 2>&1
      echo "$1 with the old $2: make exit $?; $(grep -m1 '^MAXDIFF' "$W/old-$1.log")"
    done
  }
  rg_log "$RG_W/logs/ac3-old-refs.log" old
  # (each with the fuzz that FATE gives it: ac3.mak of FFmpeg 9.1 gives fate-ac3-2.0 FUZZ = 2)
  x=$(grep -c -E ': make exit [1-9]; MAXDIFF: \|[1-9][0-9]* - 0\| >= [1-9][0-9]*$' "$RG_W/logs/ac3-old-refs.log")
  if [ "$x" = 7 ]; then rg_item ac3-old-refs-fail PASSED "all seven differ from the old references: $(grep -o -E '^fate-[^ ]+|MAXDIFF: \|[0-9]+' "$RG_W/logs/ac3-old-refs.log" | paste -sd' ' -)"
  else rg_item ac3-old-refs-fail FAILED "$x of 7 differ from the old references by their output: $(grep -E 'make exit|not there' "$RG_W/logs/ac3-old-refs.log" | tr '\n' ';' | cut -c1-200)"; fi
  # ffmpeg-9934: the reference of the IMF unit test before it (its hunk of tests/ref/fate/imf reversed on a copy) fails,
  # on the lines the patch adds
  local P9934 T=$W/imf-old
  P9934=$(git -C "$REGRESS_LE_GIT" ls-tree --name-only "$REGRESS_LE_REF" projects/Generic/patches/ffmpeg/ | grep -m1 '/ffmpeg-9934-')
  imfold() {
    mkdir -p "$T/tests/ref/fate"
    cp "$F/src/tests/ref/fate/imf" "$T/tests/ref/fate/imf" || return 1
    git -C "$REGRESS_LE_GIT" show "$REGRESS_LE_REF:$P9934" | sed -n '/^diff --git a\/tests\/ref\/fate\/imf b\/tests\/ref\/fate\/imf$/,$p' > "$T/ref.patch"
    [ -s "$T/ref.patch" ] || { echo "ffmpeg-9934 has no hunk of tests/ref/fate/imf"; return 1; }
    ( cd "$T" && patch -R -p1 -F0 --no-backup-if-mismatch < ref.patch ) || { echo "the hunk of ffmpeg-9934 does not reverse"; return 1; }
    echo "the reference of before ffmpeg-9934: $(wc -l < "$T/tests/ref/fate/imf") lines; the tree's: $(wc -l < "$F/src/tests/ref/fate/imf")"
    make -C "$B" fate-imf REF="$T/tests/ref/fate/imf" < /dev/null > "$W/old-imf.log" 2>&1
    echo "fate-imf with the reference of before ffmpeg-9934: make exit $?"
    cut -d: -f3 "$B/tests/data/fate/imf.rep" 2> /dev/null | base64 -d 2> /dev/null | grep -E '^[-+](Parse asset map|	Kept)' | head -n 3
    # (the build's own run of fate-imf is left as FATE leaves it: run again with the tree's reference)
    make -C "$B" fate-imf < /dev/null > "$W/imf-again.log" 2>&1; echo "fate-imf with the tree's reference again: make exit $?"
  }
  if [ "$(awk '$1 == "fate-imf" {print $2}' "$W/results.txt")" = PASS ] && [ -n "$P9934" ]; then
    rg_log "$RG_W/logs/imf-old-ref.log" imfold
    if grep -q -E '^fate-imf with the reference of before ffmpeg-9934: make exit [1-9]' "$RG_W/logs/imf-old-ref.log" &&
       grep -q '^+Parse asset map with paths that leave the package' "$RG_W/logs/imf-old-ref.log" &&
       grep -q -E "^fate-imf with the tree's reference again: make exit 0" "$RG_W/logs/imf-old-ref.log"; then
      rg_item imf-old-ref-fails PASSED "fate-imf passes with the tree's reference and fails with the one of before ffmpeg-9934, on the lines the patch adds"
    else rg_item imf-old-ref-fails FAILED "$(grep -E 'make exit|does not|no hunk' "$RG_W/logs/imf-old-ref.log" | tr '\n' ';' | cut -c1-200)"; fi
  else
    rg_item imf-old-ref-fails FAILED "fate-imf did not pass ($(awk '$1 == "fate-imf" {print $2}' "$W/results.txt")), or no ffmpeg-9934 in the tree"
  fi
}

# ------------------------------------------------------------------------------------------------- playback
# mov: ffmpeg-9930. The 'hvc1'/'hev1' files are made from the 'dvh1'/'dvhe' ones (tools/mp4-entry.py), and the negative
# ones from them (tools/mp4-edit2.py): which files get a Dolby Vision stream group before and after, and every stream,
# group and packet (with an MD5 of its data) of every MP4 file the same before and after but the group of the two
# 'hvc1'/'hev1' files.
mov() {
  local Bb Ab M=$P/samples L=$P/mov fail=0 f n
  Bb=$(ffbin before); Ab=$(ffbin after)
  mkdir -p "$M" "$L"
  mk() { [ -f "$M/$1" ] || $RG_PY "$HERE/tools/$2" "${@:3}" > /dev/null || { echo "FAIL: cannot make $1"; return 1; }; }
  mk FEL_test_dual_hvc1.mp4 mp4-entry.py "$SM/FEL_test_dual_dvh1.mp4" "$M/FEL_test_dual_hvc1.mp4" 2 hvc1 &&
    mk FEL_test_dual_hev1.mp4 mp4-entry.py "$SM/FEL_test_dual.mp4" "$M/FEL_test_dual_hev1.mp4" 2 hev1 &&
    mk neg_hvc1_novdep.mp4 mp4-entry.py "$SM/FEL_test_novdep.mp4" "$M/neg_hvc1_novdep.mp4" 2 hvc1 &&
    mk neg_hvc1_vdep2.mp4 mp4-edit2.py "$M/FEL_test_dual_hvc1.mp4" "$M/neg_hvc1_vdep2.mp4" vdep2 7 &&
    mk neg_hvc1_vdep2same.mp4 mp4-edit2.py "$M/FEL_test_dual_hvc1.mp4" "$M/neg_hvc1_vdep2same.mp4" vdep2 1 &&
    mk neg_hvc1_p8.mp4 mp4-edit2.py "$M/FEL_test_dual_hvc1.mp4" "$M/neg_hvc1_p8.mp4" profile 8 &&
    mk neg_hvc1_bl.mp4 mp4-edit2.py "$M/FEL_test_dual_hvc1.mp4" "$M/neg_hvc1_bl.mp4" bl &&
    mk dvh1_vdep2.mp4 mp4-edit2.py "$SM/FEL_test_dual_dvh1.mp4" "$M/dvh1_vdep2.mp4" vdep2 7 || return 1
  groups() { "$1/ffprobe" -hide_banner -v error -show_stream_groups -of compact "$2" 2> /dev/null < /dev/null | grep -c '^stream_group'; }
  expect() { # file before after
    local b a; b=$(groups "$Bb" "$1"); a=$(groups "$Ab" "$1")
    if [ "$b" = "$2" ] && [ "$a" = "$3" ]; then echo "ok: $(basename "$1"): groups before $b, after $a"
    else echo "FAIL: $(basename "$1"): groups before $b (want $2), after $a (want $3)"; fail=1; fi
  }
  expect "$M/FEL_test_dual_hvc1.mp4" 0 1
  expect "$M/FEL_test_dual_hev1.mp4" 0 1
  expect "$M/neg_hvc1_novdep.mp4" 0 0
  expect "$M/neg_hvc1_vdep2.mp4" 0 0
  expect "$M/neg_hvc1_vdep2same.mp4" 0 0
  expect "$M/neg_hvc1_p8.mp4" 0 0
  expect "$M/neg_hvc1_bl.mp4" 0 0
  expect "$M/dvh1_vdep2.mp4" 1 1
  expect "$SM/FEL_test_dual.mp4" 1 1
  expect "$SM/FEL_test_dual_dvh1.mp4" 1 1
  expect "$SM/FEL_test_novdep.mp4" 0 0
  "$Ab/ffprobe" -hide_banner -v warning "$M/neg_hvc1_vdep2.mp4" < /dev/null > "$L/warn.txt" 2>&1
  grep -q "HEVC sample entry with a 'vdep' reference to more than one track" "$L/warn.txt" \
    && echo "ok: neg_hvc1_vdep2.mp4: warned" || { echo "FAIL: neg_hvc1_vdep2.mp4: no warning"; fail=1; }
  dump() { "$1/ffprobe" -hide_banner -v error -show_streams -show_stream_groups -show_packets -show_data_hash MD5 -of compact "$2" < /dev/null 2>&1; }
  for f in "$SM/FEL_test_dual.mp4" "$SM/FEL_test_dual_dvh1.mp4" "$SM/FEL_test_novdep.mp4" "$SM/issue1-sample.mp4" \
           "$SM/open-movie_2k24p_HDR_P3PQ.mp4" "$M"/*.mp4; do
    n=$(basename "$f")
    [ -e "$f" ] || { echo "FAIL: $n: not there"; fail=1; continue; }
    dump "$Bb" "$f" > "$L/$n.before"
    dump "$Ab" "$f" > "$L/$n.after"
    if [ "$(grep -c '^packet' "$L/$n.after")" -lt 100 ]; then echo "FAIL: $n: $(grep -c '^packet' "$L/$n.after") packets read"; fail=1
    elif cmp -s "$L/$n.before" "$L/$n.after"; then echo "ok: $n: the same before and after ($(grep -c '^packet' "$L/$n.after") packets)"
    elif [ "$n" = FEL_test_dual_hvc1.mp4 ] || [ "$n" = FEL_test_dual_hev1.mp4 ]; then
      # only the group may differ: the "after" listing is the "before" one with the group section in it, which with
      # FFmpeg 9.1's ffprobe (groups list their entries) is its stream_group line and one line for each of its two
      # streams, the same lines as streams 0 and 1 of the listing
      if ! grep -q '^stream_group' "$L/$n.before" && [ "$(grep -c '^stream_group' "$L/$n.after")" = 1 ] &&
         cmp -s "$L/$n.before" <(sed '/^stream_group/,+2d' "$L/$n.after") &&
         [ "$(sed -n '/^stream_group/,+2p' "$L/$n.after" | sed -n 2p)" = "$(grep -m1 '^stream|index=0|' "$L/$n.before")" ] &&
         [ "$(sed -n '/^stream_group/,+2p' "$L/$n.after" | sed -n 3p)" = "$(grep -m1 '^stream|index=1|' "$L/$n.before")" ] &&
         [ -n "$(grep -m1 '^stream|index=1|' "$L/$n.before")" ]; then
        echo "ok: $n: only the stream group differs ($(grep -c '^packet' "$L/$n.after") packets the same)"
      else echo "FAIL: $n: more than the group differs"; fail=1; fi
    else echo "FAIL: $n: differs before and after"; fail=1; fi
    rg_rm "$L/$n.before" "$L/$n.after"
  done
  [ $fail = 0 ] && echo "ALL PASSED" || echo "SOME FAILED"
}

# clock: ffmpeg-9931. Transport streams made from one HEVC stream (tools/ts-split.py): the control, the first picture
# split, every other picture split, the conforming case; then every transport stream, Matroska and MP4 sample: every
# packet the same before and after.
clock() {
  local Bb Ab C=$P/clock L=$P/clock-logs fail=0 f n nb
  Bb=$(ffbin before); Ab=$(ffbin after2)
  rg_fresh "$C" "$L"
  "$Bb/ffmpeg" -hide_banner -v error -y -i "$SM/hdr10_240.mkv" -map 0:v:0 -c copy -bsf:v hevc_mp4toannexb -f mpegts "$C/base.ts" < /dev/null \
    || { echo "FAIL: the transport stream of hdr10_240.mkv was not made"; return 1; }
  $RG_PY "$HERE/tools/ts-split.py" "$C/base.ts" "$C/none.ts" none 0 &&
    $RG_PY "$HERE/tools/ts-split.py" "$C/base.ts" "$C/headers.ts" headers 0 &&
    $RG_PY "$HERE/tools/ts-split.py" "$C/base.ts" "$C/next.ts" next 0 &&
    $RG_PY "$HERE/tools/ts-split.py" "$C/base.ts" "$C/headers_all.ts" headers "$(seq -s, 0 2 239)" || { echo "FAIL: ts-split.py"; return 1; }
  # every video packet: times, duration, size, flags and the MD5 of its data (not its position: the split PES packets
  # add PES headers, which move the later packets in the file)
  pk() { "$1/ffprobe" -hide_banner -v error -select_streams v:0 -show_entries packet=pts,dts,duration,size,flags,data_hash -show_data_hash MD5 -of csv=p=0 "$2" < /dev/null 2>&1; }
  for f in none headers headers_all next; do pk "$Bb" "$C/$f.ts" > "$L/$f.before"; pk "$Ab" "$C/$f.ts" > "$L/$f.after"; done
  first() { head -n 1 "$1" | cut -d, -f1,2; }
  [ "$(grep -c . "$L/none.after")" = 240 ] && echo "ok: none.ts: 240 pictures" || { echo "FAIL: none.ts: $(grep -c . "$L/none.after") pictures"; fail=1; }
  [ "$(first "$L/headers.before")" = "N/A,N/A" ] && echo "ok: headers.ts before: the first picture has no time" || { echo "FAIL: headers.ts before: $(first "$L/headers.before")"; fail=1; }
  cmp -s "$L/none.before" "$L/none.after" && echo "ok: none.ts: the same before and after" || { echo "FAIL: none.ts differs"; fail=1; }
  cmp -s "$L/headers.after" "$L/none.after" && echo "ok: headers.ts after: every packet as in the control ($(first "$L/headers.after") first)" || { echo "FAIL: headers.ts after differs from the control"; fail=1; }
  nb=$(grep -c '^N/A,N/A' "$L/headers_all.before")
  [ "$nb" = 120 ] && echo "ok: headers_all.ts before: 120 pictures without a time" || { echo "FAIL: headers_all.ts before: $nb pictures without a time"; fail=1; }
  cmp -s "$L/headers_all.after" "$L/none.after" && echo "ok: headers_all.ts after: every packet as in the control" || { echo "FAIL: headers_all.ts after differs from the control"; fail=1; }
  cmp -s "$L/next.before" "$L/next.after" && echo "ok: next.ts: the same before and after ($(first "$L/next.after"), then $(sed -n 2p "$L/next.after" | cut -d, -f1,2): the time stays with the access unit that begins in its PES)" || { echo "FAIL: next.ts differs"; fail=1; }
  # decoded: the first three pictures of headers.ts with the times the decoder gives them (as Kodi takes them)
  fm() { "$1/ffprobe" -hide_banner -v error -select_streams v:0 -read_intervals '%+#3' -show_entries frame=pts,pkt_dts,best_effort_timestamp -of csv=p=0 "$2" < /dev/null 2>&1; }
  fm "$Bb" "$C/headers.ts" > "$L/headers.frames.before"; fm "$Ab" "$C/headers.ts" > "$L/headers.frames.after"; fm "$Ab" "$C/none.ts" > "$L/none.frames.after"
  [ "$(grep -c . "$L/none.frames.after")" = 3 ] && cmp -s "$L/headers.frames.after" "$L/none.frames.after" && echo "ok: headers.ts after: the first three decoded pictures have the times of the control" || { echo "FAIL: decoded pictures differ"; fail=1; }
  echo "   first decoded picture (pts,pkt_dts,best_effort): before $(head -n 1 "$L/headers.frames.before"), after $(head -n 1 "$L/headers.frames.after"), control $(head -n 1 "$L/none.frames.after")"
  dump() { "$1/ffprobe" -hide_banner -v error -show_streams -show_packets -show_data_hash MD5 -of compact "$2" < /dev/null 2>&1; }
  for n in FEL_test_188.ts FEL_test_as_disc_188.ts issue1_dual.ts issue1_otherpids.ts null_cbr.ts FEL_test_private.m2ts \
           issue1_disc.m2ts FEL_test_as_disc.m2ts FEL_test_for_AVS.m2ts hdr10plus_240.ts hdr10_240.mkv hdr10plus_240.mkv \
           FEL_test_dual.mkv issue1_dual.mkv BL_EL.mkv FEL_test_dual.mp4 open-movie_2k24p_HDR_P3PQ.mp4; do
    f=$SM/$n
    [ -e "$f" ] || { echo "FAIL: $n: not there"; fail=1; continue; }
    dump "$Bb" "$f" > "$L/$n.before"
    dump "$Ab" "$f" > "$L/$n.after"
    if [ "$(grep -c '^packet' "$L/$n.after")" -lt 100 ]; then echo "FAIL: $n: $(grep -c '^packet' "$L/$n.after") packets read"; fail=1
    elif cmp -s "$L/$n.before" "$L/$n.after"; then echo "ok: $n: the same before and after ($(grep -c '^packet' "$L/$n.after") packets)"
    else echo "FAIL: $n: differs ($(diff "$L/$n.before" "$L/$n.after" | grep -c '^>') lines)"; fail=1; fi
    rg_rm "$L/$n.before" "$L/$n.after"
  done
  [ $fail = 0 ] && echo "ALL PASSED" || echo "SOME FAILED"
}

# merge: Kodi's join of two tracks (DVLayerMerge.cpp) and the module of the layer (dvbridge_fel.c) of the Kodi tree on
# the 'hvc1'/'hev1' files, with FFmpeg with ffmpeg-9930 ("after") and without it ("before"): fel_tracks_test of the group
# fel, quick. With the patch the 'hvc1' file gives the same pictures, pairs and RPUs as the 'dvh1' file it was made of
# (the same bytes but four), and the 'hev1' file the same as the 'dvhe' one; without it the 'hvc1' file is not joined.
# Each clip is played twice, by picture order and by timestamp. Compare
# the sampled pictures as well as the table of presentation times.
merge_pictures() {
  local dir=$1 n ref=$1/dvh1-before.pics count
  [ -s "$ref" ] && [ -s "$dir/dump-dvh1-before.tsv" ] || return 1
  count=$(wc -l < "$dir/dump-dvh1-before.tsv") || return 1
  [ "$count" -gt 0 ] || return 1
  awk -v n="$count" '
    NF != 8 || $1 != (NR <= n ? "order" : "times") || $3 != (NR - 1) % n + 1 { bad=1 }
    END { exit (bad || NR != 2 * n) }
  ' "$ref" || return 1
  for n in hvc1-after dvh1-after hev1-after dvhe-after; do
    cmp -s "$ref" "$dir/$n.pics" || return 1
  done
  echo "ok: all five picture records agree ($count pictures by order and by timestamp)"
}

merge() {
  local K O=$P/merge L=$P/merge-logs fail=0 n SAN VA T=$RG_REGRESS/fel/tests
  K=$(rg_kodi) || { echo "FAIL: no Kodi tree"; return 1; }
  VA=$(rg_vastub)
  rg_fresh "$O" "$L"
  SAN="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer"
  local DV=$K/tools/dvbridge J=$K/xbmc/cores/VideoPlayer/DVDDemuxers
  bld() { # <name> <FFmpeg prefix>
    local PF=$2 Ob=$O/obj-$1
    mkdir -p "$Ob"
    g++ -std=c++20 $SAN -Wall -Wextra -I"$PF/include" -I"$J" -I"$T" -c "$T/merge_shim.cpp" -o "$Ob/shim.o" &&
      g++ -std=c++20 $SAN -Wall -Wextra -I"$PF/include" -I"$J" -I"$DV" -c "$J/DVLayerMerge.cpp" -o "$Ob/merge.o" &&
      g++ -std=c++20 $SAN -Wall -Wextra -I"$PF/include" -I"$K/xbmc/cores/VideoPlayer/DVDCodecs/Video" -I"$T" -c "$T/pairing_shim.cpp" -o "$Ob/pair.o" &&
      gcc -std=gnu11 $SAN -Wall -Wextra -I"$PF/include" -I"$DV" -c "$DV/dvbridge_probe.c" -o "$Ob/probe.o" &&
      gcc -std=gnu11 $SAN -Wall -Wextra -Wno-unused-function -I"$PF/include" -I"$DV" -I"$T" -I"$VA" -c "$T/fel_tracks_test.c" -o "$Ob/t.o" &&
      g++ $SAN -o "$O/tracks-$1" "$Ob/t.o" "$Ob/shim.o" "$Ob/merge.o" "$Ob/pair.o" "$Ob/probe.o" -L"$PF/lib" -lavformat -lavcodec -lavutil -lm -latomic -pthread
  }
  bld after "$V/after/prefix" > "$O/build-after.log" 2>&1 < /dev/null || { echo "FAIL: build with ffmpeg-9930: $(grep -m1 error "$O/build-after.log")"; return 1; }
  bld before "$V/before/prefix" > "$O/build-before.log" 2>&1 < /dev/null || { echo "FAIL: build without ffmpeg-9930: $(grep -m1 error "$O/build-before.log")"; return 1; }
  echo "built with and without ffmpeg-9930: $(cat "$O"/build-*.log | grep -c 'warning:') warning lines"
  one() { # <program> <file> <name>
    FEL_DUMP=$L/dump-$3.tsv FEL_PICTURES=$L/$3.pics ASAN_OPTIONS=detect_leaks=1 nice -n 19 timeout 3600 "$O/tracks-$1" "$2" quick < /dev/null > "$L/$3.log" 2>&1
    echo "$3: exit $?, $(grep -c '^FAIL' "$L/$3.log") FAIL, $(grep -c '^ok:' "$L/$3.log") ok, $(rg_san "$L/$3.log") sanitizer lines; last: $(tail -n 1 "$L/$3.log" | cut -c1-100)"
  }
  local M=$P/samples
  one after "$M/FEL_test_dual_hvc1.mp4" hvc1-after & one after "$SM/FEL_test_dual_dvh1.mp4" dvh1-after &
  one after "$M/FEL_test_dual_hev1.mp4" hev1-after & wait
  one after "$SM/FEL_test_dual.mp4" dvhe-after & one before "$M/FEL_test_dual_hvc1.mp4" hvc1-before &
  one before "$SM/FEL_test_dual_dvh1.mp4" dvh1-before & wait
  for n in hvc1-after dvh1-after hev1-after dvhe-after hvc1-before dvh1-before; do
    [ "$(rg_san "$L/$n.log")" = 0 ] || { echo "FAIL: $n: sanitizer reports"; fail=1; }
  done
  merge_pictures "$L" || { echo "FAIL: picture records differ or are incomplete"; fail=1; }
  [ -s "$L/dump-dvh1-after.tsv" ] && cmp -s "$L/dump-hvc1-after.tsv" "$L/dump-dvh1-after.tsv" && echo "ok: hvc1 (with ffmpeg-9930) gives what dvh1 gives: $(wc -l < "$L/dump-hvc1-after.tsv") lines" || { echo "FAIL: hvc1 differs from dvh1"; fail=1; }
  [ -s "$L/dump-dvhe-after.tsv" ] && cmp -s "$L/dump-hev1-after.tsv" "$L/dump-dvhe-after.tsv" && echo "ok: hev1 (with ffmpeg-9930) gives what dvhe gives: $(wc -l < "$L/dump-hev1-after.tsv") lines" || { echo "FAIL: hev1 differs from dvhe"; fail=1; }
  [ -s "$L/dump-dvh1-after.tsv" ] && cmp -s "$L/dump-dvh1-after.tsv" "$L/dump-dvh1-before.tsv" && echo "ok: dvh1: the same with and without ffmpeg-9930" || { echo "FAIL: dvh1 differs with ffmpeg-9930"; fail=1; }
  [ "$(grep -c '^FAIL' "$L/hvc1-before.log")" -gt 0 ] && echo "ok: hvc1 without ffmpeg-9930: not joined ($(grep -m1 '^FAIL' "$L/hvc1-before.log" | cut -c1-120))" || { echo "FAIL: hvc1 joined without the patch?"; fail=1; }
  # The 'dvhe' and 'hev1' runs pass whole. The 'dvh1' and 'hvc1' files have the parameter sets of the enhancement track
  # only in its record, and one check of fel_tracks_test runs the module "without parameter sets from outside the
  # stream" (after a seek), which can then pair nothing: it fails for 'dvh1' without ffmpeg-9930 too (a premise of the
  # test, not of the player, which hands the record on to the decoder of the layer: doviELConfig). It must be that one
  # failure, and no other, for 'hvc1' with ffmpeg-9930 and for 'dvh1' with and without it.
  for n in hev1-after dvhe-after; do
    grep -q '^FAIL' "$L/$n.log" && { echo "FAIL: $n has failures: $(grep -m1 '^FAIL' "$L/$n.log" | cut -c1-140)"; fail=1; }
  done
  local known
  known=$(grep '^FAIL:' "$L/dvh1-before.log")
  if [ "$(grep -c '^FAIL:' "$L/dvh1-before.log")" = 1 ] && case "$known" in *"without parameter sets"*|*"cannot be read yet do not start it"*) true ;; *) false ;; esac; then
    echo "ok: dvh1 without ffmpeg-9930: the one failure of the premise (${known:6:100}...)"
  else echo "FAIL: dvh1 without ffmpeg-9930: not the one failure of the premise: $(echo "$known" | head -n 2 | tr '\n' ' ' | cut -c1-160)"; fail=1; fi
  for n in hvc1-after dvh1-after; do
    if [ "$(grep '^FAIL:' "$L/$n.log")" = "$known" ] && [ "$(grep -c '^FAIL:' "$L/$n.log")" = 1 ]; then
      echo "ok: $n: only the failure that 'dvh1' has without ffmpeg-9930 too"
    else echo "FAIL: $n: failures other than that of 'dvh1' without ffmpeg-9930: $(grep -m1 '^FAIL:' "$L/$n.log" | cut -c1-140)"; fail=1; fi
  done
  [ $fail = 0 ] && echo "ALL PASSED" || echo "SOME FAILED"
}

# ffmpeg-9972: the FFmpeg of the test, with and without the patch (no other patch left out)
HLS_FF="--disable-everything --enable-avdevice --enable-avfilter --enable-swscale --enable-swresample
  --enable-indev=lavfi --enable-filter=testsrc,sine,scale,format,aformat,aresample,null,anull,buffer,buffersink,abuffer,abuffersink
  --enable-encoder=mpeg2video,mp2 --enable-decoder=mpeg2video,mp2,wrapped_avframe,pcm_s16le --enable-parser=mpegvideo,mpegaudio
  --enable-demuxer=hls,mpegts --enable-muxer=mpegts --enable-protocol=file,pipe --enable-ffmpeg --enable-ffprobe
  --extra-cflags=-fsanitize=address --extra-ldflags=-fsanitize=address"
# the checks of hls_variants.sh that fail without ffmpeg-9972 (measured when it was written: ffprobe does not know
# load_all_variants and max_bandwidth)
HLS_FAILS_WITHOUT=14
stage_hls() {
  local L=$RG_W/logs b v
  for b in after before; do
    # shellcheck disable=SC2086
    if [ $b = before ]; then RG_FF_LEAVE_OUT='^ffmpeg-9972-' rg_log "$L/build-hls-$b.log" rg_ffmpeg "$RG_W/hls-$b" $HLS_FF
    else rg_log "$L/build-hls-$b.log" rg_ffmpeg "$RG_W/hls-$b" $HLS_FF; fi
    v=$(rg_pass "$L/build-hls-$b.log" '^FF: (built in|.*already built)' '^FF: (PATCH FAILED|BUILD FAILED|sha256|no )')
    rg_item "build-hls-$b" "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -m1 '^FFSRC' "$L/build-hls-$b.log" | cut -c7-)"
  done
  export ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=0}
  if [ -x "$RG_W/hls-after/prefix/bin/ffprobe" ]; then
    rg_log "$L/hls.log" bash "$HERE/tools/hls_variants.sh" "$RG_W/hls-after/prefix/bin" "$RG_W/hls-run"
    v=$(rg_exact_checks "$L/hls.log" 24 0 "ALL PASSED")
    rg_item hls-one-variant "$(rg_say "$v")" "ffmpeg-9972: $(grep -c '^ok:' "$L/hls.log") ok; $(rg_rest "$v")"
  else rg_item hls-one-variant FAILED "no FFmpeg built with ffmpeg-9972"; fi
  if [ -x "$RG_W/hls-before/prefix/bin/ffprobe" ]; then
    rg_log "$L/hls-before.log" bash "$HERE/tools/hls_variants.sh" "$RG_W/hls-before/prefix/bin" "$RG_W/hls-run-before"
    v=$(rg_exact_checks "$L/hls-before.log" 24 "$HLS_FAILS_WITHOUT" "SOME FAILED" "$HERE/ref/failures.expected" hls-before)
    rg_item hls-one-variant.without-9972 "$(rg_say "$v")" "$(rg_rest "$v")"
  else rg_item hls-one-variant.without-9972 FAILED "no FFmpeg built without ffmpeg-9972"; fi
  rg_rm "$RG_W/hls-run" "$RG_W/hls-run-before"
}

h264_start() {
  local K
  K=$(rg_kodi) || { echo "FAIL: no Kodi tree"; return 1; }
  python3 -IBu "$HERE/tools/h264_start.py" "$K" "$V/after/prefix" "$P/h264-start"
}

# Each stream must recover the expected number of pictures in both
# thread configurations. A duplicate result cannot replace a missing one.
h264_results() {
  awk '
    BEGIN {
      frames["idr"]=24; frames["no-recovery"]=0
      frames["two"]=22; frames["four"]=20; frames["later"]=14
      frames["unmarked"]=23; frames["immediate"]=24
      frames["fast-intra"]=419; frames["fast-refresh"]=410; frames["fast-no-recovery"]=0
      for (name in frames)
        for (n=1; n<=4; n+=3)
          wanted["ok: " name " " n " threads, " frames[name] " pictures"]=1
    }
    /^ok:/ {
      if (complete || !($0 in wanted)) bad=1
      delete wanted[$0]
    }
    /^H264 START PASSED$/ { complete++ }
    END {
      for (key in wanted) bad=1
      exit (bad || complete!=1)
    }
  ' "$1"
}

stage_playback() {
  local v
  rg_fresh "$P"
  if [ -x "$(ffbin before)/ffprobe" ] && [ -x "$(ffbin after)/ffprobe" ]; then
    rg_log "$RG_W/logs/mov.log" mov
    v=$(rg_pass "$RG_W/logs/mov.log" '^ALL PASSED$' '^FAIL')
    rg_item mov-dv-group "$(rg_say "$v")" "ffmpeg-9930: $(grep -c '^ok:' "$RG_W/logs/mov.log") ok; $(rg_rest "$v")"
  else rg_item mov-dv-group FAILED "no FFmpeg built without ffmpeg-9930 and 9931, or without 9931"; fi
  if [ -x "$(ffbin before)/ffprobe" ] && [ -x "$(ffbin after2)/ffprobe" ]; then
    rg_log "$RG_W/logs/clock.log" clock
    v=$(rg_pass "$RG_W/logs/clock.log" '^ALL PASSED$' '^FAIL')
    rg_item hevc-pes-time "$(rg_say "$v")" "ffmpeg-9931: $(grep -c '^ok:' "$RG_W/logs/clock.log") ok; $(rg_rest "$v")"
  else rg_item hevc-pes-time FAILED "no FFmpeg built without ffmpeg-9930 and 9931, or with all"; fi
  if [ -f "$P/samples/FEL_test_dual_hvc1.mp4" ] && [ -f "$V/after/prefix/lib/libavcodec.a" ] && [ -f "$V/before/prefix/lib/libavcodec.a" ]; then
    rg_log "$RG_W/logs/merge.log" merge
    v=$(rg_pass "$RG_W/logs/merge.log" '^ALL PASSED$' '^FAIL')
    rg_item merge-hvc1 "$(rg_say "$v")" "ffmpeg-9930 and DVLayerMerge.cpp: $(grep -c '^ok:' "$RG_W/logs/merge.log") ok; $(rg_rest "$v")"
  else rg_item merge-hvc1 FAILED "no 'hvc1' sample made (mov-dv-group), or no FFmpeg with and without ffmpeg-9930"; fi
  rg_log "$RG_W/logs/h264-start.log" h264_start
  v=$(rg_pass "$RG_W/logs/h264-start.log" '^H264 START PASSED$' '^FAIL|^Traceback')
  if [[ $v == "PASSED "* ]] && ! h264_results "$RG_W/logs/h264-start.log"; then
    v="FAILED missing, duplicate or unexpected H.264 transport result"
  fi
  rg_item h264-start "$(rg_say "$v")" "H.264 recovery in MPEG-TS, first picture and pixels: $(rg_rest "$v")"
}

# ------------------------------------------------------------------------------------------------- MVC in Matroska
# mvcmkv: ffmpeg-9953. Matroska files of one H.264 MVC stream (the 1920x1080 two-view stream of the reference encoder,
# which tools/regress/mvc decodes against JM) in each form that declares its second view, and a 2D one
# (tools/mkv-mvc.py), read by ffprobe with and without the patch (tools/ff-extradata.py: the private data after
# avformat_find_stream_info(), and the tag mvc_configuration), and what Kodi decides of that private data with its own
# header, MultiviewChoice.h (tools/mvc_declared.cpp). With the patch: every form is decoded as two views; the mapping
# forms give the bytes of the legacy form; the stream form opens the decoder of both views with the same record as the
# legacy form; the legacy form, both forms together and the 2D file keep their bytes. Without it: the mapping and the
# stream forms are plain H.264. And every packet of the six files is the same with and without it.
mvcmkv() {
  local Nb Ab K D=$RG_W/mvcmkv fail=0 n v line
  Nb=$(ffbin nomvc); Ab=$(ffbin after2)
  rg_fresh "$D"
  mkdir -p "$D/x"
  $RG_PY "$HERE/tools/mkv-mvc.py" "$SM/mvc-bd1080.264" "$D" || { echo "FAIL: mkv-mvc.py"; return 1; }
  K=$(rg_kodi) || { echo "FAIL: no Kodi tree"; return 1; }
  g++ -std=c++20 -O1 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I "$K/xbmc/cores/VideoPlayer" -o "$D/mvc_declared" "$HERE/tools/mvc_declared.cpp" > "$D/build.log" 2>&1 \
    || { echo "FAIL: mvc_declared does not build: $(head -n 3 "$D/build.log" | tr '\n' ' ')"; return 1; }
  for n in legacy mapping maponly both stream plain; do
    for v in nomvc after2; do
      line=$($RG_PY "$HERE/tools/ff-extradata.py" "$(ffbin $v)/ffprobe" "$D/$n.mkv" "$D/x/$n.$v.bin") \
        || { echo "FAIL: $n ($v): ffprobe"; fail=1; continue; }
      echo "$n $v: private data of ${line%% *} bytes, mvc_configuration ${line#* }"
      echo "${line#* }" > "$D/x/$n.$v.tag"
    done
  done
  "$D/mvc_declared" "$D"/x/*.bin "$D/expected-legacy.bin" "$D/expected-base.bin" > "$D/decided.txt" 2>&1 \
    || { echo "FAIL: mvc_declared: $(tail -n 2 "$D/decided.txt" | tr '\n' ' ')"; fail=1; }
  sed "s#$D/##" "$D/decided.txt"
  dec() { grep "/$1 " "$D/decided.txt" | sed 's/^[^ ]* //'; }
  rec() { dec "$1" | sed 's/.*record=//'; }
  want() { # what, got, wanted
    if [ "$2" = "$3" ]; then echo "ok: $1: $2"; else echo "FAIL: $1: $2 (want $3)"; fail=1; fi
  }
  same() { # what, file, file
    if cmp -s "$2" "$3"; then echo "ok: $1"; else echo "FAIL: $1: the bytes differ"; fail=1; fi
  }
  # the premises: the legacy form is the record of the base view with the box, which Kodi decodes as two views
  want "the legacy form, as written" "$(dec expected-legacy.bin | cut -d' ' -f1-2)" "declared=1 twoviews=1"
  want "the record of the base view alone" "$(dec expected-base.bin | cut -d' ' -f1-2)" "declared=0 twoviews=0"
  # without the patch
  for n in legacy both; do
    want "$n without ffmpeg-9953" "$(dec $n.nomvc.bin | cut -d' ' -f1-2)" "declared=1 twoviews=1"
  done
  for n in mapping maponly stream plain; do
    want "$n without ffmpeg-9953 (plain H.264)" "$(dec $n.nomvc.bin | cut -d' ' -f1-2)" "declared=0 twoviews=0"
  done
  # with it
  for n in legacy mapping maponly both stream; do
    want "$n with ffmpeg-9953" "$(dec $n.after2.bin | cut -d' ' -f1-2)" "declared=1 twoviews=1"
  done
  want "plain with ffmpeg-9953 (plain H.264)" "$(dec plain.after2.bin | cut -d' ' -f1-2)" "declared=0 twoviews=0"
  for n in mapping maponly both; do
    same "$n with ffmpeg-9953: the bytes of the legacy form" "$D/x/$n.after2.bin" "$D/expected-legacy.bin"
  done
  for n in legacy both plain; do
    same "$n: the same bytes with and without ffmpeg-9953" "$D/x/$n.nomvc.bin" "$D/x/$n.after2.bin"
  done
  same "stream without ffmpeg-9953: the record of the base view" "$D/x/stream.nomvc.bin" "$D/expected-base.bin"
  want "stream with ffmpeg-9953: the decoder of both views opened with the record of the legacy form" \
    "$(rec stream.after2.bin)" "$(rec legacy.after2.bin)"
  want "legacy: the tag" "$(cat "$D/x/legacy.after2.tag")" "codec private"
  want "both: the tag" "$(cat "$D/x/both.after2.tag")" "codec private"
  want "mapping: the tag" "$(cat "$D/x/mapping.after2.tag")" "block addition mapping"
  want "maponly: the tag" "$(cat "$D/x/maponly.after2.tag")" "block addition mapping"
  want "stream: the tag" "$(cat "$D/x/stream.after2.tag")" "stream"
  want "plain: no tag" "$(cat "$D/x/plain.after2.tag")" "-"
  # every packet, with and without the patch
  for n in legacy mapping maponly both stream plain; do
    for v in nomvc after2; do
      "$(ffbin $v)/ffprobe" -hide_banner -v error -show_packets -show_data_hash MD5 -of compact "$D/$n.mkv" \
        < /dev/null > "$D/x/$n.$v.packets" 2>&1
    done
    if [ "$(grep -c '^packet' "$D/x/$n.after2.packets")" != 25 ]; then
      echo "FAIL: $n: $(grep -c '^packet' "$D/x/$n.after2.packets") packets read (want 25)"; fail=1
    else same "$n: the 25 packets the same with and without ffmpeg-9953" "$D/x/$n.nomvc.packets" "$D/x/$n.after2.packets"; fi
  done
  [ $fail = 0 ] && echo "ALL PASSED" || echo "SOME FAILED"
}

stage_mvcmkv() {
  local v L=$RG_W/logs
  # shellcheck disable=SC2086
  rg_log "$L/build-nomvc.log" ff_variant "$V/nomvc" '^ffmpeg-9953-' $RG_FF_BRIDGE
  v=$(rg_pass "$L/build-nomvc.log" '^(FF: |/)' '^FF: (PATCH FAILED|BUILD FAILED|sha256|no )')
  rg_item build-nomvc "$(rg_say "$v")" "$(rg_rest "$v")$(grep -a -m1 '^FFSRC' "$L/build-nomvc.log" | sed 's/^FFSRC/;/')"
  rg_log "$L/build-after2-mvc.log" rg_ff_bridge
  if [ -x "$(ffbin nomvc)/ffprobe" ] && [ -x "$(ffbin after2)/ffprobe" ]; then
    rg_log "$L/mvcmkv.log" mvcmkv
    v=$(rg_pass "$L/mvcmkv.log" '^ALL PASSED$' '^FAIL')
    rg_item mvc-matroska "$(rg_say "$v")" "ffmpeg-9953: $(grep -c '^ok:' "$L/mvcmkv.log") ok; $(rg_rest "$v")"
  else rg_item mvc-matroska FAILED "no FFmpeg built without ffmpeg-9953, or with all"; fi
}

# ------------------------------------------------------------------------------------------------- slkeep
# ffmpeg-9977: the hardware decoder is kept when the SPS of the base layer comes again changed only in its scaling
# lists. FFmpeg of the recipe is built with VA-API against libva of the recipe (its core, without a display backend)
# and decodes on the display of tools/slkeep.c, whose driver (tools/fakeva.c) decodes nothing and writes what each
# picture was given; the inputs are x265 streams of segments whose SPS changes at each joint (tools/make-slswitch.sh).
# With the patch and without it ("before"), with 1 and 4 frame threads: how many times get_format() is called and the
# hardware decoder is made (vaCreateContext()), the buffers of every picture the same with and without the patch (its
# picture parameters, scaling lists, slice parameters and slice data), the scaling lists of each segment its own, and
# the pictures of the software decoder the same with and without the patch, MD5 for MD5. Mutants of the patch
# (SL_MUTANTS, mutants/slkeep-*.py) must make the checks fail.
SL=$RG_W/slkeep
SL_FF="--disable-everything --disable-programs --disable-doc --disable-network --disable-autodetect --disable-x86asm
  --enable-static --disable-shared --enable-decoder=hevc --enable-parser=hevc --enable-demuxer=hevc --enable-protocol=file
  --enable-vaapi --enable-hwaccel=hevc_vaapi"
# stream : pictures : the scaling lists of its segments : get_format() and hardware decoders with the patch : without
# it : the lines of the decoder that say the hardware decoder is kept, with the patch
SL_STREAMS="slswitch8:40:ab-ca:1:5:4
slswitch10:24:aba:1:3:2
slother8:48:aaaaba:6:6:0"
# mutant : the failed checks measured when they were written : what it takes out
SL_MUTANTS="always:2:the comparison of the SPS (every change keeps the hardware decoder)
never:4:the comparison of the SPS (no change keeps it)
pixfmt:4:the format of the hardware decoder given back to the context after export_stream_params()"

# sl_libva <dest>: libva of the recipe (archive checked against PKG_SHA256), its core built by hand into <dest>/prefix
# (its meson build wants libdrm even without the DRM backend, which slkeep.c does not use), and fakeva.c into
# <dest>/drivers/hadesfake_drv_video.so
sl_libva() {
  local D=$1 ver sha tb maj min mic
  ver=$(rg_pkgvar packages/multimedia/libva PKG_VERSION); sha=$(rg_pkgvar packages/multimedia/libva PKG_SHA256)
  tb=$(rg_source libva "libva-$ver.tar.gz") || { echo "VA: no libva-$ver.tar.gz in REGRESS_SOURCES"; return 1; }
  [ "$(sha256sum < "$tb" | cut -c1-64)" = "$sha" ] || { echo "VA: sha256 of $tb is not PKG_SHA256 $sha"; return 1; }
  rg_fresh "$D"
  mkdir -p "$D/src" "$D/prefix/include/va" "$D/prefix/lib/pkgconfig" "$D/gen/va" "$D/drivers"
  tar --no-same-owner -xzf "$tb" --strip-components=1 -C "$D/src" || { echo "VA: unpack $tb"; return 1; }
  maj=$(sed -n 's/^va_api_major_version = \([0-9]*\)$/\1/p' "$D/src/meson.build")
  min=$(sed -n 's/^va_api_minor_version = \([0-9]*\)$/\1/p' "$D/src/meson.build")
  mic=$(sed -n 's/^va_api_micro_version = \([0-9]*\)$/\1/p' "$D/src/meson.build")
  [ -n "$maj" ] && [ -n "$min" ] && [ -n "$mic" ] || { echo "VA: no VA-API version in meson.build"; return 1; }
  sed -e "s/@VA_API_MAJOR_VERSION@/$maj/" -e "s/@VA_API_MINOR_VERSION@/$min/" -e "s/@VA_API_MICRO_VERSION@/$mic/" \
    -e "s/@VA_API_VERSION@/$maj.$min.$mic/" "$D/src/va/va_version.h.in" > "$D/gen/va/va_version.h"
  ( cd "$D/src/va" && cp va.h va_backend.h va_backend_prot.h va_backend_vpp.h va_compat.h va_dec_*.h va_drmcommon.h \
      va_egl.h va_enc_*.h va_fei*.h va_str.h va_tpi.h va_prot.h va_vpp.h "$D/gen/va/va_version.h" "$D/prefix/include/va/" ) \
    || { echo "VA: headers"; return 1; }
  gcc -shared -fPIC -O1 -g -I "$D/gen" -I "$D/src" -I "$D/src/va" -D_GNU_SOURCE -DHAVE_SECURE_GETENV \
    -DSYSCONFDIR='"/nonexistent"' -DVA_DRIVERS_PATH='"/nonexistent"' -Wl,-version-script,"$D/src/va/libva.syms" \
    -Wl,-soname,libva.so.2 -o "$D/prefix/lib/libva.so.2" \
    "$D/src/va/va.c" "$D/src/va/va_compat.c" "$D/src/va/va_str.c" "$D/src/va/va_trace.c" -ldl -lpthread \
    > "$D/build.log" 2>&1 || { tail -n 20 "$D/build.log"; echo "VA: BUILD FAILED"; return 1; }
  ln -sfn libva.so.2 "$D/prefix/lib/libva.so"
  # shellcheck disable=SC2016
  printf '%s\n' "prefix=$D/prefix" 'libdir=${prefix}/lib' 'includedir=${prefix}/include' 'Name: libva' \
    "Description: libva $ver of the recipe, its core only" "Version: $maj.$min.$mic" \
    'Libs: -L${libdir} -lva -Wl,-rpath,${libdir}' 'Cflags: -I${includedir}' > "$D/prefix/lib/pkgconfig/libva.pc"
  gcc -shared -fPIC -O1 -g -Wall -Wextra -Werror -I "$D/prefix/include" -o "$D/drivers/hadesfake_drv_video.so" \
    "$HERE/tools/fakeva.c" >> "$D/build.log" 2>&1 || { tail -n 20 "$D/build.log"; echo "VA: fakeva.c does not build"; return 1; }
  rg_rm "$D/src"
  echo "VA: libva $ver (VA-API $maj.$min.$mic) and fakeva.c built in $D"
}

# sl_ff <dest> <ERE of patch names left out, or -> <edit file, or ->: that FFmpeg with VA-API (SL_FF) into
# <dest>/prefix, and slkeep.c linked with it into <dest>/slkeep. The edit file defines FILE (a path in FFmpeg's source)
# and PAIRS (rg_edit). Made again only when the archive, the patches, the edit, slkeep.c or libva changed.
sl_ff() {
  local D=$1 skip=$2 edit=$3 rc f stamp
  stamp="slkeep $SL_FF $(cat "$HERE/tools/slkeep.c" "$SL/va/prefix/lib/pkgconfig/libva.pc" | sha256sum | cut -c1-64)"
  [ "$edit" = - ] || stamp="$stamp $(sha256sum < "$edit" | cut -c1-64)"
  rg_ff_source "$D" "$skip" "$stamp"
  rc=$?
  [ $rc = 2 ] && { echo "FF: $D already built from the same archive, patches, edit and options"; return 0; }
  [ $rc = 0 ] || return 1
  if [ "$edit" != - ]; then
    f=$($RG_PY -c 'import runpy, sys; print(runpy.run_path(sys.argv[1])["FILE"])' "$edit") || { echo "FF: no FILE in $edit"; return 1; }
    rg_edit "$D/src/$f" "$edit" || { echo "FF: EDIT NOT APPLIED $edit"; return 1; }
  fi
  # shellcheck disable=SC2086
  ( cd "$D/src" && PKG_CONFIG_PATH=$SL/va/prefix/lib/pkgconfig nice -n 19 ./configure --prefix="$D/prefix" $SL_FF \
      > "$D/configure.log" 2>&1 < /dev/null &&
    nice -n 19 make -j"$RG_JOBS" > "$D/make.log" 2>&1 < /dev/null && make install > "$D/install.log" 2>&1 < /dev/null ) \
    || { tail -n 30 "$D/configure.log" "$D/make.log" 2> /dev/null; echo "FF: BUILD FAILED $D"; return 1; }
  # shellcheck disable=SC2046
  gcc -O1 -g -Wall -Wextra -Werror -o "$D/slkeep" "$HERE/tools/slkeep.c" \
    $(PKG_CONFIG_PATH="$D/prefix/lib/pkgconfig:$SL/va/prefix/lib/pkgconfig" pkg-config --cflags --libs --static \
      libavformat libavcodec libavutil libva) > "$D/slkeep.log" 2>&1 \
    || { cat "$D/slkeep.log"; echo "FF: slkeep.c does not build with $D"; return 1; }
  rg_rm "$D/src"
  : > "$D/built"
  echo "FF: built in $D, and slkeep.c with it"
}

# sl_run <variant> <stream> <threads>: slkeep.c of a variant on a stream, on fakeva.c and in software, into $SL/out
sl_run() {
  local o=$SL/out/$1-$2-t$3
  rm -f "$o.va"
  LIBVA_DRIVERS_PATH=$SL/va/drivers LIBVA_MESSAGING_LEVEL=1 HADES_FAKEVA_LOG=$o.va \
    "$SL/$1/slkeep" vaapi "$IN/slkeep/$2.hevc" "$3" > "$o.hw" 2>&1 || echo "FAIL: $1 $2 (frame threads: $3): slkeep vaapi, exit $?"
  "$SL/$1/slkeep" sw "$IN/slkeep/$2.hevc" "$3" > "$o.sw" 2>&1 || echo "FAIL: $1 $2 (frame threads: $3): slkeep sw, exit $?"
}
# the get_format() calls, pictures and lines of a kept decoder of a run; the hardware decoders made
sl_sum() { sed -n 's/^SUMMARY get_format \([0-9]*\) frames \([0-9]*\) kept \([0-9]*\)$/\1 \2 \3/p' "$1.hw"; }
sl_ctx() { grep -c '^CONTEXT ' "$1.va"; }
# the buffers of each picture, without its number and context (a context is new where the decoder is made again)
sl_bufs() { grep -E '^(PIC|IQ) ' "$1.va" | sed -e 's/ context [0-9]*//' -e 's/^PIC [0-9]*/PIC/' -e 's/^IQ [0-9]*/IQ/'; }
# the scaling lists of each segment of 8 pictures, letters in the order they come (- for none), or "mixed"
sl_lists() {
  awk '/^PIC / {print $8}' "$1.va" | awk '
    { g = int((NR - 1) / 8); if ((g in s) && s[g] != $1) bad = 1; s[g] = $1; n = g }
    END { if (bad || NR == 0) { print "mixed"; exit }
          for (i = 0; i <= n; i++) { k = s[i]; if (k == "-") { o = o "-"; continue }
            if (!(k in l)) l[k] = sprintf("%c", 97 + c++); o = o l[k] } print o }'
}

# slcheck <variant>: the checks of a variant against "before" ("before" itself is checked as a premise)
slcheck() {
  local v=$1 s fr lists gfa gfb kept t gf fc kp ctx o b fail=0
  while IFS=: read -r s fr lists gfa gfb kept; do
    for t in 1 4; do
      sl_run "$v" "$s" "$t"
      [ -f "$SL/out/before-$s-t$t.va" ] || sl_run before "$s" "$t"
      o=$SL/out/$v-$s-t$t; b=$SL/out/before-$s-t$t
      read -r gf fc kp <<< "$(sl_sum "$o")"; ctx=$(sl_ctx "$o")
      if [ "$gf $ctx $kp $fc" = "$gfa $gfa $kept $fr" ]; then
        echo "ok: $v $s (frame threads: $t): get_format() $gf, hardware decoders $ctx, kept $kp times, $fc pictures"
      else echo "FAIL: $v $s (frame threads: $t): get_format() $gf, hardware decoders $ctx, kept $kp times, $fc pictures (want $gfa, $gfa, $kept, $fr)"; fail=1; fi
      read -r gf fc kp <<< "$(sl_sum "$b")"; ctx=$(sl_ctx "$b")
      if [ "$gf $ctx $kp $fc" = "$gfb $gfb 0 $fr" ]; then
        echo "ok: before $s (frame threads: $t): get_format() $gf, hardware decoders $ctx, $fc pictures"
      else echo "FAIL: before $s (frame threads: $t): get_format() $gf, hardware decoders $ctx, kept $kp times, $fc pictures (want $gfb, $gfb, 0, $fr)"; fail=1; fi
      if [ "$(sl_bufs "$o" | grep -c '^PIC')" = "$fr" ] && cmp -s <(sl_bufs "$o") <(sl_bufs "$b") &&
         [ "$(sl_lists "$o")" = "$lists" ]; then
        echo "ok: $v $s (frame threads: $t): the buffers of the $fr pictures are those without the patch; scaling lists $lists"
      else echo "FAIL: $v $s (frame threads: $t): $(sl_bufs "$o" | grep -c '^PIC') pictures, buffers $(cmp -s <(sl_bufs "$o") <(sl_bufs "$b") && echo same || echo different) from those without the patch, scaling lists $(sl_lists "$o") (want $fr, the same, $lists)"; fail=1; fi
      if [ "$(grep -c '^FRAME .* md5 ' "$o.sw")" = "$fr" ] && cmp -s <(grep '^FRAME' "$o.sw") <(grep '^FRAME' "$SL/out/before-$s-t1.sw"); then
        echo "ok: $v $s (frame threads: $t): the $fr pictures of the software decoder are those without the patch with one thread"
      else echo "FAIL: $v $s (frame threads: $t): the pictures of the software decoder differ from those without the patch with one thread"; fail=1; fi
    done
  done < <(printf '%s\n' "$SL_STREAMS")
  echo "$(grep -c . <<< "$SL_STREAMS") streams, 1 and 4 threads"
  return "$fail"
}

stage_slkeep() {
  local L=$RG_W/logs v m n what P
  mkdir -p "$SL"
  rg_fresh "$SL/out"
  rg_log "$L/build-slkeep-va.log" sl_libva "$SL/va"
  v=$(rg_pass "$L/build-slkeep-va.log" '^VA: libva .* built' '^VA: (no |sha256|unpack|headers|BUILD|fakeva)')
  rg_item build-slkeep-va "$(rg_say "$v")" "$(rg_rest "$v")"
  P=$(git -C "$REGRESS_LE_GIT" ls-tree --name-only "$REGRESS_LE_REF" projects/Generic/patches/ffmpeg/ | grep -m1 '/ffmpeg-9977-')
  [ -n "$P" ] || { rg_item slkeep FAILED "no ffmpeg-9977 in the tree"; return 1; }
  rg_log "$L/build-slkeep-after.log" sl_ff "$SL/after" - -
  # (ffmpeg-9980-00, for the streams of two layers alone, is written on the lines of ffmpeg-9977: it goes with it)
  rg_log "$L/build-slkeep-before.log" sl_ff "$SL/before" '^ffmpeg-(9977|9980-00)-' -
  for n in after before; do
    v=$(rg_pass "$L/build-slkeep-$n.log" '^FF: (built in|.*already built)' '^FF: (PATCH FAILED|BUILD FAILED|EDIT|sha256|no |slkeep.c does not)')
    rg_item "build-slkeep-$n" "$(rg_say "$v")" "$(rg_rest "$v")$(grep -a -m1 '^FFSRC' "$L/build-slkeep-$n.log" | sed 's/^FFSRC/;/')"
  done
  if [ -x "$SL/after/slkeep" ] && [ -x "$SL/before/slkeep" ] && [ -f "$SL/va/drivers/hadesfake_drv_video.so" ]; then
    rg_log "$L/slkeep.log" slcheck after
    v=$(rg_exact_checks "$L/slkeep.log" 24 0 "3 streams, 1 and 4 threads")
    rg_item slkeep "$(rg_say "$v")" "ffmpeg-9977: $(grep -c '^ok:' "$L/slkeep.log") ok; $(rg_rest "$v")"
  else rg_item slkeep FAILED "no libva and fakeva.c, or no FFmpeg with and without ffmpeg-9977"; fi
  while IFS=: read -r m n what; do
    rg_log "$L/build-slkeep-mutant-$m.log" sl_ff "$SL/mutant-$m" - "$HERE/mutants/slkeep-$m.py"
    if [ -x "$SL/mutant-$m/slkeep" ]; then
      rg_log "$L/slkeep-mutant-$m.log" slcheck "mutant-$m"
      v=$(rg_exact_checks "$L/slkeep-mutant-$m.log" 24 "$n" "3 streams, 1 and 4 threads" \
        "$HERE/ref/failures.expected" "slkeep-mutant-$m")
      rg_item "slkeep.mutant-$m" "$(rg_say "$v")" "$what: $(rg_rest "$v")"
    else
      rg_item "slkeep.mutant-$m" FAILED "the mutant does not build or its edit is no longer in the patch: $(grep -a -m1 -E '^FF: |EDIT NOT' "$L/build-slkeep-mutant-$m.log")"
    fi
  done < <(printf '%s\n' "$SL_MUTANTS")
}

# ffmpeg-9954: a VP9 frame that is shown again (tools/vp9_again.c), with it and without it
VP9_FF="--disable-everything --disable-programs --enable-decoder=vp9 --enable-parser=vp9 --enable-demuxer=matroska
  --enable-bsf=vp9_superframe_split --enable-protocol=file --extra-cflags=-fsanitize=address,undefined
  --extra-ldflags=-fsanitize=address,undefined"
stage_vp9again() {
  local D=$RG_W/vp9again L=$RG_W/logs n v t
  mkdir -p "$D"
  # shellcheck disable=SC2086
  rg_log "$L/build-vp9again-after.log" ff_variant "$D/after" - $VP9_FF
  # shellcheck disable=SC2086
  rg_log "$L/build-vp9again-before.log" ff_variant "$D/before" '^ffmpeg-9954-' $VP9_FF
  for n in after before; do
    if ! gcc -std=c17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -I"$D/$n/prefix/include" "$HERE/tools/vp9_again.c" \
      -L"$D/$n/prefix/lib" -lavformat -lavcodec -lavutil -lm -lpthread -o "$D/$n/t" > "$L/vp9again-$n.build.log" 2>&1; then
      rg_item "vp9again.$n" FAILED "not built: $(grep -a -h -m1 -E 'FF: .*FAILED|error' "$L/build-vp9again-$n.log" "$L/vp9again-$n.build.log" | cut -c1-160)"
      continue
    fi
    for t in 1 4; do
      rg_log "$L/vp9again-$n-$t.log" "$D/$n/t" "$FS/mkv/hdr10_plus_vp9_sample.webm" $t
      if [ $n = after ]; then v=$(rg_pass "$L/vp9again-$n-$t.log" '^VP9-AGAIN PASSED: 76 checks, 0 failed$' '^FAIL')
      else v=$(rg_fails "$L/vp9again-$n-$t.log" 19 '^FAIL' '^FAIL: that of its time'); fi
      rg_item "vp9again.$n.$t" "$(rg_say "$v")" "ffmpeg-9954, $t threads: $(rg_rest "$v")"
    done
  done
  rg_rm "$D"
}

# ffmpeg-9994 (the Authorization and Cookie fields of the custom headers only to the origin they were given for, and
# what the HLS and DASH demuxers open under it): tools/httpcred.py in a network namespace of its own (unshare -rn:
# servers on its loopback, no other network) with FFmpeg built with AddressSanitizer, with all the patches and without
# ffmpeg-9994, where the scenarios that leave the origin must fail (HC_FAILS_WITHOUT); the requests that get the
# credentials, byte for byte against those without it; and the mutants of the patches (HC_MUTANTS,
# mutants/httpcred-*.py), each built in the tree of the build with the patches, with the scenarios that must fail.
HC=$RG_W/httpcred
HC_FF="--disable-everything --enable-avdevice --enable-avfilter --enable-swscale --enable-indev=lavfi
  --enable-filter=testsrc,scale,format,null,buffer,buffersink --enable-encoder=mpeg2video --enable-decoder=mpeg2video,wrapped_avframe
  --enable-parser=mpegvideo --enable-demuxer=hls,dash,mpegts --enable-muxer=mpegts --enable-network
  --enable-protocol=file,pipe,http,https,tcp,tls,crypto --enable-openssl --enable-libxml2 --enable-ffmpeg
  --enable-ffprobe"
# the files of the patches that the mutants edit
HC_FILES="libavformat/http.c libavformat/aviobuf.c libavformat/hls.c libavformat/dashdec.c"
# the scenarios that fail without ffmpeg-9994 (measured when it was written: those where a server of another origin
# gets the credentials)
HC_FAILS_WITHOUT=12
# mutant : the scenarios that fail on it (measured) : what it breaks
HC_MUTANTS="port:1:the port left out of the origin
scheme:1:the scheme left out of the origin
hostcase:1:the host of the origin compared with its case
defport:3:no default port in the origin
names:11:the names of the fields compared with their case
fold:1:the lines that continue a field taken as fields of their own
export:5:the origin not exported when a request leaves it
always:3:the origin exported also by a request that does not leave it
reset:1:the exported origin kept for the next request of a kept-alive connection
aviobuf:1:the origin not among the options a demuxer copies from its input
hlsload:4:the origin not read when an HLS playlist is loaded
hlsseg:4:the HLS segments opened without the origin of their playlist
hlskey:1:the HLS keys opened without the origin of their playlist
dashload:1:the origin not read when a DASH manifest is loaded
dashseg:1:the DASH segments opened without the origin of their manifest"
# hc_ff <dest> <ERE of patch names left out>: that FFmpeg (HC_FF, with the OpenSSL and libxml2 of the build folder's
# toolchain) built with AddressSanitizer into <dest>/prefix; the tree of the build with every patch ("-") is kept in
# <dest>/src for the mutants, with the files that they edit as built in <dest>/pristine
hc_ff() {
  local D=$1 skip=$2 TC rc
  TC=${REGRESS_LE_BUILD:?set REGRESS_LE_BUILD to a LibreELEC build folder}/toolchain
  rg_ff_source "$D" "$skip" "httpcred $HC_FF"
  rc=$?
  if [ $rc = 2 ] && [ "$skip" = - ] && [ ! -x "$D/src/ffprobe" ]; then
    rg_rm "$D/built"
    rg_ff_source "$D" "$skip" "httpcred $HC_FF"
    rc=$?
  fi
  [ $rc = 2 ] && { echo "FF: $D already built from the same archive, patches and options"; return 0; }
  [ $rc = 0 ] || return 1
  # shellcheck disable=SC2086
  ( cd "$D/src" && PKG_CONFIG_PATH=$TC/lib/pkgconfig nice -n 19 ./configure --prefix="$D/prefix" --disable-doc \
      --disable-x86asm --enable-static --disable-shared --disable-autodetect $HC_FF \
      --extra-cflags="-fsanitize=address -I$TC/include" --extra-ldflags="-fsanitize=address -L$TC/lib -Wl,-rpath,$TC/lib" \
      > "$D/configure.log" 2>&1 < /dev/null &&
    nice -n 19 make -j"$RG_JOBS" > "$D/make.log" 2>&1 < /dev/null && make install > "$D/install.log" 2>&1 < /dev/null ) \
    || { tail -n 30 "$D/configure.log" "$D/make.log" 2> /dev/null; echo "FF: BUILD FAILED $D"; return 1; }
  if [ "$skip" = - ]; then
    rg_fresh "$D/pristine"
    for f in $HC_FILES; do cp "$D/src/$f" "$D/pristine/"; done
  else
    rg_rm "$D/src"
  fi
  : > "$D/built"
  echo "FF: built in $D"
}
# hc_mutant <name>: ffprobe of the tree with every patch, with the edit of mutants/httpcred-<name>.py, into
# $HC/mutant-<name> (the files that the mutants edit are put back as built before and after)
hc_mutant() {
  local S=$HC/after/src M=$HC/mutant-$1 spec=$HERE/mutants/httpcred-$1.py f p
  f=$($RG_PY -c 'import runpy, sys; print(runpy.run_path(sys.argv[1])["FILE"])' "$spec") || { echo "FF: no FILE in $spec"; return 1; }
  [ -x "$S/ffprobe" ] && [ -d "$HC/after/pristine" ] || { echo "FF: no tree of the build with the patches in $S"; return 1; }
  rg_fresh "$M"
  for p in $HC_FILES; do cp "$HC/after/pristine/${p##*/}" "$S/$p"; done
  rg_edit "$S/$f" "$spec" || { echo "FF: EDIT NOT APPLIED $spec"; return 1; }
  ( cd "$S" && nice -n 19 make -j"$RG_JOBS" ffprobe > "$M/make.log" 2>&1 < /dev/null ) \
    || { tail -n 20 "$M/make.log"; echo "FF: BUILD FAILED $M"; return 1; }
  cp "$S/ffprobe" "$M/ffprobe"
  for p in $HC_FILES; do cp "$HC/after/pristine/${p##*/}" "$S/$p"; done
  echo "FF: built in $M"
}
# hc_run <ffprobe> <run> [<requests.tsv of the run without the patches>]: tools/httpcred.py in a network namespace of
# its own, with the loopback up, into $HC/runs/<run>
hc_run() {
  # shellcheck disable=SC2086
  unshare -rn sh -c 'ip link set lo up && exec "$@"' sh $RG_PY "$HERE/tools/httpcred.py" "$1" \
    "$HC/after/prefix/bin/ffmpeg" "$HC/runs/$2" ${3:+"$3"}
}

stage_httpcred() {
  local L=$RG_W/logs b v m n what
  export ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=0}
  for b in after before; do
    if [ $b = before ]; then rg_log "$L/build-httpcred-$b.log" hc_ff "$HC/$b" '^ffmpeg-9994-'
    else rg_log "$L/build-httpcred-$b.log" hc_ff "$HC/$b" -; fi
    v=$(rg_pass "$L/build-httpcred-$b.log" '^FF: (built in|.*already built)' '^FF: (PATCH FAILED|BUILD FAILED|sha256|no )')
    rg_item "build-httpcred-$b" "$(rg_say "$v")" "$(rg_rest "$v")$(grep -a -m1 '^FFSRC' "$L/build-httpcred-$b.log" | sed 's/^FFSRC/;/')"
  done
  if [ -x "$HC/before/prefix/bin/ffprobe" ] && [ -x "$HC/after/prefix/bin/ffmpeg" ]; then
    rg_log "$L/httpcred-before.log" hc_run "$HC/before/prefix/bin/ffprobe" before
    v=$(rg_fails "$L/httpcred-before.log" "$HC_FAILS_WITHOUT" '^FAIL')
    rg_item httpcred.without-9994 "$(rg_say "$v")" "$(rg_rest "$v")"
  else rg_item httpcred.without-9994 FAILED "no FFmpeg built without ffmpeg-9994"; fi
  if [ -x "$HC/after/prefix/bin/ffprobe" ] && [ -f "$HC/runs/before/requests.tsv" ]; then
    rg_log "$L/httpcred.log" hc_run "$HC/after/prefix/bin/ffprobe" after "$HC/runs/before/requests.tsv"
    v=$(rg_pass "$L/httpcred.log" '^ALL PASSED$' '^FAIL')
    rg_item httpcred "$(rg_say "$v")" "ffmpeg-9994: $(grep -c '^ok:' "$L/httpcred.log") ok; $(rg_rest "$v")"
  else rg_item httpcred FAILED "no FFmpeg built with ffmpeg-9994, or no requests of the run without it"; fi
  while IFS=: read -r m n what; do
    [ -n "$m" ] || continue
    rg_log "$L/build-httpcred-mutant-$m.log" hc_mutant "$m"
    if [ -x "$HC/mutant-$m/ffprobe" ]; then
      rg_log "$L/httpcred-mutant-$m.log" hc_run "$HC/mutant-$m/ffprobe" "mutant-$m"
      v=$(rg_fails "$L/httpcred-mutant-$m.log" "$n" '^FAIL')
      rg_item "httpcred.mutant-$m" "$(rg_say "$v")" "$what: $(rg_rest "$v")"
    else
      rg_item "httpcred.mutant-$m" FAILED "the mutant does not build or its edit is no longer in the patch: $(grep -a -m1 -E '^FF: |EDIT NOT' "$L/build-httpcred-mutant-$m.log")"
    fi
    rg_rm "$HC/mutant-$m" "$HC/runs/mutant-$m"
  done < <(printf '%s\n' "$HC_MUTANTS")
  rg_rm "$HC/after/src" "$HC/after/pristine"
}

# A patch with a test in C of its own (tools/) and its mutants, each built in the tree of the build with every patch. What
# each of these stages gives to sp_stage: its folder (SP), what its FFmpeg is configured with (SP_FF), the source of the test
# (SP_TEST), what the test calls itself in its last line (SP_SAYS), how many checks it does (SP_CHECKS), the patch
# (SP_PATCH) and the mutants (SP_MUTANTS): name : failed checks (measured) : what it breaks
#
# ffmpeg-9963: a picture that stays
STILLPIC_FF="--disable-everything --disable-programs --enable-encoder=mpeg2video --enable-decoder=mpeg2video,h264
  --enable-parser=mpegvideo,h264 --enable-demuxer=mpegts --enable-bsf=extract_extradata --enable-protocol=file"
STILLPIC_MUTANTS="never:116:no picture given before the next one
at-once:30:a picture taken as whole as soon as its time comes
before:1136:a picture given before its time
any-clock:30:the clock of another programme
wrap:6:a clock that wraps
parser-keeps:104:the picture left in the parser
empty-packet:2:a packet without anything given to the player
not-said:12:a picture that was given to the parser whole, and not said
always:15:the option on where nobody asked for it"
# ffmpeg-9964: the language of the tracks of Matroska and MP4, with its region or its script
MKVLANG_FF="--disable-everything --disable-programs --enable-demuxer=matroska,mov --enable-muxer=matroska,webm"
MKVLANG_MUTANTS="not-read:38:the element not read, as before the patch
language-wins:8:Language kept where the tag says another language
always-the-code:3:the code of the tag where Language has the same language written otherwise
default-kept:2:English said of a language without a code
und-said:2:a tag that says no language exported
any-text:16:a text that is no tag taken for one
not-written:12:the element not written
stale-written:3:the tag written where the language was changed to another one
in-webm:2:the element written in WebM
und-written:2:Language not taken from the tag where only the tag is there
as-simpletag:12:the tag written among the tags of the track too
mp4-not-read:14:the box of MP4 not read, as before the patch
mp4-header-wins:3:the language of the media header kept where the tag says another one
mp4-always-the-code:1:the code of the tag where the media header has the same language written otherwise
mp4-bibliographic:2:a code of the bibliography, as those of Matroska are
mp4-und-said:2:a tag that says no language exported in MP4"
# ffmpeg-9965: a jump in a Matroska file without cues
MKVSEEK_FF="--disable-everything --disable-programs --enable-demuxer=matroska"
MKVSEEK_MUTANTS="not-used:22:the file read from the last key frame known on, as before the patch
no-crc:4:a cluster with a CRC-32 not known as one
short-sizes:8:only sizes of up to 4 bytes read
once-back:135:the key frame not looked for farther back
from-the-last:3:looked for from the key frame known, not from the one before it
same-cluster:2:a key frame in the first cluster read taken as it is
reads-on:14:read on after the time
any-after:176:any key frame after the time that is known taken for the first one
reads-again:2:the file read again after it was found
only-halves:10:looked for only by halves
no-halves:2:never by halves
no-start:8:nothing done where no key frame is known yet
no-resync:10:what is damaged taken for the end
with-cues:4:done in the files that have cues too
lost-as-found:138:what could not be read taken for what is not there, and looked for on and on"
# ffmpeg-9998-45 and -51: the heights of DTS:X
DTSX_FF="--disable-everything --disable-programs --enable-decoder=dca --enable-parser=dca --enable-demuxer=dts
  --enable-protocol=file"
DTSX_MUTANTS="fold-kept:12:the heights left in the bed too
pairs-swapped:12:the front heights given as the rear ones
bed-not-asked:10:the heights given to who asks for nothing
resolution:4:heights of fewer bits than the bed taken as if they had as many
not-kept:1:the speakers come and go with the extension
damaged-as-good:2:a damaged extension played as it is"
# ffmpeg-9998-52: the objects of TrueHD
TRUEHDOBJ_FF="--disable-everything --disable-programs --enable-decoder=truehd --enable-parser=mlp"
TRUEHDOBJ_MUTANTS="flag-of-objects:2:any bit of the decimal 80 taken for the one that says that there are objects, as in the first patch
still:21:the matrices start each access unit where the one before started
whole-first:22:what a matrix grows by is not cut to a whole number before it is scaled
shortened:8:the matrices of a shortened access unit go as fast as it is short
deltas-kept:20:a matrix that stops goes on
one-lsb:23:one bit of the LSBs that are apart, as in the other substreams
noise:23:the noise as loud as where the coefficients have four bits less
past-eight:20:the check of the ninth channel and those after it not as the one of the first ones
any-check:3:a check that does not agree counted as one that does
mixed:1:the channels taken after the matrices of the mix
substreams:10:every substream taken for a part of the objects
others-damaged:12:the objects given beside a damaged substream that they are made of
own-damaged:6:the objects given when their own substream is damaged
goes-on:7:the objects go on after an access unit that did not have them
counted-on:13:how many times they agreed kept after an access unit without them
past-24:1:a sample of more than 24 bits cut to them
metadata-damaged:3:damaged metadata given
always-metadata:1:what follows the substreams taken for metadata where the track does not say so
order:23:the objects in the order of the matrices
steps:22:the last bits of the channels with a larger step left in"
# ffmpeg-9999-06: a Matroska file that marks only its first picture as a key frame
MKVKEYS_MUTANTS="any-av1:132:any OBU of AV1 taken for a sequence header
any-h264:200:any picture of H.264
any-hevc:132:any picture of HEVC
any-mpeg2:132:any picture of MPEG-2
any-mpeg4:132:any picture of MPEG-4
any-sei:134:any message of H.264 taken for a recovery point
any-vc1:132:any picture of VC-1
any-vp8:132:any picture of VP8
counted-again:200:the first key frame counted each time it is read
cues-too:66:looked for too in a file with cues
first-message:156:only the first message looked at
found-forgotten:3:one that was found before the file marked others not known again where a seek goes back to it
four-bytes:156:each length taken as one of 4 bytes
marked-too:1:looked for too in a file that marks them
no-recovery-point:156:a recovery point of H.264 not taken for a place to start at
not-looked-at:200:the pictures not looked at, as before the patch
only-idr:156:only the IDR pictures of HEVC
sound-cues-enough:1:the cues of the sound taken for those of the picture
vp9-one-profile:132:profile 3 of VP9 read as the others"
# ffmpeg-9999-02 to 05 and 07: what is not played is not read
TRACKSAPART_FF="--disable-everything --disable-programs --enable-libxml2 --enable-demuxer=avi,srt,hls,dash,mpegts,mov,webvtt
  --enable-muxer=mpegts,mp4,mov --enable-parser=mpegvideo,mpegaudio --enable-encoder=mpeg2video,mp2
  --enable-decoder=mpeg2video,mp2,webvtt --enable-protocol=file"
TRACKSAPART_MUTANTS="avi-ahead:1:a stream that nobody wants ahead of the others
avi-loses-words:1:the subtitles of a GAB2 chunk left behind with the rest
avi-not-said:1:the option with the flags that it came from, and not 1
avi-reads-all:7:the chunks of a stream that nobody wants read, as before the patch
buffer-taken:1:the buffer of an application made larger, as before the patch
dash-from-the-start:3:a file that is wanted again read from its start, as before the patch
dash-seek-forgotten:1:a seek made without it forgotten
dash-where-it-was:2:what the others have read since not looked at
hls-as-before:3:nothing forgotten of the segment where the playlist was left, as before the patch
mov-any-gap:1:a gap between two fragments that were read taken for one between
mov-from-far-back:1:the other streams sought to the last known sample before the time, as before the patch
mov-passed-over:11:what is inserted at the current sample passed over, as before the patch
mov-seek-lost:1:the sample that a seek went to not kept when others are inserted before it"
# ffmpeg-9999-08: an MP4 whose first one or two pictures have lost their composition offset
MP4FIRST_FF="--disable-everything --disable-programs --enable-demuxer=mov"
MP4FIRST_MUTANTS="not-done:780:the offsets left as they are, as before the patch
exact-times:118:times that are rounded not known
past-the-group:2:looked at past the first group of pictures
longest:121:two places taken for one where some pictures last longer
any-place:1:a place farther than any decoder keeps a picture
second-place:4:the last of several free places taken
not-seen-is-none:1:no free place taken for known where too few are seen
always-before:360:both put before the others
one-before:62:the first one put where the second one goes
past-the-end:60:places that later pictures have taken for free
by-a-tick:23:a picture that is in its place moved by the rounding
not-the-edit:26:the time of the edit list not used
edit-not-shifted:36:the edit list compared without the shift of the decoding times"
# sp_ff: that FFmpeg in $SP/src, with its libraries in $SP/prefix (DASH: with the libxml2 of the toolchain)
sp_ff() {
  local rc inc="" lib="" tl=$REGRESS_LE_BUILD/toolchain
  case $SP_FF in *libxml2*) inc=" -I$tl/include" lib=" -L$tl/lib -Wl,-rpath,$tl/lib" ;; esac
  rg_ff_source "$SP" - "${SP##*/} $SP_FF"
  rc=$?
  if [ $rc = 2 ] && [ ! -d "$SP/src" ]; then
    rg_rm "$SP/built"
    rg_ff_source "$SP" - "${SP##*/} $SP_FF"
    rc=$?
  fi
  [ $rc = 2 ] && { echo "FF: $SP already built from the same archive, patches and options"; return 0; }
  [ $rc = 0 ] || return 1
  # shellcheck disable=SC2086
  ( cd "$SP/src" && PKG_CONFIG_PATH=$tl/lib/pkgconfig \
      nice -n 19 ./configure --prefix="$SP/prefix" --disable-doc --disable-x86asm --enable-static \
      --disable-shared --disable-autodetect $SP_FF --extra-cflags="-fsanitize=address,undefined$inc" \
      --extra-ldflags="-fsanitize=address,undefined$lib" > "$SP/configure.log" 2>&1 < /dev/null &&
    nice -n 19 make -j"$RG_JOBS" > "$SP/make.log" 2>&1 < /dev/null && make install > "$SP/install.log" 2>&1 < /dev/null ) \
    || { tail -n 30 "$SP/configure.log" "$SP/make.log" 2> /dev/null; echo "FF: BUILD FAILED $SP"; return 1; }
  : > "$SP/built"
  echo "FF: built in $SP"
}
# sp_test <binary>: the test with the libraries of $SP/prefix as they are now
sp_test() {
  local xml=() tl=$REGRESS_LE_BUILD/toolchain/lib
  case $SP_FF in *libxml2*) xml=(-L"$tl" "-Wl,-rpath,$tl" -lxml2) ;; esac
  gcc -std=c17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -I"$SP/prefix/include" \
    "$HERE/tools/$SP_TEST" -L"$SP/prefix/lib" -lavformat -lavcodec -lavutil "${xml[@]}" -lm -lpthread -o "$1"
}
# sp_mutant <name>: the test with the edit of mutants/<stage>-<name>.py; the file it edits is put back after it
sp_mutant() {
  local spec=$HERE/mutants/${SP##*/}-$1.py f rc
  f=$($RG_PY -c 'import runpy, sys; print(runpy.run_path(sys.argv[1])["FILE"])' "$spec") || { echo "FF: no FILE in $spec"; return 1; }
  cp "$SP/src/$f" "$SP/pristine.c" || return 1
  if rg_edit "$SP/src/$f" "$spec"; then
    ( cd "$SP/src" && nice -n 19 make -j"$RG_JOBS" install > "$SP/make-$1.log" 2>&1 < /dev/null ) &&
      sp_test "$SP/t-$1" || echo "FF: BUILD FAILED $1"
  else echo "FF: EDIT NOT APPLIED $spec"; fi
  cp "$SP/pristine.c" "$SP/src/$f"
  [ -x "$SP/t-$1" ]
}
sp_stage() {
  local L=$RG_W/logs s=${SP##*/} m n what v
  rg_log "$L/build-$s.log" sp_ff
  if ! rg_log "$L/build-$s-test.log" sp_test "$SP/t"; then
    rg_item "$s" FAILED "not built: $(grep -a -h -m1 -E 'FF: .*FAILED|error' "$L/build-$s.log" "$L/build-$s-test.log" | cut -c1-160)"
    return 1
  fi
  rg_log "$L/$s.log" "$SP/t"
  v=$(rg_pass "$L/$s.log" "^$SP_SAYS PASSED: $SP_CHECKS checks, 0 failed\$" '^FAIL')
  rg_item "$s" "$(rg_say "$v")" "$SP_PATCH: $(rg_rest "$v")"
  while IFS=: read -r m n what; do
    rg_log "$L/build-$s-mutant-$m.log" sp_mutant "$m"
    if [ -x "$SP/t-$m" ]; then
      rg_log "$L/$s-mutant-$m.log" "$SP/t-$m"
      v=$(rg_fails "$L/$s-mutant-$m.log" "$n" '^FAIL')
      grep -q "^$SP_SAYS FAILED: $SP_CHECKS checks" "$L/$s-mutant-$m.log" || v="FAILED it did not finish"
      rg_item "$s.mutant-$m" "$(rg_say "$v")" "$what: $(rg_rest "$v")"
    else
      rg_item "$s.mutant-$m" FAILED "the mutant does not build or its edit is no longer in the patch: $(grep -a -m1 -E '^FF: |EDIT NOT' "$L/build-$s-mutant-$m.log")"
    fi
  done < <(printf '%s\n' "$SP_MUTANTS")
  rg_rm "$SP"
}
stage_stillpic() {
  local SP=$RG_W/stillpic SP_FF=$STILLPIC_FF SP_TEST=still_pictures.c SP_SAYS=STILL-PICTURES SP_CHECKS=4262 \
    SP_PATCH=ffmpeg-9963 SP_MUTANTS=$STILLPIC_MUTANTS
  sp_stage
}
stage_mkvlang() {
  local SP=$RG_W/mkvlang SP_FF=$MKVLANG_FF SP_TEST=mkv_language.c SP_SAYS=MKV-LANGUAGE SP_CHECKS=184 \
    SP_PATCH=ffmpeg-9964 SP_MUTANTS=$MKVLANG_MUTANTS
  sp_stage
}
stage_mkvseek() {
  local SP=$RG_W/mkvseek SP_FF=$MKVSEEK_FF SP_TEST=mkv_seek.c SP_SAYS=MKV-SEEK SP_CHECKS=7254 \
    SP_PATCH=ffmpeg-9965 SP_MUTANTS=$MKVSEEK_MUTANTS
  sp_stage
}
# the streams, and two of them one after the other
dtsx_streams() {
  local D=$1 k b
  rg_fresh "$D"
  for k in "x 24" "x 20" "x 16" "plain 24" "badtable 24" "cut 24" "imax 24"; do
    b=${k#* } k=${k% *}
    $RG_PY "$HERE/tools/dtsx_make.py" "$D/$k$b.dts" "$D/$k$b.bed" "$D/$k$b.twelve" 1 "$k" "$b" || return 1
  done
  cat "$D/plain24.dts" "$D/x24.dts" > "$D/plain24-x24.dts" && cat "$D/x24.dts" "$D/plain24.dts" > "$D/x24-plain24.dts" &&
    echo "DTSX: $(ls "$D"/*.dts | wc -l) streams"
}
stage_dtsx() {
  local SP=$RG_W/dtsx SP_FF=$DTSX_FF SP_TEST=dtsx.c SP_SAYS=DTSX SP_CHECKS=60 \
    SP_PATCH=ffmpeg-9998-45+51 SP_MUTANTS=$DTSX_MUTANTS
  if ! rg_log "$RG_W/logs/dtsx-streams.log" dtsx_streams "$RG_W/dtsx-in"; then
    rg_item dtsx FAILED "no streams (logs/dtsx-streams.log)"
    return 1
  fi
  export DTSX_DIR=$RG_W/dtsx-in
  sp_stage
  rg_rm "$RG_W/dtsx-in"
}

stage_truehdobj() {
  local SP=$RG_W/truehdobj SP_FF=$TRUEHDOBJ_FF SP_TEST=truehd_objects.c SP_SAYS=TRUEHD-OBJECTS SP_CHECKS=130 \
    SP_PATCH=ffmpeg-9998-52 SP_MUTANTS=$TRUEHDOBJ_MUTANTS
  # (its streams are packed with the tables of the decoder)
  if ! rg_log "$RG_W/logs/build-truehdobj.log" sp_ff || ! rg_fresh "$RG_W/truehdobj-in" ||
    ! rg_log "$RG_W/logs/truehdobj-streams.log" $RG_PY "$HERE/tools/truehd_objects.py" \
      "$SP/src/libavcodec/mlpdec.c" "$RG_W/truehdobj-in"; then
    rg_item truehdobj FAILED "no streams (logs/build-truehdobj.log, logs/truehdobj-streams.log)"
    return 1
  fi
  if ! ATMOS=$(rg_input 020c9b9e67f80de105663af191740f8b60f550107c9f765b632f4cd5efb1c6ab); then
    rg_item truehdobj FAILED "no fate-suite/truehd/atmos.thd in the inputs"
    return 1
  fi
  export ATMOS TRUEHD_DIR=$RG_W/truehdobj-in
  sp_stage
  rg_rm "$RG_W/truehdobj-in"
}

stage_mkvkeys() {
  local SP=$RG_W/mkvkeys SP_FF=$MKVSEEK_FF SP_TEST=mkv_keys.c SP_SAYS=MKV-SEEK SP_CHECKS=5505 \
    SP_PATCH=ffmpeg-9999-06 SP_MUTANTS=$MKVKEYS_MUTANTS
  sp_stage
}
stage_mp4first() {
  local SP=$RG_W/mp4first SP_FF=$MP4FIRST_FF SP_TEST=mp4_first.c SP_SAYS=MP4-FIRST SP_CHECKS=726969 \
    SP_PATCH=ffmpeg-9999-08 SP_MUTANTS=$MP4FIRST_MUTANTS
  sp_stage
}
stage_tracksapart() {
  local SP=$RG_W/tracksapart SP_FF=$TRACKSAPART_FF SP_TEST=tracks_apart.c SP_SAYS=TRACKS-APART SP_CHECKS=178 \
    SP_PATCH="ffmpeg-9999-02 to 05 and 07" SP_MUTANTS=$TRACKSAPART_MUTANTS
  sp_stage
}

rg_main "inputs build fate hls playback mvcmkv slkeep vp9again httpcred stillpic mkvlang mkvseek dtsx truehdobj mkvkeys tracksapart mp4first" "$@"
