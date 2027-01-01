# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2009-2016 Stephan Raue (stephan@openelec.tv)
# Copyright (C) 2019-present Team LibreELEC (https://libreelec.tv)

PKG_NAME="fontconfig"
PKG_VERSION="2.19.0"
PKG_SHA256="726aa8ef573c08ae3a721ed537dea45070bd23f531b369a5b65034f4e3553227"
PKG_LICENSE="HPND-sell-variant"
PKG_SITE="https://www.freedesktop.org/wiki/Software/fontconfig/"
PKG_URL="https://gitlab.freedesktop.org/api/v4/projects/890/packages/generic/fontconfig/${PKG_VERSION}/${PKG_NAME}-${PKG_VERSION}.tar.xz"
PKG_DEPENDS_TARGET="toolchain util-linux util-macros freetype libxml2 zlib expat"
PKG_LONGDESC="Fontconfig is a library for font customization and configuration."

PKG_MESON_OPTS_TARGET="-Dxml-backend=expat \
                       -Dcache-dir=/storage/.cache/fontconfig \
                       -Ddefault-fonts-dirs=/usr/share/fonts \
                       -Dadditional-fonts-dirs=no \
                       -Dcache-build=disabled \
                       -Ddoc=disabled \
                       -Dfreetype=enabled \
                       -Dfontations=disabled \
                       -Dtest-hooks=disabled \
                       -Dtests-external-fonts=disabled \
                       -Dtests=disabled \
                       -Dtools=disabled"

pre_configure_target() {
  # ensure we dont use '-O3' optimization.
  CFLAGS=$(echo ${CFLAGS} | sed -e "s|-O3|-O2|")
  CXXFLAGS=$(echo ${CXXFLAGS} | sed -e "s|-O3|-O2|")
}
