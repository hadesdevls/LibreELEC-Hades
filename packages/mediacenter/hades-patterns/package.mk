# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades

PKG_NAME="hades-patterns"
PKG_VERSION="1.0"
PKG_LICENSE="GPL-2.0-or-later"
PKG_SITE="https://github.com/hadesdevls/LibreELEC-Hades"
PKG_URL=""
PKG_DEPENDS_TARGET="toolchain Python3:host x265:host"
PKG_LONGDESC="The test patterns of Kodi (System > Picture calibration > Test patterns) in SDR, HDR10, Dolby Vision and 3D, made at build time."
PKG_TOOLCHAIN="manual"
# the clips of "Check picture and sound" give the colour maths, the HEVC and Matroska writers and the RPU writer
# (their files, not their build): a change in them makes these patterns again
PKG_NEED_UNPACK="$(get_pkg_directory hades-check)/clips"

# The patterns are made here, at build time, by patterns/gen_patterns.py: pictures of its own, coded
# without loss by x265, which runs on the build host only (x265:host, outside the toolchain's PATH, as
# for hades-check); no encoder goes into the image. The host test of the files is
# tests/check_patterns_tests.py (it does not run in the build): every sample decodes to the code asked
# for, the chapters, the colour, the HDR metadata, the level 1 of every RPU, and in 3D what each eye gets. It reads the RPUs with
# hades-check's tests/dovi_blocks.c, built as hades-check's tests/run_tests.sh builds it. Two more host tests take
# Kodi's own code on a software OpenGL ES, built as tools/regress/dvbridge builds its tests (rg_bridge):
#  - tests/patterns_bridge_test.c: the Dolby Vision file through Kodi's Dolby Vision bridge (tools/dvbridge): the
#    transport carries each pattern's level 1 and scene refresh, and every flat sample is its code x 4;
#  - tests/patterns_shader_test.c: the HDR10 file through Kodi's video shaders (system/shaders/GLES) with the matrix
#    of Kodi's CConvertMatrix (tests/kodi_yuvmat.cpp): every flat pixel is the full-range code of its Y'CbCr. The
#    shaders compute at full precision where the GPU has it (GL_FRAGMENT_PRECISION_HIGH, as Mesa's software GL), so
#    the codes are exact as Kodi draws them.
HADES_PATTERNS_X265="${TOOLCHAIN}/lib/hades-check/bin/x265"

make_target() {
  case "${PKG_BUILD}" in
    */hades-patterns-*) rm -rf "${PKG_BUILD}/patterns-out" ;;
    *) die "hades-patterns: unexpected build folder ${PKG_BUILD}" ;;
  esac
  [ -x "${HADES_PATTERNS_X265}" ] || die "hades-patterns: ${HADES_PATTERNS_X265} cannot be run"
  # (-B: no __pycache__ in the package's folders, whose files make the build's stamp)
  LC_ALL=C TZ=UTC ${TOOLCHAIN}/bin/python3 -I -B ${PKG_DIR}/patterns/gen_patterns.py \
    --clips "$(get_pkg_directory hades-check)/clips" --x265 "${HADES_PATTERNS_X265}" \
    --out ${PKG_BUILD}/patterns-out || die "hades-patterns: the patterns were not made"
  (cd ${PKG_BUILD}/patterns-out && find . -maxdepth 1 -type f ! -name SHA256SUMS | sed 's|^\./||' |
    LC_ALL=C sort | xargs sha256sum > SHA256SUMS)
}

makeinstall_target() {
  mkdir -p ${INSTALL}/usr/share/hades/patterns
  cp ${PKG_BUILD}/patterns-out/* ${INSTALL}/usr/share/hades/patterns/
  # what is installed is what SHA256SUMS lists, file by file, and nothing else
  (cd ${INSTALL}/usr/share/hades/patterns && sha256sum --check --quiet --strict SHA256SUMS) ||
    die "hades-patterns: the installed patterns do not match their SHA256SUMS"
  [ "$(ls ${INSTALL}/usr/share/hades/patterns | grep -vc '^SHA256SUMS$')" = "$(wc -l <${INSTALL}/usr/share/hades/patterns/SHA256SUMS)" ] ||
    die "hades-patterns: a file is installed that SHA256SUMS does not list"
}
