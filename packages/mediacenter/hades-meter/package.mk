# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades

# What reads a colour meter that is plugged in, for the player to calibrate the display with it: five drivers of
# ArgyllCMS inside a small program (sources/hades-meter.c) with a user of its own that can open those meters and nothing
# else, no network and no files.
#
# Nothing runs until the player asks: hades-meter.socket has no process, and hades-meter@.service is one for each
# connection of the player's, which ends with it.

PKG_NAME="hades-meter"
PKG_VERSION="1.0"
PKG_LICENSE="GPL-2.0-or-later AND MIT"
PKG_SITE=""
PKG_URL=""
PKG_DEPENDS_TARGET="toolchain libseccomp"
PKG_DEPENDS_UNPACK="argyll"
# libseccomp is not installed to the sysroot (its recipe): its library and headers are found here
PKG_DEPENDS_CONFIG="libseccomp"
PKG_SECTION="mediacenter"
PKG_LONGDESC="The isolated program that reads a USB colour meter (i1Display Pro and ColorMunki Display, Spyder3, Spyder4, Spyder5, SpyderX, SpyderX2, Spyder 2024, ColorHug) for the player's calibration."
PKG_TOOLCHAIN="manual"

# the five drivers, as they are (argyll's patches apart)
HADES_METER_DRIVERS="i1d3 spyd2 spydX spydX2 colorhug"

make_target() {
  local a=$(get_build_dir argyll) f
  local options="-std=gnu17 -D_GNU_SOURCE -DSALONEINSTLIB -I${PKG_DIR}/sources/include -I${PKG_DIR}/sources"
  options+=" -isystem ${a}/spectro -isystem ${a}/xicc -isystem ${a}/cgats -isystem ${a}/numlib"

  mkdir -p ${PKG_BUILD}/objects
  for f in ${HADES_METER_DRIVERS}; do
    ${CC} ${CPPFLAGS} ${CFLAGS} ${options} -w -c ${a}/spectro/${f}.c -o ${PKG_BUILD}/objects/driver-${f}.o
  done
  # (the headers of the drivers declare two functions that they never have)
  for f in ${PKG_DIR}/sources/*.c; do
    ${CC} ${CPPFLAGS} ${CFLAGS} ${options} $(${PKG_CONFIG} --cflags libseccomp) \
      -Wall -Wextra -Wshadow -Wformat=2 -Wno-unused-function -Werror -c ${f} -o ${PKG_BUILD}/objects/$(basename ${f} .c).o
  done
  ${CC} ${CFLAGS} ${PKG_BUILD}/objects/*.o ${LDFLAGS} $(${PKG_CONFIG} --libs libseccomp) -lm -o ${PKG_BUILD}/hades-meter
}

makeinstall_target() {
  # system.d/ and udev.d/ of this package are installed by the build system
  mkdir -p ${INSTALL}/usr/lib/hades-meter ${INSTALL}/usr/share/licenses/argyll
    install -m 0755 ${PKG_BUILD}/hades-meter ${INSTALL}/usr/lib/hades-meter/
    install -m 0644 $(get_build_dir argyll)/License2.txt $(get_build_dir argyll)/cgats/License4.txt ${INSTALL}/usr/share/licenses/argyll/
}

post_install() {
  # a user of its own: nothing else runs as it, and it owns nothing but the meters (udev.d/70-hades-meter.rules)
  add_group hadesmeter 972
  add_user hadesmeter x 972 972 "Colour meters" "/" "/bin/false"
  enable_service hades-meter.socket
}
