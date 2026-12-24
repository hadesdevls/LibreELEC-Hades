# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026-present Hades

# Hades: a storage that somebody chose to encrypt (off by default; nothing here runs without it). The init runs it from
# SYSTEM before it hands over: hades-crypt (packages/sysutils/hades-crypt) says how. The format is LUKS2, which any Linux
# with cryptsetup opens with the recovery key. Without what it does not use: the tokens of other programs, the hardware
# encryption of OPAL drives, integritysetup, veritysetup (SYSTEM is checked by hades-verity) and the manual pages.
# LUKS2 reencryption stays: it encrypts a storage that has data, and takes the encryption off.

PKG_NAME="cryptsetup"
PKG_VERSION="2.8.9"
PKG_SHA256="8667085a4f59174928948b501b4a2a68f7f1cce1cfe46170b8f40fa6534742b3"
PKG_LICENSE="GPL-2.0-or-later AND LGPL-2.1-or-later WITH cryptsetup-OpenSSL-exception AND Apache-2.0"
PKG_SITE="https://gitlab.com/cryptsetup/cryptsetup"
PKG_URL="https://www.kernel.org/pub/linux/utils/cryptsetup/v$(get_pkg_version_maj_min)/${PKG_NAME}-${PKG_VERSION}.tar.xz"
PKG_DEPENDS_TARGET="toolchain json-c libdevmapper openssl popt util-linux"
PKG_LONGDESC="Disk encryption with dm-crypt, in the LUKS2 format."
PKG_TOOLCHAIN="meson"

PKG_MESON_OPTS_TARGET="-Dargon-implementation=internal \
                       -Dasciidoc=disabled \
                       -Dblkid=true \
                       -Dcrypto-backend=openssl \
                       -Dcryptsetup=true \
                       -Dexternal-tokens=false \
                       -Dfuzz-targets=false \
                       -Dhw-opal=false \
                       -Dintegritysetup=false \
                       -Dkernel_crypto=true \
                       -Dkeyring=true \
                       -Dluks2-reencryption=true \
                       -Dnls=false \
                       -Dpasswdqc=false \
                       -Dpwquality=false \
                       -Dssh-token=false \
                       -Dstatic-cryptsetup=false \
                       -Dudev=false \
                       -Dveritysetup=false"

make_target() {
  # (not its tests)
  ninja ${NINJA_OPTS} src/cryptsetup
}

makeinstall_target() {
  mkdir -p ${INSTALL}/usr/sbin ${INSTALL}/usr/lib
  cp src/cryptsetup ${INSTALL}/usr/sbin
  cp -P lib/libcryptsetup.so.12 lib/libcryptsetup.so.12.*.0 ${INSTALL}/usr/lib
}
