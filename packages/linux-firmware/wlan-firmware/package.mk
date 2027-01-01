# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2009-2016 Stephan Raue (stephan@openelec.tv)
# Copyright (C) 2016-present Team LibreELEC (https://libreelec.tv)

PKG_NAME="wlan-firmware"
PKG_VERSION="8c5dcb780a1279bd49ef9385a982d541f49003c8"
PKG_SHA256="56ac4ee77859a33558b536913a237bb9389349c95c905dc0e4dc5fd2ecdb6d5b"
PKG_LICENSE="LicenseRef-Free-to-use"
PKG_SITE="https://github.com/LibreELEC/wlan-firmware"
PKG_URL="https://github.com/LibreELEC/wlan-firmware/archive/${PKG_VERSION}.tar.gz"
PKG_DEPENDS_TARGET="toolchain"
PKG_LONGDESC="wlan-firmware: firmwares for various WLAN drivers"
PKG_TOOLCHAIN="manual"

makeinstall_target() {
  DESTDIR=${INSTALL}/$(get_kernel_overlay_dir) ./install

  # Hades: of the files for the BCM43455, only the values of the MINIX Z83-4, as a file of its own under the name that
  # the driver asks for on that computer. linux-firmware has a newer firmware of the chip (7.45.286, here 7.45.69) with
  # the same file name, in the same folder; and values without the name of a computer would come before those that the
  # UEFI firmware of any other one keeps for its own board (brcmf_fw_request_nvram_done() of brcmfmac).
  local brcm=${INSTALL}/$(get_kernel_overlay_dir)/lib/firmware/brcm/brcmfmac43455-sdio
  rm ${brcm}.MINIX-Z83-4.txt ${brcm}.MINIX-Z83-4.bin ${brcm}.bin
  mv ${brcm}.txt ${brcm}.MINIX-Z83-4.txt

  # The Generic image already gets these two files from kernel-firmware.
  # Keep the board data and Wake-on-WLAN image from this package.
  if [ "${PROJECT}" = "Generic" ] && [ "${TARGET_ARCH}" = "x86_64" ]; then
    local root="${INSTALL}/$(get_kernel_overlay_dir)/lib/firmware"
    rm "${root}/rtlwifi/rtl8192dufw.bin"
    if grep -q '^CONFIG_BRCMFMAC_SDIO=y' "$(kernel_config_path)"; then
      rm "${root}/brcm/brcmfmac43340-sdio.bin"
    fi
  fi
}
