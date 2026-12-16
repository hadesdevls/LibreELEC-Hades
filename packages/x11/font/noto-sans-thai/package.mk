# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades

PKG_NAME="noto-sans-thai"
PKG_VERSION="2.002"
PKG_SHA256="d4303fe9c63ebb72759ca8b6d2040c8ae81689f7d08d7b91c656154382b49313"
PKG_LICENSE="OFL-1.1"
PKG_SITE="https://notofonts.github.io"
# (the font of Noto's monthly release noto-monthly-release-2026.12.01, the commit of its distribution repository: the
# release of the font itself on GitHub is a zip of every format of it)
PKG_URL="https://raw.githubusercontent.com/notofonts/notofonts.github.io/7a35fe3411ec512a8a0ed9f9e7ace74a24ea3444/fonts/NotoSansThai/unhinted/ttf/NotoSansThai-Regular.ttf"
PKG_SOURCE_NAME="${PKG_NAME}-${PKG_VERSION}.ttf"
PKG_LONGDESC="Noto Sans Thai, regular: a font of Kodi's fallback fonts (hades-fonts)."
PKG_TOOLCHAIN="manual"

# (one font file, not an archive: it is copied, under the name that Noto gives it)
unpack() {
  mkdir -p ${PKG_BUILD}
  cp ${SOURCES}/${PKG_NAME}/${PKG_SOURCE_NAME} ${PKG_BUILD}/NotoSansThai-Regular.ttf
}
