# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades

# What talks to the television of the home for the player: a small program with a user of its own that can reach the home
# network and nothing else, no files and no other device. A close relative of hades-near, which asks the receiver and can
# change nothing; this one can, so it is another program, and it has the keys that the television gave.
#
# Nothing runs until the player asks: hades-tv.socket has no process, and hades-tv@.service is one for each connection of
# the player's, which ends with it.

PKG_NAME="hades-tv"
PKG_VERSION="1.0"
PKG_LICENSE="GPL-2.0-or-later"
PKG_SITE=""
PKG_URL=""
PKG_DEPENDS_TARGET="toolchain libseccomp openssl hades-near"
# libseccomp is not installed to the sysroot (its recipe): its library and headers are found here
PKG_DEPENDS_CONFIG="libseccomp"
PKG_SECTION="mediacenter"
PKG_LONGDESC="The isolated program that controls a television of the home (LG webOS, Samsung, Sony BRAVIA, Google TV of TCL and Hisense, Roku TV) over the network: power, input, volume and, where the television allows it, the picture."
PKG_TOOLCHAIN="manual"

make_target() {
  # what a text of the network may have in it, and what an address of a home is, are those of hades-near: in one place
  local near="$(get_pkg_directory hades-near)/sources"
  mkdir -p ${PKG_BUILD}
  ${CC} ${CPPFLAGS} ${CFLAGS} -std=gnu17 -D_GNU_SOURCE -DOPENSSL_NO_DEPRECATED $(${PKG_CONFIG} --cflags libseccomp) \
    -Wall -Wextra -Wshadow -Wformat=2 -Werror -ffunction-sections -fdata-sections -I${near} \
    ${PKG_DIR}/sources/*.c ${near}/{brands,formats,seek}.c \
    ${LDFLAGS} -Wl,--gc-sections -lssl -lcrypto $(${PKG_CONFIG} --libs libseccomp) -o ${PKG_BUILD}/hades-tv
}

makeinstall_target() {
  # system.d/ of this package is installed by the build system
  mkdir -p ${INSTALL}/usr/lib/hades-tv
    install -m 0755 ${PKG_BUILD}/hades-tv ${INSTALL}/usr/lib/hades-tv/
}

post_install() {
  # a user of its own: nothing else runs as it, and it owns nothing
  add_group hadestv 969
  add_user hadestv x 969 969 "The television of the home" "/" "/bin/false"
  enable_service hades-tv.socket
}
