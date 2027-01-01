# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
# Hades: what is on the displays from the start until Kodi shows its interface (src/hades-picture.c says how and why):
# the picture of the start on every display at the size of that display, and the screens that say what is going on (an
# update, the first start of a drive, a question, a notice), drawn in the language of the person (src/screens.h).

PKG_NAME="hades-picture"
PKG_VERSION="1"
PKG_LICENSE="GPL-2.0-or-later"
PKG_SITE=""
PKG_URL=""
PKG_DEPENDS_HOST="toolchain:host Python3:host"
PKG_DEPENDS_TARGET="toolchain hades-picture:host fribidi libdrm libpng"
PKG_DEPENDS_INIT="toolchain hades-picture:host fribidi libdrm libpng"
# (the sources of HarfBuzz, the catalogs of the texts, and the typefaces)
PKG_DEPENDS_UNPACK="harfbuzz kodi LibreELEC-settings"
PKG_LONGDESC="The picture of the start of LibreELEC Hades on every display at its own size and in its middle, drawn again once the graphics driver has its frame buffer (the one of the firmware is gone then), and the screens before the interface: an update and how far it is, the first start of a drive, the questions at the computer, the notices of the start of Kodi. Where displays of different sizes are on, each gets a picture of its own size through DRM, in the mode it has (an atomic commit that may not change a mode), and the program lets go of the displays before Kodi starts, its pictures staying until Kodi shows its own; else the picture goes into the console's frame buffer, as ply-image draws it."
PKG_TOOLCHAIN="manual"

# Track only the files that win the project's splash lookup. A change
# of directory also changes the file names in the build stamp.
configure_package() {
  local FOUND_PATH
  if find_file_path "splash/splash-*.png"; then
    PKG_NEED_UNPACK+=" ${FOUND_PATH}"
  fi
}

# Where the code that a screen shows for a phone leads: the guide of those screens (docs/screens.md)
HADES_HELP_ADDRESS="https://github.com/hadesdevls/LibreELEC-Hades/blob/main/docs/screens.md"

# The typefaces of the screens, in the order in which a letter is looked for: Jost, the one of LibreELEC Hades; Noto Sans
# and Arial, which Kodi brings (Arial has the letters of Chinese, Japanese, Korean, Arabic and Hebrew); and the ones that
# hades-fonts gives Kodi for the scripts that those lack
HADES_SCRIPTS="devanagari ethiopic kannada malayalam myanmar sinhala tamil telugu thai"
for f in ${HADES_SCRIPTS}; do
  PKG_DEPENDS_UNPACK+=" noto-sans-${f}"
done

# What the screens are drawn with (tools/make-kit.py): their texts, taken out of the catalogs of LibreELEC-settings, the
# letters that those texts use out of each typeface but the first, and the code of the address
make_host() {
  local kodi=$(get_build_dir kodi) fonts f
  # (the subset library of HarfBuzz in one file; it only runs here)
  ${CXX} -O1 -std=c++17 -I$(get_build_dir harfbuzz)/src -o ${PKG_BUILD}/subset-font ${PKG_DIR}/tools/subset-font.cc \
    $(get_build_dir harfbuzz)/src/harfbuzz-subset.cc -lpthread || die "hades-picture: subset-font did not compile"
  fonts="$(get_pkg_directory kodi)/brand/src/Jost-VariableFont_wght.ttf ${kodi}/addons/skin.estuary/fonts/NotoSans-Regular.ttf ${kodi}/media/Fonts/arial.ttf"
  for f in ${HADES_SCRIPTS}; do
    fonts+=" $(ls $(get_build_dir noto-sans-${f})/*.ttf)"
  done
  fonts+=" $(get_pkg_directory kodi)/fonts/DejaVuSans.ttf"
  ${TOOLCHAIN}/bin/python3 -I -B ${PKG_DIR}/tools/make-kit.py --out ${PKG_BUILD}/kit \
    --settings $(get_build_dir LibreELEC-settings) --subset ${PKG_BUILD}/subset-font \
    --help-address "${HADES_HELP_ADDRESS}" ${fonts} || die "hades-picture: what its screens are drawn with could not be made"
}

makeinstall_host() {
  rm -rf ${TOOLCHAIN}/share/hades-picture
  mkdir -p ${TOOLCHAIN}/share
  cp -r ${PKG_BUILD}/kit ${TOOLCHAIN}/share/hades-picture
}

# $1: the program; the rest: libpng. HarfBuzz and FriBidi are inside it, the first compiled here from its one file with
# nothing but what shapes a line of text (src/hb-override.h), as the program is in the initramfs too, where its size is
# the kernel's; their shared libraries need glib and the C++ library
hades_picture_program() {
  local out=$1 hb=$(get_build_dir harfbuzz)/src
  shift
  # (src/picture-test.c and src/screens-test.c are its tests on the build host, tools/regress/boot; not part of the image)
  ${CXX} ${CXXFLAGS} -std=c++11 -Os -fno-exceptions -fno-rtti -fno-threadsafe-statics -fvisibility-inlines-hidden \
    -ffunction-sections -fdata-sections -DHB_TINY -DHB_CONFIG_OVERRIDE_H=\"hb-override.h\" -I${PKG_DIR}/src \
    -c ${hb}/harfbuzz.cc -o ${out}-hb.o || die "hades-picture: HarfBuzz did not compile"
  ${CC} ${CFLAGS} -std=gnu11 -Wall -Wextra -I${hb} $(${PKG_CONFIG} --cflags fribidi libdrm libpng) -o ${out} \
    ${PKG_DIR}/src/{hades-picture,picture,screens,menu,paint,type}.c ${out}-hb.o ${LDFLAGS} -Wl,--gc-sections \
    $(${PKG_CONFIG} --libs libdrm) "$@" || die "hades-picture: it did not compile"
}

make_target() {
  # (libpng and FriBidi are built as static libraries only, so they come with what they need: zlib and libm)
  hades_picture_program ${PKG_BUILD}/hades-picture $(${PKG_CONFIG} --libs --static fribidi libpng)
}

makeinstall_target() {
  mkdir -p ${INSTALL}/usr/bin ${INSTALL}/usr/lib/hades-picture ${INSTALL}/usr/share/splash
  cp ${PKG_BUILD}/hades-picture ${INSTALL}/usr/bin
  chmod 0755 ${INSTALL}/usr/bin/hades-picture
  cp ${PKG_DIR}/scripts/boot-picture ${INSTALL}/usr/lib/hades-picture
  chmod 0755 ${INSTALL}/usr/lib/hades-picture/boot-picture
  cp -r ${TOOLCHAIN}/share/hades-picture ${INSTALL}/usr/share
  # the splash screens of the start, which the initramfs has (plymouth-lite), here for the system after it
  find_file_path "splash/splash-*.png" && cp ${FOUND_PATH} ${INSTALL}/usr/share/splash
  ls ${INSTALL}/usr/share/splash/splash-1080.png >/dev/null || die "hades-picture: no splash-1080.png"
}

# The init of the initramfs draws the picture of the start and its screens with it (packages/sysutils/busybox/scripts/init,
# load_splash), before the system is there: libpng and zlib inside it, and libdrm, which needs only the C library, next to
# it (it is made as a shared library only). The splash screens are in the initramfs already (plymouth-lite).
make_init() {
  hades_picture_program ${PKG_BUILD}/hades-picture-init $(${PKG_CONFIG} --libs fribidi) -Wl,-Bstatic -lpng16 -lz -Wl,-Bdynamic -lm
}

makeinstall_init() {
  mkdir -p ${INSTALL}/usr/bin ${INSTALL}/usr/lib ${INSTALL}/usr/share
  cp ${PKG_BUILD}/hades-picture-init ${INSTALL}/usr/bin/hades-picture
  chmod 0755 ${INSTALL}/usr/bin/hades-picture
  # (as the system has it: what the recipe of libdrm installs)
  cp -P $(get_install_dir libdrm)/usr/lib/libdrm.so.2 $(get_install_dir libdrm)/usr/lib/libdrm.so.2.* ${INSTALL}/usr/lib
  cp -r ${TOOLCHAIN}/share/hades-picture ${INSTALL}/usr/share
}

post_install() {
  enable_service hades-picture.socket
  enable_service hades-boot-picture.service
}
