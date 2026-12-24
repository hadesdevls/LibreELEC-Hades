# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2016-present Team LibreELEC (https://libreelec.tv)

PKG_NAME="strace"
PKG_VERSION="7.4"
PKG_SHA256="0f25f761009ddf1da342570ee30ebcda48306a30a88c3689aa99f7ee8f4ec2b4"
PKG_LICENSE="LGPL-2.1-or-later"
PKG_SITE="https://strace.io/"
PKG_URL="https://strace.io/files/${PKG_VERSION}/strace-${PKG_VERSION}.tar.xz"
PKG_DEPENDS_TARGET="toolchain libunwind"
PKG_LONGDESC="strace is a diagnostic, debugging and instructional userspace utility"
PKG_TOOLCHAIN="autotools"
PKG_BUILD_FLAGS="-cfg-libs"

# Hades: stack tracing (strace -k) with libunwind, declared: configure finds libdw, libunwind or
# libiberty by itself, depending on what other packages have installed when strace is configured, so
# builds of the same tree differed.
# Build against the kernel headers that strace bundles, the ones that its parsers are written for, and not
# those of the toolchain: Linux 7.4 renamed a field that strace 7.3 read (io_uring_rsrc_update2.resv).
PKG_CONFIGURE_OPTS_TARGET="--enable-stacktrace=yes --with-libunwind --without-libdw --without-libiberty --enable-bundled=yes"

if [ "${TARGET_ARCH}" = x86_64 -o "${TARGET_ARCH}" = "aarch64" ]; then
  PKG_CONFIGURE_OPTS_TARGET+=" --enable-mpers=no"
fi
