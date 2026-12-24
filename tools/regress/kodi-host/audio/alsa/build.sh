#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# build.sh <xbmc> <output> <LibreELEC build>. Use ALSA declarations only.
set -euo pipefail
[[ $# == 3 ]]
X=$1 D=$2 include=$3/toolchain/x86_64-libreelec-linux-gnu/sysroot/usr/include
here=$(cd "$(dirname "$0")" && pwd)
[[ ! -e $D/t && ! -e $D/t.link ]]
mkdir -p "$D/h"
ln -sT "$include/alsa" "$D/h/alsa"
ln -sT "$include/libavutil" "$D/h/libavutil"
cd "$X"
sink=cores/AudioEngine/Sinks/AESinkALSA
active=cores/AudioEngine/Engines/ActiveAE/ActiveAESink.cpp
# Every period and retry uses the burst base and an absolute frame offset.
grep -Fq 'maxFrames = std::min(frames, m_sinkFormat.m_frames);' "$active"
grep -Fq 'written = m_sink->AddPackets(buffer, maxFrames, totalFrames - frames);' "$active"
grep -Fq 'packBuffer = m_packer->GetBuffer();' "$active"
grep -Fq 'buffer = &packBuffer;' "$active"
# The first output and the fallback use fresh copies of the requested
# format. Also exercise the real RAW comparison and ALSA format handoff.
grep -Fq 'm_requestedFormat = data->format;' "$active"
[[ $(grep -Fc 'm_sinkFormat = m_requestedFormat;' "$active") == 2 ]]
grep -Fq 'm_packer = std::make_unique<CAEBitstreamPacker>();' "$active"
sed -n '/^bool CActiveAE::CompareFormat(/,/^}$/ {
  s/^bool CActiveAE::CompareFormat(/bool CompareFormat(/
  p
}' cores/AudioEngine/Engines/ActiveAE/ActiveAE.cpp > "$D/compare.inc"
sed -n '/^  format.m_sampleRate = outconfig.sampleRate;/,/^  m_formatSampleRateMul = /p' \
  "$sink.cpp" > "$D/format.inc"
grep -Eq 'm_format += format;' "$D/format.inc"
sed -n '/^  snd_pcm_nonblock(m_pcm, 0);$/,/^  if (m_passthrough && inconfig.channels / {
  /^  snd_pcm_nonblock(m_pcm, 0);$/d
  /^  if (m_passthrough && inconfig.channels /d
  p
}' "$sink.cpp" > "$D/prepare.inc"
grep -q '[^[:space:]]' "$D/prepare.inc"
sed -n '/^constexpr .* mat_end_code = /,/};$/p' cores/AudioEngine/Utils/PackerMAT.cpp > "$D/tail.inc"
sed 's/^private:$/public:/' "$sink.h" > "$D/sink.h"
sed -n '/^void CAESinkALSA::Deinitialize()/,/^void CAESinkALSA::AppendParams(/ {
  /^void CAESinkALSA::AppendParams(/!p
}' "$sink.cpp" > "$D/sink.inc"
grep -q '^unsigned int CAESinkALSA::AddPackets(' "$D/sink.inc"
grep -q '^void CAESinkALSA::Drain()' "$D/sink.inc"
g++ -std=c++20 -O1 -Wall -Wextra -Werror -Wno-unused-parameter -DNDEBUG \
  -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer \
  -DTARGET_POSIX -DTARGET_LINUX -I "$D" -I "$here/../../fix/stubs" -I . -I platform/posix \
  -isystem "$D/h" "$here/test.cpp" -o "$D/t.link"
mv -T -- "$D/t.link" "$D/t"
