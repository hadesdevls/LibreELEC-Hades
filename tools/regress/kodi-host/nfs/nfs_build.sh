#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# nfs_build.sh <kodi tree> <folder> <libnfs prefix> <g++ and its options...>: nfs_test.cpp with Kodi's own NFS client,
# the rest of Kodi as world.h gives it under the names of its headers
set -e
H=$(cd "$(dirname "$0")" && pwd) T=$1 D=$2 P=$3
shift 3
for f in ServiceBroker.h URL.h FileItem.h FileItemList.h PlatformDefs.h jobs/JobManager.h network/DNSNameCache.h \
  settings/AdvancedSettings.h settings/Settings.h settings/SettingsComponent.h utils/StringUtils.h utils/URIUtils.h \
  utils/log.h utils/XTimeUtils.h utils/Variant.h music/MusicDatabase.h video/VideoDatabase.h view/ViewDatabase.h; do
  mkdir -p "$D/inc/$(dirname $f)"
  printf '#pragma once\n#include "world.h"\n' > "$D/inc/$f"
done
F=$T/xbmc/filesystem
# how long a silent server is waited for, and asked for no more connections, is made short enough to see its end
cp "$F/NFSFile.cpp" "$D/NFSFile.cpp"
for t in READ_SILENCE_LIMIT:4s SILENT_LIMIT_TIMEOUT:2s; do
  [ "$(grep -c "^constexpr auto ${t%:*} = 5min;$" "$F/NFSFile.cpp")" = 1 ] || { echo "NFSFile.cpp: ${t%:*} is not 5 minutes" >&2; exit 1; }
  sed -i "s/^constexpr auto ${t%:*} = 5min;$/constexpr auto ${t%:*} = ${t#*:};/" "$D/NFSFile.cpp"
done
"$@" -Wno-unused-parameter -DTARGET_POSIX -DTARGET_LINUX -DHAS_NFS_MOUNT_GETEXPORTS_TIMEOUT -D_FILE_OFFSET_BITS=64 -I "$D/inc" -I "$H" \
  -I "$F" -I "$T/xbmc" -isystem "$P/include" "$D/NFSFile.cpp" "$F/NFSDirectory.cpp" "$F/NFSLinkPaths.cpp" \
  "$F/IFile.cpp" "$T/xbmc/platform/posix/threads/RecursiveMutex.cpp" "$H/nfs_test.cpp" "$P/lib/libnfs.a" \
  -l:libsqlite3.so.0 -pthread -o "$D/t"
