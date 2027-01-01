# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades

# "Hades in your browser": the TV controlled from a page in a phone's browser. The page (page/), and the program that
# gives it to browsers of the home network and hands what they send to the player (sources/hades-web.c), as a user of
# its own that can do nothing else. The keys, the permissions and the orders are the player's (Kodi's
# xbmc/network/hadesweb).
#
# While the player does not answer, hades-rescue does: the same lock, from the sources of Kodi, whose package builds it.
# What it can have done to the system is in scripts/rescue-do.
#
# Off by default. The player starts hades-web.socket when its setting is on (services.hadesweb) and stops it when it is
# off; with the system it starts only where the player left written that it is on.
#
# hades-key.service and what it starts are for a TV that shows nothing and no phone that was let in before: the same two
# programs, behind a door of their own that is there only while there is a key (scripts/rescue-key).

PKG_NAME="hades-web"
PKG_VERSION="1.0"
PKG_LICENSE="GPL-2.0-or-later AND MIT"
PKG_SITE=""
PKG_URL=""
PKG_DEPENDS_TARGET="toolchain libmicrohttpd libseccomp Python3:host"
# the keys and the boxes of the page: a browser has its own only for a page that comes over https (noble.py)
PKG_DEPENDS_UNPACK="noble-curves noble-ciphers noble-hashes"
# libseccomp is not installed to the sysroot (its recipe): its library and headers are found here
PKG_DEPENDS_CONFIG="libseccomp"
PKG_SECTION="mediacenter"
PKG_LONGDESC="The page to control the TV from a phone's browser, and the isolated program that gives it."
PKG_TOOLCHAIN="manual"

make_target() {
  ${CC} ${CPPFLAGS} ${CFLAGS} -std=gnu17 -D_GNU_SOURCE -Wall -Wextra -Wshadow -Wformat=2 -Werror \
    ${PKG_DIR}/sources/hades-web.c ${LDFLAGS} -lmicrohttpd $(${PKG_CONFIG} --cflags --libs libseccomp) -o ${PKG_BUILD}/hades-web
}

makeinstall_target() {
  # system.d/ and tmpfiles.d/ of this package are installed by the build system
  mkdir -p ${INSTALL}/usr/lib/hades-web ${INSTALL}/usr/share/hades-web/lang
    install -m 0755 ${PKG_BUILD}/hades-web ${INSTALL}/usr/lib/hades-web/
    install -m 0644 ${PKG_DIR}/scripts/rescue-do ${PKG_DIR}/scripts/rescue-key ${INSTALL}/usr/lib/hades-web/
    install -m 0644 ${PKG_DIR}/page/*.* ${INSTALL}/usr/share/hades-web/
    install -m 0644 ${PKG_DIR}/page/lang/* ${INSTALL}/usr/share/hades-web/lang/
    "${TOOLCHAIN}/bin/python3" -I -B ${PKG_DIR}/noble.py $(get_build_dir noble-curves) $(get_build_dir noble-ciphers) \
      $(get_build_dir noble-hashes) ${INSTALL}/usr/share/hades-web/noble.js || die "hades-web: the library of the page cannot be made"
    # the letters of the page are those of Hades everywhere else (Jost, OFL-1.1)
    install -m 0644 $(get_pkg_directory kodi)/brand/src/Jost-VariableFont_wght.ttf ${INSTALL}/usr/share/hades-web/jost.ttf
    # and each file packed beside it: a phone brings a third of the bytes
    find ${INSTALL}/usr/share/hades-web -type f -exec gzip -9 -n -k {} + || die "hades-web: the files of the page cannot be packed"
    # the same files, for a client that is not a browser: Kodi gives them through its closed channel, by this list
    "${TOOLCHAIN}/bin/python3" -I -B ${PKG_DIR}/page-list.py ${INSTALL}/usr/share/hades-web ${INSTALL}/usr/lib/hades-web/page.list || \
      die "hades-web: the list of the files of the page cannot be made"
    chmod 0644 ${INSTALL}/usr/lib/hades-web/page.list

  mkdir -p ${INSTALL}/usr/share/licenses/noble
    local p
    for p in curves ciphers hashes; do
      install -m 0644 $(get_build_dir noble-${p})/LICENSE ${INSTALL}/usr/share/licenses/noble/LICENSE-${p}
    done
}

post_install() {
  # a user of its own: nothing else runs as it, and it owns nothing
  add_group hadesweb 974
  add_user hadesweb x 974 974 "The page for a phone" "/run/hades-web" "/bin/false"
  # ... and who answers while the player does not is another one: neither can touch what is of the other
  add_group hadesrescue 973
  add_user hadesrescue x 973 973 "The page for a phone, without the player" "/run/hades-rescue" "/bin/false"

  # ... and one who can answer a phone that nobody let in, with a key made on another computer, is a third
  add_group hadeskey 971
  add_user hadeskey x 971 971 "The page for a phone with a key" "/run/hades-key" "/bin/false"

  enable_service hades-web.socket
  enable_service hades-key.service
}
