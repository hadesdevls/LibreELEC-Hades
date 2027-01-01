#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# renderer_build.sh lib <kodi tree> <archive> <jobs>: Kodi's Neptune and Platinum, but Platinum's controller
# renderer_build.sh test <kodi tree> <folder> <archive> <g++ and its options...>: renderer_test.cpp with Kodi's player
# renderer_build.sh subscription <the same>: subscription_test.cpp with the control point of the tree, not the archive's
set -e
H=$(cd "$(dirname "$0")" && pwd) what=$1 T=$2
U=${UPNP:-$T/lib/libUPnP}
I="-isystem $U"
for d in Platinum/Source/{Core,Platinum,Devices/{MediaConnect,MediaRenderer,MediaServer}} Neptune/Source/{Core,System/Posix}; do
  I="$I -isystem $U/$d"
done
if [ "$what" = lib ]; then
  A=$3
  rm -rf "$A.o" && mkdir -p "$A.o"
  { sed -n '/^set(SOURCES/,/)$/p' "$U/CMakeLists.txt" | grep -o '[A-Za-z0-9_/]*\.cpp' | grep -v PltMediaController
    printf 'Neptune/Source/System/%s\n' Posix/Npt{PosixSystem,SelectableMessageQueue,PosixQueue,PosixThreads,PosixTime}.cpp \
      Bsd/NptBsdNetwork.cpp Null/NptNullAutoreleasePool.cpp Posix/NptPosixFile.cpp StdC/NptStdc{Console,File}.cpp; } |
    xargs -P "$4" -I@ sh -c 'g++ -w -O1 -g -DNPT_CONFIG_ENABLE_LOGGING $1 -c "$2/@" -o "$3/$(basename @ .cpp).o"' _ "$I" "$U" "$A.o"
  ar rcs "$A.new" "$A.o"/*.o && mv "$A.new" "$A" && rm -rf "$A.o"
  exit
fi
D=$3 A=$4
shift 4
if [ "$what" = subscription ]; then
  # (the archive has no sanitizers, and what is freed is read in these two; a mutant's tree has only the one it changes)
  C=lib/libUPnP/Platinum/Source/Core/PltCtrlPoint.cpp
  if [ -f "$T/$C" ]; then C=$T/$C; else C=$U/Platinum/Source/Core/PltCtrlPoint.cpp; fi
  "$@" -Wno-unused-parameter -fno-access-control -DTARGET_POSIX -DTARGET_LINUX -DNPT_CONFIG_ENABLE_LOGGING $I "$H/subscription_test.cpp" \
    -w "$C" "$U/Platinum/Source/Core/PltEvent.cpp" "$A" -pthread -o "$D/t"
  exit
fi
mkdir -p "$D/inc" "$D/src"
# (beside each other, without the headers of their folder, which these stand for)
cp "$T"/xbmc/network/upnp/UPnPPlayer.{cpp,h} "$T/xbmc/network/upnp/UPnPPlayerController.h" "$D/src/"
for f in FileItem.h ServiceBroker.h ThumbLoader.h UPnP.h UPnPInternal.h cores/DataCacheCore.h cores/IPlayer.h \
  input/actions/Action.h input/actions/ActionIDs.h messaging/helpers/DialogHelper.h music/MusicFileItemClassify.h \
  music/MusicThumbLoader.h settings/Settings.h settings/SettingsComponent.h utils/StringUtils.h utils/log.h \
  utils/logtypes.h video/VideoFileItemClassify.h video/VideoThumbLoader.h threads/Thread.h dialogs/GUIDialogBusy.h; do
  mkdir -p "$D/inc/$(dirname $f)"
  printf '#pragma once\n#include "world.h"\n' > "$D/inc/$f"
done
{ echo '#include "world.h"'
  echo '#include "threads/SystemClock.h"'
  echo 'using namespace std::chrono_literals;'
  sed -n '/^bool CGUIDialogBusy::WaitOnEvent(/,/^namespace$/p' "$T/xbmc/dialogs/GUIDialogBusy.cpp" | sed '$d'; } > "$D/src/wait.cpp"
grep -q '^CGUIDialogBusy::WaitResult CGUIDialogBusy::DoWaitOnEvent(' "$D/src/wait.cpp"
{ echo '#include "world.h"'
  sed -n '/^\/\/! The folders holding the playlists/,/^}/p; /^std::string CUtil::PlaylistsPathOf(/,/^}/p; /^bool CUtil::IsInPlaylistsFolder(/,/^}/p' \
    "$T/xbmc/Util.cpp"; } > "$D/src/folder.cpp"
"$@" -Wno-unused-parameter -Wno-dangling-reference -DTARGET_POSIX -DTARGET_LINUX -DNPT_CONFIG_ENABLE_LOGGING -I "$D/inc" -I "$H" -I "$D/src" \
  -I "$T/xbmc" $I "$D/src/UPnPPlayer.cpp" "$D/src/wait.cpp" "$D/src/folder.cpp" "$H/renderer_test.cpp" "$T/xbmc/threads/Event.cpp" \
  "$T/xbmc/platform/posix/threads/RecursiveMutex.cpp" "$A" -pthread -o "$D/t"
