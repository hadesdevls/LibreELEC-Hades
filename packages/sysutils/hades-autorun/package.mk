# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades

PKG_NAME="hades-autorun"
PKG_VERSION="1"
PKG_LICENSE="GPL-2.0-or-later"
PKG_SITE=""
PKG_URL=""
PKG_DEPENDS_TARGET="toolchain Python3"
# (its header for SHA-256)
PKG_NEED_UNPACK="$(get_pkg_directory hades-verity)"
PKG_LONGDESC="What of the storage starts by itself: scripts, units of systemd, rules of the system, tasks of cron, settings that name a command, keys that let someone in, and the add-ons of Kodi that run without being opened (hades-autorun.table lists the places). The init compares it with the list of the last start, kept on the boot partition, and says once what is new, without judging it; the settings show it all (System > Seal > Things that start by themselves) and turn each one off and on, deleting nothing. A start in which nothing changed only adds up what is there (hades-autorun-sum)."
PKG_TOOLCHAIN="manual"

make_target() {
  mkdir -p ${PKG_BUILD}/target
  ${CC} ${CFLAGS} -std=gnu11 -Wall -Wextra -I$(get_pkg_directory hades-verity)/src -o ${PKG_BUILD}/target/hades-autorun-sum \
    ${PKG_DIR}/src/hades-autorun-sum.c ${LDFLAGS} || die "hades-autorun: hades-autorun-sum did not compile"
}

makeinstall_target() {
  mkdir -p ${INSTALL}/usr/lib/libreelec
  cp ${PKG_DIR}/scripts/hades-autorun ${PKG_DIR}/scripts/hades-autorun.table ${PKG_BUILD}/target/hades-autorun-sum \
    ${INSTALL}/usr/lib/libreelec
  chmod 0755 ${INSTALL}/usr/lib/libreelec/hades-autorun ${INSTALL}/usr/lib/libreelec/hades-autorun-sum
  chmod 0644 ${INSTALL}/usr/lib/libreelec/hades-autorun.table
}
