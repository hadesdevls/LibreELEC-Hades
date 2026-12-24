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

  # Hades: the windows of the add-on are drawn with the build's own pictures (LibreELEC-settings-9973 to 9978;
  # packages/mediacenter/kodi/brand/README.md says how each is made): the logo and the side of the first start, which
  # carried the logo of LibreELEC and its words "Just enough OS for KODI", the ground, the icons and the switches, and
  # the two looks as the question of LibreELEC-settings-9926 shows them, with their round corners
  ADDON_MEDIA_DIR=${ADDON_INSTALL_DIR}/resources/skins/Default/media
  # ... and the pictures of the add-on that nothing in it names now go. icon.png and fanart.png, of addon.xml, stay
  for f in arrowdown.png bg.jpg black-back.png bt.png bt-audio-card.png bt-audio-headphones.png bt-audio-headset.png \
           bt-camera-photo.png bt-camera-video.png bt-computer.png bt-input-gaming.png bt-input-keyboard.png \
           bt-input-mouse.png bt-input-tablet.png bt-modem.png bt-phone.png bt-printer.png button-fo.png \
           button-nofo.png connected.png dialog-bg.png dialog-bg-solid.png do.png eth.png favorite.png floor.png \
           focus.png icon_button_back.png key.png logo.png radio-button-off.png radio-button-on.png separator.png \
           separator-grey.png unlock.png vpn.png wizard.png wlan.png; do
    [ -f ${ADDON_MEDIA_DIR}/${f} ] || die "LibreELEC-settings: its picture ${f} is not where it was"
    rm ${ADDON_MEDIA_DIR}/${f}
  done
  cp ${PKG_DIR}/brand/*.jpg ${PKG_DIR}/brand/*.png ${PKG_DIR}/brand/media/*.png ${ADDON_MEDIA_DIR}

  python_compile ${ADDON_INSTALL_DIR}/resources/lib/
}

post_install() {
  enable_service backup-restore.service
  enable_service factory-reset.service
  # Hades: puts back the sound settings that Check this setup changed for a moment, when Kodi stopped while
  # its sounds played (it runs nothing unless the check left its journal)
  enable_service hades-check-restore.service
}
