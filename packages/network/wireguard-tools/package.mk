# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2019-present Team LibreELEC (https://libreelec.tv)

PKG_NAME="wireguard-tools"
PKG_VERSION="1.0.20260223"
PKG_SHA256="587db136e52a53999bd58df8626137b2600db90909a4020b0f7c8b356ac6799b"
PKG_LICENSE="(GPL-2.0-only OR MIT) AND MIT AND LGPL-2.1-or-later"
PKG_SITE="https://www.wireguard.com"
PKG_URL="https://git.zx2c4.com/wireguard-tools/snapshot/wireguard-tools-v${PKG_VERSION}.tar.xz"
PKG_DEPENDS_TARGET="toolchain linux"
PKG_NEED_UNPACK="${LINUX_DEPENDS}"
PKG_LONGDESC="WireGuard VPN userspace tools"
PKG_TOOLCHAIN="manual"
PKG_IS_KERNEL_PKG="yes"

pre_make_target() {
  unset LDFLAGS
}

# Hades: kernel_make runs make with LDFLAGS empty, as the builds of the kernel need, and wg is linked with $(LDFLAGS):
# the flag that binds every symbol at load, and only it
make_target() {
  kernel_make KERNELDIR=$(kernel_path) -C src/ wg LDFLAGS="${LDFLAGS_OPTIM_BINDNOW}"
}

makeinstall_target() {
  mkdir -p ${INSTALL}/usr/bin
    cp ${PKG_DIR}/scripts/wg-keygen ${INSTALL}/usr/bin
    cp ${PKG_BUILD}/src/wg ${INSTALL}/usr/bin

  mkdir -p ${INSTALL}/usr
    cp -R ${PKG_DIR}/config ${INSTALL}/usr
}
