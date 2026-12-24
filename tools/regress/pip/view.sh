#!/bin/bash
# view.sh <command...>, inside unshare -rm: a copy-on-write view of the Kodi of the build folder, which is not written
set -e
P=$REGRESS_LE_BUILD/toolchain S=$P/x86_64-libreelec-linux-gnu/sysroot
D=$(ls -d "$REGRESS_LE_BUILD"/build/kodi-[0-9a-f]*)
mount -t overlay overlay -o "lowerdir=$D,upperdir=$PIP_WORK/up,workdir=$PIP_WORK/wk,userxattr" "$D"
[ -z "${PIP_OVER:-}" ] || mount -t overlay overlay -o "lowerdir=$PIP_OVER:$S/usr,userxattr" "$S/usr"
cd "$D/.x86_64-libreelec-linux-gnu"
export KSRC=$D KBD=$D/.x86_64-libreelec-linux-gnu P
export PATH=$P/bin:$P/sbin:/usr/bin:/bin CCACHE_DISABLE=1 LC_ALL=C
export PKG_CONFIG=$P/bin/pkg-config PKG_CONFIG_PATH= PKG_CONFIG_SYSROOT_BASE=$REGRESS_LE_BUILD PKG_CONFIG_SYSROOT_DIR=$S
export PKG_CONFIG_LIBDIR=$S/usr/lib/pkgconfig:$S/usr/share/pkgconfig PKG_CONFIG_ALLOW_SYSTEM_CFLAGS=1 PKG_CONFIG_ALLOW_SYSTEM_LIBS=1
exec "$@"
