#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# emojifont_build.sh <kodi tree> <folder> <compiler and its flags>...: <folder>/t, emojifont_test.cpp with the font files
# of the tree as they are (GUIFontTTF.cpp, GUIFontCache.cpp and their headers) and the rest of Kodi from
# emojifont_stubs.h. FTINC, HBINC, FTLIB, HBLIB: FreeType and HarfBuzz.
set -e
here=$(cd "$(dirname "$0")" && pwd); X=$1/xbmc; D=$2; shift 2
mkdir -p "$D/src" "$D/stub/filesystem" "$D/stub/rendering" "$D/stub/threads" "$D/stub/utils" "$D/stub/windowing" \
  "$D/stub/harfbuzz"
cp "$X"/guilib/GUIFontTTF.cpp "$X"/guilib/GUIFontTTF.h "$X"/guilib/GUIFont.h "$X"/guilib/GUIFontCache.cpp \
  "$X"/guilib/GUIFontCache.h "$here"/emojifont_stubs.h "$here"/emojifont_test.cpp "$D/src/"
for h in GUIFontManager.h ServiceBroker.h Texture.h URL.h FileItem.h FileItemList.h filesystem/Directory.h filesystem/File.h \
         filesystem/SpecialProtocol.h rendering/RenderSystem.h threads/SystemClock.h utils/log.h utils/GLUtils.h system_gl.h \
         windowing/GraphicContext.h windowing/WinSystem.h; do
  printf '#pragma once\n#include "emojifont_stubs.h"\n' > "$D/stub/$h"
done
for h in hb.h hb-ft.h; do printf '#include <%s>\n' "$h" > "$D/stub/harfbuzz/$h"; done
"$@" -DHAS_GLES=3 -DTARGET_POSIX -DTARGET_LINUX -I "$D/src" -I "$D/stub" -I "$X" -isystem "$FTINC" -isystem "$HBINC" \
  "$D/src/GUIFontTTF.cpp" "$D/src/GUIFontCache.cpp" "$D/src/emojifont_test.cpp" "$FTLIB" "$HBLIB" -Wl,-rpath,"${FTLIB%/*}" -o "$D/t"
