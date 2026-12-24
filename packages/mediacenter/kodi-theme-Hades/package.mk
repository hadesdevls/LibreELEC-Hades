# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades

PKG_NAME="kodi-theme-Hades"
PKG_VERSION="1.0.0"
PKG_LICENSE="GPL-2.0-only AND CC-BY-SA-4.0 AND Apache-2.0 AND OFL-1.1 AND GPL-2.0-or-later"
PKG_SITE="https://github.com/hadesdevls/LibreELEC-Hades"
PKG_URL=""
PKG_DEPENDS_TARGET="kodi kodi-theme-Estuary Python3:host"
PKG_DEPENDS_UNPACK="kodi"
# Changes to Generic's Kodi patches can also change the base skin.
PKG_NEED_UNPACK="${PROJECT_DIR}/${PROJECT}/patches/kodi"
PKG_LONGDESC="Optional Hades skin for Kodi, based on Estuary."
PKG_TOOLCHAIN="manual"

makeinstall_target() {
  "${TOOLCHAIN}/bin/python3" -I -B "${PKG_DIR}/stage.py" install \
    "$(get_install_dir kodi)/.noinstall/skin.estuary" \
    "$(get_pkg_directory kodi)/brand" \
    "${INSTALL}/usr/share/kodi/addons/skin.hades" || die "Could not install the Hades skin"
}
