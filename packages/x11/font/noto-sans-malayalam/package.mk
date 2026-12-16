# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades

PKG_NAME="noto-sans-malayalam"
PKG_VERSION="2.104"
PKG_SHA256="cc39bb1f7d63b582a2aec1abf2469a43b805a3523a27e0a0eee8cd32702541d5"
PKG_LICENSE="OFL-1.1"
PKG_SITE="https://notofonts.github.io"
# (the font of Noto's monthly release noto-monthly-release-2026.12.01, the commit of its distribution repository: the
# release of the font itself on GitHub is a zip of every format of it)
PKG_URL="https://raw.githubusercontent.com/notofonts/notofonts.github.io/7a35fe3411ec512a8a0ed9f9e7ace74a24ea3444/fonts/NotoSansMalayalam/unhinted/ttf/NotoSansMalayalam-Regular.ttf"
PKG_SOURCE_NAME="${PKG_NAME}-${PKG_VERSION}.ttf"
PKG_LONGDESC="Noto Sans Malayalam, regular: a font of Kodi's fallback fonts (hades-fonts)."
PKG_TOOLCHAIN="manual"

# (one font file, not an archive: it is copied, under the name that Noto gives it)
unpack() {
  mkdir -p ${PKG_BUILD}
  cp ${SOURCES}/${PKG_NAME}/${PKG_SOURCE_NAME} ${PKG_BUILD}/NotoSansMalayalam-Regular.ttf
}
