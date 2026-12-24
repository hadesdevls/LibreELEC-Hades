#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# run-patches.sh: what the patches and the recipes of the tree at REGRESS_LE_REF say of themselves:
#   identity  every patch of Hades (packages/ and projects/) is signed by Hades' own identity, Hades
#             <15710513+hadesdevls@users.noreply.github.com> (identity_check.py): a patch signed by a misspelt account
#             (hadesdvls, three kernel patches of 1.2 before review) or by the owner's account would be published so.
#             And the other way: a copy of one patch of Hades with its From: line misspelt must be found.
#   settings  (1.3.1) the download of an update says when it writes the file to the drive and checks it
#             (settings_writing_test.py): LibreELEC-settings of the recipe (REGRESS_SOURCES, its SHA256 checked) with
#             the tree's patches at --fuzz=0. And the other way: without LibreELEC-settings-9121 it must fail.
#   users     no two users or groups of the image have one number (users_check.py): to the kernel they would be one. And
#             the other way: a recipe that takes a number that another has must be found.
# usage: run-patches.sh all | verdict [<log>] | <stage>...       (settings: lib/regress.sh)
# Writes only under $REGRESS_WORK/patches.
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../lib/regress.sh"
rg_init patches

stage_identity() {
  local T=$RG_W/tree M=$RG_W/mutant L one
  rg_le_tree "$T" packages projects || { rg_item identity FAILED "no tree of $REGRESS_LE_REF"; return 1; }
  L=$RG_W/logs/identity.log
  rg_log "$L" $RG_PY "$HERE/identity_check.py" "$T"
  if [ "$(rg_exit "$L")" = 0 ]; then
    rg_item identity PASSED "$(grep -a -m1 -E '^[0-9]+ patches' "$L")"
  else
    rg_item identity FAILED "$(grep -a -m1 -E '^[0-9]+ patches' "$L"); $(grep -a -m1 '^WRONG' "$L" | cut -c1-200)"
  fi
  # the other way: one patch of Hades, its From: line misspelt as it was found in 1.2 before review
  one=$(grep -r -l -m1 -F 'From: Hades <15710513+hadesdevls@users.noreply.github.com>' --include='*.patch' "$T" | sort | head -n 1)
  if [ -z "$one" ]; then
    rg_item identity.mutant FAILED "no patch of Hades in the tree to make a mutant of"
  else
    rg_fresh "$M"
    sed '0,/^From: Hades <15710513+hadesdevls@/s//From: Hades <15710513+hadesdvls@/' "$one" > "$M/mutant.patch"
    L=$RG_W/logs/identity-mutant.log
    rg_log "$L" $RG_PY "$HERE/identity_check.py" "$M"
    if [ "$(rg_exit "$L")" != 0 ] && grep -a -q '^WRONG mutant.patch: From: Hades <15710513+hadesdvls@' "$L"; then
      rg_item identity.mutant PASSED "a copy of ${one#$T/} signed hadesdvls is found: $(grep -a -m1 -E '^[0-9]+ patches' "$L")"
    else
      rg_item identity.mutant FAILED "a copy of ${one#$T/} signed hadesdvls is not found: $(rg_last "$L")"
    fi
  fi
  rg_rm "$T" "$M"
}

stage_settings() {
  local P=packages/mediacenter/LibreELEC-settings T=$RG_W/settings ver sha tb kind p L v
  ver=$(rg_pkgvar $P PKG_VERSION)
  sha=$(rg_pkgvar $P PKG_SHA256)
  tb=$(rg_source LibreELEC-settings "LibreELEC-settings-$ver.tar.gz") ||
    { rg_item settings FAILED "no LibreELEC-settings-$ver.tar.gz in REGRESS_SOURCES"; return 1; }
  [ -n "$sha" ] && [ "$(sha256sum "$tb" | cut -d' ' -f1)" = "$sha" ] ||
    { rg_item settings FAILED "$tb is not the archive of the recipe (its SHA256)"; return 1; }
  rg_le_tree "$T/tree" $P
  for kind in with without; do
    rg_fresh "$T/$kind"
    tar -xzf "$tb" -C "$T/$kind" --strip-components=1
    for p in $(ls "$T/tree/$P/patches/"*.patch | sort); do
      if [ $kind = without ]; then
        # (its text stays: 9935 is written beside it)
        case $p in *LibreELEC-settings-9121-*)
          awk '/^diff --git /{ on = $3 ~ /^a\/resources\/language\// } on' "$p" > "$T/words.patch"
          p=$T/words.patch ;;
        esac
      fi
      patch -d "$T/$kind" -p1 --fuzz=0 -s --no-backup-if-mismatch < "$p" ||
        { rg_item settings FAILED "$(basename "$p") does not apply at --fuzz=0"; rg_rm "$T"; return 1; }
    done
  done
  L=$RG_W/logs/settings.log
  rg_log "$L" $RG_PY "$HERE/settings_writing_test.py" "$T/with"
  if [ "$(rg_exit "$L")" = 0 ]; then
    rg_item settings PASSED "$(rg_last "$L")"
  else
    rg_item settings FAILED "$(grep -a -m1 '^FAIL' "$L" | cut -c1-200)"
  fi
  # (3.0) every text of the add-on in Spanish (settings_spanish_test.py), and the same without the ten that had none
  L=$RG_W/logs/settings-spanish.log
  rg_log "$L" $RG_PY "$HERE/settings_spanish_test.py" "$T/with"
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item settings-spanish "$(rg_say "$v")" "$(rg_rest "$v")"
  L=$RG_W/logs/settings-spanish.without-9971.log
  # (its texts out, one by one: the patches after it write beside them)
  $RG_PY - "$T/with" "$T/tree/$P/patches/"LibreELEC-settings-9971-*.patch <<'PY'
import re, sys
from pathlib import Path
ids = set(re.findall(r'^\+msgctxt "(#\d+)"$', Path(sys.argv[2]).read_text(encoding='utf-8'), re.M))
for lang in 'es_es', 'es_ar', 'es_mx':
    f = Path(sys.argv[1]) / f'resources/language/resource.language.{lang}/strings.po'
    pieces = f.read_text(encoding='utf-8').split('\n\n')
    f.write_text('\n\n'.join(p for p in pieces if not re.match(r'\n*msgctxt "(#\d+)"', p) or re.match(r'\n*msgctxt "(#\d+)"', p)[1] not in ids), encoding='utf-8')
PY
  rg_log "$L" $RG_PY "$HERE/settings_spanish_test.py" "$T/with"
  v=$(rg_fails "$L" 3 '^FAIL: es_')
  rg_item settings-spanish.without-9971 "$(rg_say "$v")" "$(rg_rest "$v")"
  L=$RG_W/logs/settings-without.log
  rg_log "$L" $RG_PY "$HERE/settings_writing_test.py" "$T/without"
  if [ "$(rg_exit "$L")" != 0 ] && grep -a -q '^FAIL: download() takes no writing callback' "$L"; then
    rg_item settings.without PASSED "without LibreELEC-settings-9121 it fails: $(rg_last "$L")"
  else
    rg_item settings.without FAILED "without LibreELEC-settings-9121: $(rg_last "$L")"
  fi
  rg_rm "$T"
}

stage_users() {
  local T=$RG_W/tree L=$RG_W/logs/users.log R=packages/mediacenter/hades-web/package.mk
  rg_le_tree "$T" packages projects || { rg_item users FAILED "no tree of $REGRESS_LE_REF"; return 1; }
  rg_log "$L" $RG_PY "$HERE/users_check.py" "$T"
  if [ "$(rg_exit "$L")" = 0 ]; then
    rg_item users PASSED "$(rg_last "$L")"
  else
    rg_item users FAILED "$(grep -a -m1 -E '^(WRONG|BAD)' "$L" | cut -c1-200)"
  fi
  # the other way: the user of the page takes the number of the one of the Blu-ray menus
  sed -i -E 's/^( *add_user hadesweb x )[0-9]+ /\1975 /' "$T/$R"
  L=$RG_W/logs/users-mutant.log
  rg_log "$L" $RG_PY "$HERE/users_check.py" "$T"
  if [ "$(rg_exit "$L")" != 0 ] && grep -a -q '^WRONG user 975 is hadesbdj .* and hadesweb ' "$L"; then
    rg_item users.mutant PASSED "hadesweb with the number of hadesbdj is found: $(rg_last "$L")"
  else
    rg_item users.mutant FAILED "hadesweb with the number of hadesbdj is not found: $(rg_last "$L")"
  fi
  rg_rm "$T"
}

rg_main "identity settings users" "$@"
