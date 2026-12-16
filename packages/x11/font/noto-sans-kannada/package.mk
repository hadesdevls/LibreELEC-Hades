# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades

PKG_NAME="noto-sans-kannada"
PKG_VERSION="2.006"
PKG_SHA256="2870274619c2a4abe5d6b11fcb7c4a372eba765b6b7881d459b0eb0a609a68eb"
PKG_LICENSE="OFL-1.1"
PKG_SITE="https://notofonts.github.io"
# (the font of Noto's monthly release noto-monthly-release-2026.12.01, the commit of its distribution repository: the
# release of the font itself on GitHub is a zip of every format of it)
PKG_URL="https://raw.githubusercontent.com/notofonts/notofonts.github.io/7a35fe3411ec512a8a0ed9f9e7ace74a24ea3444/fonts/NotoSansKannada/unhinted/ttf/NotoSansKannada-Regular.ttf"
PKG_SOURCE_NAME="${PKG_NAME}-${PKG_VERSION}.ttf"
PKG_LONGDESC="Noto Sans Kannada, regular: a font of Kodi's fallback fonts (hades-fonts)."
PKG_TOOLCHAIN="manual"

# (one font file, not an archive: it is copied, under the name that Noto gives it)
unpack() {
  mkdir -p ${PKG_BUILD}
  cp ${SOURCES}/${PKG_NAME}/${PKG_SOURCE_NAME} ${PKG_BUILD}/NotoSansKannada-Regular.ttf
}
