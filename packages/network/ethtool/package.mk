# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2009-2016 Stephan Raue (stephan@openelec.tv)
# Copyright (C) 2019-present Team LibreELEC (https://libreelec.tv)

PKG_NAME="ethtool"
PKG_VERSION="7.2"
PKG_SHA256="44256ddf4631ed08d816b7b8725f4b2e0f05e96b8c7ca64ee5c81449da2b6507"
PKG_LICENSE="GPL-2.0-only"
PKG_SITE="https://www.kernel.org/pub/software/network/ethtool/"
PKG_URL="https://www.kernel.org/pub/software/network/ethtool/${PKG_NAME}-${PKG_VERSION}.tar.xz"
PKG_DEPENDS_TARGET="toolchain libmnl"
PKG_LONGDESC="Ethtool is used for querying settings of an ethernet device and changing them."
PKG_BUILD_FLAGS="-cfg-libs"

# Hades: Wake-on-LAN of each adapter as the user chose it, on by default (udev.d/99-wakeup-eth.rules at each start, and
# the settings add-on when the choice changes)
post_makeinstall_target() {
  mkdir -p ${INSTALL}/usr/lib/hades-ethtool
  cp ${PKG_DIR}/scripts/wake-on-lan ${INSTALL}/usr/lib/hades-ethtool
  chmod 0755 ${INSTALL}/usr/lib/hades-ethtool/wake-on-lan
}
