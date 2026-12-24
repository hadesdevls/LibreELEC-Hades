# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades

PKG_NAME="pefile-license"
PKG_VERSION="2024.8.26"
PKG_SHA256="b44409c067c6da52bfb54bb6624fb11a7b52157c3a13ae1400232f8196e86ad3"
PKG_LICENSE="MIT"
PKG_SITE="https://github.com/erocarrera/pefile"
PKG_URL="https://raw.githubusercontent.com/erocarrera/pefile/4b3b1e2e568a88d4f1897d694d684f23d9e270c4/LICENSE"
PKG_SOURCE_NAME="${PKG_NAME}-${PKG_VERSION}.txt"
PKG_LONGDESC="MIT license for pefile"
PKG_TOOLCHAIN="manual"

unpack() {
  local src="${SOURCES}/${PKG_NAME}/${PKG_SOURCE_NAME}"
  [[ -f "${src}" && ! -L "${src}" ]] || die "${PKG_NAME}: expected one regular file"
  install -Dm644 "${src}" "${PKG_BUILD}/input/${PKG_URL##*/}"
}
