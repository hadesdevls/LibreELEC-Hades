# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2020-present Team LibreELEC (https://libreelec.tv)

PKG_NAME="dbussy"
PKG_VERSION="6bd52a849e631e0432a7d7bc7b07651bdbff9f0e"
PKG_SHA256="c636a2d420fa9c41af1f5ff20e0734252e2039d26079b5fd6fb90ba684c93694"
PKG_LICENSE="LGPL-2.1-or-later"
PKG_SITE="https://gitlab.com/ldo/dbussy"
PKG_URL="https://gitlab.com/ldo/dbussy/-/archive/${PKG_VERSION}/dbussy-${PKG_VERSION}.tar.gz"
PKG_DEPENDS_TARGET="toolchain Python3 dbus setuptools:host"
PKG_LONGDESC="DBussy is a wrapper around libdbus, written in pure Python"
PKG_TOOLCHAIN="python"

post_makeinstall_target() {
  python_remove_source
}
