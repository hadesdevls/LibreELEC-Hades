# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
# Hades: the system checked as it is read, the decisions kept on the boot partition, and the question to a person at the
# computer before anything of the drive runs (src/hades-verity.c and src/hades-ask.c say how and why).

PKG_NAME="hades-verity"
PKG_VERSION="1"
PKG_LICENSE="GPL-2.0-or-later"
PKG_SITE=""
PKG_URL=""
PKG_DEPENDS_TARGET="toolchain"
PKG_DEPENDS_INIT="toolchain"
PKG_LONGDESC="What the init of LibreELEC Hades checks before it runs anything of the drive, with the C library and the kernel alone: hades-verity gives the kernel the hash tree of SYSTEM and its signature (dm-verity: each block is checked when it is read), and reads and writes the decisions of the boot partition in two copies, signed with the Secure Boot key of the computer; hades-ask takes the yes of a person at the computer (its power button, or arrows shown only on the screen)."
PKG_TOOLCHAIN="manual"

verity_compile() {
  local p
  for p in hades-verity hades-ask; do
    ${CC} ${CFLAGS} -std=gnu11 -Wall -Wextra -o "${1}/${p}" ${PKG_DIR}/src/${p}.c ${LDFLAGS} ||
      die "hades-verity: ${p} did not compile"
  done
}

# (the system has hades-verity too: the settings ask it whether a block of SYSTEM did not match)
make_target() {
  mkdir -p ${PKG_BUILD}/target
  verity_compile ${PKG_BUILD}/target
}

makeinstall_target() {
  mkdir -p ${INSTALL}/usr/bin
  cp ${PKG_BUILD}/target/hades-verity ${INSTALL}/usr/bin
  chmod 0755 ${INSTALL}/usr/bin/hades-verity
}

make_init() {
  mkdir -p ${PKG_BUILD}/init
  verity_compile ${PKG_BUILD}/init
}

makeinstall_init() {
  mkdir -p ${INSTALL}/usr/bin
  cp ${PKG_BUILD}/init/hades-verity ${PKG_BUILD}/init/hades-ask ${INSTALL}/usr/bin
  chmod 0755 ${INSTALL}/usr/bin/hades-verity ${INSTALL}/usr/bin/hades-ask
}
