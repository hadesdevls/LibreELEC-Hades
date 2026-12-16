# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades

# The isolated service for the Java (BD-J) menus of Blu-ray discs: the Java code of a disc runs in
# hades-bdj@.service, one instance per disc, never in Kodi's process (Kodi runs as root, and Java
# 24 and later have no security manager). The service's user, its socket, and the file system of the
# discs' persistent storage. The server itself (/usr/lib/hades-bdj/hades-bdj-host) is built with
# libbluray, the Java runtime (/usr/lib/hades-bdj/jre) by openjdk, the jar by libbluray-bdj.
#
# No network (PrivateNetwork=yes) in hades-bdj@.service. BD-Live, the Internet for the Java of a
# disc, is the player's setting (bluray.hadesbdlive, off by default): on, the player connects to
# hades-bdj-net.socket, whose hades-bdj-net@.service reaches IPv4 addresses of the Internet only
# (that unit says how). Names are resolved by the player; the JVM gets them through the resolver of
# the module org.videolan.hades.bdlive (bdlive/, JEP 418), built here with the compiler that openjdk
# makes for the build host on the way, and installed as /usr/lib/hades-bdj/hades-bdlive.jar.
#
# With BD-Live, what a disc downloads is kept from one time it is played to the next in a file system
# of its own, 1 GiB at most, that nothing can run from: /storage/.cache/hades-bdlive/buda.img,
# mounted by hades-bdj-buda.service (as root, before the first disc with BD-Live). The persistent
# storage of every disc (saved games, bookmarks) is one too, of 64 MiB:
# /storage/.cache/hades-bdj/persistent.img, mounted by hades-bdj-persistent.service, which moves into
# it the folder it was before. Both with scripts/hades-bdj-store; scripts/hades-bdj-buda is the name by
# which the player deletes the first ("Delete what BD-Live discs keep").

PKG_NAME="hades-bdj"
PKG_VERSION="1.0"
PKG_LICENSE="GPL-2.0-or-later"
PKG_SITE=""
PKG_URL=""
PKG_DEPENDS_TARGET="libbluray libbluray-bdj openjdk libseccomp"
# the module is made again when the compiler or the script that writes its jar changes
PKG_NEED_UNPACK="$(get_pkg_directory openjdk) $(get_pkg_directory libbluray-bdj)"
PKG_SECTION="mediacenter"
PKG_LONGDESC="The isolated service in which the Java (BD-J) menus of a Blu-ray disc run."
PKG_TOOLCHAIN="manual"

make_target() {
  local jdk="$(get_build_dir openjdk)/.${TARGET_NAME}/buildjdk/jdk" version
  [ -x "${jdk}/bin/javac" ] || die "hades-bdj: openjdk left no javac in ${jdk}"
  # the class files are of the version of that Java, which is the only one that runs them (44 + 27: 71)
  version="$(get_pkg_version openjdk)"
  version="$((44 + ${version%%.*}))"
  rm -rf ${PKG_BUILD}/bdlive
  mkdir -p ${PKG_BUILD}/bdlive/classes
  "${jdk}/bin/javac" -Xlint:all -Werror -d ${PKG_BUILD}/bdlive/classes \
    ${PKG_DIR}/bdlive/module-info.java ${PKG_DIR}/bdlive/org/videolan/hades/bdlive/ResolverProvider.java ||
    die "hades-bdj: the module org.videolan.hades.bdlive did not compile"
  # every entry with the date of the sources of this package, so that two builds give the same bytes
  python3 -I $(get_pkg_directory libbluray-bdj)/scripts/jar-of-classes.py \
    ${PKG_BUILD}/bdlive/classes ${PKG_BUILD}/bdlive/hades-bdlive.jar 2026-11-04 ${version} module ||
    die "hades-bdj: hades-bdlive.jar could not be written"
}

makeinstall_target() {
  # system.d/ and tmpfiles.d/ of this package are installed by the build system
  mkdir -p ${INSTALL}/usr/lib/hades-bdj
    cp -p ${PKG_BUILD}/bdlive/hades-bdlive.jar ${INSTALL}/usr/lib/hades-bdj/
    install -m 0755 ${PKG_DIR}/scripts/hades-bdj-store ${PKG_DIR}/scripts/hades-bdj-buda \
      ${INSTALL}/usr/lib/hades-bdj/
}

post_install() {
  # a user of its own: nothing else runs as it, it owns nothing but the discs' persistent storage
  add_group hadesbdj 975
  add_user hadesbdj x 975 975 "Blu-ray Java menus" "/var/lib/hades-bdj" "/bin/false"
  enable_service hades-bdj.socket
  enable_service hades-bdj-net.socket
}
