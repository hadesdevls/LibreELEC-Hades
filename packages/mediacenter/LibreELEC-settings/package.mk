# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2009-2016 Stephan Raue (stephan@openelec.tv)
# Copyright (C) 2017-present Team LibreELEC (https://libreelec.tv)

PKG_NAME="LibreELEC-settings"
PKG_VERSION="2dce34b4e9de85e20d25284992dd80d27d36ad67"
PKG_SHA256="aed64aa3abfc77acc8b63bee8a75f6c360eed3372a1484fae85ca208ce2d2e93"
PKG_LICENSE="GPL-2.0-or-later"
PKG_SITE="https://libreelec.tv"
PKG_URL="https://github.com/LibreELEC/service.libreelec.settings/archive/${PKG_VERSION}.tar.gz"
PKG_DEPENDS_TARGET="toolchain Python3 connman dbussy"
# Hades: the clips of "Check this setup" (System > Check this setup, LibreELEC-settings-9050), made at
# build time with x265 for the build host, which the tree has for x86_64 and aarch64
if [ "${TARGET_ARCH}" = "x86_64" ]; then
  PKG_DEPENDS_TARGET+=" hades-check"
fi
# Hades: the update channel of LibreELEC Hades, which the add-on reads (hades-update-channel)
PKG_DEPENDS_TARGET+=" hades-update-channel"
PKG_LONGDESC="LibreELEC-settings: is a settings dialog for LibreELEC"

PKG_MAKE_OPTS_TARGET="ADDON_VERSION=${OS_VERSION} \
                      DISTRONAME=${DISTRONAME} \
                      ROOT_PASSWORD=${ROOT_PASSWORD}"

if [ "${DISPLAYSERVER}" = "x11" ]; then
  PKG_DEPENDS_TARGET+=" setxkbmap"
else
  PKG_DEPENDS_TARGET+=" bkeymaps"
fi

post_makeinstall_target() {
  mkdir -p ${INSTALL}/usr/lib/libreelec
    cp ${PKG_DIR}/scripts/* ${INSTALL}/usr/lib/libreelec
    sed -e "s/@DISTRONAME@/${DISTRONAME}/g" \
      -i ${INSTALL}/usr/lib/libreelec/backup-restore
    sed -e "s/@DISTRONAME@/${DISTRONAME}/g" \
      -i ${INSTALL}/usr/lib/libreelec/factory-reset

  ADDON_INSTALL_DIR=${INSTALL}/usr/share/kodi/addons/service.libreelec.settings

  # Hades: the two pictures of the add-on that carry the logo of LibreELEC and its words "Just
  # enough OS for KODI" are the build's own (packages/mediacenter/kodi/brand/README.md): this is not
  # LibreELEC's build, and it does not show itself as Kodi.
  for f in logo.png wizard.png; do
    [ -f ${ADDON_INSTALL_DIR}/resources/skins/Default/media/${f} ] || die "LibreELEC-settings: its picture ${f} is not where it was"
    cp ${PKG_DIR}/brand/${f} ${ADDON_INSTALL_DIR}/resources/skins/Default/media/${f}
  done
  # Hades: the two looks as the question of LibreELEC-settings-9926 shows them (what is on their
  # screens was drawn for these pictures), and their round corners
  for f in skin-estuary.jpg skin-hades.jpg skin-mask.png; do
    cp ${PKG_DIR}/brand/${f} ${ADDON_INSTALL_DIR}/resources/skins/Default/media/${f}
  done
  python_compile ${ADDON_INSTALL_DIR}/resources/lib/
}

post_install() {
  enable_service backup-restore.service
  enable_service factory-reset.service
  # Hades: puts back the sound settings that Check this setup changed for a moment, when Kodi stopped while
  # its sounds played (it runs nothing unless the check left its journal)
  enable_service hades-check-restore.service
}
