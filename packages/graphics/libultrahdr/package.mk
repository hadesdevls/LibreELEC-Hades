# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present LibreELEC Hades

PKG_NAME="libultrahdr"
PKG_VERSION="2.0.2"
PKG_SHA256="aa8d193bb887c348c419780511dd03b374f4e07af8812b6d3f80c8537cf1ef2c"
# its own files: Apache-2.0 or MIT, at the licensee's option (MIT taken); third_party/image_io: Apache-2.0; its
# modp_b64: BSD-3-Clause. With it: "This product includes Gain Map technology under license by Adobe."
PKG_LICENSE="MIT AND Apache-2.0 AND BSD-3-Clause"
PKG_SITE="https://github.com/google/libultrahdr"
PKG_URL="https://github.com/google/libultrahdr/archive/v${PKG_VERSION}.tar.gz"
PKG_DEPENDS_TARGET="cmake:host ninja:host gcc:host libjpeg-turbo"
PKG_LONGDESC="libultrahdr: JPEG photos with a gain map (Ultra HDR, ISO 21496-1), for Kodi's slideshow in HDR."
PKG_TOOLCHAIN="cmake"
PKG_BUILD_FLAGS="+pic +hardening +speed"

# Hades: a static library (core and image_io in one archive) that Kodi links; decoding only is used. No HEIF or AVIF
# (libheif), no GLES, no SMPTE 2094-50, nothing downloaded (UHDR_BUILD_DEPS off: libjpeg-turbo of the sysroot), no
# programs, tests or Java
PKG_CMAKE_OPTS_TARGET="-DBUILD_SHARED_LIBS=OFF \
                       -DUHDR_BUILD_DEPS=OFF \
                       -DUHDR_BUILD_EXAMPLES=OFF \
                       -DUHDR_BUILD_TESTS=OFF \
                       -DUHDR_BUILD_BENCHMARK=OFF \
                       -DUHDR_BUILD_FUZZERS=OFF \
                       -DUHDR_BUILD_JAVA=OFF \
                       -DUHDR_BUILD_PACKAGING=OFF \
                       -DUHDR_ENABLE_HEIF=OFF \
                       -DUHDR_ENABLE_GLES=OFF \
                       -DUHDR_ENABLE_SMPTE2094_50=OFF \
                       -DUHDR_ENABLE_LOGS=OFF \
                       -DUHDR_ENABLE_INSTALL=OFF"

# (its install targets are off when cross compiling: the library, its header and a pkg-config file by hand, into the
# sysroot; the library is static, so its .pc names libjpeg, which it needs at the link)
makeinstall_target() {
  mkdir -p ${SYSROOT_PREFIX}/usr/lib/pkgconfig ${SYSROOT_PREFIX}/usr/include
  cp -a libuhdr.a ${SYSROOT_PREFIX}/usr/lib/
  cp -a ${PKG_BUILD}/ultrahdr_api.h ${SYSROOT_PREFIX}/usr/include/
  cat >${SYSROOT_PREFIX}/usr/lib/pkgconfig/libuhdr.pc <<EOF
prefix=/usr
exec_prefix=\${prefix}
libdir=\${exec_prefix}/lib
includedir=\${prefix}/include

Name: libuhdr
Description: Library for encoding and decoding ultrahdr images
Version: ${PKG_VERSION}
Requires: libjpeg
Libs: -L\${libdir} -luhdr
Cflags: -I\${includedir}
EOF

  # into the image only its licences, whose notices go with the binary that links it (kodi.bin), each with its
  # copyright line: its own MIT text (the one of its two licences taken), the Apache-2.0 text of image_io, the BSD text
  # of modp_b64 (compiled into image_io), and Adobe's notice for the gain map, which its licence asks to go with it
  local f
  for f in LICENSE-MIT third_party/image_io/LICENSE third_party/image_io/src/modp_b64/LICENSE \
    adobe-hdr-gain-map-license/NOTICE; do
    [ -f ${PKG_BUILD}/${f} ] || die "libultrahdr: no ${f}"
  done
  mkdir -p ${INSTALL}/usr/share/licenses/${PKG_NAME}
    cp -p ${PKG_BUILD}/LICENSE-MIT ${INSTALL}/usr/share/licenses/${PKG_NAME}/LICENSE-MIT
    cp -p ${PKG_BUILD}/third_party/image_io/LICENSE ${INSTALL}/usr/share/licenses/${PKG_NAME}/image_io-LICENSE
    cp -p ${PKG_BUILD}/third_party/image_io/src/modp_b64/LICENSE \
      ${INSTALL}/usr/share/licenses/${PKG_NAME}/modp_b64-LICENSE
    cp -p ${PKG_BUILD}/adobe-hdr-gain-map-license/NOTICE ${INSTALL}/usr/share/licenses/${PKG_NAME}/NOTICE-Adobe-gain-map
}
