# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2009-2016 Stephan Raue (stephan@openelec.tv)
# Copyright (C) 2016-present Team LibreELEC (https://libreelec.tv)

PKG_NAME="configtools"
PKG_VERSION="428664896cf9e92d264976a960c76660938dffce"
PKG_SHA256="2ceecf9eb9187934bfe85d18861eb01d9373b1571db6610370ce6cc0bf85a30b"
PKG_LICENSE="GPL-3.0-or-later"
PKG_SITE="http://git.savannah.gnu.org/cgit/config.git"
PKG_URL="https://git.savannah.gnu.org/cgit/config.git/snapshot/config-${PKG_VERSION}.tar.gz"
PKG_DEPENDS_HOST=""
PKG_LONGDESC="configtools"
PKG_TOOLCHAIN="manual"

makeinstall_host() {
  mkdir -p ${TOOLCHAIN}/configtools
  cp config.* ${TOOLCHAIN}/configtools
}
