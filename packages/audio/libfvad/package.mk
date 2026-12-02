# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades

PKG_NAME="libfvad"
PKG_VERSION="532ab666c20d3cfda38bca63abbb0f152706c369"
PKG_SHA256="bf639e4a5bc37b1c90e047c42524e80a1d0cecadeb6e0a61a33580fca22a00ab"
PKG_LICENSE="BSD-3-Clause"
PKG_SITE="https://github.com/dpirch/libfvad"
PKG_URL="https://github.com/dpirch/libfvad/archive/${PKG_VERSION}.tar.gz"
PKG_DEPENDS_TARGET="toolchain"
PKG_LONGDESC="libfvad: WebRTC's voice activity detector as a library, for Kodi's speech sync of subtitles."
PKG_TOOLCHAIN="cmake"
PKG_BUILD_FLAGS="+pic"

# a static library (its CMake build makes no other), for Kodi alone: into the sysroot; into the image only its
# licence, whose notice goes with the binary that links it (kodi.bin): its own texts, with their copyright lines
makeinstall_target() {
  DESTDIR=${SYSROOT_PREFIX} ninja install
  [ -f ${PKG_BUILD}/LICENSE ] && [ -f ${PKG_BUILD}/PATENTS ] || die "libfvad: no LICENSE or PATENTS"
  mkdir -p ${INSTALL}/usr/share/licenses/${PKG_NAME}
    cp -p ${PKG_BUILD}/LICENSE ${PKG_BUILD}/PATENTS ${INSTALL}/usr/share/licenses/${PKG_NAME}
}
