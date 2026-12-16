# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2018-present Team LibreELEC (https://libreelec.tv)

PKG_NAME="memtester"
PKG_VERSION="4.7.1"
PKG_SHA256="e427de663f7bd22d1ebee8af12506a852c010bd4fcbca1e0e6b02972d298b5bb"
PKG_LICENSE="GPL-2.0-only"
PKG_SITE="http://pyropus.ca/software/memtester/"
PKG_URL="https://pyropus.ca/software/memtester/old-versions/memtester-${PKG_VERSION}.tar.gz"
PKG_DEPENDS_TARGET="toolchain"
PKG_LONGDESC="A userspace utility for testing the memory subsystem for faults."
PKG_TOOLCHAIN="manual"

# Hades: memtester is linked with the first line of conf-ld ("$CC -s" after 0001-cross-compile.patch), never with
# LDFLAGS: the flag that binds every symbol at load goes on that line
pre_make_target() {
  sed -i "1s|^[\$]CC -s\$|\$CC -s ${LDFLAGS_OPTIM_BINDNOW}|" ${PKG_BUILD}/conf-ld
  [ "$(head -n 1 ${PKG_BUILD}/conf-ld)" = "\$CC -s ${LDFLAGS_OPTIM_BINDNOW}" ] ||
    die "memtester: the first line of conf-ld is not the link command expected: $(head -n 1 ${PKG_BUILD}/conf-ld)"
}

make_target() {
  make memtester
}

makeinstall_target() {
  mkdir -p ${INSTALL}/usr/bin
  cp memtester ${INSTALL}/usr/bin
}
