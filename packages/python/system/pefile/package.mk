# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades

PKG_NAME="pefile"
PKG_VERSION="2024.8.26"
PKG_SHA256="0d0eb68f0f169182613dc64b3ab50b20855508c1c1d2faafe8fccf23edb6a345"
PKG_LICENSE="MIT"
PKG_SITE="https://github.com/erocarrera/pefile"
PKG_URL="https://raw.githubusercontent.com/erocarrera/pefile/4b3b1e2e568a88d4f1897d694d684f23d9e270c4/pefile.py"
PKG_SOURCE_NAME="${PKG_NAME}-${PKG_VERSION}.py"
PKG_DEPENDS_TARGET="toolchain Python3"
PKG_DEPENDS_UNPACK="pefile-license pefile-ordlookup pefile-oleaut32 pefile-ws2-32 pefile-wsock32"
PKG_LONGDESC="PE file support for the systemd ukify tool"
PKG_TOOLCHAIN="manual"

unpack() {
  local src="${SOURCES}/${PKG_NAME}/${PKG_SOURCE_NAME}"
  [[ -f "${src}" && ! -L "${src}" ]] || die "${PKG_NAME}: expected one regular file"
  install -Dm644 "${src}" "${PKG_BUILD}/input/${PKG_URL##*/}"
}

# ukify imports pefile, which imports all three tables through ordlookup.
# Keep each file in the source manifest without fetching the test corpus.
makeinstall_target() {
  local p path dir src url sha dst files record
  local site="${INSTALL:?}/usr/lib/${PKG_PYTHON_VERSION:?}/site-packages"
  local license="${INSTALL}/usr/share/licenses/pefile/LICENSE"
  local -a modules=()

  [[ ! -e "${INSTALL}/usr" && ! -L "${INSTALL}/usr" ]] || die "pefile: unexpected files in staging area"
  for p in "${PKG_NAME}" ${PKG_DEPENDS_UNPACK}; do
    case "${p}" in
      pefile)            path="pefile.py" ;;
      pefile-license)    path="LICENSE" ;;
      pefile-ordlookup)  path="ordlookup/__init__.py" ;;
      pefile-oleaut32)   path="ordlookup/oleaut32.py" ;;
      pefile-ws2-32)     path="ordlookup/ws2_32.py" ;;
      pefile-wsock32)    path="ordlookup/wsock32.py" ;;
      *) die "pefile: unexpected input ${p}" ;;
    esac

    dir="$(get_build_dir "${p}")/input"
    src="${SOURCES}/${p}/$(get_pkg_variable "${p}" PKG_SOURCE_NAME)"
    url="$(get_pkg_variable "${p}" PKG_URL)"
    sha="$(get_pkg_sha256 "${p}")"
    [[ "${url}" = "${PKG_URL%/*}/${path}" ]] || die "pefile: inconsistent origin for ${p}"
    for record in "${src}" "${src}.url" "${src}.sha256"; do
      [[ -f "${record}" && ! -L "${record}" ]] || die "pefile: missing regular file ${record}"
    done
    [[ ! -L "${dir}" && -f "${dir}/${path##*/}" && ! -L "${dir}/${path##*/}" &&
       "$(find "${dir}" -mindepth 1 -printf x)" = x ]] || die "pefile: expected only ${path} in ${p}"
    cmp -s "${src}.url" <(echo "${url}") || die "pefile: wrong source URL for ${p}"
    cmp -s "${src}.sha256" <(echo "${sha}") || die "pefile: wrong checksum record for ${p}"

    if [ "${path}" = LICENSE ]; then
      dst="${license}"
    else
      dst="${site}/${path}"
      modules+=("${dst}")
    fi
    [[ ! -e "${dst}" && ! -L "${dst}" ]] || die "pefile: duplicate file ${path}"
    install -Dm644 "${dir}/${path##*/}" "${dst}"
    [[ "$(sha256sum "${dst}")" = "${sha}  ${dst}" ]] || die "pefile: wrong checksum for ${path}"
    cmp -s "${src}" "${dst}" || die "pefile: source changed for ${p}"
  done

  [[ -f "${license}" && ${#modules[@]} = 5 ]] || die "pefile: incomplete set of inputs"
  python_compile "${site}"
  for dst in "${modules[@]}"; do
    [[ -s "${dst}c" && ! -L "${dst}c" ]] || die "pefile: missing bytecode for ${dst}"
  done
  files="$(find "${INSTALL}" ! -type d -printf .)"
  [ "${#files}" = 6 ] || die "pefile: unexpected bytecode layout"
}
