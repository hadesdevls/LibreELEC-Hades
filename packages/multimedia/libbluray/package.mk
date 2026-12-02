# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2009-2016 Stephan Raue (stephan@openelec.tv)
# Copyright (C) 2018-present Team LibreELEC (https://libreelec.tv)

PKG_NAME="libbluray"
# also bump packages/addons/tools/jre.zulu/package.mk
PKG_VERSION="1.5.2"
PKG_SHA256="c7e2d9946132335fd19390831df289a5a6bcc32c432d6661a01da24c0817c072"
PKG_LICENSE="LGPL-2.1-or-later"
PKG_SITE="https://www.videolan.org/developers/libbluray.html"
# Hades: VideoLAN tagged 1.5.1 and 1.5.2 but has put no archive after 1.5.0 on its download server, so this
# is the archive of the tag, from its repository. It has no contrib/libudfread (a submodule), which is only
# built where the system has no libudfread; here the libudfread package is found first.
PKG_URL="https://code.videolan.org/videolan/${PKG_NAME}/-/archive/${PKG_VERSION}/${PKG_NAME}-${PKG_VERSION}.tar.bz2"
PKG_DEPENDS_TARGET="toolchain fontconfig freetype libxml2 libudfread libseccomp"
# libseccomp is not installed to the sysroot (its recipe): hades-bdj-host finds it here
PKG_DEPENDS_CONFIG="libseccomp"
PKG_LONGDESC="libbluray is an open-source library designed for Blu-Ray Discs playback for media players."

if [ "${BLURAY_AACS_SUPPORT}" = "yes" ]; then
  PKG_DEPENDS_TARGET+=" libaacs"
fi

if [ "${BLURAY_BDPLUS_SUPPORT}" = "yes" ]; then
  PKG_DEPENDS_TARGET+=" libbdplus"
fi

PKG_MESON_OPTS_TARGET="-Ddefault_library=shared \
                       -Denable_docs=false \
                       -Denable_tools=false \
                       -Denable_devtools=false \
                       -Denable_examples=false \
                       -Dbdj_jar=disabled \
                       -Dembed_udfread=true \
                       -Dfontconfig=enabled \
                       -Dfreetype=enabled \
                       -Dlibxml2=enabled \
                       -Dhades_bdj_host=enabled"
