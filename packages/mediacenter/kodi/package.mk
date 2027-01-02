# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2009-2016 Stephan Raue (stephan@openelec.tv)
# Copyright (C) 2017-present Team LibreELEC (https://libreelec.tv)

PKG_NAME="kodi"
PKG_VERSION="a9802a5e722d62f994d4cdd8fd904a46b2673a43"
PKG_SHA256="f6d3561440172b1ad4440a6ca439d9173c9fb96eb35fdfc7ff4fc23de66b5e9f"
PKG_LICENSE="GPL-3.0-or-later"
PKG_SITE="http://www.kodi.tv"
PKG_URL="https://github.com/xbmc/xbmc/archive/${PKG_VERSION}.tar.gz"
PKG_DEPENDS_TARGET="toolchain plymouth-lite hades-picture libplacebo JsonSchemaBuilder:host TexturePacker:host Python3 zlib systemd lzo pcre2 swig:host libass curl exiv2 fontconfig fribidi tinyxml tinyxml2 libjpeg-turbo freetype libcdio taglib libxml2 libxslt nlohmann-json sqlite ffmpeg crossguid libdvdnav libfmt libfstrcmp flatbuffers:host flatbuffers libudfread spdlog libxkbcommon libfvad"
PKG_DEPENDS_HOST="toolchain"
# Hades: the test patterns of System > Picture calibration (settings: videoscreen.hadespatterns)
PKG_DEPENDS_TARGET+=" hades-patterns"
# Hades: the page that controls the TV from a phone's browser (setting services.hadesweb, off by default)
PKG_DEPENDS_TARGET+=" hades-web"
# (its filter of system calls, for hades-rescue: libseccomp is not installed to the sysroot, and is found here)
PKG_DEPENDS_TARGET+=" libseccomp"
PKG_DEPENDS_CONFIG="libseccomp"
# Hades: the program that reads a colour meter, for the calibration of the display (it runs only then); xz: to read the
# codes that some meters ask for, of the source of ArgyllCMS as Debian publishes it
PKG_DEPENDS_TARGET+=" hades-meter xz"
# Hades: the program that asks an AV receiver of the home which sound it gets (it runs only while somebody looks)
PKG_DEPENDS_TARGET+=" hades-near"
# Hades: the program that talks to the television of the home (it runs only once one has been connected)
PKG_DEPENDS_TARGET+=" hades-tv"
# Hades: the fonts for the letters that the fonts of Kodi have no glyph for (media/Fonts/fallback)
PKG_DEPENDS_TARGET+=" hades-fonts"
# Hades: Kodi in every language that it is translated to, for a first start without a network (system/language-addons)
PKG_DEPENDS_TARGET+=" hades-languages"
# Hades: the colours of a photo with an ICC profile, such as the Display P3 of telephones
PKG_DEPENDS_TARGET+=" lcms2"
PKG_LONGDESC="A free and open source cross-platform media player."
PKG_BUILD_FLAGS="+speed"

# Keep the Kodi install stamp in sync with the optional skin on Generic.
PKG_HADES_SKIN="no"
if [ "${PROJECT}" = "Generic" ] && listcontains "${SKINS}" "Hades"; then
  PKG_HADES_SKIN="yes"
  PKG_DEPENDS_TARGET+=" Python3:host"
  PKG_STAMP+=" optional-skin.hades"
fi

if [ "${TARGET_ARCH}" = "arm" ]; then
  PKG_BUILD_FLAGS+=" -gold"
fi

configure_package() {
  # Single threaded LTO is very slow so rely on Kodi for parallel LTO support
  if [ "${LTO_SUPPORT}" = "yes" ] && ! build_with_debug; then
    PKG_KODI_USE_LTO="-DUSE_LTO=${CONCURRENCY_MAKE_LEVEL}"
  fi

  # Set linker options
  case $(get_target_linker) in
    gold)
      PKG_KODI_LINKER="-DENABLE_GOLD=ON \
                       -DENABLE_MOLD=OFF"
      ;;
    mold)
      PKG_KODI_LINKER="-DENABLE_GOLD=OFF \
                       -DENABLE_MOLD=ON \
                       -DMOLD_EXECUTABLE=${TOOLCHAIN}/${TARGET_NAME}/bin/mold"
      ;;
    *)
      PKG_KODI_LINKER="-DENABLE_GOLD=OFF \
                       -DENABLE_MOLD=OFF"
      ;;
  esac

  get_graphicdrivers

  if [ "${TARGET_ARCH}" = "x86_64" ]; then
    PKG_DEPENDS_TARGET+=" pciutils"
  fi

  PKG_DEPENDS_TARGET+=" dbus"

  if [ "${DISPLAYSERVER}" = "x11" ]; then
    PKG_DEPENDS_TARGET+=" libX11 libXext libdrm libXrandr"
    KODI_PLATFORM="-DCORE_PLATFORM_NAME=x11 \
                   -DAPP_RENDER_SYSTEM=gl"
  elif [ "${DISPLAYSERVER}" = "wl" ]; then
    PKG_DEPENDS_TARGET+=" wayland waylandpp"
    PKG_PATCH_DIRS+=" wayland"
    CFLAGS+=" -DEGL_NO_X11"
    CXXFLAGS+=" -DEGL_NO_X11"
    KODI_PLATFORM="-DCORE_PLATFORM_NAME=wayland \
                   -DAPP_RENDER_SYSTEM=gles \
                   -DWAYLANDPP_SCANNER=${TOOLCHAIN}/bin/wayland-scanner++ \
                   -DWAYLANDPP_PROTOCOLS_DIR=${SYSROOT_PREFIX}/usr/share/waylandpp/protocols"
  else # GBM
    if [ ! "${KODIPLAYER_DRIVER}" = "default" ]; then
      PKG_DEPENDS_TARGET+=" ${KODIPLAYER_DRIVER}"
    fi
    PKG_DEPENDS_TARGET+=" libinput libdisplay-info"
    # Hades: a JPEG photo with a gain map shown in HDR (Kodi's pictures/HdrGainMap.h); required, so that a build
    # without libultrahdr stops instead of leaving it out
    PKG_DEPENDS_TARGET+=" libultrahdr"
    KODI_PLATFORM="-DCORE_PLATFORM_NAME=gbm -DENABLE_LIBULTRAHDR=ON"
    if [ ! "${OPENGL}" = "no" ]; then
      KODI_PLATFORM+=" -DAPP_RENDER_SYSTEM=gl"
    else
      KODI_PLATFORM+=" -DAPP_RENDER_SYSTEM=gles"
    fi
    CFLAGS+=" -DEGL_NO_X11"
    CXXFLAGS+=" -DEGL_NO_X11"
    if [ "${PROJECT}" = "Generic" ]; then
      PKG_APPLIANCE_XML="${PKG_DIR}/config/appliance-gbm-generic.xml"
    else
      PKG_APPLIANCE_XML="${PKG_DIR}/config/appliance-gbm.xml"
    fi
  fi

  if [ ! "${OPENGL}" = "no" ]; then
    PKG_DEPENDS_TARGET+=" ${OPENGL} glu"
  fi

  if [ "${OPENGLES_SUPPORT}" = yes ]; then
    PKG_DEPENDS_TARGET+=" ${OPENGLES}"
  fi

  if [ "${KODI_ALSA_SUPPORT}" = yes ]; then
    PKG_DEPENDS_TARGET+=" alsa-lib"
    KODI_ALSA="-DENABLE_ALSA=ON"
  else
    KODI_ALSA="-DENABLE_ALSA=OFF"
  fi

  if [ "${KODI_PULSEAUDIO_SUPPORT}" = yes ]; then
    PKG_DEPENDS_TARGET+=" pulseaudio"
    KODI_PULSEAUDIO="-DENABLE_PULSEAUDIO=ON"
  else
    KODI_PULSEAUDIO="-DENABLE_PULSEAUDIO=OFF"
  fi

  if [ "${ESPEAK_SUPPORT}" = yes ]; then
    PKG_DEPENDS_TARGET+=" espeak-ng"
  fi

  if [ "${KODI_PIPEWIRE_SUPPORT}" = yes ]; then
    PKG_DEPENDS_TARGET+=" pipewire"
    KODI_PIPEWIRE="-DENABLE_PIPEWIRE=ON"

    if [ "${KODI_PULSEAUDIO_SUPPORT}" = "yes" -o "${KODI_ALSA_SUPPORT}" = "yes" ]; then
      die "KODI_PULSEAUDIO_SUPPORT and KODI_ALSA_SUPPORT cannot be used with KODI_PIPEWIRE_SUPPORT"
    fi
  else
    KODI_PIPEWIRE="-DENABLE_PIPEWIRE=OFF"
  fi

  if [ "${CEC_SUPPORT}" = yes ]; then
    PKG_DEPENDS_TARGET+=" libcec"
    KODI_CEC="-DENABLE_CEC=ON"
  else
    KODI_CEC="-DENABLE_CEC=OFF"
  fi

  # Hades: not in Generic, where adapters of the kernel come and go: the CEC adapter of a
  # DisplayPort output (DP-AUX, a DP to HDMI converter) is unregistered 1 s after its hot-plug goes
  # low (drm_dp_cec.c) and comes back as a new node, and a Pulse-Eight adapter can be plugged in
  # later. The patch stops Kodi's search for adapters once it finds one of the kernel.
  if [ "${CEC_FRAMEWORK_SUPPORT}" = "yes" -a "${PROJECT}" != "Generic" ]; then
    PKG_PATCH_DIRS+=" cec-framework"
  fi

  # Hades: the second folder of Hades' patches of Kodi, projects/Generic/patches/kodi/x86-2.
  # scripts/unpack applies the project's folders named in PKG_PATCH_DIRS after the one of the
  # architecture (x86), whose four-figure numbers are taken: kodi-8901 to kodi-9022 in the folder
  # above it (8901 and 8902 change what commits of Kodi do, and go first; 9001 to 9011 were
  # commits that Kodi's branch has now) and kodi-9023 to kodi-9984 in x86. The series goes on there
  # from kodi-9001 again, as x86 did after the patches of the Intel fork in the first versions.
  # x86-2 is full at kodi-9992 (1.3.1); the series goes on in x86-3 from kodi-9001, applied after it.
  # x86-3 is full at kodi-9999 (2.0); the series goes on in x86-4 from kodi-9001, applied after it.
  # x86-4 is full at kodi-9999 (2.0); the series goes on in x86-5 from kodi-9001, applied after it.
  # x86-5 is full at kodi-9995 (3.0); the series goes on in x86-6 from kodi-9001, applied after it.
  if [ "${TARGET_ARCH}" = "x86_64" ]; then
    PKG_PATCH_DIRS+=" x86-2 x86-3 x86-4 x86-5 x86-6"
  fi

  if [ "${KODI_OPTICAL_SUPPORT}" = yes ]; then
    KODI_OPTICAL="-DENABLE_OPTICAL=ON"
  else
    KODI_OPTICAL="-DENABLE_OPTICAL=OFF"
  fi

  if [ "${KODI_DVDCSS_SUPPORT}" = yes ]; then
    KODI_DVDCSS="-DENABLE_DVDCSS=ON \
                 -DLIBDVDCSS_URL=${SOURCES}/libdvdcss/libdvdcss-$(get_pkg_version libdvdcss).tar.xz \
                 -DLIBDVDCSS_HASH=SHA256=$(get_pkg_variable libdvdcss PKG_SHA256)"
  else
    KODI_DVDCSS="-DENABLE_DVDCSS=OFF"
  fi

  if [ "${KODI_BLURAY_SUPPORT}" = yes ]; then
    # Hades: and the Java part of the same libbluray, and the isolated service in which the Java
    # (BD-J) menus of a disc run, with its own Java runtime (hades-bdj)
    PKG_DEPENDS_TARGET+=" libbluray libbluray-bdj hades-bdj"
    KODI_BLURAY="-DENABLE_BLURAY=ON"
  else
    KODI_BLURAY="-DENABLE_BLURAY=OFF"
  fi

  if [ "${AVAHI_DAEMON}" = yes ]; then
    PKG_DEPENDS_TARGET+=" avahi nss-mdns"
    KODI_AVAHI="-DENABLE_AVAHI=ON"
  else
    KODI_AVAHI="-DENABLE_AVAHI=OFF"
  fi

  case "${KODI_MYSQL_SUPPORT}" in
    mysql)
      PKG_DEPENDS_TARGET+=" mysql"
      KODI_MYSQL="-DENABLE_MYSQLCLIENT=ON -DENABLE_MARIADBCLIENT=OFF"
      ;;
    mariadb)
      PKG_DEPENDS_TARGET+=" mariadb-connector-c"
      KODI_MYSQL="-DENABLE_MARIADBCLIENT=ON -DENABLE_MYSQLCLIENT=OFF"
      ;;
    *)
      KODI_MYSQL="-DENABLE_MYSQLCLIENT=OFF -DENABLE_MARIADBCLIENT=OFF"
      ;;
  esac

  if [ "${KODI_AIRPLAY_SUPPORT}" = yes ]; then
    PKG_DEPENDS_TARGET+=" libplist"
    KODI_AIRPLAY="-DENABLE_PLIST=ON"
  else
    KODI_AIRPLAY="-DENABLE_PLIST=OFF"
  fi

  if [ "${KODI_AIRTUNES_SUPPORT}" = yes ]; then
    PKG_DEPENDS_TARGET+=" libshairplay"
    KODI_AIRTUNES="-DENABLE_AIRTUNES=ON"
  else
    KODI_AIRTUNES="-DENABLE_AIRTUNES=OFF"
  fi

  if [ "${KODI_NFS_SUPPORT}" = yes ]; then
    PKG_DEPENDS_TARGET+=" libnfs"
    KODI_NFS="-DENABLE_NFS=ON"
  else
    KODI_NFS="-DENABLE_NFS=OFF"
  fi

  if [ "${KODI_SAMBA_SUPPORT}" = yes ]; then
    PKG_DEPENDS_TARGET+=" samba"
    KODI_SAMBA="-DENABLE_SMBCLIENT=ON"
  else
    KODI_SAMBA="-DENABLE_SMBCLIENT=OFF"
  fi

  if [ "${KODI_WEBSERVER_SUPPORT}" = yes ]; then
    PKG_DEPENDS_TARGET+=" libmicrohttpd"
  fi

  if [ "${KODI_UPNP_SUPPORT}" = yes ]; then
    KODI_UPNP="-DENABLE_UPNP=ON"
  else
    KODI_UPNP="-DENABLE_UPNP=OFF"
  fi

  if [ "${TARGET_ARCH}" = "aarch64" -o "${TARGET_ARCH}" = "arm" ]; then
    if target_has_feature neon; then
      KODI_NEON="-DENABLE_NEON=ON"
    else
      KODI_NEON="-DENABLE_NEON=OFF"
    fi
  else
    KODI_NEON=""
  fi

  if [ "${VAAPI_SUPPORT}" = yes ]; then
    PKG_DEPENDS_TARGET+=" libva"
    KODI_VAAPI="-DENABLE_VAAPI=ON"
  else
    KODI_VAAPI="-DENABLE_VAAPI=OFF"
  fi

  if [ "${TARGET_ARCH}" = "x86_64" ]; then
    KODI_ARCH="-DWITH_CPU=${TARGET_ARCH}"
  else
    KODI_ARCH="-DWITH_ARCH=${TARGET_ARCH}"
  fi

  if [ "${REMOTE_SUPPORT}" = "yes" -a "${DISPLAYSERVER}" = "x11" ]; then
    KODI_LIRCCLIENT="-DENABLE_LIRCCLIENT=ON"
    PKG_DEPENDS_TARGET+=" lirc"
  else
    KODI_LIRCCLIENT="-DENABLE_LIRCCLIENT=OFF"
  fi

  if [ "${PROJECT}" = "Allwinner" -o "${PROJECT}" = "Amlogic" -o "${PROJECT}" = "Rockchip" -o "${PROJECT}" = "Samsung" ]; then
    PKG_PATCH_DIRS+=" drmprime-filter"
  fi

  KODI_LIBDVD="${KODI_DVDCSS} \
               -DLIBDVDNAV_URL=${SOURCES}/libdvdnav/libdvdnav-$(get_pkg_version libdvdnav).tar.xz \
               -DLIBDVDNAV_HASH=SHA256=$(get_pkg_variable libdvdnav PKG_SHA256) \
               -DLIBDVDREAD_URL=${SOURCES}/libdvdread/libdvdread-$(get_pkg_version libdvdread).tar.xz \
               -DLIBDVDREAD_HASH=SHA256=$(get_pkg_variable libdvdread PKG_SHA256)"

  PKG_CMAKE_OPTS_TARGET="-DENABLE_DVBRIDGE=ON -DNATIVEPREFIX=${TOOLCHAIN} \
                         -DWITH_TEXTUREPACKER=${TOOLCHAIN}/bin/TexturePacker \
                         -DWITH_JSONSCHEMABUILDER=${TOOLCHAIN}/bin/JsonSchemaBuilder \
                         -DSWIG_EXECUTABLE=${TOOLCHAIN}/bin/swig \
                         -DPYTHON_EXECUTABLE=${TOOLCHAIN}/bin/${PKG_PYTHON_VERSION} \
                         -DGIT_VERSION=${PKG_VERSION} \
                         -DFFMPEG_PATH=${SYSROOT_PREFIX}/usr \
                         -DENABLE_INTERNAL_CROSSGUID=OFF \
                         -DENABLE_INTERNAL_EXIV2=OFF \
                         -DENABLE_INTERNAL_FFMPEG=OFF \
                         -DENABLE_INTERNAL_FLATBUFFERS=OFF \
                         -DENABLE_INTERNAL_MARIADBCLIENT=OFF \
                         -DENABLE_INTERNAL_SPDLOG=OFF \
                         -DENABLE_UDEV=ON \
                         -DENABLE_DBUS=ON \
                         -DENABLE_XSLT=ON \
                         -DENABLE_CCACHE=OFF \
                         ${KODI_LIRCCLIENT} \
                         -DENABLE_EVENTCLIENTS=ON \
                         -DENABLE_DEBUGFISSION=OFF \
                         -DENABLE_APP_AUTONAME=OFF \
                         -DENABLE_TESTING=OFF \
                         -DENABLE_BLUETOOTH=OFF \
                         -DENABLE_LCMS2=ON \
                         -DENABLE_FVAD=ON \
                         -DADDONS_CONFIGURE_AT_STARTUP=OFF \
                         -DPCRE2_USE_STATIC_LIBS=ON \
                         ${PKG_KODI_USE_LTO} \
                         ${PKG_KODI_LINKER} \
                         ${KODI_ARCH} \
                         ${KODI_NEON} \
                         ${KODI_VAAPI} \
                         ${KODI_CEC} \
                         ${KODI_PLATFORM} \
                         ${KODI_SAMBA} \
                         ${KODI_NFS} \
                         ${KODI_LIBDVD} \
                         ${KODI_AVAHI} \
                         ${KODI_UPNP} \
                         ${KODI_MYSQL} \
                         ${KODI_AIRPLAY} \
                         ${KODI_AIRTUNES} \
                         ${KODI_OPTICAL} \
                         ${KODI_BLURAY} \
                         ${KODI_ALSA} \
                         ${KODI_PULSEAUDIO} \
                         ${KODI_PIPEWIRE}"
}

configure_host() {
  setup_toolchain target:cmake
  cmake ${CMAKE_GENERATOR_NINJA} \
    -DCMAKE_TOOLCHAIN_FILE=${CMAKE_CONF} \
    -DCMAKE_INSTALL_PREFIX=/usr \
    -DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE} \
    -DHEADERS_ONLY=ON \
    ${KODI_ARCH} \
    ${KODI_NEON} \
    ${KODI_PLATFORM} ..
}

make_host() {
  :
}

makeinstall_host() {
  DESTDIR=${SYSROOT_PREFIX} cmake -DCMAKE_INSTALL_COMPONENT="kodi-addon-dev" -P cmake_install.cmake

  # more binaddons cross compile badness meh
  sed -e "s:INCLUDE_DIR /usr/include/kodi:INCLUDE_DIR ${SYSROOT_PREFIX}/usr/include/kodi:g" \
      -e "s:CMAKE_MODULE_PATH /usr/lib/kodi /usr/share/kodi/cmake:CMAKE_MODULE_PATH ${SYSROOT_PREFIX}/usr/share/kodi/cmake:g" \
      -i ${SYSROOT_PREFIX}/usr/lib/kodi/cmake/KodiConfig.cmake
}

post_patch() {
  # Hades: texture of the player information button in the Estuary OSD (kodi-9027); a binary file,
  # which GNU patch cannot add, packed into Textures.xbt with the rest of the skin media.
  cp ${PKG_DIR}/hades/processinfo.png \
     ${PKG_BUILD}/addons/skin.estuary/media/osd/fullscreen/buttons/processinfo.png
  # Hades: texture of the button of the Estuary OSD that opens "Dolby Vision output (this video)"
  # (PlayerControl(HadesDVOutput)), drawn by hades/make-dvoutput-icon.py, the same way
  cp ${PKG_DIR}/hades/dvoutput.png \
     ${PKG_BUILD}/addons/skin.estuary/media/osd/fullscreen/buttons/dvoutput.png
  # Hades: texture of the button of the Estuary OSD that opens the video analyser
  # (PlayerControl(HadesScopes)), drawn by hades/make-scopes-icon.py, the same way
  cp ${PKG_DIR}/hades/scopes.png \
     ${PKG_BUILD}/addons/skin.estuary/media/osd/fullscreen/buttons/scopes.png
  # Hades: texture of the button of the Estuary OSD that turns on the commentary of a Blu-ray in a
  # window (the action DiscCommentary), drawn by hades/make-commentary-icon.py, the same way
  cp ${PKG_DIR}/hades/commentary.png \
     ${PKG_BUILD}/addons/skin.estuary/media/osd/fullscreen/buttons/commentary.png
  # Hades: texture of the button of the Estuary OSD that opens the main menu of a disc whose film has a
  # pop-up menu (the action DiscTopMenu), drawn by hades/make-discmenu-icon.py, the same way
  cp ${PKG_DIR}/hades/discmenu.png \
     ${PKG_BUILD}/addons/skin.estuary/media/osd/fullscreen/buttons/discmenu.png
  # Hades: texture of the button of the Estuary OSD that shows the other episodes of the series that
  # plays (the window hadesepisodes), drawn by hades/make-episodes-icon.py, the same way
  cp ${PKG_DIR}/hades/episodes.png \
     ${PKG_BUILD}/addons/skin.estuary/media/osd/fullscreen/buttons/episodes.png
  # Hades: the figure of the video calibration that is stretched until it is as wide as it is high,
  # with the mark of this build where Estuary's has the logo of Kodi, drawn by
  # hades/make-calibration-figure.py, the same way
  cp ${PKG_DIR}/hades/cal_ratio.png \
     ${PKG_BUILD}/addons/skin.estuary/media/calibrate/cal_ratio.png
  # Hades: the picture of the Eclipse screensaver in the list of them, the same way
  cp ${PKG_DIR}/hades/eclipse.png \
     ${PKG_BUILD}/addons/screensaver.hades.eclipse/icon.png
}

pre_configure_target() {
  # Keep source-location diagnostics useful without embedding build-host paths.
  export CFLAGS+=" -ffile-prefix-map=${ROOT}=/usr/src/libreelec"
  export CXXFLAGS+=" -ffile-prefix-map=${ROOT}=/usr/src/libreelec"
  export LIBS="${LIBS} -lncurses"
  if [ "${TARGET_ARCH}" = "arm" ]; then
    LDFLAGS+=" -Wl,--allow-shlib-undefined"
  fi
}

post_make_target() {
  # Hades: puts the last lines of a Kodi that crashed or was killed in its log (kodi.sh, kodi.service)
  ${CXX} ${CPPFLAGS} ${CXXFLAGS} -std=c++20 -I${PKG_BUILD}/xbmc ${PKG_DIR}/hades/kodi-log-finish.cpp \
    ${PKG_BUILD}/xbmc/platform/linux/LogQueue.cpp ${LDFLAGS} -o kodi-log-finish
  # Hades: who answers the page for a phone while Kodi does not (hades-rescue.service of the package hades-web): the
  # lock of the page, from the same files that Kodi has
  ${CXX} ${CPPFLAGS} ${CXXFLAGS} -std=c++20 -Wall -Wextra -Werror -I${PKG_BUILD}/xbmc \
    ${PKG_BUILD}/xbmc/network/hadesweb/rescue/Rescue.cpp \
    ${PKG_BUILD}/xbmc/network/hadesweb/{Noise,Phones,Channel,Service}.cpp ${LDFLAGS} -lcrypto \
    $(${PKG_CONFIG} --cflags --libs libseccomp) -o hades-rescue
  # Hades: which display Kodi is going to show itself on, by Kodi's own rule (kodi-display-notice)
  ${CXX} ${CPPFLAGS} ${CXXFLAGS} -std=c++20 -I${PKG_BUILD}/xbmc -I${SYSROOT_PREFIX}/usr/include/libdrm \
    ${PKG_DIR}/hades/kodi-which-display.cpp ${LDFLAGS} -ldrm -o kodi-which-display
}

post_makeinstall_target() {
  mkdir -p ${INSTALL}/.noinstall
  mv ${INSTALL}/usr/share/kodi/addons/skin.estuary \
     ${INSTALL}/usr/share/kodi/addons/service.xbmc.versioncheck \
     ${INSTALL}/.noinstall

  rm -rf ${INSTALL}/usr/bin/kodi
  rm -rf ${INSTALL}/usr/bin/kodi-standalone
  rm -rf ${INSTALL}/usr/bin/xbmc
  rm -rf ${INSTALL}/usr/bin/xbmc-standalone
  rm -rf ${INSTALL}/usr/share/kodi/cmake
  rm -rf ${INSTALL}/usr/share/applications
  rm -rf ${INSTALL}/usr/share/icons
  rm -rf ${INSTALL}/usr/share/pixmaps
  rm -rf ${INSTALL}/usr/share/xsessions

  # Hades: the build shows itself under its own name and images, not as Kodi (brand/README.md).
  # What Kodi installs in its media folder, but for its fonts, has to be the list that brand/ was
  # made for: a file more, a file less or a file in another place stops the build, so that a logo
  # that a later Kodi adds, moves or renames is seen, not shipped.
  (cd ${INSTALL}/usr/share/kodi/media && find . -type f ! -path './Fonts/*' | LC_ALL=C sort) > ${PKG_BUILD}/.hades-kodi-media
  if ! cmp -s ${PKG_BUILD}/.hades-kodi-media ${PKG_DIR}/brand/kodi-media.txt; then
    diff ${PKG_DIR}/brand/kodi-media.txt ${PKG_BUILD}/.hades-kodi-media || true
    die "kodi: what Kodi installs in its media folder is not what ${PKG_DIR}/brand was made for"
  fi
  # (every file of the list has its counterpart, but for the picture of a site for games, which is
  # not Kodi's and stays, and the two of the page of Kodi's donations, which go)
  for f in $(grep -v '^\./qr/' ${PKG_DIR}/brand/kodi-media.txt); do
    [ -f ${PKG_DIR}/brand/${f} ] || die "kodi: media/${f} has no counterpart in ${PKG_DIR}/brand"
    cp ${PKG_DIR}/brand/${f} ${INSTALL}/usr/share/kodi/media/${f}
  done
  rm -rf ${INSTALL}/usr/share/kodi/media/qr/kodilove
  mkdir -p ${INSTALL}/usr/share/kodi/media/about
  cp ${PKG_DIR}/brand/about/hades.png ${INSTALL}/usr/share/kodi/media/about
  # Hades: the record that Estuary shows while a song with no cover plays, drawn by hades/make-nocover.py
  cp ${PKG_DIR}/hades/nocover.png ${INSTALL}/usr/share/kodi/media

  mkdir -p ${INSTALL}/usr/lib/kodi
  cp ${PKG_DIR}/scripts/kodi-config ${INSTALL}/usr/lib/kodi
  # Hades: the notices of a start with several displays (kodi-which-display: the one that Kodi takes) and of a Kodi that
  # stops at every start (kodi.service); hades-picture draws them
  cp ${PKG_DIR}/scripts/kodi-display-notice ${INSTALL}/usr/lib/kodi
  cp ${PKG_BUILD}/.${TARGET_NAME}/kodi-which-display ${INSTALL}/usr/lib/kodi
  cp ${PKG_DIR}/scripts/kodi-failed-notice ${INSTALL}/usr/lib/kodi
  cp ${PKG_DIR}/scripts/kodi-safe-mode ${INSTALL}/usr/lib/kodi
  cp ${PKG_BUILD}/.${TARGET_NAME}/kodi-log-finish ${INSTALL}/usr/lib/kodi
  mkdir -p ${INSTALL}/usr/lib/hades-web
  cp ${PKG_BUILD}/.${TARGET_NAME}/hades-rescue ${INSTALL}/usr/lib/hades-web
  cp ${PKG_DIR}/scripts/kodi.sh ${INSTALL}/usr/lib/kodi

  # Configure safe mode triggers - default 5 restarts within 900 seconds/15 minutes
  sed -e "s|@KODI_MAX_RESTARTS@|${KODI_MAX_RESTARTS:-5}|g" \
      -e "s|@KODI_MAX_SECONDS@|${KODI_MAX_SECONDS:-900}|g" \
      -i ${INSTALL}/usr/lib/kodi/kodi.sh

  if [ "${KODI_PIPEWIRE_SUPPORT}" = "yes" ]; then
    KODI_AUDIO_ARGS="--audio-backend=pipewire"
  elif [ "${KODI_PULSEAUDIO_SUPPORT}" = "yes" -a "${KODI_ALSA_SUPPORT}" = "yes" ]; then
    KODI_AUDIO_ARGS="--audio-backend=alsa+pulseaudio"
  elif [ "${KODI_PULSEAUDIO_SUPPORT}" = "yes" -a "${KODI_ALSA_SUPPORT}" != "yes" ]; then
    KODI_AUDIO_ARGS="--audio-backend=pulseaudio"
  elif [ "${KODI_PULSEAUDIO_SUPPORT}" != "yes" -a "${KODI_ALSA_SUPPORT}" = "yes" ]; then
    KODI_AUDIO_ARGS="--audio-backend=alsa"
  fi

  # adjust audio output device to what was built
  sed "s/@KODI_AUDIO_ARGS@/${KODI_AUDIO_ARGS}/" ${PKG_DIR}/config/kodi.conf.in >${INSTALL}/usr/lib/kodi/kodi.conf

  # set default display environment
  if [ "${DISPLAYSERVER}" = "x11" ]; then
    echo "DISPLAY=:0.0" >>${INSTALL}/usr/lib/kodi/kodi.conf
  elif [ "${DISPLAYSERVER}" = "wl" ]; then
    echo "WAYLAND_DISPLAY=wayland-1" >>${INSTALL}/usr/lib/kodi/kodi.conf
  fi

  # nvidia: Enable USLEEP to reduce CPU load while rendering
  if listcontains "${GRAPHIC_DRIVERS}" "nvidia"; then
    echo "__GL_YIELD=USLEEP" >> ${INSTALL}/usr/lib/kodi/kodi.conf
  fi

  # nvidia-ng: prevent high GPU power consumption during video decode
  if listcontains "${GRAPHIC_DRIVERS}" "nvidia-ng"; then
    echo "CUDA_DISABLE_PERF_BOOST=1" >> ${INSTALL}/usr/lib/kodi/kodi.conf
  fi

  mkdir -p ${INSTALL}/usr/sbin
  cp ${PKG_DIR}/scripts/service-addon-wrapper ${INSTALL}/usr/sbin

  mkdir -p ${INSTALL}/usr/bin
  cp ${PKG_DIR}/scripts/kodi-remote ${INSTALL}/usr/bin
  cp ${PKG_DIR}/scripts/setwakeup.sh ${INSTALL}/usr/bin
  cp ${PKG_DIR}/scripts/pastekodi ${INSTALL}/usr/bin
  ln -sf /usr/bin/pastekodi ${INSTALL}/usr/bin/pastecrash

  mkdir -p ${INSTALL}/usr/share/kodi/addons
  cp -R ${PKG_DIR}/config/repository.libreelec.tv ${INSTALL}/usr/share/kodi/addons
  sed -e "s|@ADDON_URL@|${ADDON_URL}|g" -i ${INSTALL}/usr/share/kodi/addons/repository.libreelec.tv/addon.xml
  sed -e "s|@ADDON_VERSION@|${ADDON_VERSION}|g" -i ${INSTALL}/usr/share/kodi/addons/repository.libreelec.tv/addon.xml

  mkdir -p ${INSTALL}/usr/share/kodi/config

  ln -sf /run/libreelec/cacert.pem ${INSTALL}/usr/share/kodi/system/certs/cacert.pem

  mkdir -p ${INSTALL}/usr/share/kodi/system/settings

  ${PKG_DIR}/scripts/xml_merge.py ${PKG_DIR}/config/guisettings.xml \
                                  ${PROJECT_DIR}/${PROJECT}/kodi/guisettings.xml \
                                  ${PROJECT_DIR}/${PROJECT}/devices/${DEVICE}/kodi/guisettings.xml \
                                  >${INSTALL}/usr/share/kodi/config/guisettings.xml

  ${PKG_DIR}/scripts/xml_merge.py ${PKG_DIR}/config/sources.xml \
                                  ${PROJECT_DIR}/${PROJECT}/kodi/sources.xml \
                                  ${PROJECT_DIR}/${PROJECT}/devices/${DEVICE}/kodi/sources.xml \
                                  >${INSTALL}/usr/share/kodi/config/sources.xml

  ${PKG_DIR}/scripts/xml_merge.py ${PKG_DIR}/config/advancedsettings.xml \
                                  ${PROJECT_DIR}/${PROJECT}/kodi/advancedsettings.xml \
                                  ${PROJECT_DIR}/${PROJECT}/devices/${DEVICE}/kodi/advancedsettings.xml \
                                  >${INSTALL}/usr/share/kodi/system/advancedsettings.xml

  ${PKG_DIR}/scripts/xml_merge.py ${PKG_DIR}/config/appliance.xml \
                                  ${PKG_APPLIANCE_XML} \
                                  ${PROJECT_DIR}/${PROJECT}/kodi/appliance.xml \
                                  ${PROJECT_DIR}/${PROJECT}/devices/${DEVICE}/kodi/appliance.xml \
                                  >${INSTALL}/usr/share/kodi/system/settings/appliance.xml

  mkdir -p ${INSTALL}/usr/cache/libreelec
  cp ${PKG_DIR}/config/network_wait ${INSTALL}/usr/cache/libreelec

  # GBM: install udev rule to ignore the power button in libinput/kodi so logind can handle it
  if [ "${DISPLAYSERVER}" = "no" ]; then
    mkdir -p ${INSTALL}/usr/lib/udev/rules.d/
    cp ${PKG_DIR}/config/70-libinput-ignore-power-button.rules ${INSTALL}/usr/lib/udev/rules.d/
  fi

  # install well-known XDG user directories config file
  mkdir -p ${INSTALL}/usr/config
  cp ${PKG_DIR}/config/user-dirs.dirs ${INSTALL}/usr/config

  # update addon manifest
  ADDON_MANIFEST=${INSTALL}/usr/share/kodi/system/addon-manifest.xml
  xmlstarlet ed -L -d "/addons/addon[text()='service.xbmc.versioncheck']" ${ADDON_MANIFEST}
  xmlstarlet ed -L --subnode "/addons" -t elem -n "addon" -v "repository.libreelec.tv" ${ADDON_MANIFEST}
  if [ -n "${DISTRO_PKG_SETTINGS}" ]; then
    xmlstarlet ed -L --subnode "/addons" -t elem -n "addon" -v "${DISTRO_PKG_SETTINGS_ID}" ${ADDON_MANIFEST}
  fi

  if [ "${DRIVER_ADDONS_SUPPORT}" = "yes" ]; then
    xmlstarlet ed -L --subnode "/addons" -t elem -n "addon" -v "script.program.driverselect" ${ADDON_MANIFEST}
  fi
  if [ "${PKG_HADES_SKIN}" = "yes" ]; then
    "${TOOLCHAIN}/bin/python3" -I -B "${PKG_DIR}/scripts/optional-hades-skin.py" \
      "${ADDON_MANIFEST}" || die "Could not register the Hades skin"
  fi

  # more binaddons cross compile badness meh
  sed -e "s:INCLUDE_DIR /usr/include/kodi:INCLUDE_DIR ${SYSROOT_PREFIX}/usr/include/kodi:g" \
      -e "s:CMAKE_MODULE_PATH /usr/lib/kodi /usr/share/kodi/cmake:CMAKE_MODULE_PATH ${SYSROOT_PREFIX}/usr/share/kodi/cmake:g" \
      -i ${SYSROOT_PREFIX}/usr/lib/kodi/cmake/KodiConfig.cmake

  if [ "${KODI_EXTRA_FONTS}" = yes ]; then
    mkdir -p ${INSTALL}/usr/share/kodi/media/Fonts
    cp ${PKG_DIR}/fonts/*.ttf ${INSTALL}/usr/share/kodi/media/Fonts
  fi

  # Compile kodi Python site-packages to .pyc bytecode, and remove .py source code
  python_compile ${INSTALL}/usr/lib/${PKG_PYTHON_VERSION}/site-packages/kodi

  debug_strip ${INSTALL}/usr/lib/kodi/kodi.bin
}

post_install() {
  enable_service kodi.target
  enable_service kodi-autostart.service
  enable_service kodi-cleanlogs.service
  enable_service kodi-halt.service
  enable_service kodi-poweroff.service
  enable_service kodi-reboot.service
  enable_service kodi-waitonnetwork.service
  enable_service kodi.service
}
