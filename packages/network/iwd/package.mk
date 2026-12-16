# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2018-present Team LibreELEC (https://libreelec.tv)

PKG_NAME="iwd"
PKG_VERSION="3.12"
PKG_SHA256="d89a5e45c7180170e19be828f9e944a768c593758094fc57a358d0e7c4cb1a49"
PKG_LICENSE="LGPL-2.1-or-later"
PKG_SITE="https://git.kernel.org/cgit/network/wireless/iwd.git/about/"
PKG_URL="https://www.kernel.org/pub/linux/network/wireless/iwd-${PKG_VERSION}.tar.xz"
PKG_DEPENDS_TARGET="autotools:host gcc:host readline dbus"
PKG_LONGDESC="Wireless daemon for Linux"
PKG_TOOLCHAIN="autotools"
# Hades: stack protector, FORTIFY and full RELRO for a daemon that parses untrusted network
# or radio input
PKG_BUILD_FLAGS="+hardening"

PKG_CONFIGURE_OPTS_TARGET="--enable-client \
                           --enable-monitor \
                           --enable-systemd-service \
                           --enable-dbus-policy \
                           --disable-manual-pages"

pre_configure_target() {
  export LIBS="-lncurses"
}

post_makeinstall_target() {
  # ProtectSystem et al seems to break the service when systemd isn't built with seccomp.
  # investigate this more as it might be a systemd problem or kernel problem
  sed -e 's|^\(PrivateTmp=.*\)$|#\1|g' \
      -e 's|^\(NoNewPrivileges=.*\)$|#\1|g' \
      -e 's|^\(PrivateDevices=.*\)$|#\1|g' \
      -e 's|^\(ProtectHome=.*\)$|#\1|g' \
      -e 's|^\(ProtectSystem=.*\)$|#\1|g' \
      -e 's|^\(ReadWritePaths=.*\)$|#\1|g' \
      -e 's|^\(ProtectControlGroups=.*\)$|#\1|g' \
      -e 's|^\(ProtectKernelModules=.*\)$|#\1|g' \
      -e 's|^\(ConfigurationDirectory=.*\)$|#\1|g' \
      -i ${INSTALL}/usr/lib/systemd/system/iwd.service

  # Hades: Wi-Fi power saving off unless the user turns it on (LibreELEC settings > Network > Wireless Power Saving):
  # wifi-power-save writes the configuration of iwd for the choice before iwd starts
  # (system.d/iwd.service.d/hades-wifi-power-save.conf) and applies a change at once (the settings add-on)
  mkdir -p ${INSTALL}/usr/lib/hades-iwd
  cp ${PKG_DIR}/scripts/wifi-power-save ${INSTALL}/usr/lib/hades-iwd
  chmod 0755 ${INSTALL}/usr/lib/hades-iwd/wifi-power-save
}

post_install() {
  enable_service iwd.service
}
