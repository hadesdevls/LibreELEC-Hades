# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2009-2016 Stephan Raue (stephan@openelec.tv)
# Copyright (C) 2018-present Team LibreELEC (https://libreelec.tv)

PKG_NAME="busybox"
PKG_VERSION="1.38.0"
PKG_SHA256="34f9ea6ff8636f2c9241153b9114eefa9e65674a45318ae1ef95bb5f31c53bb2"
PKG_LICENSE="GPL-2.0-only"
PKG_SITE="http://www.busybox.net"
PKG_URL="https://busybox.net/downloads/${PKG_NAME}-${PKG_VERSION}.tar.bz2"
PKG_DEPENDS_TARGET="toolchain libtirpc"
PKG_DEPENDS_INIT="toolchain libtirpc"
PKG_LONGDESC="BusyBox combines tiny versions of many common UNIX utilities into a single small executable."
PKG_BUILD_FLAGS="-parallel +lto +size"

pre_build_target() {
  PKG_MAKE_OPTS_TARGET="ARCH=${TARGET_ARCH} \
                        HOSTCC=${HOST_CC} \
                        CROSS_COMPILE=${TARGET_PREFIX} \
                        KBUILD_VERBOSE=1 \
                        install"

  mkdir -p ${PKG_BUILD}/.${TARGET_NAME}
  cp -RP ${PKG_BUILD}/* ${PKG_BUILD}/.${TARGET_NAME}
}

pre_build_init() {
  PKG_MAKE_OPTS_INIT="ARCH=${TARGET_ARCH} \
                      HOSTCC=${HOST_CC} \
                      CROSS_COMPILE=${TARGET_PREFIX} \
                      KBUILD_VERBOSE=1 \
                      install"

  mkdir -p ${PKG_BUILD}/.${TARGET_NAME}-init
  cp -RP ${PKG_BUILD}/* ${PKG_BUILD}/.${TARGET_NAME}-init
}

configure_target() {
  cd ${PKG_BUILD}/.${TARGET_NAME}
    find_file_path config/busybox-target.conf
    cp ${FOUND_PATH} .config

    # set install dir
    sed -i -e "s|^CONFIG_PREFIX=.*$|CONFIG_PREFIX=\"${INSTALL}/usr\"|" .config

    if [ ! "${CRON_SUPPORT}" = "yes" ]; then
      sed -i -e "s|^CONFIG_CROND=.*$|# CONFIG_CROND is not set|" .config
      sed -i -e "s|^CONFIG_FEATURE_CROND_D=.*$|# CONFIG_FEATURE_CROND_D is not set|" .config
      sed -i -e "s|^CONFIG_CRONTAB=.*$|# CONFIG_CRONTAB is not set|" .config
      sed -i -e "s|^CONFIG_FEATURE_CROND_SPECIAL_TIMES=.*$|# CONFIG_FEATURE_CROND_SPECIAL_TIMES is not set|" .config
    fi

    if [ ! "${SAMBA_SUPPORT}" = yes ]; then
      sed -i -e "s|^CONFIG_FEATURE_MOUNT_CIFS=.*$|# CONFIG_FEATURE_MOUNT_CIFS is not set|" .config
    fi

    CFLAGS+=" -I${SYSROOT_PREFIX}/usr/include/tirpc"

    LDFLAGS+=" -fwhole-program"

    make oldconfig
}

configure_init() {
  cd ${PKG_BUILD}/.${TARGET_NAME}-init
    find_file_path config/busybox-init.conf
    cp ${FOUND_PATH} .config

    # set install dir
    sed -i -e "s|^CONFIG_PREFIX=.*$|CONFIG_PREFIX=\"${INSTALL}/usr\"|" .config

    CFLAGS+=" -I${SYSROOT_PREFIX}/usr/include/tirpc"

    LDFLAGS+=" -fwhole-program"

    make oldconfig
}

makeinstall_target() {
  mkdir -p ${INSTALL}/usr/bin
    if [ ${TARGET_ARCH} = x86_64 ]; then
      cp ${PKG_DIR}/scripts/getedid ${INSTALL}/usr/bin
    else
      cp ${PKG_DIR}/scripts/dump-active-edids-drm ${INSTALL}/usr/bin/dump-active-edids
    fi
    cp ${PKG_DIR}/scripts/create-edid-cpio ${INSTALL}/usr/bin/
    if [ "${PROJECT}" = "RPi" ]; then
      cp ${PKG_DIR}/scripts/update-bootloader-edid-rpi ${INSTALL}/usr/bin/update-bootloader-edid
      cp ${PKG_DIR}/scripts/getedid-drm ${INSTALL}/usr/bin/getedid
    fi
    if [ "${PROJECT}" = "Amlogic" ] || [ "${PROJECT}" = "Rockchip" ]; then
      cp ${PKG_DIR}/scripts/update-bootloader-edid-extlinux ${INSTALL}/usr/bin/getedid
    fi
    cp ${PKG_DIR}/scripts/simple_zip.py ${INSTALL}/usr/bin/
    cp ${PKG_DIR}/scripts/createlog ${INSTALL}/usr/bin/
    cp ${PKG_DIR}/scripts/dthelper ${INSTALL}/usr/bin
      ln -sf dthelper ${INSTALL}/usr/bin/dtfile
      ln -sf dthelper ${INSTALL}/usr/bin/dtflag
      ln -sf dthelper ${INSTALL}/usr/bin/dtname
      ln -sf dthelper ${INSTALL}/usr/bin/dtsoc
    cp ${PKG_DIR}/scripts/ledfix ${INSTALL}/usr/bin
    cp ${PKG_DIR}/scripts/lsb_release ${INSTALL}/usr/bin/
    cp ${PKG_DIR}/scripts/pkgapp ${INSTALL}/usr/bin/
      ln -sf pkgapp ${INSTALL}/usr/bin/apt
      ln -sf pkgapp ${INSTALL}/usr/bin/apt-get
      ln -sf pkgapp ${INSTALL}/usr/bin/dnf
      ln -sf pkgapp ${INSTALL}/usr/bin/rpm
      ln -sf pkgapp ${INSTALL}/usr/bin/yum
    cp ${PKG_DIR}/scripts/sudo ${INSTALL}/usr/bin/
    cp ${PKG_DIR}/scripts/pastebinit ${INSTALL}/usr/bin/
      sed -e "s/@DISTRONAME@-@OS_VERSION@/${DISTRONAME}-${OS_VERSION}/g" \
          -i ${INSTALL}/usr/bin/pastebinit
      ln -sf pastebinit ${INSTALL}/usr/bin/paste

  mkdir -p ${INSTALL}/usr/sbin
    cp ${PKG_DIR}/scripts/kernel-overlays-setup ${INSTALL}/usr/sbin

  mkdir -p ${INSTALL}/usr/lib/libreelec
    cp ${PKG_DIR}/scripts/functions ${INSTALL}/usr/lib/libreelec
    cp ${PKG_DIR}/scripts/fs-resize ${INSTALL}/usr/lib/libreelec
    sed -e "s/@DISTRONAME@/${DISTRONAME}/g" \
        -i ${INSTALL}/usr/lib/libreelec/fs-resize
    # Hades: what was answered in the installer, which fs-resize carries into the storage that it makes
    cp ${PKG_DIR}/scripts/hades-first-setup ${INSTALL}/usr/lib/libreelec
    chmod 0755 ${INSTALL}/usr/lib/libreelec/hades-first-setup
    # Hades: the setting "show the internal disks", which is the default entry of the boot menus of a
    # PC (syslinux.cfg, grub.cfg): see hades_bootmenu_default in scripts/init
    if [ ${TARGET_ARCH} = x86_64 ]; then
      cp ${PKG_DIR}/scripts/internal-disks ${INSTALL}/usr/lib/libreelec
      chmod 0755 ${INSTALL}/usr/lib/libreelec/internal-disks
      # Hades: what the clock of the computer keeps, measured once the time comes from the internet, for
      # the setting "Hardware clock" on Automatic: see hades_clock_mode in scripts/init
      cp ${PKG_DIR}/scripts/clock-measure ${INSTALL}/usr/lib/libreelec
      chmod 0755 ${INSTALL}/usr/lib/libreelec/clock-measure
    fi
    # Hades: which internal partitions are shown while the internal disks are shown, asked by
    # 95-udevil-mount.rules (udevil) before it mounts one, on every device: without it nothing internal
    # is mounted
    cp ${PKG_DIR}/scripts/internal-partitions ${INSTALL}/usr/lib/libreelec
    chmod 0755 ${INSTALL}/usr/lib/libreelec/internal-partitions
    # Hades: which internal disks are kept away from the kernel while the internal disks are shown, for
    # the settings; the initramfs has the same script, which the init asks (makeinstall_init)
    cp ${PKG_DIR}/scripts/internal-disk-choice ${INSTALL}/usr/lib/libreelec
    chmod 0755 ${INSTALL}/usr/lib/libreelec/internal-disk-choice
    # Hades: a storage moved to a larger disk grows (system.d/hades-grow-storage@.service, by udev.d)
    cp ${PKG_DIR}/scripts/hades-grow-storage ${INSTALL}/usr/lib/libreelec
    chmod 0755 ${INSTALL}/usr/lib/libreelec/hades-grow-storage

  mkdir -p ${INSTALL}/usr/lib/systemd/system-generators/
    cp ${PKG_DIR}/scripts/libreelec-target-generator ${INSTALL}/usr/lib/systemd/system-generators/

  mkdir -p ${INSTALL}/etc
    cp ${PKG_DIR}/config/profile ${INSTALL}/etc
    cp ${PKG_DIR}/config/inputrc ${INSTALL}/etc
    cp ${PKG_DIR}/config/suspend-modules.conf ${INSTALL}/etc

  # /etc/fstab is needed by...
    touch ${INSTALL}/etc/fstab

  # /etc/machine-id, needed by systemd and dbus
    ln -sf /storage/.cache/systemd-machine-id ${INSTALL}/etc/machine-id

  # /etc/mtab is needed by udisks etc...
    ln -sf /proc/self/mounts ${INSTALL}/etc/mtab

  # create /etc/hostname
    ln -sf /proc/sys/kernel/hostname ${INSTALL}/etc/hostname
}

post_install() {
  # Hades: not setuid root: nothing that is not root needs it, and it gave the services that do not run
  # as root a large program that runs as root
  echo "chmod 0755 ${INSTALL}/usr/bin/busybox" >>${FAKEROOT_SCRIPT}
  echo "chmod 000 ${INSTALL}/usr/cache/shadow" >>${FAKEROOT_SCRIPT}

  add_user root "${ROOT_PASSWORD}" 0 0 "Root User" "/storage" "/bin/sh"
  add_group root 0
  add_group users 100

  add_user nobody x 65534 65534 "Nobody" "/" "/bin/sh"
  add_group nogroup 65534

  enable_service fs-resize.service
  enable_service ledfix.service
  enable_service shell.service
  enable_service show-version.service
  enable_service var.mount
  enable_service locale.service
  if [ ${TARGET_ARCH} = x86_64 ]; then
    enable_service hades-clock-measure.path
  fi

  # cron support
  if [ "${CRON_SUPPORT}" = "yes" ]; then
    mkdir -p ${INSTALL}/usr/lib/systemd/system
      cp ${PKG_DIR}/system.d.opt/cron.service ${INSTALL}/usr/lib/systemd/system
      enable_service cron.service
    mkdir -p ${INSTALL}/usr/share/services
      cp -P ${PKG_DIR}/default.d/*.conf ${INSTALL}/usr/share/services
      cp ${PKG_DIR}/system.d.opt/cron-defaults.service ${INSTALL}/usr/lib/systemd/system
      enable_service cron-defaults.service
  fi
}

makeinstall_init() {
  mkdir -p ${INSTALL}/bin
    ln -sf busybox ${INSTALL}/usr/bin/sh
    chmod 4755 ${INSTALL}/usr/bin/busybox

  mkdir -p ${INSTALL}/etc
    touch ${INSTALL}/etc/fstab
    ln -sf /proc/self/mounts ${INSTALL}/etc/mtab

  if find_file_path initramfs/platform_init; then
    cp ${FOUND_PATH} ${INSTALL}
    sed -e "s/@BOOT_LABEL@/${DISTRO_BOOTLABEL}/g" \
        -e "s/@DISK_LABEL@/${DISTRO_DISKLABEL}/g" \
        -i ${INSTALL}/platform_init
    chmod 755 ${INSTALL}/platform_init
  fi

  cp ${PKG_DIR}/scripts/functions ${INSTALL}
  cp ${PKG_DIR}/scripts/init ${INSTALL}
  sed -e "s/@DISTRONAME@/${DISTRONAME}/g" \
      -e "s/@KERNEL_NAME@/${KERNEL_NAME}/g" \
      -e "s/@SYSTEM_SIZE@/${SYSTEM_SIZE}/g" \
      -i ${INSTALL}/init
  chmod 755 ${INSTALL}/init

  # Hades: which internal disks the init keeps away from the kernel while the internal disks are shown
  # (hide_chosen_disks in the init); the system has the same script, for the settings
  mkdir -p ${INSTALL}/usr/lib/libreelec
    cp ${PKG_DIR}/scripts/internal-disk-choice ${INSTALL}/usr/lib/libreelec
    chmod 0755 ${INSTALL}/usr/lib/libreelec/internal-disk-choice
}
