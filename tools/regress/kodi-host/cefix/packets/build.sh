#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Build the packet tests against the queue, codec, parser and IEC packer of this tree.
# Use only objects from the positive test in this run, and only for identical compiler input.
set -eu -o pipefail
X=$1 D=$2 base=$3 FF=$4 GT=$5 GTO=$6
here=$(cd "$(dirname "$0")" && pwd)
cd "$X"
V=cores/VideoPlayer
A=cores/AudioEngine/Utils

# Keep the queue, message selection and EOF dispatch in the same test.
player="$V/VideoPlayerAudio.cpp"
sed -n '/^    int priority = 1;$/,/^    if (MSGQ_IS_ERROR(ret))$/ {
  /MSGQ_IS_ERROR/d
  p
}' "$player" > "$D/packet-selection.inc"
sed -n '/^    else if (pMsg->IsType(CDVDMsg::GENERAL_EOF))$/,/^    }$/ {
  /else if (pMsg->IsType/d
  p
}' "$player" > "$D/packet-end.inc"
sed -n '/^      const bool skipAudio =$/,/^      if (bPacketDrop)$/ {
  /if (bPacketDrop)/d
  p
}' "$player" > "$D/packet-drop.inc"
test "$(grep -c 'm_pAudioCodec->Reset();' "$D/packet-drop.inc")" = 1
test "$(grep -c '^    if (onlyPrioMsgs)$' "$D/packet-selection.inc")" = 1
test "$(grep -c '^    {$' "$D/packet-end.inc")" = 1
sed -n '/^    else if (pMsg->IsType(CDVDMsg::GENERAL_STREAMCHANGE))$/,/^      auto msg = std::static_pointer_cast<CDVDMsgAudioCodecChange>/ {
  /else if (pMsg->IsType/d
  /^    {$/d
  /^      auto msg = /d
  p
}' "$player" > "$D/packet-change.inc"
test "$(grep -c 'm_messageQueue.PutBack(pMsg);' "$D/packet-change.inc")" = 1
generated=$D
if [[ $base != "$D" ]] && cmp -s "$D/packet-selection.inc" "$base/packet-selection.inc" &&
   cmp -s "$D/packet-end.inc" "$base/packet-end.inc" &&
   cmp -s "$D/packet-change.inc" "$base/packet-change.inc" &&
   cmp -s "$D/packet-drop.inc" "$base/packet-drop.inc"; then
  generated=$base
fi
san=(-fsanitize=address,undefined -fno-sanitize-recover=undefined)
cc=(g++ -std=c++20 -O1 -g -Wall -Wextra -Werror -Wno-unused-parameter -DNDEBUG "${san[@]}"
    -pthread -DTARGET_POSIX -DTARGET_LINUX -I "$here/stubs" -I "$here/../../fix/stubs"
    -I . -I "$V" -I platform/posix -isystem "$GT/../../include" -isystem "$FF/include" -I "$GT" -I "$generated")
objects=()
for f in "$here/test.cpp" "$V"/{DVDCodecs/Audio/DVDAudioCodecPassthrough,DVDMessageQueue,DVDMessage}.cpp \
         "$V/DVDDemuxers/DVDDemuxUtils.cpp" platform/linux/MemUtils.cpp threads/Event.cpp \
         platform/posix/threads/RecursiveMutex.cpp utils/BitstreamReader.cpp \
         "$A"/{AEBitstreamPacker,AEPackIEC61937,PackerMAT,AEChannelInfo,AEStreamInfo}.cpp; do
  name=${f##*/}
  # Ignore only the directory marker GCC adds with -g. Keep source lines, headers and macros.
  "${cc[@]}" -fno-working-directory -E "$f" | sha256sum > "$D/$name.sha256"
  obj="$D/$name.o"
  if [[ $base != "$D" && -f $base/$name.o ]] &&
     cmp -s "$base/$name.sha256" "$D/$name.sha256"; then
    obj="$base/$name.o"
  else
    echo "compiling $name"
    "${cc[@]}" -c "$f" -o "$obj"
  fi
  objects+=("$obj")
done
g++ "${san[@]}" -pthread "${objects[@]}" "$GTO/main.o" "$GTO/gtest-all.o" \
  "$FF/lib/libavcodec.a" "$FF/lib/libavutil.a" -lm -o "$D/t"
