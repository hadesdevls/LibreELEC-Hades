# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# A private work directory per part keeps inputs, temporary builds and mutations apart.
rg_parts_main() {
  local first=$1 second=$2 all=$3 part s selected= seal= left=0 right=0
  shift 3
  if [ "${1:-}" != part ]; then
    rg_main "$all" "$@"
    return $?
  fi
  local split=0 caches=0
  if [ "$#" = 3 ] && [ "$2" = core ] && [ "$3" = --separate-cache ] && [ "$RG_GROUP" = kodi-host ]; then
    split=1
  else
    [ "$#" = 2 ] || rg_fail "part expects one name"
  fi
  part=$2
  case $part in
    core|"$first"|"$second") ;;
    cache) [ "$RG_GROUP" = kodi-host ] || rg_fail "invalid part: $part"; split=1 ;;
    seal) [ "$RG_GROUP" = boot ] || rg_fail "invalid part: $part" ;;
    *) rg_fail "invalid part: $part" ;;
  esac
  [ "$(basename "$REGRESS_WORK")" = "$RG_GROUP.$part" ] || rg_fail "no separate folder for $part"
  mkdir "$REGRESS_WORK/.part-started" || rg_fail "part already used"
  for s in $all; do
    case $s in
      "$first") left=$((left + 1)); [ "$part" = "$first" ] || continue ;;
      "$second") right=$((right + 1)); [ "$part" = "$second" ] || continue ;;
      cache)
        caches=$((caches + 1))
        if [ "$split" = 1 ]; then
          [ "$part" = cache ] || continue
        else
          [ "$part" = core ] || continue
        fi ;;
      sealinit|sbrenew|sbroll)
        if [ "$RG_GROUP" = boot ]; then
          seal="$seal $s"
          [ "$part" = seal ] || continue
        else
          [ "$part" = core ] || continue
        fi ;;
      *) [ "$part" = core ] || continue ;;
    esac
    selected="$selected $s"
  done
  [ "$left" = 1 ] && [ "$right" = 1 ] && [ -n "$selected" ] || rg_fail "invalid stage list"
  if [ "$RG_GROUP" = boot ]; then
    [ "$seal" = " sealinit sbrenew sbroll" ] || rg_fail "invalid boot stage list"
  fi
  [ "$split" = 0 ] || [ "$caches" = 1 ] || rg_fail "missing or repeated cache stage"
  local RG_RUN_PART=$part
  rg_main "${selected# }" all
}
