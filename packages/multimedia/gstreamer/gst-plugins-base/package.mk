# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2022-present Team LibreELEC (https://libreelec.tv)

PKG_NAME="gst-plugins-base"
PKG_VERSION="1.28.10"
PKG_SHA256="b8794b37bf24ab961444a32e4584d80718ef46f6172b5894a1cff472703520ab"
PKG_LICENSE="LGPL-2.1-or-later"
PKG_SITE="https://gstreamer.freedesktop.org/modules/gst-plugins-base.html"
PKG_URL="https://gstreamer.freedesktop.org/src/gst-plugins-base/${PKG_NAME}-${PKG_VERSION}.tar.xz"
PKG_DEPENDS_TARGET="toolchain gstreamer"
PKG_LONGDESC="Base GStreamer plugins and helper libraries"
PKG_BUILD_FLAGS="-gold"

if [ "${BLUETOOTH_SUPPORT}" = "yes" ]; then
  # Hades: appsink (the app plugin), which PulseAudio's GStreamer codecs of Bluetooth use
  PKG_GST_PLUGINS_BASE_APP="enabled"
else
  PKG_GST_PLUGINS_BASE_APP="disabled"
fi

pre_configure_target() {
  PKG_MESON_OPTS_TARGET="-Dgl=disabled \
                         -Dadder=disabled \
                         -Dapp=${PKG_GST_PLUGINS_BASE_APP} \
                         -Daudioconvert=disabled \
                         -Daudiomixer=disabled \
                         -Daudiorate=disabled \
                         -Daudioresample=disabled \
                         -Daudiotestsrc=disabled \
                         -Dcompositor=disabled \
                         -Dencoding=disabled \
                         -Dgio=disabled \
                         -Dgio-typefinder=disabled \
                         -Doverlaycomposition=disabled \
                         -Dpbtypes=disabled \
                         -Dplayback=disabled \
                         -Drawparse=enabled \
                         -Dsubparse=enabled \
                         -Dtcp=disabled \
                         -Dtypefind=disabled \
                         -Dvideoconvertscale=disabled \
                         -Dvideorate=disabled \
                         -Dvideotestsrc=disabled \
                         -Dvolume=disabled \
                         -Dalsa=disabled \
                         -Dcdparanoia=disabled \
                         -Dlibvisual=disabled \
                         -Dogg=disabled \
                         -Dopus=disabled \
                         -Dpango=disabled \
                         -Dtheora=disabled \
                         -Dtremor=disabled \
                         -Dvorbis=disabled \
                         -Dx11=disabled \
                         -Dxshm=disabled \
                         -Dxi=disabled \
                         -Dxvideo=disabled \
                         -Dexamples=disabled \
                         -Dtests=disabled \
                         -Dtools=disabled \
                         -Dintrospection=disabled \
                         -Dnls=disabled \
                         -Dorc=disabled \
                         -Dglib_debug=disabled \
                         -Dglib_assert=false \
                         -Dglib_checks=false \
                         -Dpackage-name=gst-plugins-base \
                         -Dpackage-origin=LibreELEC.tv \
                         -Ddoc=disabled"
}

post_makeinstall_target() {
  # Keep the libraries needed at run time: libgstcodecparsers (gst-plugins-bad), which
  # nvidia-vaapi-driver loads, links against libgstvideo-1.0, which links against
  # libgstallocators-1.0.
  rm -rf ${PKG_BUILD}/.runtime-libs ${PKG_BUILD}/.runtime-plugins
  mkdir -p ${PKG_BUILD}/.runtime-libs
  cp -P ${INSTALL}/usr/lib/libgstvideo-1.0.so.0* ${PKG_BUILD}/.runtime-libs
  cp -P ${INSTALL}/usr/lib/libgstallocators-1.0.so.0* ${PKG_BUILD}/.runtime-libs
  # Hades: PulseAudio's GStreamer codecs of Bluetooth (aptX, aptX HD, LDAC) take appsink, the app
  # plugin, which links against libgstapp-1.0, and the codec plugins of gst-plugins-bad link against
  # libgstaudio-1.0, which links against libgsttag-1.0.
  if [ "${BLUETOOTH_SUPPORT}" = "yes" ]; then
    cp -P ${INSTALL}/usr/lib/libgstapp-1.0.so.0* ${PKG_BUILD}/.runtime-libs
    cp -P ${INSTALL}/usr/lib/libgstaudio-1.0.so.0* ${PKG_BUILD}/.runtime-libs
    cp -P ${INSTALL}/usr/lib/libgsttag-1.0.so.0* ${PKG_BUILD}/.runtime-libs
    mkdir -p ${PKG_BUILD}/.runtime-plugins
    cp -P ${INSTALL}/usr/lib/gstreamer-1.0/libgstapp.so ${PKG_BUILD}/.runtime-plugins
  fi

  # clean up
  safe_remove ${INSTALL}

  mkdir -p ${INSTALL}/usr/lib
    cp -P ${PKG_BUILD}/.runtime-libs/* ${INSTALL}/usr/lib
  if [ -d ${PKG_BUILD}/.runtime-plugins ]; then
    mkdir -p ${INSTALL}/usr/lib/gstreamer-1.0
      cp -P ${PKG_BUILD}/.runtime-plugins/* ${INSTALL}/usr/lib/gstreamer-1.0
  fi
}
