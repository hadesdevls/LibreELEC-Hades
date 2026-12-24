#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# build.sh <xbmc> <output> <positive output> <ffmpeg prefix> <fmt includes> [DTS positive output [music]]
# Use the audio stage's sanitized FFmpeg for DTS, TrueHD and music passthrough.
set -euo pipefail
[[ $# == 5 || $# == 6 || ( $# == 7 && $7 == music ) ]]
X=$1 D=$2 positive=$3 ff=$4 fmt=$5
# Each test has a fresh directory. Never publish a stale result on failure.
[[ ! -e $D/t && ! -e $D/t.link ]]
here=$(cd "$(dirname "$0")" && pwd)
cd "$X"
utils=cores/AudioEngine/Utils
video=cores/VideoPlayer
sink=cores/AudioEngine/Engines/ActiveAE/ActiveAESink.cpp

# Compile the source tree's own route, format check and EOF dispatch in
# the fixture. Both device capabilities and the end event are test inputs.
sed -n '/^bool CActiveAESink::SupportsFormat(/,/^}$/p' "$sink" > "$D/query.inc"
sed -n '/^CAEStreamInfo::DataType CAudioSinkAE::GetPassthroughStreamType(/,/^}$/p' \
  "$video/AudioSinkAE.cpp" > "$D/route.inc"
sed -n '/^    const bool eac3 = /,/;$/p
        /^    else if (pMsg->IsType(CDVDMsg::GENERAL_EOF))$/,/^    }$/ {
          /else if (pMsg->IsType/d
          p
        }' "$video/VideoPlayerAudio.cpp" > "$D/end.inc"
test "$(grep -c '^    const bool eac3 = ' "$D/end.inc")" = 1
test "$(grep -c '^    {$' "$D/end.inc")" = 1

# An absolute include path in the preprocessor output would rebuild the
# simulated device on every change, even with all three inputs identical.
generated=$D
if [[ $D != "$positive" && -x $positive/t ]] &&
   cmp -s "$D/query.inc" "$positive/query.inc" &&
   cmp -s "$D/route.inc" "$positive/route.inc" &&
   cmp -s "$D/end.inc" "$positive/end.inc"; then
  generated=$positive
fi

san=(-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
cc=(g++ -std=c++20 -O1 -Wall -Wextra -Werror -Wno-unused-parameter -DNDEBUG "${san[@]}"
    -pthread -DTARGET_POSIX -DTARGET_LINUX -I "$here/../../cefix/packets/stubs"
    -I "$here/../../fix/stubs" -I . -I "$video" -I platform/posix -I "$utils"
    -isystem "$fmt" -isystem "$ff/include")
tests=("$here/transport.cpp" "$here/device.cpp")
if (( $# == 6 )); then
  tests=("$here/../mat/test.cpp")
elif (( $# == 7 )); then
  # Extract the production reader, its seek and the codec reset after a
  # track change. Keep each variant's source in its own build directory.
  generated=$D
  tests=("$here/../music/packets.cpp")
  pap=cores/paplayer
  sed -n '/^static Bytes unit(/,/^}$/p' "$here/../mat/test.cpp" > "$D/samples.inc"
  sed -n '/^struct Frame$/,/^};$/p; /^static Frame synthetic(/,/^}$/p' \
    "$here/transport.cpp" >> "$D/samples.inc"
  sed -n '/^bool CDVDDemuxFFmpeg::ReadEnded(/,/^}$/p' \
    "$video/DVDDemuxers/DVDDemuxFFmpeg.cpp" > "$D/ended.inc"
  sed -n '/^bool VideoPlayerCodec::InitFormatFromStream(/,/^}$/ {
            /^  m_audioFrame = {};$/,/^  return true;$/p
          }' "$pap/VideoPlayerCodec.cpp" > "$D/stream.inc"
  sed -n '/^int VideoPlayerCodec::ReadRaw(/,/^}$/p
          /^bool VideoPlayerCodec::Seek(/,/^}$/p
          /^bool VideoPlayerCodec::PacketIsBeforeSeek(/,/^}$/p' \
    "$pap/VideoPlayerCodec.cpp" > "$D/reader.inc"
  # Use the raw branch of ReadSamples, down to the return to the player.
  sed -n '/^#define READ_/p' "$pap/ICodec.h" > "$D/status.inc"
  sed -n '/^#define STATUS_/p; /^#define RET_/p' "$pap/AudioDecoder.h" >> "$D/status.inc"
  sed -n '/^int64_t CAudioDecoder::Seek(/,/^}$/p
          /^uint8_t \*CAudioDecoder::GetRawData(/,/^}$/p
          /^int CAudioDecoder::ReadSamples(/,/^}$/ {
            /^  if (m_codec->m_format.m_dataFormat != AE_FMT_RAW)/,/^  else$/d
            p
          }' "$pap/AudioDecoder.cpp" > "$D/decode.inc"
  test "$(grep -c 'm_codec->ReadRaw(' "$D/decode.inc")" = 1
  test "$(grep -c 'm_pAudioCodec->Reset();' "$D/stream.inc")" = 1
fi
objects=()
for src in "$utils"/{AEStreamInfo,AEBitstreamPacker,AEPackIEC61937,AEChannelInfo,PackerMAT}.cpp \
           "$video/DVDCodecs/Audio/DVDAudioCodecPassthrough.cpp" utils/BitstreamReader.cpp \
           "${tests[@]}"; do
  name=${src##*/}
  obj="$D/$name.o"
  # Source paths for Kodi are relative to the tree. Only identical compiler
  # input in this run may reuse a positive object, including generated files.
  "${cc[@]}" -I "$generated" -fno-working-directory -E "$src" | sha256sum > "$D/$name.sha256"
  # The MAT and music suites follow DTS. Share their seven common
  # objects only after a successful link and for identical compiler input.
  for shared in "$positive" "${6:-$D}"; do
    if [[ $D != "$shared" && -x $shared/t && -s $shared/$name.o ]] &&
       cmp -s "$D/$name.sha256" "$shared/$name.sha256"; then
      obj="$shared/$name.o"
      break
    fi
  done
  if [[ $obj == "$D/$name.o" ]]; then
    echo "compiling $name"
    "${cc[@]}" -I "$generated" -c "$src" -o "$obj"
  fi
  objects+=("$obj")
done
g++ "${san[@]}" -pthread "${objects[@]}" "$ff/lib/libavcodec.a" "$ff/lib/libswresample.a" \
  "$ff/lib/libavutil.a" -lm -o "$D/t.link"
# A missing or interrupted build must leave no completed executable.
mv -T -- "$D/t.link" "$D/t"
