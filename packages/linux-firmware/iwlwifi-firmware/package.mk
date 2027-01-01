# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2009-2016 Stephan Raue (stephan@openelec.tv)
# Copyright (C) 2017-present Team LibreELEC (https://libreelec.tv)

PKG_NAME="iwlwifi-firmware"
PKG_VERSION="b9cef4c7ac0ce6f004a787ddbfc0c68b88b84c11"
PKG_SHA256="3161b9446c0e29b7718e649bbc822364b0b1261ff47f3561f12b4e524462715c"
PKG_LICENSE="LicenseRef-Free-to-use"
PKG_SITE="https://github.com/LibreELEC/iwlwifi-firmware"
PKG_URL="https://github.com/LibreELEC/iwlwifi-firmware/archive/${PKG_VERSION}.tar.gz"
PKG_DEPENDS_TARGET="toolchain"
PKG_LONGDESC="iwlwifi-firmware: firmwares for various Intel WLAN drivers"
PKG_TOOLCHAIN="manual"

# Use the same reviewed snapshot as the kernel for newer firmware.
# Track it for incremental builds as well as clean images.
if [ "${PROJECT}" = "Generic" ] && [ "${TARGET_ARCH}" = "x86_64" ]; then
  PKG_DEPENDS_UNPACK+=" kernel-firmware"
fi

makeinstall_target() {
  local target="${INSTALL}/$(get_kernel_overlay_dir)/lib/firmware"
  mkdir -p "${target}"
  cp -a firmware/. "${target}/"

  if [ "${PROJECT}" = "Generic" ] && [ "${TARGET_ARCH}" = "x86_64" ]; then
    # Match the API requested by each radio. AX210 with GF needs
    # the external PNVM from the same release. Newer devices use
    # the one embedded in the microcode. Keep the AX200 at API 77.
    local source="$(get_build_dir kernel-firmware)/intel/iwlwifi"
    local fw
    for fw in \
      iwlwifi-{so-a0,ma-b0}-{gf-a0,gf4-a0,hr-b0}-89.ucode \
      iwlwifi-ty-a0-gf-a0-89.ucode \
      iwlwifi-{so-a0,ma-b0}-{gf-a0,gf4-a0}.pnvm \
      iwlwifi-ty-a0-gf-a0.pnvm \
      iwlwifi-{bz-b0,sc-a0}-gf-a0-100.ucode \
      iwlwifi-bz-b0-hr-b0-100.ucode \
      iwlwifi-{bz-b0,sc-a0}-wh-b0-c109.ucode \
      iwlwifi-gl-c0-fm-c0-c109.ucode
    do
      [ -f "${source}/${fw}" ] && [ ! -L "${source}/${fw}" ] ||
        die "iwlwifi-firmware: missing regular file ${fw}"
      install -m 0644 "${source}/${fw}" "${target}/${fw}" ||
        die "iwlwifi-firmware: failed to install ${fw}"
    done
  fi
}
