# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades

PKG_NAME="hades-fonts"
PKG_VERSION="1.0"
PKG_LICENSE="OFL-1.1"
PKG_SITE="https://github.com/hadesdevls/LibreELEC-Hades"
PKG_URL=""
PKG_DEPENDS_TARGET="toolchain"
PKG_DEPENDS_UNPACK="noto-sans-devanagari noto-sans-ethiopic noto-sans-kannada noto-sans-malayalam noto-sans-myanmar noto-sans-sinhala noto-sans-tamil noto-sans-telugu noto-sans-thai"
PKG_LONGDESC="Kodi's fallback fonts: the letters of the scripts that Kodi's fonts have no glyph for (Indic, Sinhala, Myanmar, Ethiopic and Thai), from Noto."
PKG_TOOLCHAIN="manual"

# Kodi draws a letter that the font of a text has no glyph for with the first of its fallback fonts that has one:
# its own arial.ttf (Chinese, Japanese, Korean, Arabic), then the files of media/Fonts/fallback in the order of their
# names (CFallbackFonts, xbmc/guilib/GUIFontTTF.cpp). These fill in the scripts of Kodi's languages that neither has.
# Each one keeps its copyright and its licence (the SIL Open Font License 1.1) in its own name table, as Noto ships it.
makeinstall_target() {
  local p f n=0
  mkdir -p ${INSTALL}/usr/share/kodi/media/Fonts/fallback
  for p in ${PKG_DEPENDS_UNPACK}; do
    for f in $(get_build_dir ${p})/NotoSans*-Regular.ttf; do
      [ -f "${f}" ] || die "hades-fonts: ${p} has no font"
      cp "${f}" ${INSTALL}/usr/share/kodi/media/Fonts/fallback/
      n=$((n + 1))
    done
  done
  [ ${n} = 9 ] || die "hades-fonts: ${n} fonts installed"
}
