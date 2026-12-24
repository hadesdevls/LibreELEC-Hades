# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades

PKG_NAME="pefile-oleaut32"
PKG_VERSION="2024.8.26"
PKG_SHA256="d3199a7ea2f1ef42a93cb8b20acc752de67789671cb4248584e2b43f441e5aaf"
PKG_LICENSE="MIT"
PKG_SITE="https://github.com/erocarrera/pefile"
PKG_URL="https://raw.githubusercontent.com/erocarrera/pefile/4b3b1e2e568a88d4f1897d694d684f23d9e270c4/ordlookup/oleaut32.py"
PKG_SOURCE_NAME="${PKG_NAME}-${PKG_VERSION}.py"
PKG_LONGDESC="OLE Automation ordinal names for pefile"
PKG_TOOLCHAIN="manual"

unpack() {
  local src="${SOURCES}/${PKG_NAME}/${PKG_SOURCE_NAME}"
  [[ -f "${src}" && ! -L "${src}" ]] || die "${PKG_NAME}: expected one regular file"
  install -Dm644 "${src}" "${PKG_BUILD}/input/${PKG_URL##*/}"
}
