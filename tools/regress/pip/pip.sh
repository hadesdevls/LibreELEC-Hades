#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# pip.sh: the bench of the picture-in-picture commentary of a Blu-ray, by hand (not in run-regress.sh: linking
# Kodi takes minutes). Kodi whole, with a window and a sound card made of memory (hostmain.cpp), plays discs that
# are made here (pipdisc.py: nothing of a published disc) and what it showed and played is measured.
#
#   pip.sh unit                    TestBlurayPip.cpp, TestBlurayPipClip.cpp and TestDiscPip.cpp with sanitizers and against broken headers
#   pip.sh discs <ffmpeg>          the discs, with an FFmpeg of the host that has mpeg2video, ac3 and eac3
#   pip.sh build <name> [commit]   Kodi of the working tree, or of a commit, linked as bin/<name>
#   pip.sh play <name> <run> <on|off> <disc> <plan> [VARIABLE=value ...]
#                                  one run (drive.py has the words of the plan), into out/<run>. PASS=true asks for
#                                  passthrough, with HADES_RAW=1 for a sound card that takes it, DECODE=true for the
#                                  setting that decodes the film's sound while there is a commentary
#                                  SKIN=skin.hades asks for the skin of that name that is in PIP_WORK/skins (made by
#                                  stage.py of kodi-theme-Hades)
#   pip.sh see <run>               the pictures of the window against those of the film, and the two sounds
#   pip.sh shot <run> <name> <ffmpeg> <video in discs/es> <x,y,w,h> [<x,y,size>]
#                                  the window in a picture of the screen against its video (shot.py)
#   pip.sh same <run> <run>...     whether two runs showed and played the same bytes; the others are more runs of the
#                                  second, for what differs from one of them to the next by itself
#
# PIP_WORK          folder of the bench; ext4, some 3 GB
# PIP_KODI          tree of Kodi
# REGRESS_LE_BUILD  the build folder of LibreELEC, which is only read: what is compiled goes to a layer over it
#
# PIP_OVER          a folder laid over the usr of its sysroot, where the tree needs headers or libraries that are newer
#                   than the build folder (its lib is also the first one that a run looks in)
#
# PIP_QUOTA         a run with less of the processor, as systemd says it (150%: a core and a half), to see a slow PC
#
# Each step runs in namespaces of its own with 6 GB at most, a run without any network.
set -eu
H=$(cd "$(dirname "$0")" && pwd)
: "${PIP_WORK:?}" "${PIP_KODI:?}" "${REGRESS_LE_BUILD:?}"
export H PIP_WORK PIP_KODI REGRESS_LE_BUILD
mkdir -p "$PIP_WORK"/{up,wk,log,bin,out,discs,gl}
limits() { systemd-run --user --scope -q -p MemoryMax=6G "$@"; }
what=${1:?}; shift
case $what in
  unit) limits bash "$H/unit.sh" "$PIP_KODI" "$PIP_WORK/unit" ;;
  discs) limits python3 "$H/pipdisc.py" "$1" "$PIP_WORK/discs" < /dev/null ;;
  build) limits unshare -rm bash "$H/view.sh" bash "$H/build.sh" "$@" ;;
  play)
    # (the software renderer of the host, for a program that runs with the libraries of the image)
    for l in libEGL.so.1 libEGL_mesa.so.0 libGLESv2.so.2 libGLdispatch.so.0 libgbm.so.1; do
      ln -sf /usr/lib/x86_64-linux-gnu/$l "$PIP_WORK/gl/$l"
    done
    limits ${PIP_QUOTA:+-p CPUQuota=$PIP_QUOTA} unshare -rnm bash "$H/view.sh" timeout -k 5 "${PIP_SECONDS:-400}" bash "$H/run.sh" "$@"
    ;;
  see) python3 -I "$H/analyze.py" "$PIP_WORK/out/$1" ;;
  shot) r=$1 n=$2 f=$3 v=$4; shift 4; python3 -I "$H/shot.py" "$f" "$PIP_WORK/out/$r/$n.ppm" "$PIP_WORK/discs/es/$v" "$@" ;;
  same) python3 -I "$H/same.py" "${@/#/$PIP_WORK/out/}" ;;
  *) echo "pip.sh: what is '$what'?" >&2; exit 2 ;;
esac
