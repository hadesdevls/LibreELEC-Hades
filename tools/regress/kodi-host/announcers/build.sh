#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# build.sh cec|airplay <kodi tree> <folder> <g++ and its options...>: <which>_threads_test.cpp with the CEC adapter of
# the tree (PeripheralCecAdapter.cpp) or its AirPlay server (AirPlayServer.cpp, without what a request asks for), and
# its announcements, its job manager and its threads. Needs FMT (the headers of fmt), and the first one CEC (those of
# libCEC).
set -e
H=$(cd "$(dirname "$0")" && pwd) W=$1 T=$2 D=${3:?}
X=$T/xbmc
shift 3
rm -rf "${D:?}/inc" "${D:?}/src"
rm -f "${D:?}"/*.o "${D:?}/t"
mkdir -p "$D/inc" "$D/src"
stubs() { # <what they are> <header>...
  local what=$1 f
  shift
  for f; do
    mkdir -p "$D/inc/$(dirname "$f")"
    printf '#pragma once\n#include "%s"\n' "$what" > "$D/inc/$f"
  done
}

stubs ${W}_world.h ServiceBroker.h application/Application{Components,Player,VolumeHandling}.h messaging/ApplicationMessenger.h
# The announcements without what they say of a file
{ printf '#include "interfaces/AnnouncementManager.h"\n#include "ServiceBroker.h"\n#include "threads/SingleLock.h"\n'
  printf 'using namespace ANNOUNCEMENT;\nusing namespace KODI;\n'
  [ $W = airplay ] || printf 'class CFileItem\n{\n};\nusing CFileItemPtr = std::shared_ptr<CFileItem>;\n'
  printf 'const std::string CAnnouncementManager::ANNOUNCEMENT_SENDER = "xbmc";\n'
  printf 'static CVariant CreateDataObjectFromItem(CFileItem&, const CVariant& data)\n{\n  return data;\n}\n'
  sed -n '/^CAnnouncementManager::CAnnouncementManager()/,$p' "$X/interfaces/AnnouncementManager.cpp" |
    sed '/^  CLog::LogFC(/,/;$/d'; } > "$D/src/announcements.cpp"
grep -q '^void CAnnouncementManager::Process()' "$D/src/announcements.cpp"
case $W in
  cec)
    cp "$X"/peripherals/devices/PeripheralCec*.{cpp,h} "$D/src/"
    stubs cec_world.h XBDateTime.h application/Application{Enums,PowerHandling}.h dialogs/GUIDialogKaiToast.h \
      guilib/GUI{Component,Utils,WindowManager}.h input/InputManager.h input/actions/Action.h input/keyboard/Key.h \
      peripherals/Peripherals.h pictures/GUIWindowSlideShow.h resources/{LocalizeStrings,ResourcesComponent}.h PeripheralHID.h
    # A libCEC that answers at once with nothing but what the test asks it
    { printf '#include "cec_world.h"\n#include <libcec/cec.h>\nnamespace CEC\n{\nstruct SilentCec : ICECAdapter\n{\n'
      sed -n '/^  class ICECAdapter/,/^  };/p' "$CEC/libcec/cec.h" |
        sed -nE 's/ = (true|false|nullptr|NULL|10000|[A-Z][A-Z0-9_]+)([,)])/\2/g; s/^ *virtual (.*) = 0;.*/  \1 { return {}; }/p' |
        sed -E 's/^(  void .*) \{ return \{\}; \}/\1 {}/; s/^(  const char ?\*.*) \{ return \{\}; \}/\1 { return ""; }/'
      printf '};\n}\n'; } > "$D/inc/silent_cec.h"
    sources="$D/src/PeripheralCecAdapter.cpp $X/jobs/JobManager.cpp"
    opts="-DHAVE_LIBCEC -isystem $CEC"
    ;;
  airplay)
    cp "$X/network/AirPlayServer.h" "$D/src/"
    stubs airplay_world.h FileItem.h FileItemList.h URL.h filesystem/{Directory,File}.h input/actions/{Action,ActionIDs}.h \
      network/Network.h playlists/PlayListTypes.h settings/{Settings,SettingsComponent}.h utils/Digest.h plist/plist.h
    # (up to its clients, and the volume)
    { grep -v '^using KODI::UTILITY::CDigest;' "$X/network/AirPlayServer.cpp" | sed '/^void CAirPlayServer::CTCPClient::PushBuffer(/,$d'
      sed -n '/^void CAirPlayServer::backupVolume()/,/^}/p; /^void CAirPlayServer::restoreVolume()/,/^}/p' "$X/network/AirPlayServer.cpp"
    } > "$D/src/AirPlayServer.cpp"
    [ "$(grep -c '^void CAirPlayServer::\(backupVolume\|restoreVolume\|StopServer\|Process\)(' "$D/src/AirPlayServer.cpp")" = 4 ]
    sources="$D/src/AirPlayServer.cpp $X/utils/HttpParser.cpp"
    opts=""
    ;;
esac
I="-I$D/src -I$D/inc -I$H -I$H/stub -I$H/../jobs/stubs/commons -I$H/../audio/stubs -I$X -I$X/platform/linux -I$X/platform/posix -isystem $FMT"
CF="-w -fno-access-control -pthread -DTARGET_POSIX -DTARGET_LINUX -DFMT_HEADER_ONLY $opts"
objs="" pids=()
for s in $sources "$D/src/announcements.cpp" "$H/${W}_threads_test.cpp" "$X"/commons/Exception.cpp \
  "$X"/platform/posix/threads/RecursiveMutex.cpp "$X"/threads/{Thread,Event}.cpp "$X"/platform/linux/threads/ThreadImplLinux.cpp \
  "$X"/utils/Variant.cpp; do
  o=$D/$(basename "$s" .cpp).o
  "$@" $CF $I -c "$s" -o "$o" &
  pids+=("$!") objs="$objs $o"
done
for p in "${pids[@]}"; do wait "$p"; done
"$@" -pthread $objs -o "$D/t"
