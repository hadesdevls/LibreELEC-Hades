# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades

# The languages of Kodi, so that a first start without a network speaks the one that is chosen: the language add-ons of
# Kodi's own repository, of one commit of its branch for this series (Kodi v22 reads those of v21: "omega" has them, and
# "piers" has none). They are texts: no code, and languages.py stops the build at anything else.
#
# They go beside the add-ons and not among them (xbmc/addons/BuildLanguages.h): Kodi reads the one that it speaks, and
# takes a newer one from its repository as always. update.py says what changes with a newer commit, and docs/languages.md
# how it is done in each release.

PKG_NAME="hades-languages"
PKG_VERSION="00eecf3a3970288b36b6a9edc4eb79e9fcc8ec18"
PKG_SHA256="b8a7a4519202509d2768563720cd4f070a4dd6497853d3e4c3ae60eb25cfa3e8"
PKG_LICENSE="GPL-2.0-or-later"
PKG_SITE="https://github.com/xbmc/repo-resources"
PKG_URL="https://github.com/xbmc/repo-resources/archive/${PKG_VERSION}.tar.gz"
PKG_DEPENDS_TARGET="toolchain Python3:host"
PKG_SECTION="mediacenter"
PKG_LONGDESC="The language add-ons of Kodi, in the image: Kodi in 79 languages besides English without a network."
PKG_TOOLCHAIN="manual"

# how many languages that commit has: one that goes missing upstream is not lost without anybody seeing it
PKG_HADES_LANGUAGES="79"

makeinstall_target() {
  local to=${INSTALL}/usr/share/kodi/system/language-addons
  mkdir -p ${to}
  "${TOOLCHAIN}/bin/python3" -I -B ${PKG_DIR}/languages.py ${PKG_BUILD} ${to} ${PKG_HADES_LANGUAGES} ||
    die "hades-languages: the languages are not as they should be"
}
