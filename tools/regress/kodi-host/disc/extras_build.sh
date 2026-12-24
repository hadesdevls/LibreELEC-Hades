#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# extras_build.sh <kodi tree> <folder> <gtest include> <gtest objects> <g++ and its options...>: what Kodi reads of a
# disc to find its extras (the navigation of MovieObject.bdmv, the names of the project) and the reading of an image for
# its menu, each with Kodi's own tests, over extras_world.h
set -e
H=$(cd "$(dirname "$0")" && pwd) T=$1 D=$2 GT=$3 GO=$4
shift 4
mkdir -p "$D/inc" "$D/src/filesystem/bluray" "$D/src/video"
for f in FileItem.h ServiceBroker.h URL.h filesystem/Directory.h filesystem/File.h filesystem/SpecialProtocol.h \
  jobs/JobManager.h utils/DiscsUtils.h utils/StringUtils.h utils/URIUtils.h utils/log.h; do
  mkdir -p "$D/inc/$(dirname $f)"
  printf '#pragma once\n#include "extras_world.h"\n' > "$D/inc/$f"
done
# (copied, so that an include of the same folder does not bring the rest of Kodi's folder)
cp "$T"/xbmc/filesystem/bluray/{MovieObjectParser,IndexParser,BlurayPlaylistHints}.{cpp,h} \
  "$T"/xbmc/filesystem/bluray/{NavigationCommand,BitReader,ProjectParser}.h "$D/src/filesystem/bluray/"
cp "$T"/xbmc/video/DiscImageProbe.{cpp,h} "$D/src/video/"
"$@" -Wno-unused-parameter -DTARGET_POSIX -DTARGET_LINUX -I "$D/inc" -I "$H" -I "$D/src" -I "$GT" -I "$T/xbmc" \
  "$D"/src/filesystem/bluray/{MovieObjectParser,IndexParser,BlurayPlaylistHints}.cpp "$D/src/video/DiscImageProbe.cpp" \
  "$T"/xbmc/filesystem/test/Test{MovieObjectParser,NavigationCommand,BlurayPlaylistHints}.cpp \
  "$T/xbmc/video/test/TestDiscImageProbe.cpp" "$T/xbmc/threads/Event.cpp" \
  "$T/xbmc/platform/posix/threads/RecursiveMutex.cpp" "$GO/main.o" "$GO/gtest-all.o" -pthread -o "$D/t"
