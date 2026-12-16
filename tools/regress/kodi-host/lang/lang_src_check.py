#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# lang_src_check.py <Kodi tree>: in the source, the translations that the build brings over Kodi's language add-ons
# (system/language-overlay, read by xbmc/resources/LocalizeStrings.cpp):
#   - the folder is installed (cmake/installdata/common/common.txt) and is the one the code reads;
#   - every file of it is <language add-on>/strings.po (the core) or <language add-on>/<add-on id>.po, of an add-on of
#     the tree with English strings, never for English;
#   - every entry has a numeric id, a translation, an empty line after it (Kodi reads the entries between empty lines:
#     two entries without one are one, and the second is lost), no twin, and as its msgid the English text of this
#     tree, byte for byte. An entry made from another English text is never shown (LocalizeStrings.cpp leaves it
#     out): here it fails, so that it is translated again rather than carried along unused.
# Before the files of the tree, it shows on entries made up for it that each of those faults is found.
# Prints "FAIL: ..." for each fault and a last line "ALL PASSED: ..." or "NOT ALL PASSED: ...".
import os
import re
import sys

FOLDER = 'system/language-overlay'
LANG = re.compile(r'^resource\.language\.[a-z]{2,3}(_[a-z]{2,4})?(@latin)?$')
QUOTED = re.compile(r'"((?:[^"\\]|\\.)*)"')

fails = []
checks = 0


def check(ok, what):
    global checks
    checks += 1
    if not ok:
        fails.append(what)
        print('FAIL: ' + what)


def field(block, key):
    """The value of msgctxt/msgid/msgstr in an entry, its lines joined (None if absent)."""
    m = re.search(r'^' + key + r' ("(?:[^"\\]|\\.)*")((?:\n"(?:[^"\\]|\\.)*")*)', block, re.M)
    if not m:
        return None
    return ''.join(QUOTED.findall(m.group(1) + m.group(2)))


def entries(text):
    """(entry number, block) of a .po file split as Kodi splits it: at each empty line."""
    return [b for b in text.replace('\r\n', '\n').split('\n\n') if b.strip()]


def english(path):
    out = {}
    for block in entries(open(path, encoding='utf-8').read()):
        ctxt = field(block, 'msgctxt')
        if ctxt and ctxt.startswith('#') and ctxt[1:].isdigit():
            out[int(ctxt[1:])] = field(block, 'msgid')
    return out


def faults(text, en):
    """What is wrong in the text of one file, against the English strings en {id: msgid}."""
    out = []
    blocks = entries(text)
    if not blocks or field(blocks[0], 'msgid') != '' or field(blocks[0], 'msgctxt') is not None:
        out.append('no header entry (msgid "") first')
        return out
    seen = set()
    for n, block in enumerate(blocks[1:], 2):
        if len(re.findall(r'^msgctxt ', block, re.M)) != 1 or len(re.findall(r'^msgid ', block, re.M)) != 1:
            out.append('entry %d is not one entry (an empty line missing?)' % n)
            continue
        ctxt, msgid, msgstr = field(block, 'msgctxt'), field(block, 'msgid'), field(block, 'msgstr')
        if not ctxt or not ctxt.startswith('#') or not ctxt[1:].isdigit():
            out.append('entry %d has no numeric id' % n)
            continue
        i = int(ctxt[1:])
        if i in seen:
            out.append('id %d twice' % i)
        seen.add(i)
        if i not in en:
            out.append('id %d: no such English string' % i)
        elif msgid != en[i]:
            out.append('id %d: made from another English text' % i)
        if not msgstr:
            out.append('id %d: no translation' % i)
    return out


def self_test(en):
    """Each fault of faults() found on entries made up for it, and none on good ones."""
    good = sorted(i for i in en if en[i])[:2]
    a, b = good
    head = 'msgid ""\nmsgstr ""\n"Content-Type: text/plain; charset=UTF-8\\n"\n\n'
    def entry(i, msgid, msgstr='x'):
        return 'msgctxt "#%d"\nmsgid "%s"\nmsgstr "%s"\n\n' % (i, msgid, msgstr)
    cases = [
        ('good entries', head + entry(a, en[a]) + entry(b, en[b]), 0),
        ('made from another English text', head + entry(a, en[a] + ' (before)'), 1),
        ('an id the English lacks', head + entry(9999999, 'Nothing'), 1),
        ('no translation', head + entry(a, en[a], ''), 1),
        ('an id twice', head + entry(a, en[a]) + entry(a, en[a]), 1),
        ('two entries without an empty line', head + entry(a, en[a]).rstrip('\n') + '\n' + entry(b, en[b]), 1),
        ('no header', entry(a, en[a]), 1),
    ]
    for what, text, want in cases:
        got = faults(text, en)
        check(len(got) == want, 'self-test, %s: %d fault(s) found, %d expected (%s)' % (what, len(got), want,
                                                                                     '; '.join(got)))


def main():
    k = sys.argv[1]
    common = open(os.path.join(k, 'cmake/installdata/common/common.txt'), encoding='utf-8').read().split('\n')
    check(FOLDER + '/*' in common, 'the folder is not installed (cmake/installdata/common/common.txt)')
    header = open(os.path.join(k, 'xbmc/resources/LocalizeStrings.h'), encoding='utf-8').read()
    check('LANGUAGE_OVERLAY_FOLDER = "special://xbmc/' + FOLDER + '/"' in header,
          'LocalizeStrings.h does not read special://xbmc/' + FOLDER + '/')
    check(os.path.isfile(os.path.join(k, FOLDER, 'README.txt')), 'no ' + FOLDER + '/README.txt')
    core = english(os.path.join(k, 'addons/resource.language.en_gb/resources/strings.po'))
    self_test(core)
    files = entries_total = 0
    top = os.path.join(k, FOLDER)
    for lang in sorted(os.listdir(top)) if os.path.isdir(top) else []:
        path = os.path.join(top, lang)
        if not os.path.isdir(path):
            continue
        check(LANG.match(lang) is not None and lang != 'resource.language.en_gb',
              '%s: not the id of a language add-on other than English' % lang)
        for name in sorted(os.listdir(path)):
            rel = '%s/%s/%s' % (FOLDER, lang, name)
            if not name.endswith('.po'):
                check(False, rel + ': not a .po file')
                continue
            part = name[:-3]
            if part == 'strings':
                en = core
            else:
                cands = [os.path.join(k, 'addons', part, 'language/resource.language.en_gb/strings.po'),
                         os.path.join(k, 'addons', part, 'resources/language/resource.language.en_gb/strings.po')]
                found = [c for c in cands if os.path.isfile(c)]
                check(bool(found), rel + ': no add-on %s with English strings in the tree' % part)
                if not found:
                    continue
                en = english(found[0])
            text = open(os.path.join(path, name), encoding='utf-8').read()
            files += 1
            entries_total += max(0, len(entries(text)) - 1)
            for f in faults(text, en):
                check(False, '%s: %s' % (rel, f))
            check(True, rel)
    summary = '%d checks (%d files of translations, %d entries)' % (checks, files, entries_total)
    if fails:
        print('NOT ALL PASSED: %d of %s failed' % (len(fails), summary))
        return 1
    print('ALL PASSED: ' + summary)
    return 0


if __name__ == '__main__':
    sys.exit(main())
