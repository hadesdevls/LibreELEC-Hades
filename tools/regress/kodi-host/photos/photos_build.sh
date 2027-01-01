#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# photos_build.sh <kodi tree> <folder> <gtest include> <gtest objects> <g++ and its options...>: Kodi's MotionPhoto.cpp
# with its own tests and photos_test.cpp, and the functions of the slideshow, of the end of a playback and of the bridge
# that photos_test.cpp calls, taken from their sources
set -e
H=$(cd "$(dirname "$0")" && pwd) T=$1 D=$2 GT=$3 GO=$4
shift 4
mkdir -p "$D/inc" "$D/src"
cp "$T/xbmc/pictures/MotionPhoto.cpp" "$D/src/"
for f in FileItem.h FileItemList.h ServiceBroker.h dialogs/GUIDialogBusy.h filesystem/Directory.h filesystem/File.h \
  filesystem/SpecialProtocol.h messaging/ApplicationMessenger.h settings/Settings.h settings/SettingsComponent.h \
  utils/StringUtils.h utils/URIUtils.h utils/log.h test/TestUtils.h; do
  mkdir -p "$D/inc/$(dirname $f)"
  printf '#pragma once\n#include "world.h"\n' > "$D/inc/$f"
done
cp "$T/xbmc/pictures/MotionPhoto.h" "$D/src/"
fn() { sed -n "/^$2(/,/^}/p" "$T/$1" | tee -a "$D/src/taken.inc" | grep -q '^}'; }
: > "$D/src/taken.inc"
fn xbmc/pictures/GUIWindowSlideShow.cpp 'bool CGUIWindowSlideShow::PlayVideo'
fn xbmc/pictures/GUIWindowSlideShow.cpp 'void CGUIWindowSlideShow::VideoStopped'
fn xbmc/pictures/GUIWindowSlideShow.cpp 'bool CGUIWindowSlideShow::PlayMotion'
fn xbmc/application/ApplicationPlayerCallback.cpp 'void CApplicationPlayerCallback::OnPlayerCloseFile'
fn xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp 'void DVBRIDGE::PlayFileAsSdr'
"$@" -Wno-unused-parameter -DTARGET_POSIX -DTARGET_LINUX -I "$D/inc" -I "$H" -I "$D/src" -I "$GT" -I "$T/xbmc" \
  "$D/src/MotionPhoto.cpp" "$T/xbmc/pictures/test/TestMotionPhoto.cpp" "$H/photos_test.cpp" "$T/xbmc/utils/Crc32.cpp" \
  "$T/xbmc/platform/posix/threads/RecursiveMutex.cpp" "$GO/gtest-all.o" -pthread -o "$D/t"
