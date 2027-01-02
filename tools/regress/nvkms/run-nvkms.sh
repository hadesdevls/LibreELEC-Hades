#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# run-nvkms.sh: the host tests of Hades' patches to NVIDIA's open kernel modules (packages/graphics/
# nvidia-open-kernel-modules), against the source of the recipe at REGRESS_LE_REF (its archive checked against
# PKG_SHA256) with every patch of the recipe applied with -F0, as scripts/unpack applies them:
#   vrrrm   nvHadesVrrHeadForRm() (vrr_rm_test.c, nvkms-hades.h): whether NVKMS tells RM that a head can extend its
#           vblank. And the other way: on the same source with the patches before the one that adds that function
#           (found by its content, not by its number; the later ones may build on it), the test must not build.
#   frlkeep nvHadesFrlKeepDecide() and nvHadesFrlKeepWhyNot() (frl_keep_test.c, nvkms-hades.h): whether an HDMI head
#           that runs over FRL stays on FRL for a mode that TMDS would carry (NV_HDMI_FRL_KEEP). The other way as for
#           vrrrm: without the patch that adds nvHadesFrlKeepDecide(), found by its content, the test must not build.
#   contenttype nvHadesAviContent(), nvHadesContentTypeOf() and nvHadesContentTypeOverride() (content_type_test.c,
#           nvkms-hades.h): the content type of the AVI InfoFrame ("content type" of nvidia-drm), with the AVI
#           InfoFrames built by the timing code of the tree for the CTA modes of an LG C5, in the open modules and
#           in nvidia-legacy-open (its recipe and archive, the same way). The other way as for vrrrm: without the
#           patch that adds nvHadesAviContent(), found by its content, the test must not build.
#   stereocta nvHadesHalfLayoutVsif(), nvHadesEdidRead3D(), nvHadesEdidDeclares3D() and nvHadesStereoAviCtaVic()
#           (stereo_cta_vic_test.c, nvkms-hades.h): the CTA VIC in the AVI InfoFrame next to a client's half 3D
#           layout in a mode that NVKMS names by its HDMI_VIC, to a display whose EDID declares it, as Linux reads the
#           EDID (whatever its HDMI version); the vendor and AVI InfoFrames byte for byte, the latter built by the
#           timing code of the tree; on two real EDIDs (inputs-nvkms.tsv) and synthetic ones, in the open modules and
#           in nvidia-legacy-open (its recipe and archive, the same way). Each rule changed by a mutant
#           (stereo_mutants.py) must fail with its count of failed checks, in both; and the other way as for vrrrm.
#   colorformat nvHadesColorFormatToColorSpace() (nvkms-hades.h) and nv_drm_connector_translate_color_format() and
#           nv_drm_connector_check_dv_output() (taken from nvidia-drm-connector.c as they are, cf_extract) of
#           nvidia-legacy-open (color_format_test.c): NV_CONNECTOR_COLOR_FORMAT of driver 620 on driver 580, from the
#           property to the request of the mode set ("auto" leaves it as before, byte for byte), and Dolby Vision
#           only with "auto" or RGB. Each rule changed by a mutant (color_format_mutants.py) must fail with its count
#           of failed checks; and the other way as for vrrrm: without the patch that adds
#           nvHadesColorFormatToColorSpace(), found by its content, and those after it, the test must not build.
#   underscan nvHadesAviUnderscanned() (underscan_test.c, nvkms-hades.h): the scan information of the AVI InfoFrame,
#           underscanned with every Dolby Vision vendor InfoFrame (Standard, Low-Latency, HDMI 1.4b) and, with
#           nvidia-modeset.hades_avi_underscan, with every picture; NVKMS's own otherwise; every other byte as NVKMS
#           makes it, built by the timing code of the tree for two CTA modes of an LG C5. The call in
#           SendVideoInfoFrame() and the parameter, off by default, read in the source (us_call). In the open modules
#           and in nvidia-legacy-open, the same way; and the other way: without the patch that adds
#           nvHadesAviUnderscanned(), found by its content, and those after it, the test must not build and the call
#           must not be found.
#   mode48hz nvHadesIs48HzOf() (mode48_test.c, nvkms-hades-48hz.h): the 48 Hz modes made of a mode of the EDID that NVKMS
#           takes over a digital link, and every near miss that it goes on refusing; its place in the validation of a
#           mode, read in nvkms-modepool.c (m48_call). In the open modules and in nvidia-legacy-open, the same way. Each
#           rule changed by a mutant (mode48_mutants.py) must fail with its count of failed checks; and the other way:
#           without the patch that adds nvHadesIs48HzOf(), found by its content, and those after it, the test must not
#           build and its place must not be found.
#   cscmatrix the RGB to limited range YCbCr matrices of the output (nvkms-evo3.c), as the hardware holds them (S5.14),
#           set against the exact ones of BT.2020, BT.709 and BT.601 over the RGB cube (linux/csc_matrix.py): a grey
#           neutral at every level, black, white and grey on their codes, the worst colour within a bound. In the open
#           modules and in nvidia-legacy-open. And the other way: each coefficient as NVIDIA has it, caught by a rule.
#   outputlink NV_OUTPUT_LINK of nvidia-drm, how NVKMS drives a display now, with the colorimetry, the range and the signal
#           (output_link.py, output_link_test.c): GetHadesOutputLink() of the tree run on heads of SDR, HDR10, HLG, HDR10+
#           and Dolby Vision, over TMDS, FRL and DisplayPort; and when nvidia-drm asks for it. In the open modules and in
#           nvidia-legacy-open. And the other way: 15 variants of the code, each caught by a check.
#   probewait nvidia.ko waits for the probes of its own GPUs, not of every driver of the system (probe_wait_src.py: nv-pci.c
#           and nv.c). Each rule the other way, the source as NVIDIA has it among them, caught.
#   audioeld  another list of a display's sound given to RM without a mode set (audio_eld.py, audio_eld_test.c):
#           nvHdmiDpUpdateAudioEld() of the tree, on a head whose display gives another EDID. Each mutant of
#           audio_eld.py must fail. In the open modules and in nvidia-legacy-open.
#   vendorend the end of Dolby Vision and of 3D said to the display (vendor_end.py, vendor_end_test.c): the InfoFrames that
#           nvkms-hdmi.c of the tree, whole, puts in the slots of the head as it goes from one signal to another (Dolby
#           Vision, half 3D and frame packing to SDR, HDR10, HDR10+, a 4K mode with an HDMI_VIC, ALLM and back), read by a
#           display that does not take a silence for an end; with the slots apart, and with one for the HDR InfoFrame and
#           the vendor one. In the open modules and in nvidia-legacy-open. And the other way: 13 variants of the code, the
#           silence of before among them, each caught by a check.
#   vadriver nvidia-vaapi-driver, the VA-API of NVIDIA (packages/multimedia/nvidia-vaapi-driver, its recipe and its archive,
#           the same way), run whole over a card made here that knows which picture each of its surfaces holds
#           (va_driver.py, va_driver_test.c, va_driver_direct.c): a picture that did not reach its surface is told and
#           never passed for the one that was there, for each way it can fail; the grain of AV1 on the first pictures;
#           the surfaces that a small card starts with, how they grow, and that no reference is lost nor written over.
#           With the address and undefined behaviour sanitizers. And the other way: each rule changed, caught; and
#           the driver without the patches, which passes an old picture for the one to show.
#   dpconverter Dolby Vision through an active DisplayPort to HDMI converter (dp_converter.py): the two InfoFrame SDPs that
#           NVKMS sends, byte for byte against the header that i915 and amdgpu go by (drm_dvbridge_pcon.h, made from the
#           patches of the kernel as run-linux.sh makes it) and against those of an HDMI head, their slots, and the end
#           said to the display (dp_converter_test.c, with nvkms-hdmi.c whole); what a mode set or a flip with it is
#           refused for; what is read of the DPCD (dp_converter_dpcd_test.cpp); the verdict and the identity that
#           nvidia-drm gives, and why it refuses a commit (dp_converter_drm_test.c); and where each is called. And the
#           other way: 69 variants of the code, each caught by a check. In the open modules alone.
# usage: run-nvkms.sh all | verdict [<log>] | <stage>...       (settings: lib/regress.sh)
# Needs REGRESS_SOURCES (nvidia-open-kernel-modules/nvidia-open-kernel-modules-<version>.tar.gz, and for contenttype,
# underscan, cscmatrix, outputlink, audioeld and vendorend nvidia-legacy-open/nvidia-legacy-open-<version>.tar.gz; colorformat only the latter;
# vadriver only nvidia-vaapi-driver/nvidia-vaapi-driver-<version>.tar.gz), and for stereocta REGRESS_INPUTS, and for vadriver
# REGRESS_LE_BUILD (the headers of VA-API, NVDEC, EGL and libdrm). Writes only under
# $REGRESS_WORK/nvkms.
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../lib/regress.sh"
rg_init nvkms
P=packages/graphics/nvidia-open-kernel-modules
# (the package of P, as its sources are named; contenttype sets both for nvidia-legacy-open)
PKG=nvidia-open-kernel-modules
NV=$RG_W/nv
nv_cache=
if [ "${REGRESS_NV_TREE:-0}" = 1 ] && [ "${1:-}" = all ]; then
  nv_cache=$(mktemp -d "$RG_W/tmp/nv.XXXXXXXX") || rg_fail "NVIDIA tree cache"
fi

# Finish listing before testing. A process substitution loses the exit status
# of the producer and can turn a truncated list into a passing result.
nv_list() {
  local tool=$1 dest=$2 minimum=$3 fields=$4
  $RG_PY "$tool" list > "$dest" && awk -v n="$minimum" -v f="$fields" '
    NF != f || $1 !~ /^[A-Za-z0-9_-]+$/ || $2 !~ /^[1-9][0-9]*$/ || seen[$1]++ {exit 1}
    f == 3 && $3 != "nvkms-hades.h" && $3 != "color-format-drm.h" {exit 1}
    END {if (NR < n) exit 1}
  ' "$dest"
}
nv_rejection() {
  local log=$1 expected=$2 pattern=$3
  if [ "$(rg_exit "$log")" != 1 ] || [ "$(rg_san "$log")" != 0 ]; then
    echo "FAILED expected a failed check, exit $(rg_exit "$log")"
  else
    rg_fails "$log" "$expected" "$pattern"
  fi
}

# nvtree <dest> <ERE of patch names left out, or ^$> [stop]: <dest>, the source of the recipe with its patches but
# those whose names match; with "stop", none after the first that is left out either (a later patch may change the
# same lines); an "NVTREE" line says what was applied and left out
nvtree() {
  local D=$1 skip=$2 stop=${3:-} ver sha tb T p n=0 out="" cut=""
  ver=$(rg_pkgvar $P PKG_VERSION); sha=$(rg_pkgvar $P PKG_SHA256)
  [ -n "$ver" ] && [ -n "$sha" ] || { echo "NV: no version or hash of $P at $REGRESS_LE_REF"; return 1; }
  tb=$(rg_source $PKG "$PKG-$ver.tar.gz") ||
    { echo "NV: no $PKG-$ver.tar.gz in REGRESS_SOURCES"; return 1; }
  [ "$(sha256sum < "$tb" | cut -c1-64)" = "$sha" ] || { echo "NV: sha256 of $tb is not PKG_SHA256 $sha"; return 1; }
  local key=
  # Cache only the complete tree, within this invocation. Each negative
  # control still unpacks the original and applies its own patch prefix.
  if [ -n "$nv_cache" ] && [ "$skip" = '^$' ] && [ -z "$stop" ]; then
    key=$nv_cache/$PKG-$sha
    if [ -f "$key.sha256" ]; then
      ( cd "$key.tree" && sha256sum --status -c "$key.sha256" ) || return 1
      rg_rm "$D"
      ln -sT "$key.tree" "$D" && cat "$key.log"
      return
    fi
  fi
  T=$D.le
  rg_le_tree "$T" $P/patches || { echo "NV: the patches of $REGRESS_LE_REF"; return 1; }
  rg_fresh "$D"
  tar -xzf "$tb" --strip-components=1 -C "$D" || { echo "NV: unpack $tb"; return 1; }
  local -a patches=("$T/$P/patches/"*.patch)
  [ -f "${patches[0]}" ] || return 1
  for p in "${patches[@]}"; do
    if [ -n "$cut" ]; then cut="$cut $(basename "$p")"; continue; fi
    if basename "$p" | grep -E -q -- "$skip"; then out="$out $(basename "$p")"; [ -z "$stop" ] || cut=" after it:"; continue; fi
    patch -d "$D" -p1 -F0 -s --no-backup-if-mismatch < "$p" || { echo "NV: PATCH FAILED $(basename "$p")"; return 1; }
    n=$((n + 1))
  done
  rg_rm "$T"
  local detail="NVTREE $PKG $ver, $n patches of $REGRESS_LE_REF applied with -F0; left out:${out:- none}${cut}"
  if [ -n "$key" ]; then
    # Readers never patch this tree. The edits and objects are in each
    # control's own folder. Removing the stage link leaves the tree intact.
    mv -T "$D" "$key.tree" && ln -sT "$key.tree" "$D" &&
      echo "$detail" > "$key.log" &&
      ( cd "$key.tree" && find . -type f -print0 | sort -z | xargs -0 sha256sum -- && sha256sum "$key.log" ) \
        > "$key.part" && mv "$key.part" "$key.sha256" || return 1
  fi
  echo "$detail"
}
# build_rm <tree> <binary> [<test source>]: vrr_rm_test.c (or another test of nvkms-hades.h) against a tree, as its
# head says
build_rm() {
  gcc -std=gnu11 -Wall -Wextra -Werror -Wno-unused-function -I "$1/src/nvidia-modeset/include" \
    -I "$1/src/common/sdk/nvidia/inc" -I "$1/src/common/inc" -I "$1/kernel-open/common/inc" \
    -I "$1/src/nvidia-modeset/interface" -o "$2" \
    "$HERE/${3:-vrr_rm_test.c}"
}

stage_vrrrm() {
  local L v the
  L=$RG_W/logs/tree.log
  if ! rg_log "$L" nvtree "$NV/all" '^$'; then
    rg_item vrr_rm FAILED "no source with the patches: $(rg_last "$L")"
    rg_item vrr_rm.without FAILED "no source with the patches"
    return 1
  fi
  echo "$(grep -a '^NVTREE' "$L")"
  L=$RG_W/logs/vrr_rm.log
  if rg_log "$RG_W/logs/vrr_rm.build.log" build_rm "$NV/all" "$RG_W/vrr_rm"; then
    rg_log "$L" "$RG_W/vrr_rm"
    v=$(rg_pass "$L" '^PASSED$')
    rg_item vrr_rm "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -m1 -E '^[0-9]+ checks' "$L")"
  else
    rg_item vrr_rm FAILED "not built: $(grep -a -m1 'error' "$RG_W/logs/vrr_rm.build.log" | cut -c1-180)"
  fi
  # the other way: the patch that adds nvHadesVrrHeadForRm(), found by its content, left out
  rg_le_tree "$RG_W/le-list" $P/patches
  the=$(grep -l -F 'nvHadesVrrHeadForRm' "$RG_W/le-list/$P/patches"/*.patch | head -n 1)
  rg_rm "$RG_W/le-list"
  if [ -z "$the" ]; then rg_item vrr_rm.without FAILED "no patch of $P adds nvHadesVrrHeadForRm()"; return 1; fi
  the=$(basename "$the")
  L=$RG_W/logs/tree-without.log
  if ! rg_log "$L" nvtree "$NV/without" "^$(printf '%s' "$the" | sed 's/[.]/[.]/g')\$" stop; then
    rg_item vrr_rm.without FAILED "no source without $the: $(rg_last "$L")"; return 1
  fi
  if build_rm "$NV/without" "$RG_W/vrr_rm-without" > "$RG_W/logs/vrr_rm-without.build.log" 2>&1; then
    rg_item vrr_rm.without FAILED "it builds without $the"
  elif grep -a -q 'nvHadesVrrHeadForRm' "$RG_W/logs/vrr_rm-without.build.log"; then
    rg_item vrr_rm.without PASSED "it does not build without $the, as it must: $(grep -a -m1 'error' "$RG_W/logs/vrr_rm-without.build.log" | sed 's/.*error: //' | cut -c1-120)"
  else
    rg_item vrr_rm.without FAILED "it does not build without $the, for another reason: $(grep -a -m1 'error' "$RG_W/logs/vrr_rm-without.build.log" | cut -c1-160)"
  fi
  rg_rm "$NV/all" "$NV/without"
}

stage_frlkeep() {
  local L v the
  L=$RG_W/logs/tree-frlkeep.log
  if ! rg_log "$L" nvtree "$NV/all-frlkeep" '^$'; then
    rg_item frl_keep FAILED "no source with the patches: $(rg_last "$L")"
    rg_item frl_keep.without FAILED "no source with the patches"
    return 1
  fi
  echo "$(grep -a '^NVTREE' "$L")"
  L=$RG_W/logs/frl_keep.log
  if rg_log "$RG_W/logs/frl_keep.build.log" build_rm "$NV/all-frlkeep" "$RG_W/frl_keep" frl_keep_test.c; then
    rg_log "$L" "$RG_W/frl_keep"
    v=$(rg_pass "$L" '^PASSED$')
    rg_item frl_keep "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -m1 -E '^[0-9]+ checks' "$L")"
  else
    rg_item frl_keep FAILED "not built: $(grep -a -m1 'error' "$RG_W/logs/frl_keep.build.log" | cut -c1-180)"
  fi
  # the other way: the patch that adds nvHadesFrlKeepDecide(), found by its content, left out
  rg_le_tree "$RG_W/le-list" $P/patches
  the=$(grep -l -F 'nvHadesFrlKeepDecide' "$RG_W/le-list/$P/patches"/*.patch | head -n 1)
  rg_rm "$RG_W/le-list"
  if [ -z "$the" ]; then rg_item frl_keep.without FAILED "no patch of $P adds nvHadesFrlKeepDecide()"; return 1; fi
  the=$(basename "$the")
  L=$RG_W/logs/tree-frlkeep-without.log
  if ! rg_log "$L" nvtree "$NV/without-frlkeep" "^$(printf '%s' "$the" | sed 's/[.]/[.]/g')\$" stop; then
    rg_item frl_keep.without FAILED "no source without $the: $(rg_last "$L")"; return 1
  fi
  if build_rm "$NV/without-frlkeep" "$RG_W/frl_keep-without" frl_keep_test.c \
    > "$RG_W/logs/frl_keep-without.build.log" 2>&1; then
    rg_item frl_keep.without FAILED "it builds without $the"
  elif grep -a -q 'nvHadesFrlKeep' "$RG_W/logs/frl_keep-without.build.log"; then
    rg_item frl_keep.without PASSED "it does not build without $the, as it must: $(grep -a -m1 'error' "$RG_W/logs/frl_keep-without.build.log" | sed 's/.*error: //' | cut -c1-120)"
  else
    rg_item frl_keep.without FAILED "it does not build without $the, for another reason: $(grep -a -m1 'error' "$RG_W/logs/frl_keep-without.build.log" | cut -c1-160)"
  fi
  rg_rm "$NV/all-frlkeep" "$NV/without-frlkeep"
}

# build_ct <tree> <binary> [<test>]: content_type_test.c (or <test>) with the timing code of the tree
# (src/common/modeset/timing, NVIDIA's code as it is: compiled without -Werror, the test with it)
build_ct() {
  local T=$1 O=$2.obj f
  rg_fresh "$O"
  for f in "$T"/src/common/modeset/timing/*.c; do
    gcc -std=gnu11 -c -w -I "$T/src/common/inc" -I "$T/src/common/modeset/timing" -I "$T/src/common/sdk/nvidia/inc" \
      -I "$T/src/common/shared/inc" "$f" -o "$O/$(basename "$f" .c).o" || return 1
  done
  gcc -std=gnu11 -Wall -Wextra -Werror -Wno-unused-function -I "$T/src/nvidia-modeset/include" \
    -I "$T/src/common/sdk/nvidia/inc" -I "$T/src/common/inc" -I "$T/src/common/modeset/timing" \
    -I "$T/kernel-open/common/inc" -I "$T/src/nvidia-modeset/interface" -I "$T/src/common/unix/common/inc" \
    -o "$2" "$HERE/${3:-content_type_test.c}" "$O"/*.o
}
# ct_one <package folder> <package> <item>: content_type_test.c on the source of that recipe with its patches, and
# without the patch that adds nvHadesAviContent()
ct_one() {
  local P=$1 PKG=$2 it=$3 L v the
  L=$RG_W/logs/tree-$it.log
  if ! rg_log "$L" nvtree "$NV/all-$it" '^$'; then
    rg_item $it FAILED "no source with the patches: $(rg_last "$L")"
    rg_item $it.without FAILED "no source with the patches"
    return 1
  fi
  echo "$(grep -a '^NVTREE' "$L")"
  L=$RG_W/logs/$it.log
  if rg_log "$RG_W/logs/$it.build.log" build_ct "$NV/all-$it" "$RG_W/$it"; then
    rg_log "$L" "$RG_W/$it"
    v=$(rg_pass "$L" '^PASSED$')
    rg_item $it "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -m1 -E '^[0-9]+ checks' "$L")"
  else
    rg_item $it FAILED "not built: $(grep -a -m1 'error' "$RG_W/logs/$it.build.log" | cut -c1-180)"
  fi
  # the other way: the patch that adds nvHadesAviContent(), found by its content, left out
  rg_le_tree "$RG_W/le-list" $P/patches
  the=$(grep -l -F 'nvHadesAviContent' "$RG_W/le-list/$P/patches"/*.patch | head -n 1)
  rg_rm "$RG_W/le-list"
  if [ -z "$the" ]; then rg_item $it.without FAILED "no patch of $P adds nvHadesAviContent()"; return 1; fi
  the=$(basename "$the")
  L=$RG_W/logs/tree-$it-without.log
  if ! rg_log "$L" nvtree "$NV/without-$it" "^$(printf '%s' "$the" | sed 's/[.]/[.]/g')\$" stop; then
    rg_item $it.without FAILED "no source without $the: $(rg_last "$L")"; return 1
  fi
  if build_ct "$NV/without-$it" "$RG_W/$it-without" > "$RG_W/logs/$it-without.build.log" 2>&1; then
    rg_item $it.without FAILED "it builds without $the"
  elif grep -a -q 'nvHadesAviContent\|NV_HADES_CONTENT_TYPE' "$RG_W/logs/$it-without.build.log"; then
    rg_item $it.without PASSED "it does not build without $the, as it must: $(grep -a -m1 'error' "$RG_W/logs/$it-without.build.log" | sed 's/.*error: //' | cut -c1-120)"
  else
    rg_item $it.without FAILED "it does not build without $the, for another reason: $(grep -a -m1 'error' "$RG_W/logs/$it-without.build.log" | cut -c1-160)"
  fi
  rg_rm "$NV/all-$it" "$NV/without-$it" "$RG_W/$it.obj" "$RG_W/$it-without.obj"
}

stage_contenttype() {
  ct_one packages/graphics/nvidia-open-kernel-modules nvidia-open-kernel-modules content_type
  ct_one packages/graphics/nvidia-legacy-open nvidia-legacy-open content_type.legacy
}

# us_call <tree> <ERE of the Dolby Vision test of the head>: "CALL ok" where, in SendVideoInfoFrame() of
# nvkms-hdmi.c, or in the ConstructVideoInfoFrame() that it calls before it sends anything, the scan information is set to underscanned from nvHadesAviUnderscanned() of that test and of
# nvkms_hades_avi_underscan(), before NVKMS builds the AVI InfoFrame; and nvidia-modeset-linux.c has the parameter
# hades_avi_underscan, false by default, and that function returns it. Else "CALL no: " and what is missing.
us_call() {
  python3 -I - "$1" "$2" << 'EOF'
import re, sys
tree, dv = sys.argv[1], sys.argv[2]
def read(path):
    try:
        return open(path, encoding='utf-8', errors='replace').read()
    except OSError:
        return ''
# the function, from its definition to the brace that closes it at the start of a line, with its blanks made one
hdmi = read(tree + '/src/nvidia-modeset/src/nvkms-hdmi.c')
def func(kind, name):
    m = re.search(r'^static ' + kind + ' ' + name + r'\([^;{]*\)\s*\{.*?^\}', hdmi, re.S | re.M)
    return ' '.join(m.group(0).split()) if m else ''
send = func('void', 'SendVideoInfoFrame')
# (nvidia-open-kernel-modules-9098: the InfoFrame is built apart, for a head and for a converter)
apart = func('NvBool', 'ConstructVideoInfoFrame')
calls = send.find('if (!ConstructVideoInfoFrame(pDispEvo, head, ')
body = apart if send and apart and 0 <= calls < send.find('->SendHdmiInfoFrame(') else send
lin = ' '.join(read(tree + '/kernel-open/nvidia-modeset/nvidia-modeset-linux.c').split())
build = body.find('NvTiming_ConstructVideoInfoframe(')
call = re.search(r'if \(nvHadesAviUnderscanned\( ?' + dv + r' ?, ?nvkms_hades_avi_underscan\(\) ?\)\) ?\{ ?'
                 r'videoCtrl\.scan_info = NV_HADES_AVI_S1S0_UNDERSCANNED; ?\}', body)
miss = []
if not body:
    miss.append('no SendVideoInfoFrame()')
elif not call:
    miss.append('no scan information from nvHadesAviUnderscanned() in SendVideoInfoFrame()')
elif build < 0 or call.start() > build:
    miss.append('the scan information is not set before NvTiming_ConstructVideoInfoframe()')
if 'static bool hades_avi_underscan = false; module_param_named(hades_avi_underscan, hades_avi_underscan, bool, 0644);' not in lin:
    miss.append('no parameter hades_avi_underscan, false by default')
if 'NvBool nvkms_hades_avi_underscan(void) { return hades_avi_underscan; }' not in lin:
    miss.append('no nvkms_hades_avi_underscan() that returns it')
print('CALL ok' if not miss else 'CALL no: ' + '; '.join(miss))
EOF
}

# us_one <package folder> <package> <item> <ERE of the Dolby Vision test of the head>: underscan_test.c on the source
# of that recipe with its patches, the call (us_call), and both without the patch that adds nvHadesAviUnderscanned()
# and those after it
us_one() {
  local P=$1 PKG=$2 it=$3 dv=$4 L v the c
  L=$RG_W/logs/tree-$it.log
  if ! rg_log "$L" nvtree "$NV/all-$it" '^$'; then
    rg_item $it FAILED "no source with the patches: $(rg_last "$L")"
    rg_item $it.call FAILED "no source with the patches"
    rg_item $it.without FAILED "no source with the patches"
    return 1
  fi
  echo "$(grep -a '^NVTREE' "$L")"
  L=$RG_W/logs/$it.log
  if rg_log "$RG_W/logs/$it.build.log" build_ct "$NV/all-$it" "$RG_W/$it" underscan_test.c; then
    rg_log "$L" "$RG_W/$it"
    v=$(rg_pass "$L" '^PASSED$')
    rg_item $it "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -m1 -E '^[0-9]+ checks' "$L")"
  else
    rg_item $it FAILED "not built: $(grep -a -m1 'error' "$RG_W/logs/$it.build.log" | cut -c1-180)"
  fi
  c=$(us_call "$NV/all-$it" "$dv")
  if [ "$c" = "CALL ok" ]; then
    rg_item $it.call PASSED "SendVideoInfoFrame() asks nvHadesAviUnderscanned() before it builds the AVI InfoFrame; hades_avi_underscan off by default"
  else
    rg_item $it.call FAILED "$c"
  fi
  # the other way: the patch that adds nvHadesAviUnderscanned(), found by its content, left out, and those after it
  rg_le_tree "$RG_W/le-list" $P/patches
  the=$(grep -l -F 'nvHadesAviUnderscanned' "$RG_W/le-list/$P/patches"/*.patch | head -n 1)
  rg_rm "$RG_W/le-list"
  if [ -z "$the" ]; then rg_item $it.without FAILED "no patch of $P adds nvHadesAviUnderscanned()"; return 1; fi
  the=$(basename "$the")
  L=$RG_W/logs/tree-$it-without.log
  if ! rg_log "$L" nvtree "$NV/without-$it" "^$(printf '%s' "$the" | sed 's/[.]/[.]/g')\$" stop; then
    rg_item $it.without FAILED "no source without $the: $(rg_last "$L")"; return 1
  fi
  echo "$(grep -a '^NVTREE' "$L")"
  c=$(us_call "$NV/without-$it" "$dv")
  if build_ct "$NV/without-$it" "$RG_W/$it-without" underscan_test.c > "$RG_W/logs/$it-without.build.log" 2>&1; then
    rg_item $it.without FAILED "it builds without $the"
  elif [ "$c" = "CALL ok" ]; then
    rg_item $it.without FAILED "the call is there without $the"
  elif grep -a -q 'nvHadesAviUnderscanned\|NV_HADES_AVI_S1S0_UNDERSCANNED' "$RG_W/logs/$it-without.build.log"; then
    rg_item $it.without PASSED "it does not build without $the, as it must: $(grep -a -m1 'error' "$RG_W/logs/$it-without.build.log" | sed 's/.*error: //' | cut -c1-120); and the call is not found (${c#CALL no: })"
  else
    rg_item $it.without FAILED "it does not build without $the, for another reason: $(grep -a -m1 'error' "$RG_W/logs/$it-without.build.log" | cut -c1-160)"
  fi
  rg_rm "$NV/all-$it" "$NV/without-$it" "$RG_W/$it.obj" "$RG_W/$it-without.obj"
}

stage_underscan() {
  us_one packages/graphics/nvidia-open-kernel-modules nvidia-open-kernel-modules underscan \
    'nvHadesIsDolbyVisionVsif\( ?pDispEvo->headState\[head\]\.hdmiVsifMetadata\.payload, ?pDispEvo->headState\[head\]\.hdmiVsifMetadata\.payloadSize\)'
  us_one packages/graphics/nvidia-legacy-open nvidia-legacy-open underscan.legacy \
    'nvHadesVsifIsDolbyVision\( ?&pInfoFrameState->hdmiVsifMetadata\)'
}

# build_st <tree> <timing objects> <binary> [<folder of a mutated nvkms-hades.h>]: stereo_cta_vic_test.c with the
# timing code of the tree compiled once into <timing objects> as NVKMS compiles it (-DNVT_USE_NVKMS, which 580 needs
# for the order of the HDMI_VIC timings: prioritizeEdidHDMIExtTiming()), the header of the mutant first where one is
# given
build_st() {
  local T=$1 O=$2 f
  if [ ! -f "$O/.done" ]; then
    rg_fresh "$O"
    for f in "$T"/src/common/modeset/timing/*.c; do
      # (the include folders of src/nvidia-modeset/Makefile that the timing code reaches)
      gcc -std=gnu11 -c -w -DNVT_USE_NVKMS -I "$T/src/common/inc" -I "$T/src/common/modeset/timing" \
        -I "$T/src/common/sdk/nvidia/inc" -I "$T/src/common/sdk/nvidia/inc/hw" -I "$T/src/common/shared/inc" \
        -I "$T/src/common/unix/common/utils/interface" -I "$T/src/common/unix/common/inc" -I "$T/src/common/modeset" \
        -I "$T/src/nvidia-modeset/os-interface/include" -I "$T/src/nvidia-modeset/kapi/interface" \
        -I "$T/src/nvidia/arch/nvalloc/unix/include" -I "$T/src/nvidia-modeset/interface" \
        -I "$T/src/nvidia-modeset/include" "$f" -o "$O/$(basename "$f" .c).o" || return 1
    done
    touch "$O/.done"
  fi
  gcc -std=gnu11 -Wall -Wextra -Werror -Wno-unused-function ${4:+-I "$4"} -I "$T/src/nvidia-modeset/include" \
    -I "$T/src/common/sdk/nvidia/inc" -I "$T/src/common/inc" -I "$T/src/common/modeset/timing" \
    -I "$T/kernel-open/common/inc" -I "$T/src/nvidia-modeset/interface" -I "$T/src/common/unix/common/inc" \
    -o "$3" "$HERE/stereo_cta_vic_test.c" "$O"/*.o
}

# st_one <package folder> <package> <item>: stereo_cta_vic_test.c on the source of that recipe with its patches, its
# mutants, and the test without the patch that adds nvHadesStereoAviCtaVic()
st_one() {
  local P=$1 PKG=$2 it=$3 L v the IN=$RG_W/in-stereo O=$RG_W/st-obj-$3 M=$RG_W/mut-$3 name want
  L=$RG_W/logs/tree-$it.log
  if ! rg_log "$L" nvtree "$NV/all-$it" '^$'; then
    rg_item $it FAILED "no source with the patches: $(rg_last "$L")"
    rg_item $it.without FAILED "no source with the patches"
    rg_item $it.mutants FAILED "no source with the patches"
    return 1
  fi
  echo "$(grep -a '^NVTREE' "$L")"
  if ! rg_inputs "$HERE/inputs-nvkms.tsv" "$IN"; then
    rg_item $it FAILED "the inputs of inputs-nvkms.tsv"
  elif rg_log "$RG_W/logs/$it.build.log" build_st "$NV/all-$it" "$O" "$RG_W/$it"; then
    L=$RG_W/logs/$it.log
    rg_log "$L" "$RG_W/$it" "$IN"
    v=$(rg_pass "$L" '^PASSED$')
    rg_item $it "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -m1 -E '^[0-9]+ checks' "$L")"
    # the other way: each rule of the patch changed in a copy of nvkms-hades.h, with its count of failed checks
    rg_fresh "$M"
    local good=0 bad=0 detail=""
    nv_list "$HERE/stereo_mutants.py" "$M/list" 15 2 || rg_fail "incomplete $it mutant list"
    while read -r name want; do
      mkdir -p "$M/$name"
      cp "$NV/all-$it/src/nvidia-modeset/include/nvkms-hades.h" "$M/$name/"
      if ! $RG_PY "$HERE/stereo_mutants.py" "$name" "$M/$name/e.py" ||
         ! rg_edit "$M/$name/nvkms-hades.h" "$M/$name/e.py" > "$M/$name/edit.log" 2>&1; then
        bad=$((bad + 1)); detail="$detail $name: the mutant no longer applies;"; continue
      fi
      if ! build_st "$NV/all-$it" "$O" "$M/$name/t" "$M/$name" > "$M/$name/build.log" 2>&1; then
        bad=$((bad + 1)); detail="$detail $name: not built ($(grep -a -m1 'error' "$M/$name/build.log" | cut -c1-100));"
        continue
      fi
      rg_log "$M/$name/run.log" "$M/$name/t" "$IN"
      v=$(nv_rejection "$M/$name/run.log" "$want" "^FAIL")
      echo "mutant $it $name: $v"
      if [ "$(rg_say "$v")" = PASSED ]; then good=$((good + 1)); else bad=$((bad + 1)); detail="$detail $name: $(rg_rest "$v");"; fi
    done < "$M/list"
    if [ $bad = 0 ] && [ $good -gt 0 ]; then
      rg_item $it.mutants PASSED "all $good mutants of the rules caught, each with its count of failed checks"
    else
      rg_item $it.mutants FAILED "$bad of $((good + bad)) mutants not as they must be:$detail"
    fi
  else
    rg_item $it FAILED "not built: $(grep -a -m1 'error' "$RG_W/logs/$it.build.log" | cut -c1-180)"
    rg_item $it.mutants FAILED "the test was not built"
  fi
  # the other way: the patch that adds nvHadesStereoAviCtaVic(), found by its content, left out
  rg_le_tree "$RG_W/le-list" $P/patches
  the=$(grep -l -F 'nvHadesStereoAviCtaVic' "$RG_W/le-list/$P/patches"/*.patch | head -n 1)
  rg_rm "$RG_W/le-list"
  if [ -z "$the" ]; then rg_item $it.without FAILED "no patch of $P adds nvHadesStereoAviCtaVic()"; return 1; fi
  the=$(basename "$the")
  L=$RG_W/logs/tree-$it-without.log
  if ! rg_log "$L" nvtree "$NV/without-$it" "^$(printf '%s' "$the" | sed 's/[.]/[.]/g')\$" stop; then
    rg_item $it.without FAILED "no source without $the: $(rg_last "$L")"; return 1
  fi
  if build_st "$NV/without-$it" "$RG_W/st-obj-$it-without" "$RG_W/$it-without" \
    > "$RG_W/logs/$it-without.build.log" 2>&1; then
    rg_item $it.without FAILED "it builds without $the"
  elif grep -a -q 'nvHadesStereoAviCtaVic\|nvHadesEdidRead3D\|nvHadesHalfLayoutVsif\|NvHadesEdid3D\|NV_HADES_HALF_' \
    "$RG_W/logs/$it-without.build.log"; then
    rg_item $it.without PASSED "it does not build without $the, as it must: $(grep -a -m1 'error' "$RG_W/logs/$it-without.build.log" | sed 's/.*error: //' | cut -c1-120)"
  else
    rg_item $it.without FAILED "it does not build without $the, for another reason: $(grep -a -m1 'error' "$RG_W/logs/$it-without.build.log" | cut -c1-160)"
  fi
  rg_rm "$NV/all-$it" "$NV/without-$it" "$O" "$RG_W/st-obj-$it-without" "$M"
}

stage_stereocta() {
  st_one packages/graphics/nvidia-open-kernel-modules nvidia-open-kernel-modules stereo_cta_vic
  st_one packages/graphics/nvidia-legacy-open nvidia-legacy-open stereo_cta_vic.legacy
  rg_rm "$RG_W/in-stereo"
}

# cf_extract <tree> <folder>: the parts of nvidia-drm that color_format_test.c runs, from the tree as they are: the enum
# of NV_CONNECTOR_COLOR_FORMAT (nvidia-drm-connector.h) into color-format-enum.h; nv_drm_vsif_is_dolby_hdmi14b(),
# nv_drm_connector_state_has_dolby_vision(), nv_drm_connector_translate_color_format() and
# nv_drm_connector_check_dv_output() (nvidia-drm-connector.c), each from the line "static ... <name>(" to the first
# line "}", into color-format-drm.h. A part that is not there is left out, and the test does not build; an "EXTRACT"
# line says how many lines each part has
cf_extract() {
  local D=$1/kernel-open/nvidia-drm f
  rg_fresh "$2"
  awk '/^enum nv_drm_connector_color_format \{$/ { on = 1 } on { print } on && /^\};$/ { on = 0 }' \
    "$D/nvidia-drm-connector.h" > "$2/color-format-enum.h"
  echo "EXTRACT enum nv_drm_connector_color_format: $(grep -c '' "$2/color-format-enum.h") lines"
  : > "$2/color-format-drm.h"
  for f in nv_drm_vsif_is_dolby_hdmi14b nv_drm_connector_state_has_dolby_vision \
           nv_drm_connector_translate_color_format nv_drm_connector_check_dv_output; do
    awk -v f="$f" 'index($0, "static ") == 1 && index($0, " " f "(") > 0 { on = 1 } on { print } on && /^}$/ { on = 0; print "" }' \
      "$D/nvidia-drm-connector.c" > "$2/part"
    echo "EXTRACT $f: $(grep -c '' "$2/part") lines"
    cat "$2/part" >> "$2/color-format-drm.h"
  done
  rm -f "$2/part"
}
# build_cf <tree> <folder of the parts> <binary> [<folder of a mutant>]: color_format_test.c against the tree and the
# parts that cf_extract took, the mutant's copies of nvkms-hades.h and of the parts first where one is given
build_cf() {
  gcc -std=gnu11 -Wall -Wextra -Werror -Wno-unused-function ${4:+-I "$4"} -I "$2" -I "$1/src/nvidia-modeset/include" \
    -I "$1/src/common/sdk/nvidia/inc" -I "$1/src/common/inc" -I "$1/kernel-open/common/inc" \
    -I "$1/src/nvidia-modeset/interface" -I "$1/src/common/unix/common/inc" -o "$3" "$HERE/color_format_test.c"
}

stage_colorformat() {
  local P=packages/graphics/nvidia-legacy-open PKG=nvidia-legacy-open it=color_format.legacy L v the
  local X=$RG_W/cf-parts M=$RG_W/mut-cf name want file good=0 bad=0 detail=""
  L=$RG_W/logs/tree-$it.log
  if ! rg_log "$L" nvtree "$NV/all-$it" '^$'; then
    rg_item $it FAILED "no source with the patches: $(rg_last "$L")"
    rg_item $it.mutants FAILED "no source with the patches"
    rg_item $it.without FAILED "no source with the patches"
    return 1
  fi
  echo "$(grep -a '^NVTREE' "$L")"
  cf_extract "$NV/all-$it" "$X"
  if rg_log "$RG_W/logs/$it.build.log" build_cf "$NV/all-$it" "$X" "$RG_W/$it"; then
    L=$RG_W/logs/$it.log
    rg_log "$L" "$RG_W/$it"
    v=$(rg_pass "$L" '^PASSED$')
    rg_item $it "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -m1 -E '^[0-9]+ checks' "$L")"
    # each rule of the patches changed in a copy of nvkms-hades.h or of the parts, with its count of failed checks
    rg_fresh "$M"
    nv_list "$HERE/color_format_mutants.py" "$M/list" 10 3 || rg_fail "incomplete $it mutant list"
    while read -r name want file; do
      mkdir -p "$M/$name"
      cp "$NV/all-$it/src/nvidia-modeset/include/nvkms-hades.h" "$X/color-format-enum.h" "$X/color-format-drm.h" \
        "$M/$name/"
      if ! $RG_PY "$HERE/color_format_mutants.py" "$name" "$M/$name/e.py" ||
         ! rg_edit "$M/$name/$file" "$M/$name/e.py" > "$M/$name/edit.log" 2>&1; then
        bad=$((bad + 1)); detail="$detail $name: the mutant no longer applies;"; continue
      fi
      if ! build_cf "$NV/all-$it" "$X" "$M/$name/t" "$M/$name" > "$M/$name/build.log" 2>&1; then
        bad=$((bad + 1)); detail="$detail $name: not built ($(grep -a -m1 'error' "$M/$name/build.log" | cut -c1-100));"
        continue
      fi
      rg_log "$M/$name/run.log" "$M/$name/t"
      # (the failed checks only, "FAIL (line ...)", not the last line "FAILED")
      v=$(nv_rejection "$M/$name/run.log" "$want" '^FAIL \(')
      echo "mutant $it $name: $v"
      if [ "$(rg_say "$v")" = PASSED ]; then good=$((good + 1)); else bad=$((bad + 1)); detail="$detail $name: $(rg_rest "$v");"; fi
    done < "$M/list"
    if [ $bad = 0 ] && [ $good -gt 0 ]; then
      rg_item $it.mutants PASSED "all $good mutants of the rules caught, each with its count of failed checks"
    else
      rg_item $it.mutants FAILED "$bad of $((good + bad)) mutants not as they must be:$detail"
    fi
  else
    rg_item $it FAILED "not built: $(grep -a -m1 'error' "$RG_W/logs/$it.build.log" | cut -c1-180)"
    rg_item $it.mutants FAILED "the test was not built"
  fi
  # the other way: the patch that adds nvHadesColorFormatToColorSpace(), found by its content, left out, and those
  # after it (the check of Dolby Vision builds on it)
  rg_le_tree "$RG_W/le-list" $P/patches
  the=$(grep -l -F 'nvHadesColorFormatToColorSpace' "$RG_W/le-list/$P/patches"/*.patch | head -n 1)
  rg_rm "$RG_W/le-list"
  if [ -z "$the" ]; then rg_item $it.without FAILED "no patch of $P adds nvHadesColorFormatToColorSpace()"; return 1; fi
  the=$(basename "$the")
  L=$RG_W/logs/tree-$it-without.log
  if ! rg_log "$L" nvtree "$NV/without-$it" "^$(printf '%s' "$the" | sed 's/[.]/[.]/g')\$" stop; then
    rg_item $it.without FAILED "no source without $the: $(rg_last "$L")"; return 1
  fi
  echo "$(grep -a '^NVTREE' "$L")"
  cf_extract "$NV/without-$it" "$X-without"
  if build_cf "$NV/without-$it" "$X-without" "$RG_W/$it-without" > "$RG_W/logs/$it-without.build.log" 2>&1; then
    rg_item $it.without FAILED "it builds without $the"
  elif grep -a -q 'nvHadesColorFormatToColorSpace\|nv_drm_connector_translate_color_format\|nv_drm_connector_color_format' \
    "$RG_W/logs/$it-without.build.log"; then
    rg_item $it.without PASSED "it does not build without $the, as it must: $(grep -a -m1 'error' "$RG_W/logs/$it-without.build.log" | sed 's/.*error: //' | cut -c1-120)"
  else
    rg_item $it.without FAILED "it does not build without $the, for another reason: $(grep -a -m1 'error' "$RG_W/logs/$it-without.build.log" | cut -c1-160)"
  fi
  rg_rm "$NV/all-$it" "$NV/without-$it" "$X" "$X-without" "$M"
}

# build_48 <tree> <binary> [<folder of a mutated nvkms-hades-48hz.h>]: mode48_test.c against a tree, the header of the
# mutant first where one is given
build_48() {
  gcc -std=gnu11 -Wall -Wextra -Werror -Wno-unused-function ${3:+-I "$3"} -I "$1/src/nvidia-modeset/include" \
    -I "$1/src/common/sdk/nvidia/inc" -I "$1/src/common/inc" -I "$1/kernel-open/common/inc" \
    -I "$1/src/common/unix/common/inc" -o "$2" "$HERE/mode48_test.c"
}
# m48_call <tree>: "CALL ok" where nvkms-modepool.c refuses a mode that is not of the EDID unless it is such a 48 Hz
# mode, sets that only for one that nvHadesIs48HzOf() names, after the search of the EDID and of the VESA modes, and
# gives its AVI InfoFrame VIC 0. Else "CALL no: " and what is missing.
m48_call() {
  python3 -I - "$1" << 'EOF'
import re, sys
try:
    t = open(sys.argv[1] + '/src/nvidia-modeset/src/nvkms-modepool.c', encoding='utf-8', errors='replace').read()
except OSError:
    t = ''
def body(name):
    m = re.search(r'^static [^\n;]*\b' + name + r'\([^;]*?\n\{.*?^\}', t, re.S | re.M)
    return ' '.join(re.sub(r'/\*.*?\*/', ' ', m.group(0), flags=re.S).split()) if m else ''
v, c, f = body('ValidateModeTimings'), body('ConstructModeTimingsMetaData'), body('HadesEdidTimingOf48Hz')
miss = []
if not re.search(r'if \(\(flags->source != NvKmsModeSourceEdid\) && \(overrides & '
                 r'NVKMS_MODE_VALIDATION_ALLOW_NON_EDID_MODES\) == 0 && !flags->hades48Hz(?: && !isDPFailSafeMode)?\) \{', v):
    miss.append('ValidateModeTimings() does not let it through')
# (nvidia-open-kernel-modules-9098: behind a DisplayPort to HDMI converter as on an HDMI head)
c = c.replace('if (nvDpyIsHdmiEvo(pDpyEvo) || (nvHadesDpyConverterRoute(pDpyEvo) != NV_HADES_DP_CONVERTER_NONE)) {',
              'if (nvDpyIsHdmiEvo(pDpyEvo)) {')
place = c.find('pTiming = HadesEdidTimingOf48Hz(pDpyEvo, &modeTimings); if (pTiming != NULL) { flags.hades48Hz = TRUE; '
               'if (nvDpyIsHdmiEvo(pDpyEvo)) { NVT_TIMING timing = *pTiming; '
               'NvTiming_ConstructVideoInfoframeCtrl(&timing, &infoFrameCtrl); infoFrameCtrl.video_format_id = 0; } }')
if place < 0 or place < c.find('flags.source = NvKmsModeSourceVesa') or c.count('hades48Hz') != 1:
    miss.append('ConstructModeTimingsMetaData() does not say it where nothing else was found')
if 'if (nvHadesIs48HzOf(pModeTimings, &base)) { return pTiming; }' not in f or not f.endswith('return NULL; }'):
    miss.append('HadesEdidTimingOf48Hz() does not go by nvHadesIs48HzOf()')
print('CALL ok' if not miss else 'CALL no: ' + '; '.join(miss))
EOF
}
# m48_one <package folder> <package> <item>: mode48_test.c on the source of that recipe with its patches, its mutants,
# its place (m48_call), and both without the patch that adds nvHadesIs48HzOf()
m48_one() {
  local P=$1 PKG=$2 it=$3 L v the c M=$RG_W/mut-$3 name want good=0 bad=0 detail=""
  L=$RG_W/logs/tree-$it.log
  if ! rg_log "$L" nvtree "$NV/all-$it" '^$'; then
    rg_item $it FAILED "no source with the patches: $(rg_last "$L")"
    rg_item $it.call FAILED "no source with the patches"
    rg_item $it.mutants FAILED "no source with the patches"
    rg_item $it.without FAILED "no source with the patches"
    return 1
  fi
  echo "$(grep -a '^NVTREE' "$L")"
  if rg_log "$RG_W/logs/$it.build.log" build_48 "$NV/all-$it" "$RG_W/$it"; then
    L=$RG_W/logs/$it.log
    rg_log "$L" "$RG_W/$it"
    v=$(rg_pass "$L" '^PASSED$')
    rg_item $it "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -m1 -E '^[0-9]+ checks' "$L")"
    rg_fresh "$M"
    nv_list "$HERE/mode48_mutants.py" "$M/list" 12 2 || rg_fail "incomplete $it mutant list"
    while read -r name want; do
      mkdir -p "$M/$name"
      cp "$NV/all-$it/src/nvidia-modeset/include/nvkms-hades-48hz.h" "$M/$name/"
      if ! $RG_PY "$HERE/mode48_mutants.py" "$name" "$M/$name/e.py" ||
         ! rg_edit "$M/$name/nvkms-hades-48hz.h" "$M/$name/e.py" > "$M/$name/edit.log" 2>&1; then
        bad=$((bad + 1)); detail="$detail $name: the mutant no longer applies;"; continue
      fi
      if ! build_48 "$NV/all-$it" "$M/$name/t" "$M/$name" > "$M/$name/build.log" 2>&1; then
        bad=$((bad + 1)); detail="$detail $name: not built ($(grep -a -m1 'error' "$M/$name/build.log" | cut -c1-100));"
        continue
      fi
      rg_log "$M/$name/run.log" "$M/$name/t"
      v=$(nv_rejection "$M/$name/run.log" "$want" '^FAIL \(')
      echo "mutant $it $name: $v"
      if [ "$(rg_say "$v")" = PASSED ]; then good=$((good + 1)); else bad=$((bad + 1)); detail="$detail $name: $(rg_rest "$v");"; fi
    done < "$M/list"
    if [ $bad = 0 ] && [ $good -gt 0 ]; then
      rg_item $it.mutants PASSED "all $good mutants of the rules caught, each with its count of failed checks"
    else
      rg_item $it.mutants FAILED "$bad of $((good + bad)) mutants not as they must be:$detail"
    fi
  else
    rg_item $it FAILED "not built: $(grep -a -m1 'error' "$RG_W/logs/$it.build.log" | cut -c1-180)"
    rg_item $it.mutants FAILED "the test was not built"
  fi
  c=$(m48_call "$NV/all-$it")
  if [ "$c" = "CALL ok" ]; then
    rg_item $it.call PASSED "a mode that the EDID does not list is refused but for such a 48 Hz mode, whose AVI InfoFrame has VIC 0"
  else
    rg_item $it.call FAILED "$c"
  fi
  # the other way: the patch that adds nvHadesIs48HzOf(), found by its content, left out, and those after it
  rg_le_tree "$RG_W/le-list" $P/patches
  the=$(grep -l -F 'nvHadesIs48HzOf' "$RG_W/le-list/$P/patches"/*.patch | head -n 1)
  rg_rm "$RG_W/le-list"
  if [ -z "$the" ]; then rg_item $it.without FAILED "no patch of $P adds nvHadesIs48HzOf()"; return 1; fi
  the=$(basename "$the")
  L=$RG_W/logs/tree-$it-without.log
  if ! rg_log "$L" nvtree "$NV/without-$it" "^$(printf '%s' "$the" | sed 's/[.]/[.]/g')\$" stop; then
    rg_item $it.without FAILED "no source without $the: $(rg_last "$L")"; return 1
  fi
  c=$(m48_call "$NV/without-$it")
  if build_48 "$NV/without-$it" "$RG_W/$it-without" > "$RG_W/logs/$it-without.build.log" 2>&1; then
    rg_item $it.without FAILED "it builds without $the"
  elif [ "$c" = "CALL ok" ]; then
    rg_item $it.without FAILED "its place is there without $the"
  elif grep -a -q 'nvkms-hades-48hz' "$RG_W/logs/$it-without.build.log"; then
    rg_item $it.without PASSED "it does not build without $the, as it must, and its place is not found (${c#CALL no: })"
  else
    rg_item $it.without FAILED "it does not build without $the, for another reason: $(grep -a -m1 'error' "$RG_W/logs/$it-without.build.log" | cut -c1-160)"
  fi
  rg_rm "$NV/all-$it" "$NV/without-$it" "$M"
}

stage_mode48hz() {
  m48_one packages/graphics/nvidia-open-kernel-modules nvidia-open-kernel-modules mode48hz
  m48_one packages/graphics/nvidia-legacy-open nvidia-legacy-open mode48hz.legacy
}

# (3.0) cm_one <package dir> <package> <item>: the matrices of a YCbCr output
cm_one() {
  local P=$1 PKG=$2 it=$3 L T n names total=0 caught=0 missed= f=src/nvidia-modeset/src/nvkms-evo3.c
  T=$NV/all-$it
  L=$RG_W/logs/tree-$it.log
  if ! rg_log "$L" nvtree "$T" '^$'; then
    rg_item $it FAILED "no source with the patches: $(rg_last "$L")"
    rg_item $it.mutants FAILED "no source with the patches"
    return 1
  fi
  echo "$(grep -a '^NVTREE' "$L")"
  L=$RG_W/logs/$it.log
  rg_log "$L" $RG_PY "$HERE/../linux/csc_matrix.py" nvkms "$T/$f"
  if [ "$(rg_exit "$L")" = 0 ] && grep -a -q '^csc matrix: [1-9][0-9]* rules, 0 failed$' "$L"; then
    rg_item $it PASSED "$(grep -a -m1 '^csc matrix:' "$L")"
  else
    rg_item $it FAILED "exit $(rg_exit "$L"); $(grep -a '^FAILED' "$L" | head -n 5 | tr '\n' ';') $(rg_last "$L")"
  fi
  names=$($RG_PY "$HERE/../linux/csc_matrix.py" nvmutants) || names=
  for n in $names; do
    total=$((total + 1))
    L=$RG_W/logs/$it-$n.log
    rg_log "$L" $RG_PY "$HERE/../linux/csc_matrix.py" nvkms "$T/$f" "$n"
    if [ "$(rg_exit "$L")" = 1 ] && grep -a -q "^mutant $n made" "$L" && grep -a -q '^FAILED ' "$L"; then
      caught=$((caught + 1))
    else
      missed="$missed $n"
    fi
  done
  if [ "$total" -ge 6 ] && [ "$caught" = "$total" ]; then
    rg_item $it.mutants PASSED "$caught of $total mutants caught by a rule: $(echo $names)"
  else
    rg_item $it.mutants FAILED "caught $caught of $total; not caught:${missed:- none}"
  fi
  rg_rm "$T"
}
stage_cscmatrix() {
  cm_one packages/graphics/nvidia-open-kernel-modules nvidia-open-kernel-modules cscmatrix
  cm_one packages/graphics/nvidia-legacy-open nvidia-legacy-open cscmatrix.legacy
}

# py_one <package> <its sources' name> <item> <script> <what its line of totals starts with> <mutants at least>: the script
# (check <tree> [<mutant>], mutants <tree>) on the tree with the patches, and on its mutants
py_one() {
  local P=$1 PKG=$2 it=$3 script=$4 lead=$5 least=$6 L T n names total=0 caught=0 missed=
  T=$NV/all-$it
  L=$RG_W/logs/tree-$it.log
  if ! rg_log "$L" nvtree "$T" '^$'; then
    rg_item $it FAILED "no source with the patches: $(rg_last "$L")"
    rg_item $it.mutants FAILED "no source with the patches"
    return 1
  fi
  echo "$(grep -a '^NVTREE' "$L")"
  L=$RG_W/logs/$it.log
  rg_log "$L" $RG_PY "$HERE/$script" check "$T"
  if [ "$(rg_exit "$L")" = 0 ] && [ "$(rg_san "$L")" = 0 ] && grep -a -q "^$lead of .*: [1-9][0-9]* checks, 0 failed\$" "$L"; then
    rg_item $it PASSED "$(grep -a -m1 "^$lead of" "$L")"
  else
    rg_item $it FAILED "exit $(rg_exit "$L"); $(grep -a '^FAILED' "$L" | head -n 5 | tr '\n' ';') $(rg_last "$L")"
  fi
  names=$($RG_PY "$HERE/$script" mutants "$T") || names=
  for n in $names; do
    total=$((total + 1))
    L=$RG_W/logs/$it-$n.log
    rg_log "$L" $RG_PY "$HERE/$script" check "$T" "$n"
    if [ "$(rg_exit "$L")" = 1 ] && [ "$(rg_san "$L")" = 0 ] && grep -a -q '^FAILED ' "$L" &&
       ! grep -a -q -E '^FAILED (not built|no verdict)' "$L"; then
      caught=$((caught + 1))
    else
      missed="$missed $n"
    fi
  done
  if [ "$total" -ge "$least" ] && [ "$caught" = "$total" ]; then
    rg_item $it.mutants PASSED "$caught of $total mutants caught by a check: $(echo $names)"
  else
    rg_item $it.mutants FAILED "caught $caught of $total; not caught:${missed:- none}"
  fi
  rg_rm "$T"
}
stage_outputlink() {
  py_one packages/graphics/nvidia-open-kernel-modules nvidia-open-kernel-modules outputlink output_link.py "output link" 15
  py_one packages/graphics/nvidia-legacy-open nvidia-legacy-open outputlink.legacy output_link.py "output link" 15
}
stage_vendorend() {
  py_one packages/graphics/nvidia-open-kernel-modules nvidia-open-kernel-modules vendorend vendor_end.py "vendor end" 13
  py_one packages/graphics/nvidia-legacy-open nvidia-legacy-open vendorend.legacy vendor_end.py "vendor end" 13
}

stage_audioeld() {
  py_one packages/graphics/nvidia-open-kernel-modules nvidia-open-kernel-modules audioeld audio_eld.py "audio eld" 8
  py_one packages/graphics/nvidia-legacy-open nvidia-legacy-open audioeld.legacy audio_eld.py "audio eld" 8
}

# (3.0) the wait for the probes, in the open modules alone (driver 580 has none)
stage_probewait() {
  local L T n names total=0 caught=0 missed=
  T=$NV/all-probewait
  L=$RG_W/logs/tree-probewait.log
  if ! rg_log "$L" nvtree "$T" '^$'; then
    rg_item probewait FAILED "no source with the patches: $(rg_last "$L")"
    rg_item probewait.mutants FAILED "no source with the patches"
    return 1
  fi
  echo "$(grep -a '^NVTREE' "$L")"
  L=$RG_W/logs/probewait.log
  rg_log "$L" $RG_PY "$HERE/probe_wait_src.py" "$T"
  if [ "$(rg_exit "$L")" = 0 ] && grep -a -q '^probe wait: [1-9][0-9]* rules, 0 failed$' "$L"; then
    rg_item probewait PASSED "$(grep -a -m1 '^probe wait:' "$L")"
  else
    rg_item probewait FAILED "exit $(rg_exit "$L"); $(grep -a '^FAILED' "$L" | head -n 5 | tr '\n' ';') $(rg_last "$L")"
  fi
  names=$($RG_PY "$HERE/probe_wait_src.py" mutants) || names=
  for n in $names; do
    total=$((total + 1))
    L=$RG_W/logs/probewait-$n.log
    rg_log "$L" $RG_PY "$HERE/probe_wait_src.py" "$T" "$n"
    if [ "$(rg_exit "$L")" = 1 ] && grep -a -q "^mutant $n made" "$L" && grep -a -q '^FAILED ' "$L"; then
      caught=$((caught + 1))
    else
      missed="$missed $n"
    fi
  done
  if [ "$total" -ge 4 ] && [ "$caught" = "$total" ]; then
    rg_item probewait.mutants PASSED "$caught of $total mutants caught by a rule: $(echo $names)"
  else
    rg_item probewait.mutants FAILED "caught $caught of $total; not caught:${missed:- none}"
  fi
  rg_rm "$T"
}

stage_vadriver() {
  local P=packages/multimedia/nvidia-vaapi-driver PKG=nvidia-vaapi-driver T=$RG_W/vadriver x
  rg_fresh "$T"; mkdir -p "$T/inc"
  local s=${REGRESS_LE_BUILD:?set REGRESS_LE_BUILD to a LibreELEC build folder}/toolchain/x86_64-libreelec-linux-gnu/sysroot/usr/include
  for x in va ffnvcodec EGL KHR libdrm; do
    [ -d "$s/$x" ] && ln -sT "$s/$x" "$T/inc/$x" || { rg_item vadriver NOT-RUN "no $s/$x"; return; }
  done
  export HADES_VA_INC=$T/inc HADES_VA_OBJ=$T/obj
  if ! nvtree "$T/nv" '^$' > "$T/log" 2>&1; then rg_item vadriver FAILED "$(tail -n 1 "$T/log")"; return; fi
  cat "$T/log"
  if $RG_PY "$HERE/va_driver.py" check "$T/nv" > "$T/check.log" 2>&1; then
    rg_item vadriver PASSED "$(tail -n 1 "$T/check.log")"
  else
    grep '^FAILED\|rror' "$T/check.log" | head -n 20; rg_item vadriver FAILED "$(tail -n 1 "$T/check.log")"; return
  fi
  if $RG_PY "$HERE/va_driver.py" mutants "$T/nv" > "$T/mutants.log" 2>&1; then
    rg_item vadriver.mutants PASSED "$(tail -n 1 "$T/mutants.log")"
  else
    grep -i 'not ' "$T/mutants.log" | head -n 20; rg_item vadriver.mutants FAILED "$(tail -n 1 "$T/mutants.log")"
  fi
  # the driver as it is published
  if nvtree "$T/old" . > "$T/old.log" 2>&1 && $RG_PY "$HERE/va_driver.py" before "$T/old" > "$T/before.log" 2>&1; then
    rg_item vadriver.without PASSED "without the patches: $(head -n 2 "$T/before.log" | tr '\n' ';') $(tail -n 2 "$T/before.log" | head -n 1)"
  else
    rg_item vadriver.without FAILED "$(tail -n 1 "$T/old.log"): $(tail -n 3 "$T/before.log" 2> /dev/null | tr '\n' ';')"
  fi
  rg_rm "$T"
}

stage_dpconverter() {
  local T=$RG_W/le-dpconverter L=$RG_W/logs/dpconverter-header.log
  export DRM_PCON_H=$RG_W/dpconverter/drm_dvbridge_pcon.h
  rg_fresh "${DRM_PCON_H%/*}"
  if ! rg_le_tree "$T" packages/linux projects/Generic/patches/linux ||
     ! rg_log "$L" env RG_TREE="$T" $RG_PY "$HERE/../linux/pcon_policy.py" header-common "$DRM_PCON_H"; then
    rg_item dpconverter FAILED "no common header: $(rg_last "$L")"
    rg_item dpconverter.mutants FAILED "no common header"
    return 1
  fi
  rg_rm "$T"
  py_one packages/graphics/nvidia-open-kernel-modules nvidia-open-kernel-modules dpconverter dp_converter.py "dp converter" 69
}

rg_main "vrrrm frlkeep contenttype stereocta colorformat underscan mode48hz cscmatrix outputlink probewait vendorend audioeld vadriver dpconverter" "$@"
