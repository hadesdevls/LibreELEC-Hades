#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2027 LibreELEC Hades
#
# sink_build.sh <xbmc> <output> <LibreELEC build>: CAESinkALSA::Initialize() of the tree, and the
# two functions that it has for the controls of the kernel, on a card that stands for the HDA HDMI
# codec (sink_test.cpp). ALSA's declarations only.
set -euo pipefail
[[ $# == 3 ]]
X=$1 D=$2 include=$3/toolchain/x86_64-libreelec-linux-gnu/sysroot/usr/include
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$D/h"
ln -sfT "$include/alsa" "$D/h/alsa"
ln -sfT "$include/libavutil" "$D/h/libavutil"
cd "$X"
sink=cores/AudioEngine/Sinks/AESinkALSA
sed 's/^private:$/public:/' "$sink.h" > "$D/sink.h"
{
  echo 'namespace {'
  sed -n '/^struct SndConfigDeleter$/,/^} \/\/ namespace$/p' "$sink.cpp"
  echo 'namespace {'
  sed -n '/^bool BeyondEldControl($/,/^} \/\/ unnamed namespace$/p' "$sink.cpp"
  sed -n '/^void CAESinkALSA::GetAESParams(/,/^}$/p; /^bool CAESinkALSA::Initialize(/,/^}$/p' "$sink.cpp"
} > "$D/sink.inc"
for what in '^bool BeyondEldControl(' '^bool TakesRate(' '^bool CAESinkALSA::Initialize(' '^void CAESinkALSA::GetAESParams('; do
  [ "$(grep -c "$what" "$D/sink.inc")" = 1 ] || { echo "sink_build.sh: no $what in the sink"; exit 1; }
done
g++ -std=c++20 -O1 -Wall -Wextra -Werror -Wno-unused-parameter -DNDEBUG \
  -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer \
  -DTARGET_POSIX -DTARGET_LINUX -I "$D" -I "$here/../../fix/stubs" -I . -I platform/posix \
  -isystem "$D/h" "$here/sink_test.cpp" -o "$D/t"
