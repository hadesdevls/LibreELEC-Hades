# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades

# Only a source for hades-meter: the drivers of the colour meters it knows (spectro/i1d3.c, spyd2.c, spydX.c,
# spydX2.c and colorhug.c) and the headers that they include. Nothing else of it is built, and no script of it runs. Those files are
# GPL-2.0-or-later (cgats/cgats.h, cgats/pars.h and spectro/xdg_bds.h, MIT); most of the rest, and the spectra and
# tables of ref/, are AGPL-3.0, and nothing of them goes into the image: the test hades-meter (tools/regress) has the
# list, file by file, of what hades-meter takes, and fails if it takes anything else.
#
# Debian's copy of the source, without the firmware and the libraries that the original brings (its address has a date
# in it: it does not change).
#
# The codes that the i1Display meters ask for are in no image and in no archive that Hades gives: without_codes.py takes
# them out before anything reads them, and makes the copy of the archive that goes with the sources of a release, always
# the same bytes. With that copy in place of the original, under the same name, the source and the program are the same.

PKG_NAME="argyll"
PKG_VERSION="3.5.0"
PKG_SHA256="34144953b2d33133f95955d2a2c13402a879cc9361925bc478910ed5e72d9598"
PKG_LICENSE="GPL-2.0-or-later AND MIT"
PKG_SITE="https://www.argyllcms.com"
PKG_URL="https://snapshot.debian.org/archive/debian/20260707T142919Z/pool/main/a/argyll/argyll_${PKG_VERSION}+repack.orig.tar.xz"
PKG_SOURCE_NAME="${PKG_NAME}-${PKG_VERSION}.tar.xz"
PKG_SOURCE_DIR="Argyll_V${PKG_VERSION}"
PKG_LONGDESC="ArgyllCMS, the colour management system: the drivers of colour meters for hades-meter"
PKG_TOOLCHAIN="manual"

post_unpack() {
  python3 -I -B ${PKG_DIR}/without_codes.py --tree ${PKG_BUILD} ${SOURCES}/${PKG_NAME}/${PKG_SOURCE_NAME} ${PKG_SHA256} ||
    die "${PKG_NAME}: its source is not as it was read (without_codes.py)"
}
