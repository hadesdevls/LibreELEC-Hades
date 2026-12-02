# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2009-2016 Stephan Raue (stephan@openelec.tv)
# Copyright (C) 2016-present Team LibreELEC (https://libreelec.tv)

PKG_NAME="libaacs"
PKG_VERSION="0.12.0"
PKG_SHA256="1996673a9fc45ee4a364c66ffa84756629bf3923e52346c7358b71becb8e4419"
PKG_LICENSE="LGPL-2.1-or-later"
PKG_SITE="http://www.videolan.org/developers/libaacs.html"
PKG_URL="https://download.videolan.org/pub/videolan/libaacs/${PKG_VERSION}/${PKG_NAME}-${PKG_VERSION}.tar.bz2"
PKG_DEPENDS_TARGET="toolchain bison:host libgcrypt"
PKG_LONGDESC="Open implementation of the AACS (Advanced Access Content System) specification."

PKG_CONFIGURE_OPTS_TARGET="--disable-optimizations \
                           --with-libgcrypt-prefix=${SYSROOT_PREFIX}/usr \
                           --with-libgpg-error-prefix=${SYSROOT_PREFIX}/usr \
                           --with-gnu-ld"

# Hades: libaacs-9001 changes the grammar of KEYDB.cfg. The archive has the parser that was made from it, and make
# does not make again one that is there (AM_MAINTAINER_MODE), so it is made here as its Makefile does it (ylwrap), with
# the Bison of the toolchain (3.8.2, as for the one of the archive: without the patch it has the same bytes).
pre_configure_target() {
  (
    cd ${PKG_BUILD}
    sh build-aux/ylwrap src/file/keydbcfg-parser.y y.tab.c src/file/keydbcfg-parser.c y.tab.h src/file/keydbcfg-parser.h \
       y.output src/file/keydbcfg-parser.output -- bison -y -d -p libaacs_yy
  )
}

post_configure_target() {
  libtool_remove_rpath libtool
}

post_makeinstall_target() {
  mkdir -p ${INSTALL}/usr/config/aacs
    cp -P ../KEYDB.cfg ${INSTALL}/usr/config/aacs
}
