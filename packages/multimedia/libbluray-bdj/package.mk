# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2019-present Team LibreELEC (https://libreelec.tv)
# Copyright (C) 2026-present Hades

# The Java part of libbluray for BD-J menus: libbluray-j2se-<version>.jar and
# libbluray-awt-j2se-<version>.jar in /usr/share/java, where the library looks for them
# (../share/java next to it). Only the isolated service of hades-bdj runs them, with the runtime of
# openjdk: libbluray loads no JVM in any other process (bdj_sandbox_check), and that service has its
# JAVA_HOME set and no access to /storage, where an add-on with a Java runtime would be.
#
# libbluray takes only the jar of its own version, because the two halves call each other by
# signature (1.5.0 changed the constructor of org.videolan.TIMark that the native side calls). So
# the jar is built here from the archive and the patches of packages/multimedia/libbluray: the
# version in its name and its Java code are those of the library of the image.
#
# It is compiled by the javac of openjdk, and no Java of the build host takes part. openjdk is
# built before this package; the JDK that it makes for the build host on the way (buildjdk) has the
# compiler, and the one of the image leaves its classes in jdk/modules. The compiler takes those
# instead of its own, which are not all the modules: libbluray's java.awt, java.io and sun classes
# go inside those of the runtime (--patch-module) and extend or call internal classes of it. If one
# is not there any more, the build stops, not a disc.
#
# The class files are of version 52 (Java 8), the oldest that this javac makes, and the one that
# libbluray's meson.build chooses for a javac as new as this. build.xml, which needs ant (and ant
# needs a Java with more modules than that JDK has), is not used: what it does is done here, and the
# build stops if it changes.

. $(get_pkg_directory libbluray)/package.mk
# libbluray's recipe sets the meson options of the library. This package is built by hand
# (PKG_TOOLCHAIN="manual"), and LibreELEC stops a manual build if an option of another toolchain is
# defined at all (check_toolchain_config in config/functions), so they are taken out, not emptied
unset PKG_MESON_OPTS_TARGET

# the archive of libbluray, as its recipe names it (before its name changes to this package's)
PKG_SOURCE_NAME_LIBBLURAY="${PKG_URL##*/}"

PKG_NAME="libbluray-bdj"
PKG_LICENSE="LGPL-2.1-or-later AND BSD-3-Clause"
PKG_LONGDESC="The Java part of libbluray for BD-J menus, built from the archive and patches of libbluray."
PKG_URL=""
PKG_DEPENDS_TARGET="toolchain openjdk"
# (libbluray's, for its host program)
PKG_DEPENDS_CONFIG=""
PKG_DEPENDS_UNPACK+=" libbluray"
# compiled again when openjdk changes
PKG_NEED_UNPACK+=" $(get_pkg_directory openjdk)"
PKG_PATCH_DIRS+=" $(get_pkg_directory libbluray)/patches"
PKG_TOOLCHAIN="manual"
PKG_BUILD_FLAGS="-sysroot"

# build.xml of libbluray 1.5.2 (with the patches): the options of javac, the sources and what goes
# into each jar. When it changes, what make_target and jar-of-classes.py do has to be reviewed.
HADES_BDJ_BUILD_XML="58d6bd0cf1c796b7dc937a8350b87b117c6ef6633849c179b4c38ecd56c186aa"
# Java 8, and nothing newer
HADES_BDJ_CLASS=52
# the modules whose classes libbluray's Java code uses, with what they require: those of the runtime
# (HADES_OPENJDK_MODULES in openjdk's recipe) without the two that only have data
HADES_BDJ_MODULES="java.base java.datatransfer java.desktop java.logging java.prefs java.rmi java.xml"

unpack() {
  local archive="${SOURCES}/libbluray/${PKG_SOURCE_NAME_LIBBLURAY}"
  # the archive that libbluray's recipe verified when it was downloaded, checked again here
  echo "${PKG_SHA256}  ${archive}" | sha256sum -c --quiet - ||
    die "libbluray-bdj: ${archive} is not the archive of libbluray ${PKG_VERSION}"
  mkdir -p ${PKG_BUILD}
  tar --strip-components=1 -xf "${archive}" -C ${PKG_BUILD}
}

make_target() {
  local jdk="$(get_build_dir openjdk)/.${TARGET_NAME}" src="${PKG_BUILD}/src/libbluray/bdj"
  local out="${PKG_BUILD}/.hades-classes" m classes=""

  echo "${HADES_BDJ_BUILD_XML}  ${src}/build.xml" | sha256sum -c --quiet - ||
    die "libbluray-bdj: ${src}/build.xml changed: review what this recipe does in its place"
  [ -x "${jdk}/buildjdk/jdk/bin/javac" ] || die "libbluray-bdj: openjdk left no javac in ${jdk}/buildjdk"
  for m in ${HADES_BDJ_MODULES}; do
    [ -f "${jdk}/jdk/modules/${m}/module-info.class" ] || die "libbluray-bdj: openjdk left no classes of ${m}"
    classes+="${classes:+:}${jdk}/jdk/modules/${m}"
  done

  # all the sources of build.xml (the J2SE ones, and ASM), compiled together, in the same order
  # always. The two jars are made of the same classes.
  rm -rf "${out}"
  mkdir -p "${out}"
  ( cd "${PKG_BUILD}"
    LC_ALL=C find contrib/asm/src src/libbluray/bdj/java src/libbluray/bdj/java-j2se \
      src/libbluray/bdj/java-build-support -name '*.java' | LC_ALL=C sort >"${out}.sources" )
  [ -s "${out}.sources" ] || die "libbluray-bdj: no Java sources in ${PKG_BUILD}"
  ( cd "${PKG_BUILD}"
    LC_ALL=C.UTF-8 "${jdk}/buildjdk/jdk/bin/javac" -g -encoding UTF-8 -proc:none -nowarn \
      -source 8 -target 8 -Xlint:-options,-removal -XDignore.symbol.file \
      -bootclasspath "${classes}" -d "${out}" "@${out}.sources" ) ||
    die "libbluray-bdj: the Java part of libbluray did not compile"
}

makeinstall_target() {
  local version date which jar
  # the version that the library looks for in the name of the jar (its meson.build, patched)
  version="$(sed -n "s/^ *version: '\([0-9.]*\)',$/\1/p" ${PKG_BUILD}/meson.build | head -n 1)"
  [ -n "${version}" ] || die "libbluray-bdj: no version in ${PKG_BUILD}/meson.build"
  # every entry of the jars gets the date of the files of libbluray's archive (the newest one), so
  # that two builds give the same bytes
  date="$(tar -tvjf "${SOURCES}/libbluray/${PKG_SOURCE_NAME_LIBBLURAY}" | awk '{print $4}' | sort | tail -n 1)"
  mkdir -p ${INSTALL}/usr/share/java
  for which in bdj awt; do
    jar="libbluray-j2se-${version}.jar"
    [ "${which}" = "awt" ] && jar="libbluray-awt-j2se-${version}.jar"
    python3 -I ${PKG_DIR}/scripts/jar-of-classes.py \
      "${PKG_BUILD}/.hades-classes" "${INSTALL}/usr/share/java/${jar}" "${date}" "${HADES_BDJ_CLASS}" "${which}" ||
      die "libbluray-bdj: ${jar} could not be written"
  done

  # The jar holds ASM (contrib/asm of libbluray's archive), whose BSD licence asks for its notice to go with
  # the binary: its own text, with its copyright line (licenses/BSD-3-Clause.txt is the generic one).
  [ -f ${PKG_BUILD}/contrib/asm/LICENSE.txt ] || die "libbluray-bdj: no contrib/asm/LICENSE.txt"
  mkdir -p ${INSTALL}/usr/share/licenses/${PKG_NAME}
    cp -p ${PKG_BUILD}/contrib/asm/LICENSE.txt ${INSTALL}/usr/share/licenses/${PKG_NAME}/ASM-LICENSE.txt
}
