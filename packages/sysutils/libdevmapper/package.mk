# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026-present Hades

# Hades: the library of the device mapper and dmsetup, out of the sources of LVM2: what cryptsetup needs, for a storage that
# somebody chose to encrypt (packages/sysutils/cryptsetup). Nothing of LVM is built: no lvm, no daemon, no rule of udev.

PKG_NAME="libdevmapper"
PKG_VERSION="2.03.44"
PKG_SHA256="42f829927d2d459f5733fcdb38a5bf2455a8b84072193092450a9c69d6596eca"
PKG_LICENSE="LGPL-2.1-only AND GPL-2.0-only"
PKG_SITE="https://sourceware.org/lvm2/"
PKG_URL="https://sourceware.org/pub/lvm2/releases/LVM2.${PKG_VERSION}.tgz"
PKG_SOURCE_DIR="LVM2.${PKG_VERSION}"
PKG_DEPENDS_TARGET="autotools:host gcc:host"
PKG_LONGDESC="libdevmapper and dmsetup: the device mapper of the kernel, from user space."
PKG_TOOLCHAIN="configure"
# (the makefiles of LVM2 are written for a build in the folder of the sources)
PKG_BUILD_FLAGS="-cfg-libs"

# (no udev: only the init uses it, before udev is there)
PKG_CONFIGURE_OPTS_TARGET="--disable-blkid_wiping \
                           --disable-dmeventd \
                           --disable-fsadm \
                           --disable-nls \
                           --disable-readline \
                           --disable-selinux \
                           --disable-udev_rules \
                           --disable-udev_sync \
                           --enable-pkgconfig \
                           --with-cache=none \
                           --with-integrity=none \
                           --with-mirrors=none \
                           --with-snapshots=none \
                           --with-thin=none \
                           --with-vdo=none \
                           --with-writecache=none \
                           --without-systemd \
                           --without-udev"

pre_configure_target() {
  cd ${PKG_BUILD}
  rm -rf .${TARGET_NAME}
}

make_target() {
  make libdm.device-mapper
  make -C libdm/dm-tools device-mapper
}

makeinstall_target() {
  local v="$(cd libdm/ioctl && ls libdevmapper.so.*)"
  local d
  for d in ${SYSROOT_PREFIX} ${INSTALL}; do
    mkdir -p ${d}/usr/lib
    cp libdm/ioctl/${v} ${d}/usr/lib
    ln -sf ${v} ${d}/usr/lib/libdevmapper.so
  done
  mkdir -p ${SYSROOT_PREFIX}/usr/include ${SYSROOT_PREFIX}/usr/lib/pkgconfig ${INSTALL}/usr/sbin
  cp libdm/libdevmapper.h ${SYSROOT_PREFIX}/usr/include
  cp libdm/libdevmapper.pc ${SYSROOT_PREFIX}/usr/lib/pkgconfig/devmapper.pc
  cp libdm/dm-tools/dmsetup ${INSTALL}/usr/sbin
}
