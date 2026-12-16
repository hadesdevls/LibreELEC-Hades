#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# The settings and the language files of a Kodi tree are well formed: settings.xml parses; each strings.po has no duplicate id and every entry is msgctxt/msgid/
# msgstr; no entry but the header is without msgctxt (one without it is no string of the skin: a piece of a conflict); the Hades ids of the Estuary files
# are in order; in es_es, es_ar and es_mx each msgctxt has the msgid of Estuary's en_gb, none of en_gb missing; and every entry ends at an empty
# line, as Kodi reads them (CPODocument::GetNextEntry() in xbmc/utils/POUtils.cpp: two entries with none between them are one, the second
# lost). Every other language of Estuary that has strings of Hades (ids from 32000; Estuary's own are below) is checked the same way, and each
# string of Hades it has carries the msgid of en_gb (Kodi shows a translation only where its msgid is the English of the build), with no id
# that en_gb does not have. Usage: po_check.py <Kodi tree>
import pathlib, re, sys, xml.dom.minidom

root = pathlib.Path(sys.argv[1])
fail = 0
msgids = {}
EST = "addons/skin.estuary/language/resource.language.{}/strings.po"
xml.dom.minidom.parse(str(root / "system/settings/settings.xml"))
print("settings.xml parses")
# the other languages of Estuary with strings of Hades
others = []
for p in sorted((root / "addons/skin.estuary/language").glob("resource.language.*/strings.po")):
    lang = p.parent.name[len("resource.language."):]
    if lang not in ("en_gb", "es_es", "es_ar", "es_mx") and any(
            int(i) >= 32000 for i in re.findall(r'^msgctxt "#(\d+)"$', p.read_text(encoding="utf-8"), re.M)):
        others.append(lang)
for rel in ["addons/resource.language.en_gb/resources/strings.po"] + [
        EST.format(l) for l in ("en_gb", "es_es", "es_ar", "es_mx")] + [EST.format(l) for l in others]:
    text = (root / rel).read_text(encoding="utf-8")
    ids = re.findall(r'^msgctxt "#(\d+)"$', text, re.M)
    dup = sorted({i for i in ids if ids.count(i) > 1})
    blocks = re.findall(r'^msgctxt "#\d+"\nmsgid "(?:[^"\\]|\\.)*"\nmsgstr "(?:[^"\\]|\\.)*"$', text, re.M)
    hades = [int(i) for i in ids if 51740 <= int(i) < 52000]
    order = hades == sorted(hades) if "skin.estuary" in rel else True
    # (an entry without msgctxt: its msgid not the empty one of the header)
    bare = [m.group(1)[:50] for b in re.split(r"\n\s*\n", text) if not re.search(r'^msgctxt ', b, re.M)
            for m in [re.search(r'^msgid "((?:[^"\\]|\\.)*)"$', b, re.M)] if m and m.group(1)]
    # (entries read as Kodi reads them, each up to an empty line: a piece with two msgctxt loses the second)
    joined = [" + ".join(re.findall(r'^msgctxt "#(\d+)"$', piece, re.M)) for piece in text.split("\n\n")
              if len(re.findall(r'^msgctxt ', piece, re.M)) > 1]
    msgids[rel] = dict(re.findall(r'^msgctxt "#(\d+)"\nmsgid "((?:[^"\\]|\\.)*)"$', text, re.M))
    ok = not dup and len(blocks) == len(ids) and order and "\r" not in text and "<<<<<<<" not in text and not bare and not joined
    fail += not ok
    print(f"{'ok  ' if ok else 'FAIL'} {rel}: {len(ids)} strings, {len(blocks)} well formed, duplicates {dup}"
          + (f", ids from 51740 in order: {order} ({len(hades)})" if "skin.estuary" in rel else "")
          + (f", entries without msgctxt: {bare}" if bare else "")
          + (f", entries joined (Kodi reads only the first): {joined}" if joined else ""))
# the Spanish files of Estuary against its en_gb: the same msgctxt with the same msgid
en = msgids[EST.format("en_gb")]
for l in ("es_es", "es_ar", "es_mx"):
    es = msgids[EST.format(l)]
    other = sorted(i for i in es if i in en and es[i] != en[i])
    missing = sorted(i for i in en if i not in es)
    ok = not other and not missing
    fail += not ok
    print(f"{'ok  ' if ok else 'FAIL'} {l} against en_gb: another msgid {other[:10]}, missing {missing[:10]}")
# the other languages: each string of Hades with the msgid of en_gb, and none that en_gb does not have
for l in others:
    tr = {i: m for i, m in msgids[EST.format(l)].items() if int(i) >= 32000}
    other = sorted(i for i in tr if i in en and tr[i] != en[i])
    unknown = sorted(i for i in tr if i not in en)
    ok = not other and not unknown
    fail += not ok
    print(f"{'ok  ' if ok else 'FAIL'} {l} against en_gb: {len(tr)} strings of Hades, another msgid {other[:10]}, "
          f"not in en_gb {unknown[:10]}")
print("PO-CHECK", "ALL PASSED" if not fail else f"FAILED ({fail})")
sys.exit(1 if fail else 0)
