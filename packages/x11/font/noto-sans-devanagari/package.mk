# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades

PKG_NAME="noto-sans-devanagari"
PKG_VERSION="2.007"
PKG_SHA256="9c7d935139ea6a1e6ad9dbac4f6d27ece1e04bca8123c8888d00a0f9df4724cd"
PKG_LICENSE="OFL-1.1"
PKG_SITE="https://notofonts.github.io"
# (the font of Noto's monthly release noto-monthly-release-2026.12.01, the commit of its distribution repository: the
# release of the font itself on GitHub is a zip of every format of it)
PKG_URL="https://raw.githubusercontent.com/notofonts/notofonts.github.io/7a35fe3411ec512a8a0ed9f9e7ace74a24ea3444/fonts/NotoSansDevanagari/unhinted/ttf/NotoSansDevanagari-Regular.ttf"
PKG_SOURCE_NAME="${PKG_NAME}-${PKG_VERSION}.ttf"
PKG_LONGDESC="Noto Sans Devanagari, regular: a font of Kodi's fallback fonts (hades-fonts)."
PKG_TOOLCHAIN="manual"

# (one font file, not an archive: it is copied, under the name that Noto gives it)
unpack() {
  mkdir -p ${PKG_BUILD}
  cp ${SOURCES}/${PKG_NAME}/${PKG_SOURCE_NAME} ${PKG_BUILD}/NotoSansDevanagari-Regular.ttf
}
