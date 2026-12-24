# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2009-2016 Stephan Raue (stephan@openelec.tv)
# Copyright (C) 2018-present Team LibreELEC (https://libreelec.tv)

PKG_NAME="gettext"
PKG_VERSION="1.0"
PKG_SHA256="71132a3fb71e68245b8f2ac4e9e97137d3e5c02f415636eb508ae607bc01add7"
PKG_LICENSE="GPL-3.0-or-later AND LGPL-2.1-or-later"
PKG_SITE="https://www.gnu.org/s/gettext/"
PKG_URL="https://ftp.gnu.org/pub/gnu/gettext/${PKG_NAME}-${PKG_VERSION}.tar.xz"
PKG_DEPENDS_HOST="make:host"
PKG_DEPENDS_TARGET="autotools:host make:host gcc:host libxml2"
PKG_LONGDESC="A program internationalization library and tools."
PKG_BUILD_FLAGS="+local-cc"

PKG_CONFIGURE_OPTS_COMMON="--disable-rpath \
                           --disable-modula2"

PKG_CONFIGURE_OPTS_HOST="${PKG_CONFIGURE_OPTS_COMMON} \
                         --disable-static --enable-shared \
                         --with-gnu-ld \
                         --disable-java \
                         --disable-curses \
                         --with-included-libxml \
                         --disable-native-java \
                         --disable-csharp \
                         --without-emacs"

# No Java part (libintl.jar): the image has no Java to run it, and configure builds it wherever the build
# host has a javac, which the JDK 8 of libbluray-bdj puts there
PKG_CONFIGURE_OPTS_TARGET="${PKG_CONFIGURE_OPTS_COMMON} \
                           --disable-java \
                           --disable-curses \
                           --disable-xattr \
                           --with-libxml2-prefix=${SYSROOT_PREFIX}/usr \
                           --with-sysroot=yes"

# Two independent pairs can overlap, with up to three active subconfigures.
# Respect a serial build, small job budgets and an explicit opt-out.
pre_configure_host() {
  if [[ ${MAKEFLAGS:-} =~ ^-j([3-9]|[1-9][0-9]+)([[:space:]]|$) && ${HADES_GETTEXT_HOST_JOBS:-2} == 2 ]]; then
    export HADES_GETTEXT_HOST_JOBS=2
  else
    export HADES_GETTEXT_HOST_JOBS=1
  fi
}

post_configure_host() {
  unset HADES_GETTEXT_HOST_JOBS
}

post_configure_target() {
  libtool_remove_rpath gettext-runtime/libasprintf/libtool
  libtool_remove_rpath gettext-tools/libtool
}
