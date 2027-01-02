#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# run-playerinfo.sh: the player information of Hades in the Kodi tree of REGRESS_KODI_REF (Estuary's panel, the
# generated pages for other skins in system/hades) and the language files, without Kodi, each check with its other
# direction (a broken copy of the files must fail it):
#   pocheck     settings.xml parses; each strings.po is well formed, without a duplicate id, every entry apart from the
#               next as Kodi reads them; the ids of Hades in Estuary's files in order; the strings of Hades of every
#               language with the msgid of en_gb and a msgstr that is not empty; and every text of Hades in Kodi's own
#               catalogue in the three Spanish ones (po_check.py)
#   picheck     make-playerinfo.py --check (system/hades is what it makes of Estuary's files); validate_skin.py (the
#               strings in four languages, $VAR/$MAP/includes, the properties read and published, tabs and pages,
#               no text of the pages that says TV-led in native Dolby Vision Low-Latency, and the row Live bitrate
#               without its video part with music) with its broken copies (validate_skin_mutants.py);
#               validate_hades_dialog.py (the generated pages); the shapes of system/hades are those of the Hades skin
#   skinpasses  the row of the GPU time of the passes (hades.dv.passes) in the generated dialog and in Estuary's file,
#               and every text of the panel fits its label as Kodi measures it, in en_gb, es_es, es_ar, es_mx, de_de
#               and ru_ru (skin_check.py: FreeType through ctypes, the fonts of the tree); and in each of the other
#               languages that the image has the letters of, with both skins, nothing is cut: what does not fit scrolls
#   focus       the way of the focus in the pages of Estuary, of system/hades and of the Hades skin of this tree, as
#               Kodi moves it (focus_check.py): what closes the panel, "?" and the rows that it leads to, the buttons,
#               and the words of each term; and tools/hades-playerinfo/explain-rows.py --check (each row with the term
#               and the directions that the script gives it); and the variables of the Hades skin, which say what the
#               ones of Estuary do (skin_variables.py); with broken copies
#   settings    the layout of the settings (settings_layout_check.py): every setting id of 1.1 still there (a value set
#               in 1.1 is kept, and 1.1 reads it back), the groups and their order, levels, parents, the override files
#               of the build, the strings of the layout in four languages; with its broken copies
# usage: run-playerinfo.sh all | verdict [<log>] | <stage>...      (settings: lib/regress.sh)
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
# shellcheck source=../lib/regress.sh
. "$HERE/../lib/regress.sh"
rg_init playerinfo

setup() { K=$(rg_kodi) || rg_fail "no Kodi tree of $REGRESS_KODI_REF"; }
# same_shapes <folder>: each shape is the one of the Hades skin with its name (enable.png, what is on, and those that
# make-shapes.py draws are of the panel alone: no other window of the skin has them)
same_shapes() {
  local f n=0
  for f in "$1"/*.png; do
    case ${f##*/} in enable.png | tab-first.png | tab-last.png | thin.png | place.png) continue ;; esac
    cmp "$f" "$HERE/../../../packages/mediacenter/kodi-theme-Hades/overlay/media/hades/$(basename "$f")" || return 1
    n=$((n + 1))
  done
  echo "$n shapes"
  [ "$n" -gt 0 ]
}
# copy <dest> <path>...: paths of the Kodi tree copied (the copies are changed, never the tree)
copy() {
  local d=$1 p
  shift
  rg_fresh "$d"
  for p in "$@"; do mkdir -p "$d/$(dirname "$p")" && cp -a "$K/$p" "$d/$p" || return 1; done
}
# edit <file> <old> <new>: an exact edit of a copy (the text there exactly once)
edit() {
  $RG_PY - "$1" "$2" "$3" <<'PY'
import sys
p, old, new = sys.argv[1:4]
t = open(p, encoding='utf-8', newline='').read()
if t.count(old) != 1:
    print('EDIT NOT APPLIED to %s: the text is there %d times: %r' % (p, t.count(old), old[:80]))
    sys.exit(3)
open(p, 'w', encoding='utf-8', newline='').write(t.replace(old, new))
PY
}

# --------------------------------------------------------------------------------------------------- pocheck
PO_FILES="system/settings/settings.xml addons/resource.language.en_gb/resources/strings.po
  addons/skin.estuary/language/resource.language.en_gb/strings.po addons/skin.estuary/language/resource.language.es_es/strings.po
  addons/skin.estuary/language/resource.language.es_ar/strings.po addons/skin.estuary/language/resource.language.es_mx/strings.po
  addons/skin.estuary/language/resource.language.de_de/strings.po system/language-overlay/resource.language.es_es/strings.po
  system/language-overlay/resource.language.es_ar/strings.po system/language-overlay/resource.language.es_mx/strings.po"
# po_mutant <name> <file> <python: the text t of the file changed>: a copy with one fault; po_check.py must fail it
po_mutant() {
  local d=$RG_W/po-$1 f=$2 r
  # shellcheck disable=SC2086
  copy "$d" $PO_FILES || { rg_item "pocheck-mutant-$1" FAILED "the copy could not be made"; return; }
  $RG_PY -c "import sys; p = sys.argv[1]; t = open(p, encoding='utf-8').read(); $3; open(p, 'w', encoding='utf-8').write(t)" "$d/$f"
  r=$($RG_PY "$HERE/po_check.py" "$d" 2>&1 | tail -n 1)
  rg_item "pocheck-mutant-$1" "$(echo "$r" | grep -q '^PO-CHECK FAILED' && echo PASSED || echo FAILED)" "a copy with $4: $r"
  rg_rm "$d"
}
stage_pocheck() {
  setup
  local L=$RG_W/logs/po-check.log v
  rg_log "$L" $RG_PY "$HERE/po_check.py" "$K"
  v=$(rg_pass "$L" '^PO-CHECK ALL PASSED')
  rg_item pocheck "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -c '^ok' "$L") files ok"
  po_mutant dup addons/skin.estuary/language/resource.language.en_gb/strings.po \
    "i = t.index('msgctxt \"#'); j = t.index('msgctxt \"#', i + 1); t = t + '\n' + t[i:j]" "an entry of Estuary's en_gb given twice"
  po_mutant order addons/skin.estuary/language/resource.language.es_es/strings.po \
    "import re; ids = [m for m in re.finditer(r'^msgctxt \"#(5[12][0-9]{3})\"\$', t, re.M) if 51740 <= int(m.group(1)) < 52000]; a, b = ids[0], ids[1]; t = t[:a.start()] + b.group(0) + t[a.end():b.start()] + a.group(0) + t[b.end():]" \
    "two ids of Hades in es_es out of order"
  po_mutant bare addons/skin.estuary/language/resource.language.es_es/strings.po \
    "t = t + '\\nmsgid \"An entry without msgctxt\"\\nmsgstr \"Una entrada sin msgctxt\"\\n'" \
    "an entry of es_es without msgctxt"
  po_mutant msgid addons/skin.estuary/language/resource.language.es_ar/strings.po \
    "i = t.index('\\nmsgid \"', t.index('msgctxt \"#3')); t = t[:i] + '\\nmsgid \"X' + t[i + 9:]" \
    "an Estuary string of es_ar with another msgid than en_gb"
  po_mutant form addons/resource.language.en_gb/resources/strings.po \
    "i = t.index('\nmsgstr \"', t.index('msgctxt \"#')); t = t[:i] + '\nmsgstr_x \"' + t[i + 9:]" "an entry of the core strings that is not msgctxt/msgid/msgstr"
  po_mutant joined addons/skin.estuary/language/resource.language.es_mx/strings.po \
    "j = t.index('msgctxt \"#', t.index('msgctxt \"#') + 1); k = t.rindex('\n\n', 0, j); t = t[:k] + t[k + 1:]" \
    "two entries of es_mx with no empty line between them (Kodi reads them as one)"
  po_mutant otherlang addons/skin.estuary/language/resource.language.de_de/strings.po \
    "import re; i = re.search(r'^msgctxt \"#5[0-9]{4}\"\nmsgid \"', t, re.M).end(); t = t[:i] + 'X' + t[i:]" \
    "a string of Hades in de_de with another msgid than en_gb"
  po_mutant notinen addons/skin.estuary/language/resource.language.de_de/strings.po \
    "t = t.rstrip('\\n') + '\\n\\nmsgctxt \"#99999\"\\nmsgid \"Gone\"\\nmsgstr \"Fort\"\\n'" \
    "a string of Hades in de_de that en_gb does not have"
  po_mutant empty addons/skin.estuary/language/resource.language.de_de/strings.po \
    "import re; m = re.search(r'^msgctxt \"#5[0-9]{4}\"\nmsgid \".*\"\nmsgstr (\".+\")\$', t, re.M); t = t[:m.start(1)] + '\"\"' + t[m.end(1):]" \
    "a string of Hades in de_de with an empty msgstr"
  po_mutant nospanish system/language-overlay/resource.language.es_mx/strings.po \
    "i = t.index('msgctxt \"#66483\"'); t = t[:i] + t[t.index('msgctxt ', i + 1):]" "a text of Hades in Kodi's catalogue with no Spanish of Mexico"
  po_mutant oldenglish system/language-overlay/resource.language.es_ar/strings.po \
    "i = t.index('msgid \"', t.index('msgctxt \"#66483\"')); t = t[:i + 7] + 'X' + t[i + 7:]" "one whose Spanish of Argentina is of another English"
}

# --------------------------------------------------------------------------------------------------- picheck
stage_picheck() {
  setup
  local L=$RG_W/logs/pi-check.log v M n
  # Check live and file rates together, with a binary substitution at each display site.
  L=$RG_W/logs/bitrate.log
  rg_log "$L" $RG_PY "$HERE/bitrate_check.py" "$K"
  v=$(rg_pass "$L" '^BITRATES PASSED: 7 decimal conversions, 7 binary substitutions rejected$')
  rg_item bitrate-units "$(rg_say "$v")" "$(rg_rest "$v")"
  # make-playerinfo.py --check: system/hades is what it makes from Estuary's files (it reads the tree, writes nothing)
  L=$RG_W/logs/make-playerinfo.log
  rg_log "$L" bash -c 'cd "$1" && exec '"$RG_PY"' tools/hades-playerinfo/make-playerinfo.py --check' _ "$K"
  v=$(rg_pass "$L" '^make-playerinfo: .*up to date$')
  rg_item make-playerinfo "$(rg_say "$v")" "$(rg_rest "$v")"
  # its other direction: a copy whose include of Estuary has another width is not up to date
  M=$RG_W/mkpi
  copy "$M" tools/hades-playerinfo system/hades addons/skin.estuary || rg_fail "copy"
  $RG_PY - "$M/addons/skin.estuary/xml/Includes_HadesPlayerInfo.xml" <<'PY'
import re, sys
p = sys.argv[1]
s = open(p, encoding="utf-8").read()
s2 = re.sub(r"<width>(\d+)</width>", lambda m: "<width>%d</width>" % (int(m.group(1)) + 7), s, count=1)
assert s2 != s
open(p, "w", encoding="utf-8").write(s2)
PY
  L=$RG_W/logs/make-playerinfo-changed.log
  rg_log "$L" bash -c 'cd "$1" && exec '"$RG_PY"' tools/hades-playerinfo/make-playerinfo.py --check' _ "$M"
  v=$(rg_exit "$L")
  rg_item make-playerinfo-changed "$([ "$v" = 1 ] && echo PASSED || echo FAILED)" "a copy with a width of an include changed: --check exit $v (1: not up to date); $(rg_last "$L" | cut -c1-120)"
  rg_rm "$M"
  # validate_skin.py (with the labels that the panel shows, ref/labels.txt), and every broken copy of it must fail
  L=$RG_W/logs/validate-skin.log
  rg_log "$L" $RG_PY "$HERE/validate_skin.py" "$K" "$HERE/ref/labels.txt"
  v=$(rg_pass "$L" '^skin checks: all passed')
  rg_item validate-skin "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -m1 '^note: labels of the reference' "$L" | cut -c7-)"
  # the labels' other direction: a reference with a label that the panel does not show
  cat "$HERE/ref/labels.txt" > "$RG_W/labels-more.txt" && echo 'hades.no.such.label' >> "$RG_W/labels-more.txt"
  L=$RG_W/logs/validate-skin-labels.log
  rg_log "$L" $RG_PY "$HERE/validate_skin.py" "$K" "$RG_W/labels-more.txt"
  rg_item validate-skin-labels "$([ "$(rg_exit "$L")" = 1 ] && grep -a -q 'showed hades.no.such.label' "$L" && echo PASSED || echo FAILED)" \
    "a reference with a label the panel does not show: exit $(rg_exit "$L"); $(grep -a -m1 'hades.no.such.label' "$L" | cut -c1-110)"
  L=$RG_W/logs/validate-skin-mutants.log
  rg_log "$L" $RG_PY "$HERE/validate_skin_mutants.py" "$K" "$RG_W/mut-skin" "$HERE/validate_skin.py"
  n=$(grep -a -c '^mutant ' "$L")
  v=$(grep -a -m1 '^mutants that survived or an unbroken copy that failed: ' "$L")
  if [ "$v" = "mutants that survived or an unbroken copy that failed: 0" ] && [ "$n" -ge 1 ] && [ "$(rg_exit "$L")" = 0 ]; then
    rg_item validate-skin-mutants PASSED "$n broken copies, every one fails validate_skin.py; the unbroken one passes"
  else rg_item validate-skin-mutants FAILED "${v:-no result line} ($n mutants); $(grep -a -E 'SURVIVED|not in|Error' "$L" | head -n 2 | cut -c1-120 | tr '\n' ';')"; fi
  # the round shapes of the player information (system/hades/shapes) are those of the Hades skin of this tree
  M=$RG_W/shapes-mut
  L=$RG_W/logs/shapes.log
  rg_log "$L" same_shapes "$K/system/hades/shapes"
  rg_item shapes-as-the-skin "$(rg_exit "$L" | grep -q '^0$' && echo PASSED || echo FAILED)" "$(grep -a -v '^==' "$L" | tail -n 1 | cut -c1-150)"
  L=$RG_W/logs/shapes-mutant.log
  rg_fresh "$M" && cp "$K"/system/hades/shapes/*.png "$M/" && cp "$M/r14.png" "$M/r22.png" || rg_fail "copy"
  rg_log "$L" same_shapes "$M"
  rg_item shapes-as-the-skin-mutant "$([ "$(rg_exit "$L")" = 1 ] && grep -a -q 'r22.png' "$L" && echo PASSED || echo FAILED)" \
    "a copy with another corner in r22.png: exit $(rg_exit "$L")"
  rg_rm "$M"
  # validate_hades_dialog.py, and a copy of system/hades with a variable that HadesIncludes.xml does not define
  L=$RG_W/logs/validate-hades-dialog.log
  rg_log "$L" $RG_PY "$HERE/validate_hades_dialog.py" "$K"
  v=$(rg_pass "$L" '^generated pages: all checks passed')
  rg_item validate-hades-dialog "$(rg_say "$v")" "$(rg_rest "$v")"
  local HADES_PAGES="system/hades addons/skin.estuary/xml/DialogPlayerProcessInfo.xml addons/skin.estuary/xml/Variables.xml
    addons/skin.estuary/language/resource.language.en_gb/strings.po addons/resource.language.en_gb/resources/strings.po"
  M=$RG_W/hd-mut
  copy "$M" $HADES_PAGES || rg_fail "copy"
  n=$(grep -o -m1 '\$VAR\[[A-Za-z0-9_]*\]' "$M/system/hades/DialogHadesPlayerInfo.xml" | head -n 1)
  L=$RG_W/logs/validate-hades-dialog-mutant.log
  if [ -n "$n" ] && $RG_PY -c "import sys; p, o = sys.argv[1:3]; t = open(p, encoding='utf-8').read(); open(p, 'w', encoding='utf-8').write(t.replace(o, '\$VAR[HadesNoSuchVariable]', 1))" "$M/system/hades/DialogHadesPlayerInfo.xml" "$n"; then
    rg_log "$L" $RG_PY "$HERE/validate_hades_dialog.py" "$M"
    v=$(rg_exit "$L")
    rg_item validate-hades-dialog-mutant "$([ "$v" = 1 ] && grep -a -q 'HadesNoSuchVariable' "$L" && echo PASSED || echo FAILED)" \
      "a copy of the generated dialog with $n made \$VAR[HadesNoSuchVariable]: exit $v; $(grep -a -m1 'HadesNoSuchVariable' "$L" | cut -c1-100)"
  else rg_item validate-hades-dialog-mutant FAILED "no \$VAR in the generated dialog to change"; fi
  rg_rm "$M"
  # one where "not known" is said also where the light of the scene is known, over it
  M=$RG_W/hd-over
  copy "$M" $HADES_PAGES || rg_fail "copy"
  L=$RG_W/logs/validate-hades-dialog-over.log
  if $RG_PY -c "import sys; p = sys.argv[1]; t = open(p, encoding='utf-8').read(); a = '<label>\$ADDON[skin.estuary 51853]</label>'; i = t.index('<visible>String.IsEmpty(Window(Home).Property(hades.dv.l1))', t.index(a)); open(p, 'w', encoding='utf-8').write(t[:i] + '<visible>!' + t[i + 9:])" "$M/system/hades/DialogHadesPlayerInfo.xml"; then
    rg_log "$L" $RG_PY "$HERE/validate_hades_dialog.py" "$M"
    v=$(rg_exit "$L")
    rg_item validate-hades-dialog-over "$([ "$v" = 1 ] && grep -a -q 'drawn one over the other' "$L" && echo PASSED || echo FAILED)" \
      "a copy of the generated dialog with \"not known\" where the light is known: exit $v; $(grep -a -m1 'drawn one over' "$L" | cut -c1-150)"
  else rg_item validate-hades-dialog-over FAILED "no \"not known\" of the light in the generated dialog to change"; fi
  rg_rm "$M"
  # and a copy of system/hades where the first control that runs PlayerControl(HadesDVOutput) closes the dialog instead
  M=$RG_W/hd-out
  copy "$M" $HADES_PAGES || rg_fail "copy"
  L=$RG_W/logs/validate-hades-dialog-output.log
  if $RG_PY -c "import sys; p = sys.argv[1]; t = open(p, encoding='utf-8').read(); assert 'PlayerControl(HadesDVOutput)' in t; open(p, 'w', encoding='utf-8').write(t.replace('PlayerControl(HadesDVOutput)', 'Close', 1))" "$M/system/hades/DialogHadesPlayerInfo.xml"; then
    rg_log "$L" $RG_PY "$HERE/validate_hades_dialog.py" "$M"
    v=$(rg_exit "$L")
    rg_item validate-hades-dialog-output "$([ "$v" = 1 ] && grep -a -q 'the output of this video is not reachable' "$L" && echo PASSED || echo FAILED)" \
      "a copy of the generated dialog with the first PlayerControl(HadesDVOutput) made Close: exit $v; $(grep -a -m1 'the output of this video' "$L" | cut -c1-110)"
  else rg_item validate-hades-dialog-output FAILED "no PlayerControl(HadesDVOutput) in the generated dialog to change"; fi
  rg_rm "$M"
  # and one where the first control that runs PlayerControl(HadesUpscaler) closes the dialog instead
  M=$RG_W/hd-ups
  copy "$M" $HADES_PAGES || rg_fail "copy"
  L=$RG_W/logs/validate-hades-dialog-upscaler.log
  if $RG_PY -c "import sys; p = sys.argv[1]; t = open(p, encoding='utf-8').read(); assert 'PlayerControl(HadesUpscaler)' in t; open(p, 'w', encoding='utf-8').write(t.replace('PlayerControl(HadesUpscaler)', 'Close', 1))" "$M/system/hades/DialogHadesPlayerInfo.xml"; then
    rg_log "$L" $RG_PY "$HERE/validate_hades_dialog.py" "$M"
    v=$(rg_exit "$L")
    rg_item validate-hades-dialog-upscaler "$([ "$v" = 1 ] && grep -a -q 'the upscaler of the videos of this kind is not reachable' "$L" && echo PASSED || echo FAILED)" \
      "a copy of the generated dialog with the first PlayerControl(HadesUpscaler) made Close: exit $v; $(grep -a -m1 'the upscaler of the videos' "$L" | cut -c1-110)"
  else rg_item validate-hades-dialog-upscaler FAILED "no PlayerControl(HadesUpscaler) in the generated dialog to change"; fi
  rg_rm "$M"
}

# --------------------------------------------------------------------------------------------------- skinpasses
# sc_mutant <item> <python: s2 made of s, the text of Includes_HadesPlayerInfo.xml> <what> <ERE of a FAIL line or "">
# [<file of the skin instead of that include>]: the tree as links with that file changed (the change must change it);
# skin_check.py must fail it
sc_mutant() {
  local item=$1 code=$2 what=$3 re=$4 M=$RG_W/sc-$1 f=${5:-addons/skin.estuary/xml/Includes_HadesPlayerInfo.xml} L n
  rg_fresh "$M"
  cp -as "$K/." "$M/" || { rg_item "$item" FAILED "the tree of links"; return; }
  rm -f "$M/$f"
  if ! $RG_PY -c "import re, sys; s = open(sys.argv[1], encoding='utf-8').read(); $code; assert s2 != s, 'the change does not apply'; open(sys.argv[2], 'w', encoding='utf-8').write(s2)" "$K/$f" "$M/$f"; then
    rg_item "$item" FAILED "the mutant does not apply to $f: $what"; rg_rm "$M"; return
  fi
  L=$RG_W/logs/$item.log
  rg_log "$L" $RG_PY "$HERE/skin_check.py" "$M"
  n=$(grep -a -c -E "^FAIL.*${re}" "$L")
  rg_item "$item" "$([ "$(rg_exit "$L")" = 1 ] && [ "$n" -gt 0 ] && echo PASSED || echo FAILED)" \
    "$what: exit $(rg_exit "$L"), $n failed checks; $(grep -a -m1 -E "^FAIL.*${re}" "$L" | cut -c1-120)"
  rg_rm "$M"
}
# each_language <tree> <name>: skin_check.py on the tree in every language that the image has the letters of, one at a time;
# how many there are, and those that failed
each_language() {
  local D=$RG_W/logs/$2
  rg_fresh "$D"
  ls "$K/system/language-overlay" | sed -n 's/^resource\.language\.//p' | grep -v -x -E 'am_et|hi_in|kn_in|ml_in|my_mm|si_lk|ta_in|te_in|th_th' |
    xargs -P "$RG_JOBS" -I{} sh -c "HADES_LANGS={} $RG_PY '$HERE/skin_check.py' '$1' > '$D/{}.log' 2>&1 < /dev/null"
  EACH=$(ls "$D" | wc -l)
  CUT=$(cd "$D" && grep -L -x 'SKIN-CHECK ALL PASSED' ./*.log | sed 's/^..//; s/\.log$//' | tr '\n' ' ')
}
# language_mutant <item> <python: s2 made of s, Estuary's DialogPlayerProcessInfo.xml> <what> <ERE of a FAIL line> <language>
language_mutant() { HADES_LANGS=$5 sc_mutant "$1" "$2" "$3, in $5" "$4" addons/skin.estuary/xml/DialogPlayerProcessInfo.xml; }
stage_skinpasses() {
  setup
  local L=$RG_W/logs/skin-check.log v r1 i1 r2 M
  r1=$(grep -c 'hades\.dv\.passes' "$K/system/hades/DialogHadesPlayerInfo.xml")
  i1=$(grep -c 'hades\.dv\.passes' "$K/addons/skin.estuary/xml/DialogPlayerProcessInfo.xml")
  rg_log "$L" $RG_PY "$HERE/skin_check.py" "$K"
  v=$(rg_pass "$L" '^SKIN-CHECK ALL PASSED')
  rg_item skin-check "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -c '^FAIL' "$L") texts cut"
  # ... and with the letter of the Hades skin, which takes the pages of Estuary and has variables and fonts of its own
  local S J
  S=$(cd "$HERE/../../../packages/mediacenter" && pwd) || rg_fail "no Hades skin in this tree"
  J=$RG_W/sc-hades
  rg_fresh "$J"
  cp -as "$K/." "$J/" || rg_fail "the tree of links"
  for f in Font.xml Variables.xml; do
    rm -f "$J/addons/skin.estuary/xml/$f"
    cp "$S/kodi-theme-Hades/overlay/xml/$f" "$J/addons/skin.estuary/xml/$f" || rg_fail "no $f in the Hades skin"
  done
  cp "$S/kodi/brand/src/Jost-VariableFont_wght.ttf" "$J/addons/skin.estuary/fonts/" || rg_fail "no letter of the Hades skin"
  L=$RG_W/logs/skin-check-hades.log
  rg_log "$L" $RG_PY "$HERE/skin_check.py" "$J"
  v=$(rg_pass "$L" '^SKIN-CHECK ALL PASSED')
  rg_item skin-check-hades "$(rg_say "$v")" "with the letter of the Hades skin: $(rg_rest "$v"); $(grep -a -c '^FAIL' "$L") texts cut"
  # every other language, in both: nothing is cut in any
  local EACH CUT
  each_language "$K" languages
  rg_item skin-check-languages "$([ "$EACH" -ge 60 ] && [ -z "$CUT" ] && echo PASSED || echo FAILED)" "$EACH languages, one by one; with something cut: ${CUT:-none}"
  each_language "$J" languages-hades
  rg_item skin-check-languages-hades "$([ "$EACH" -ge 60 ] && [ -z "$CUT" ] && echo PASSED || echo FAILED)" "$EACH languages, with the letter of the Hades skin; with something cut: ${CUT:-none}"
  language_mutant skin-check-language-cut 's2 = s.replace("<scroll>true</scroll>", "")' "the texts that do not fit cut instead of scrolled" 'px in a label of' fr_fr
  language_mutant skin-check-language-room 's2 = s.replace("!String.IsEmpty(VideoPlayer.VideoAspect) + String.IsEmpty(Player.Process(videodar))", "!String.IsEmpty(VideoPlayer.VideoAspect)")' \
    "the shape of the picture said twice" '12 rows take 588 of its 576 px' fr_fr
  # (3.0.1) the heading over the pages, the first thing that is read, does not scroll in any language
  sc_mutant skin-check-heading-scrolls 's2 = s.replace("<width>850</width>", "<width>600</width>")' \
    "the heading of a video that is not Dolby Vision in a label of 600 px" 'the heading [a-z0-9_]+ scrolls' \
    addons/skin.estuary/xml/DialogPlayerProcessInfo.xml
  # a copy with that letter at 30 px must be found to cut
  $RG_PY - "$J/addons/skin.estuary/xml/Font.xml" <<'PY'
import re, sys
s = open(sys.argv[1], encoding="utf-8").read()
s2 = re.sub(r"(<name>HadesPanel</name>\s*<filename>[^<]*</filename>\s*<size>)\d+", r"\g<1>30", s)
assert s2 != s
open(sys.argv[1], "w", encoding="utf-8").write(s2)
PY
  L=$RG_W/logs/skin-check-hades-mutant.log
  rg_log "$L" $RG_PY "$HERE/skin_check.py" "$J"
  rg_item skin-check-hades-mutant "$([ "$(rg_exit "$L")" = 1 ] && [ "$(grep -a -c '^FAIL.*HadesPanel' "$L")" -gt 0 ] && echo PASSED || echo FAILED)" \
    "that letter at 30 px: exit $(rg_exit "$L"), $(grep -a -c '^FAIL' "$L") texts cut"
  rg_rm "$J"
  # its other direction: the tree with every width of the panel (in its include and in the dialog, as a <width> or as
  # the width parameter of an include) made a third of what it is (copies of those two files in a tree of links to the
  # files of the tree)
  M=$RG_W/sc-mut
  rg_fresh "$M"
  cp -as "$K/." "$M/" || rg_fail "the tree of links"
  for f in addons/skin.estuary/xml/Includes_HadesPlayerInfo.xml addons/skin.estuary/xml/DialogPlayerProcessInfo.xml; do
    rm -f "$M/$f"
    $RG_PY - "$K/$f" "$M/$f" <<'PY'
import re, sys
s = open(sys.argv[1], encoding="utf-8").read()
s2 = re.sub(r"<width>(\d+)</width>", lambda m: "<width>%d</width>" % (int(m.group(1)) // 3), s)
s2 = re.sub(r'(<param name="width" value=")(\d+)(")', lambda m: "%s%d%s" % (m.group(1), int(m.group(2)) // 3, m.group(3)), s2)
open(sys.argv[2], "w", encoding="utf-8").write(s2)
PY
  done
  L=$RG_W/logs/skin-check-mutant.log
  rg_log "$L" $RG_PY "$HERE/skin_check.py" "$M"
  rg_item skin-check-mutant "$([ "$(rg_exit "$L")" = 1 ] && [ "$(grep -a -c '^FAIL' "$L")" -gt 0 ] && echo PASSED || echo FAILED)" \
    "every width of the panel a third: exit $(rg_exit "$L"), $(grep -a -c '^FAIL' "$L") texts cut; $(rg_last "$L" | cut -c1-80)"
  rg_rm "$M"
  # the rows of automatic height (a grouplist as high as what it holds, the value a text box as high as its lines up to
  # its max): a copy whose text boxes may hold one short line at most must cut the values of more than one line, and a
  # copy whose rows are at least 200 px high must overflow the columns (a checker that measured no text box, or took an
  # automatic height as 0, passes both)
  local n
  n=$(grep -c -E '<height min="1" max="[^"]+">auto</height>' "$K/addons/skin.estuary/xml/Includes_HadesPlayerInfo.xml")
  if [ "$n" -gt 0 ]; then
    sc_mutant skin-check-textbox-lines 's2 = re.sub(r"<height min=\"1\" max=\"[^\"]+\">auto</height>", "<height min=\"1\" max=\"20\">auto</height>", s)' \
      "every text box of automatic height at most 20 px high (one line, cut)" 'lines of at most'
    sc_mutant skin-check-autorow-room 's2 = re.sub(r"<height min=\"\$PARAM\[rowheight\]\" max=\"400\">auto</height>", "<height min=\"200\" max=\"400\">auto</height>", s)' \
      "every row of automatic height at least 200 px high (the columns overflow)" ''
  else
    rg_item skin-check-textbox-lines NOT-RUN "the panel of this tree has no text box of automatic height"
    rg_item skin-check-autorow-room NOT-RUN "the panel of this tree has no row of automatic height"
  fi
  # (1.2.3) the names of the speakers: a copy whose labels are as wide as their discs again (44 and 54, 1.2.2) must fail
  sc_mutant skin-check-speaker-room-before 's2 = s.replace("<width>$PARAM[room]</width>", "<width>$PARAM[size]</width>")' \
    "the labels of the speakers as wide as their discs (1.2.2)" 'speaker'
  # the rows of what the picture is given, in the column of the video output: a copy with the zoom to the active area
  # beside the stretch, which a view mode never has together, must reach the button of the upscaler
  if grep -q 'hades\.video\.stretch' "$K/addons/skin.estuary/xml/DialogPlayerProcessInfo.xml"; then
    sc_mutant skin-check-zoom-and-stretch 's2 = s.replace(" + String.IsEmpty(Window(Home).Property(hades.video.stretch))", "")' \
      "the row of the zoom to the active area beside that of the stretch" 'reaches' addons/skin.estuary/xml/DialogPlayerProcessInfo.xml
  else
    rg_item skin-check-zoom-and-stretch NOT-RUN "the panel of this tree has no row of the stretch"
  fi
  # a button of one page under its columns (the upscaler's, 5562, on the Video page): a copy with it moved up into the
  # column of the video output, and a copy with it on the button of the output of this video in the bar, must fail
  local D=addons/skin.estuary/xml/DialogPlayerProcessInfo.xml
  if grep -q '<control type="button" id="5562">' "$K/$D"; then
    sc_mutant skin-check-page-button-column 's2 = re.sub(r"(<control type=\"button\" id=\"5562\">\s*<left>\d+</left>\s*<top>)\d+(</top>)", r"\g<1>400\g<2>", s)' \
      "the button of the upscaler moved up to 400, into the column of the video output" 'reaches' "$D"
    sc_mutant skin-check-page-button-bar 's2 = re.sub(r"(<control type=\"button\" id=\"5562\">\s*<left>)\d+(</left>\s*<top>)\d+(</top>\s*<width>)\d+(</width>)", r"\g<1>1116\g<2>750\g<3>600\g<4>", s)' \
      "the button of the upscaler on the button of the output of this video, in the bar" 'lies on' "$D"
  else
    rg_item skin-check-page-button-column NOT-RUN "the panel of this tree has no button of the upscaler"
    rg_item skin-check-page-button-bar NOT-RUN "the panel of this tree has no button of the upscaler"
  fi
  # the graph of the light of a film over the rows of the Dolby Vision page, as it was up to 2.0
  sc_mutant skin-check-row-rule 's2 = s.replace("name=\"ruletop\" value=\"-1.5\"", "name=\"ruletop\" value=\"-3.5\"")' \
    "the rule of the rows of more lines two pixels higher than that of the others, as it was" 'a row of' \
    addons/skin.estuary/xml/DialogPlayerProcessInfo.xml
  sc_mutant skin-check-graph-over-rows 's2 = s.replace("<visible>!Skin.HasSetting(HadesPanelAllValues)</visible>", "")' \
    "the light of the film and every value of the page at once" 'lies over the column' "$D"
  M=$RG_W/sp-mut
  copy "$M" system/hades addons/skin.estuary/xml/DialogPlayerProcessInfo.xml || rg_fail "copy"
  sed -i 's/hades\.dv\.passes/hades.dv.nopasses/g' "$M/system/hades/DialogHadesPlayerInfo.xml"
  r2=$(grep -c 'hades\.dv\.passes' "$M/system/hades/DialogHadesPlayerInfo.xml")
  rg_rm "$M"
  if [ "$r1" -ge 1 ] && [ "$i1" -ge 1 ] && [ "$r2" = 0 ]; then
    rg_item skin-passes PASSED "the row of the pass times: $r1 in the generated dialog, $i1 in Estuary's DialogPlayerProcessInfo.xml; a copy without it: found 0 times"
  else rg_item skin-passes FAILED "the row of the pass times: $r1 in the generated dialog, $i1 in Estuary's file; the copy without it: $r2"; fi
}

# --------------------------------------------------------------------------------------------------- focus
# focus_mutant <item> <python: s2 made of s, Estuary's DialogPlayerProcessInfo.xml> <what> <ERE of a FAIL line>:
# focus_check.py must fail the copy
focus_mutant() {
  local item=$1 code=$2 what=$3 re=$4 M=$RG_W/focus-$1 X=addons/skin.estuary/xml L n
  copy "$M" $X/DialogPlayerProcessInfo.xml $X/Includes_HadesPlayerInfo.xml $X/Variables.xml || rg_fail "copy"
  if ! $RG_PY -c "import re, sys; p = sys.argv[1]; s = open(p, encoding='utf-8').read(); $code; assert s2 != s, 'the change does not apply'; open(p, 'w', encoding='utf-8').write(s2)" \
      "$M/$X/DialogPlayerProcessInfo.xml"; then
    rg_item "$item" FAILED "the mutant does not apply: $what"; rg_rm "$M"; return
  fi
  L=$RG_W/logs/$item.log
  rg_log "$L" $RG_PY "$HERE/focus_check.py" "$M/$X/DialogPlayerProcessInfo.xml" "$M/$X/Includes_HadesPlayerInfo.xml" "$M/$X/Variables.xml"
  n=$(grep -a -c -E "^FAIL.*${re}" "$L")
  rg_item "$item" "$([ "$(rg_exit "$L")" = 1 ] && [ "$n" -gt 0 ] && echo PASSED || echo FAILED)" \
    "$what: exit $(rg_exit "$L"), $n such checks failed; $(grep -a -m1 -E "^FAIL.*${re}" "$L" | cut -c1-120)"
  rg_rm "$M"
}
stage_focus() {
  setup
  local L v M X S name E=$K/tools/hades-playerinfo/explain-rows.py
  if [ ! -f "$E" ]; then
    rg_item focus-check NOT-RUN "the panel of this tree has no row that explains its term"
    return
  fi
  S=$(cd "$HERE/../../../packages/mediacenter/kodi-theme-Hades/overlay/xml" && pwd) || rg_fail "no Hades skin in this tree"
  X=$K/addons/skin.estuary/xml
  for name in estuary generated hades; do
    L=$RG_W/logs/focus-$name.log
    case $name in
      estuary) rg_log "$L" $RG_PY "$HERE/focus_check.py" "$X/DialogPlayerProcessInfo.xml" "$X/Includes_HadesPlayerInfo.xml" "$X/Variables.xml" ;;
      generated) rg_log "$L" $RG_PY "$HERE/focus_check.py" "$K/system/hades/DialogHadesPlayerInfo.xml" "$K/system/hades/HadesIncludes.xml" ;;
      # (since 3.0 the Hades skin takes the pages of Estuary, with variables of its own)
      hades) rg_log "$L" $RG_PY "$HERE/focus_check.py" "$X/DialogPlayerProcessInfo.xml" "$X/Includes_HadesPlayerInfo.xml" "$S/Variables.xml" ;;
    esac
    v=$(rg_pass "$L" '^FOCUS-CHECK ALL PASSED$')
    rg_item focus-$name "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -m1 '^focus:' "$L")"
  done
  # the variables of the Hades skin say what the ones of Estuary do, and a copy without one of the reasons is found
  L=$RG_W/logs/hades-variables.log
  rg_log "$L" $RG_PY "$HERE/skin_variables.py" "$X/Variables.xml" "$S/Variables.xml" "$X/DialogPlayerProcessInfo.xml" "$X/Includes_HadesPlayerInfo.xml"
  v=$(rg_pass "$L" '^SKIN-VARIABLES ALL PASSED')
  rg_item hades-variables "$(rg_say "$v")" "$(rg_rest "$v"); $(rg_last "$L" | cut -c1-160)"
  M=$RG_W/variables-mut; mkdir -p "$M"; grep -v 'hades.dv.reason),profile20)' "$S/Variables.xml" > "$M/Variables.xml"
  L=$RG_W/logs/hades-variables-missing.log
  rg_log "$L" $RG_PY "$HERE/skin_variables.py" "$X/Variables.xml" "$M/Variables.xml" "$X/DialogPlayerProcessInfo.xml" "$X/Includes_HadesPlayerInfo.xml"
  v=$(rg_exit "$L"); n=$(grep -a -c '^FAIL HadesDVReasonVar: only in Estuary' "$L")
  rg_item hades-variables-missing "$([ "$v" = 1 ] && [ "$n" = 1 ] && [ "$(grep -a -c '^FAIL' "$L")" = 1 ] && echo PASSED || echo FAILED)" \
    "a copy of the Hades skin without one of the reasons: exit $v, $(grep -a -c '^FAIL' "$L") failed"
  rg_rm "$M"
  L=$RG_W/logs/explain-rows.log
  rg_log "$L" $RG_PY "$E" --check "$K/addons/skin.estuary/xml"
  v=$(rg_exit "$L")
  rg_item explain-rows "$([ "$v" = 0 ] && echo PASSED || echo FAILED)" "--check of Estuary: exit $v; $(rg_last "$L" | cut -c1-120)"
  # a copy with the term of one row changed is not what the script writes
  M=$RG_W/explain-mut
  copy "$M" addons/skin.estuary/xml || rg_fail "copy"
  $RG_PY - "$M/addons/skin.estuary/xml/DialogPlayerProcessInfo.xml" <<'PY'
import re, sys
p = sys.argv[1]
s = open(p, encoding='utf-8').read()
s2 = re.sub(r'(<param name="term" value=")\w+(")', r'\g<1>other\g<2>', s, count=1)
assert s2 != s
open(p, 'w', encoding='utf-8').write(s2)
PY
  L=$RG_W/logs/explain-rows-changed.log
  rg_log "$L" $RG_PY "$E" --check "$M/addons/skin.estuary/xml"
  v=$(rg_exit "$L")
  rg_item explain-rows-changed "$([ "$v" = 1 ] && echo PASSED || echo FAILED)" "a copy with the term of one row changed: --check exit $v (1: not up to date)"
  rg_rm "$M"
  focus_mutant focus-term-unsaid 's2 = re.sub(r"(<param name=\"term\" value=\")\w+(\")", r"\g<1>other\g<2>", s, count=1)' \
    "a row whose term has no words" 'terms without words'
  focus_mutant focus-help-left-out 's2 = re.sub(r"\t*<ondown condition=\"[^\"]*\">5600</ondown>\n", "", s)' \
    'the tabs that no longer lead to "?"' 'neither down nor right'
  focus_mutant focus-change-unreached 's2 = re.sub(r"\t*<ondown condition=\"Control.IsVisible\(5564\)\">5564</ondown>\n", "", s)' \
    "the button of the advice that nothing leads to" '5564'
  focus_mutant focus-help-closes 's2 = re.sub(r"(<control type=\"togglebutton\" id=\"5600\">.*?<ondown>)0(</ondown>)", r"\g<1>Close\g<2>", s, flags=re.S)' \
    'the panel closed from "?" by who goes down through the rows' 'ondown from 5600 closes the panel'
  focus_mutant focus-card-unexplained 's2 = re.sub(r"(<include content=\"HadesPanelCard\w*\">\s*<param name=\"explained\" value=\")true", r"\g<1>false", s)' \
    "the cards without the focus and without words, as before 3.0" 'which is not there'
  focus_mutant focus-row-lost 's2 = re.sub(r"(<param name=\"before\" value=\")\d+(\")", r"\g<1>5550\g<2>", s)' \
    "rows whose left leaves for the tabs" 'leaves the rows'
}

# --------------------------------------------------------------------------------------------------- settings
# st_mutant <name> <file of the tree> <python: t changed> <what> [<extra override file>]: a tree of links with that file
# changed (the change must apply); settings_layout_check.py must fail it
st_mutant() {
  local M=$RG_W/st-$1 f=$2 L
  rg_fresh "$M"
  cp -as "$K/." "$M/" || { rg_item "settings-mutant-$1" FAILED "the tree of links"; return; }
  rm -f "$M/$f"
  if ! $RG_PY -c "import sys; t = open(sys.argv[1], encoding='utf-8').read(); t0 = t; $3; assert t != t0, 'the change does not apply'; open(sys.argv[2], 'w', encoding='utf-8').write(t)" "$K/$f" "$M/$f"; then
    rg_item "settings-mutant-$1" FAILED "the mutant does not apply to $f: $4"; rg_rm "$M"; return
  fi
  L=$RG_W/logs/settings-mutant-$1.log
  rg_log "$L" $RG_PY "$HERE/settings_layout_check.py" "$M" "$HERE/ref/settings-ids-1.1.txt" "${st_files[@]}" "$M/system/settings/linux.xml" "${@:5}"
  rg_item "settings-mutant-$1" "$([ "$(rg_exit "$L")" = 1 ] && grep -a -q '^SETTINGS-LAYOUT FAILED' "$L" && echo PASSED || echo FAILED)" \
    "$4: exit $(rg_exit "$L"); $(grep -a -m1 '^FAIL' "$L" | cut -c1-120)"
  rg_rm "$M"
}
stage_settings() {
  setup
  local L=$RG_W/logs/settings-layout.log v X=system/settings/settings.xml
  # Use the same appliance settings from the selected LibreELEC commit for the baseline and all mutations.
  local config=packages/mediacenter/kodi/config
  rg_le_tree "$RG_W/le-settings" "$config"/appliance{,-gbm,-gbm-generic}.xml || rg_fail "cannot read the appliance settings from $REGRESS_LE_REF"
  local -a st_files=("$RG_W/le-settings/$config"/appliance{,-gbm,-gbm-generic}.xml)
  rg_log "$L" $RG_PY "$HERE/settings_layout_check.py" "$K" "$HERE/ref/settings-ids-1.1.txt" "${st_files[@]}" "$K/system/settings/linux.xml"
  v=$(rg_pass "$L" '^SETTINGS-LAYOUT ALL PASSED')
  rg_item settings-layout "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -c '^ok' "$L") checks ok"
  # its other direction: a setting of 1.1 gone, the setting of Kodi back where it was, a child before its parent, an
  # override file that names a setting where it no longer is, a translation missing, the categories of 1.3 out of order
  # or not mapped
  st_mutant gone $X "import re; t = re.sub(r'\n[ \t]*<setting id=\"videoscreen.hadesdvmenus\".*?</setting>', '', t, count=1, flags=re.S)" \
    "a copy without the setting Dolby Vision for the menus (the value of 1.1 would be lost)"
  st_mutant back $X "t = t.replace('label=\"13436\" help=\"62502\"', 'label=\"13436\" help=\"36299\"', 1)" \
    "a copy where Adjust display HDR mode has Kodi's help again"
  st_mutant parent $X "t = t.replace('<setting id=\"videoscreen.hadeshdrassdr\" parent=\"winsystem.ishdrdisplay\"', '<setting id=\"videoscreen.hadeshdrassdr\" parent=\"videoscreen.hadesdvnative\"', 1)" \
    "a copy where Play HDR videos as SDR hangs from a setting of a later group"
  st_mutant unmapped xbmc/settings/dialogs/GUIDialogSettingsBase.cpp "t = t.replace('if (labelId == 62082 || labelId == 62083)', 'if (labelId == -62082)', 1)" \
    "a copy where the upscalers AiUpscale (film) and (animation) are not mapped to Estuary (English in Spanish)"
  # (1.3: the categories of Hades for the picture after Display, and their strings, which are past 62999)
  st_mutant categories $X "a = t.index('<category id=\"hdr\"'); b = t.index('<category id=\"projector\"'); c = t.index('<category id=\"picturecalibration\"'); t = t[:a] + t[b:c] + t[a:b] + t[c:]" \
    "a copy where the category Projector comes before HDR"
  st_mutant unmapped-category xbmc/settings/dialogs/GUIDialogSettingsBase.cpp "t = t.replace('if ((labelId >= 63700 && labelId <= 63707) ||', 'if ((labelId >= 63700 && labelId <= 63699) ||', 1)" \
    "a copy where the names and help of the categories Dolby Vision, HDR, Projector and Picture calibration are not mapped to Estuary"
  # (2.0: the strings of Hades from 64000 on; those of Dolby Vision mapped to a display, 64100 to 64199)
  st_mutant unmapped-2.0 xbmc/settings/dialogs/GUIDialogSettingsBase.cpp "t = t.replace('if (labelId >= 64100 && labelId <= 64199)', 'if (labelId >= 64100 && labelId <= 64099)', 1)" \
    "a copy where the strings of the curve, the black lift and brighter than mastered of Dolby Vision are not mapped to Estuary"
  # (3.1: a group with a condition that Kodi does not read there, so it shows on every PC)
  st_mutant group-shown $X "t = t.replace('<requirement>HAS_LIGHT_BAR</requirement>', '<visible><condition>HAS_LIGHT_BAR</condition></visible>', 1)" \
    "a copy where the group of the light bar hides itself with an element that Kodi does not read in a group"
  # (2.0: the reset of Hades; a setting of Hades in neither of its lists)
  st_mutant reset-list xbmc/settings/DisplaySettings.cpp "t = t.replace('    \"videoscreen.hadestwopictures\",\n', '', 1)" \
    "a copy where Two pictures is in neither list of Reset the settings of LibreELEC Hades"
  # (3.0: a button that nobody listens to: it is drawn, and does nothing)
  st_mutant deaf-button xbmc/settings/Settings.cpp "t = t.replace(' CSettings::SETTING_VIDEOSCREEN_HADESMETER,', '', 1)" \
    "a copy where nobody listens to Calibrate with a colour meter"
  # (3.0: a setting whose strings are only in the core and its overlays)
  st_mutant overlay system/language-overlay/resource.language.de_de/strings.po \
    "import re; t = re.sub(r'(msgctxt \"#65911\"\nmsgid \"[^\"\n]*\"\nmsgstr \")[^\"\n]*\"', r'\1\"', t, count=1)" \
    "a copy whose German overlay does not translate the help of the start badges"
  cat > "$RG_W/override-old-place.xml" <<'XML'
<?xml version="1.0" encoding="utf-8" ?>
<settings version="1">
  <section id="system">
    <category id="display">
      <group id="8">
        <setting id="videoscreen.hadeshdrassdr">
          <visible>false</visible>
        </setting>
      </group>
    </category>
  </section>
</settings>
XML
  st_mutant override addons/skin.estuary/language/resource.language.en_gb/strings.po "t = t + ' '" \
    "an override file that names Play HDR videos as SDR in the group it was in up to 1.1" "$RG_W/override-old-place.xml"
  st_mutant spanish addons/skin.estuary/language/resource.language.es_ar/strings.po \
    "import re; t = re.sub(r'(msgctxt \"#54500\"\nmsgid \"[^\"]*\"\nmsgstr \")[^\"]*\"', r'\1\"', t, count=1)" \
    "a copy of es_ar without the translation of the heading Other videos as Dolby Vision"
  rm -f "$RG_W/override-old-place.xml"
}

rg_main "pocheck picheck skinpasses focus settings" "$@"
