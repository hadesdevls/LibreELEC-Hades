# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades

# What asks an AV receiver or a soundbar of the home what it plays, for the player to show it: a small program with a user
# of its own that can reach the home network and nothing else, no files and no other device.
#
# Nothing runs until the player asks: hades-near.socket has no process, and hades-near@.service is one for each question of
# the player's, which ends with its answer.

PKG_NAME="hades-near"
PKG_VERSION="1.0"
PKG_LICENSE="GPL-2.0-or-later"
PKG_SITE=""
PKG_URL=""
PKG_DEPENDS_TARGET="toolchain libseccomp"
# libseccomp is not installed to the sysroot (its recipe): its library and headers are found here
PKG_DEPENDS_CONFIG="libseccomp"
PKG_SECTION="mediacenter"
PKG_LONGDESC="The isolated program that asks an AV receiver or a soundbar (Denon, Marantz, Onkyo, Pioneer, Integra, Yamaha, Sonos, Anthem, Arcam, JBL Synthesis) what sound it gets and how it plays it."
PKG_TOOLCHAIN="manual"

make_target() {
  mkdir -p ${PKG_BUILD}
  ${CC} ${CPPFLAGS} ${CFLAGS} -std=gnu17 -D_GNU_SOURCE $(${PKG_CONFIG} --cflags libseccomp) \
    -Wall -Wextra -Wshadow -Wformat=2 -Werror ${PKG_DIR}/sources/*.c \
    ${LDFLAGS} $(${PKG_CONFIG} --libs libseccomp) -o ${PKG_BUILD}/hades-near
}

makeinstall_target() {
  # system.d/ of this package is installed by the build system
  mkdir -p ${INSTALL}/usr/lib/hades-near
    install -m 0755 ${PKG_BUILD}/hades-near ${INSTALL}/usr/lib/hades-near/
}

post_install() {
  # a user of its own: nothing else runs as it, and it owns nothing
  add_group hadesnear 970
  add_user hadesnear x 970 970 "What the receiver plays" "/" "/bin/false"
  enable_service hades-near.socket
}
