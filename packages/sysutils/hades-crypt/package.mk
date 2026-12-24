# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades

PKG_NAME="hades-crypt"
PKG_VERSION="1"
PKG_LICENSE="GPL-2.0-or-later"
PKG_SITE=""
PKG_URL=""
PKG_DEPENDS_TARGET="toolchain Python3 cryptsetup e2fsprogs hades-verity libdevmapper"
PKG_LONGDESC="A storage that a person chose to encrypt (System > Encryption; off as it comes, and then nothing of this runs): it is opened before anything mounts it, by the TPM of the computer, a PIN or the recovery key; one that has data is encrypted, and the encryption taken off, without losing any of it wherever the power goes (scripts/hades-crypt says how). The format is LUKS2, which any Linux with cryptsetup opens with the recovery key."
PKG_TOOLCHAIN="manual"

makeinstall_target() {
  mkdir -p ${INSTALL}/usr/lib/libreelec
  cp ${PKG_DIR}/scripts/hades-crypt ${INSTALL}/usr/lib/libreelec
  chmod 0755 ${INSTALL}/usr/lib/libreelec/hades-crypt
}
