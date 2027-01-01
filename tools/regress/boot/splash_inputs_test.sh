#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Build stamps must follow the same splash files as the install hooks.
# Work on an isolated tree, never in the image or in the checkout.
set -e
src=$(cd "$1" && pwd)
ROOT=$(cd "$2" && pwd)
[ "$src" != "$ROOT" ] && [ -z "$(ls -A "$ROOT")" ] || exit 2
cd "$ROOT"
PROJECT=Generic DEVICE= DISTRO=LibreELEC
DISTRO_DIR=$ROOT/distributions PROJECT_DIR=$ROOT/projects
common=$DISTRO_DIR/$DISTRO/splash
override=$PROJECT_DIR/$PROJECT/splash
mkdir -p "$common" "$override" kit/share/hades-picture fake
cp "$src"/distributions/LibreELEC/splash/splash-{720,1080}.png "$common"
touch fake/ply-image fake/hades-picture
PKG_BUILD=$ROOT/fake TOOLCHAIN=$ROOT/kit
sed -n '/^calculate_stamp() {$/,/^}$/p; /^find_path() {$/,/^}$/p; /^find_file_path() {$/,/^}$/p' \
    "$src/config/functions" > helpers
. ./helpers

measure() (
  PKG_DIR=$ROOT/$1
  PKG_NEED_UNPACK= PKG_STAMP=
  . "$PKG_DIR/package.mk"
  if declare -F configure_package >/dev/null; then configure_package; fi
  calculate_stamp
)

install_picture() (
  PKG_DIR=$ROOT/$1
  INSTALL=$ROOT/install/$2
  . "$PKG_DIR/package.mk"
  if declare -F configure_package >/dev/null; then configure_package; fi
  if [ "$PKG_NAME" = plymouth-lite ]; then
    (cd "$PKG_BUILD" && makeinstall_init)
    dest=$INSTALL/splash
  else
    makeinstall_target
    dest=$INSTALL/usr/share/splash
  fi
  cmp "$3/splash-1080.png" "$dest/splash-1080.png"
  if [ "${2##*/}" = overlay ]; then
    [ ! -e "$dest/splash-720.png" ]
  else
    cmp "$3/splash-720.png" "$dest/splash-720.png"
  fi
)

for pkg in packages/tools/plymouth-lite packages/sysutils/hades-picture; do
  mkdir -p "$pkg/scripts"
  cp "$src/$pkg/package.mk" "$pkg"
  touch "$pkg/scripts/boot-picture"
done
# Exercise replacement, overrides and a return to the distribution artwork.
for pkg in packages/tools/plymouth-lite packages/sysutils/hades-picture; do
  label=$(basename "$pkg")
  INSTALL_ROOT="$ROOT/$label"
  mkdir -p "$INSTALL_ROOT"
  before=$(measure "$pkg")
  [[ $before =~ ^[0-9a-f]{64}$ ]]
  install_picture "$pkg" "$label/original" "$common"
  cp "$common/splash-720.png" "$common/splash-1080.png"
  after=$(measure "$pkg")
  [ "$before" != "$after" ] || { echo "FAIL: $label missed a replacement"; exit 1; }
  install_picture "$pkg" "$label/changed" "$common"
  cp "$src/distributions/LibreELEC/splash/splash-1080.png" "$override"
  project=$(measure "$pkg")
  [ "$after" != "$project" ] || { echo "FAIL: $label missed the project override"; exit 1; }
  install_picture "$pkg" "$label/overlay" "$override"
  cp "$src/distributions/LibreELEC/splash/splash-1080.png" "$common"
  [ "$(measure "$pkg")" = "$project" ] || { echo "FAIL: $label tracked a hidden file"; exit 1; }
  mv "$override/splash-1080.png" "$INSTALL_ROOT/previous.png"
  [ "$(measure "$pkg")" = "$before" ] || { echo "FAIL: $label did not restore the original input"; exit 1; }
  echo "SPLASHIMAGE=other" > "$common/splash.conf"
  if [ "$label" = plymouth-lite ]; then
    [ "$(measure "$pkg")" != "$before" ]
    install_picture "$pkg" "$label/config" "$common"
    cmp "$common/splash.conf" "install/$label/config/splash/splash.conf"
  else
    [ "$(measure "$pkg")" = "$before" ]
  fi
  mv "$common/splash.conf" "$INSTALL_ROOT/previous.conf"
  echo "checked $label $before $after $project"
done
echo "SPLASH INPUTS PASSED"
