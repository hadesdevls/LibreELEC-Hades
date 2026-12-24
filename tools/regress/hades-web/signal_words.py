# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# What the player information of the TV says of the signal, for the page of a phone: the same facts, in the same words.
# The TV words the codes that Kodi gives (hades.sum.code and the rest) in system/hades/HadesIncludes.xml, with texts of
# its skin; the page has them in its own files as f.<fact>.<code>, for it cannot read those. This takes them from there:
# "write" puts them in the files of the page, and without it page_check.py compares them, so that a code that Kodi
# learns to give, or a word that is said better on the TV, does not stay out of the page.
#   usage: signal_words.py <the source of Kodi> <the folder of the page> [write]
import json
import os
import re
import sys

# the variable of the TV that words a code, the fact that it looks at, and the name that it has on the page
FACTS = [('HadesSumHeadVar', 'sum.head', 'head'), ('HadesSumSubVar', 'sum.code', 'sum'), ('HadesSumTodoVar', 'sum.todo', 'todo'),
         ('HadesDVReasonVar', 'dv.reason', 'dv'), ('HadesHdrWhyVar', 'sum.arg', 'hdr'), ('HadesAudioWhyVar', 'sum.arg', 'audio'),
         ('HadesSysVrrVar', 'out.vrr', 'vrr'), ('HadesTvDvVar', 'tv.dv', 'tvdv')]
# These send to a button or a page that is only on the TV: here the page has words of its own, that must be there
OWN = {'f.sum.step_down', 'f.todo.tv', 'f.todo.choice', 'f.todo.dvthisvideo', 'f.todo.system'}
# This one is a text of another fact, that says it whole
LEFT = {'f.vrr.repeats'}


def strings(path):
    text = open(path, encoding='utf-8').read() if os.path.exists(path) else ''
    one = lambda s: json.loads('"%s"' % ''.join(re.findall(r'"((?:[^"\\]|\\.)*)"', s)))
    line = r'((?:"(?:[^"\\]|\\.)*"\n?)+)'
    return {int(n): one(said) or one(source) for n, source, said in
            re.findall(r'msgctxt "#(\d+)"\nmsgid ' + line + r'msgstr ' + line, text)}


def words(kodi, language):
    """The texts of the page, by their key, in a language; and the codes of each fact"""
    skin = os.path.join(kodi, 'addons/skin.estuary/language/resource.language.%s/strings.po')
    said = {**strings(skin % 'en_gb'), **strings(skin % language)}
    core = {**strings(os.path.join(kodi, 'addons/resource.language.en_gb/resources/strings.po')),
            **strings(os.path.join(kodi, 'system/language-overlay/resource.language.%s/strings.po' % language))}
    page = open(os.path.join(kodi, 'system/hades/HadesIncludes.xml'), encoding='utf-8').read()
    texts = {}
    for name, fact, short in FACTS:
        inside = re.search(r'<variable name="%s">(.*?)</variable>' % name, page, re.S)[1]
        for when, value in re.findall(r'<value(?: condition="([^"]*)")?>(.*?)</value>', inside, re.S):
            codes = {f.lower(): c for f, c in re.findall(r'String\.IsEqual\(Window\(home\)\.Property\(hades\.([\w.]+)\),([^)]*)\)', when, re.I)}
            many = re.findall(r'String\.IsEqual\(Window\(home\)\.Property\(hades\.%s\),([^)]*)\)' % re.escape(fact), when, re.I) or ['else']
            for code in many:
                key = 'f.%s.%s' % (short, code)
                if short == 'sum' and 'sum.arg' in codes:
                    key += '.' + codes['sum.arg']
                text = re.sub(r'\$ADDON\[skin\.estuary (\d+)\]', lambda m: said.get(int(m[1]), ''), value)
                text = re.sub(r'\$LOCALIZE\[(\d+)\]', lambda m: core.get(int(m[1]), ''), text)
                text = re.sub(r'\$VAR\[Hades(?:DVReason|HdrWhy|AudioWhy)Var\]', '{why}', text)
                text = re.sub(r'\$INFO\[Window\(home\)\.Property\(hades\.tv\.dvversion\)[^\]]*\]', '', text, flags=re.I)
                text = re.sub(r'\$INFO\[Window\(home\)\.Property\(hades\.sum\.arg\)([^\],]*)\]', '{n}', text, flags=re.I)
                text = text.replace('$COMMA', ',').replace('&amp;', '&').replace('&quot;', '"').strip()
                if key not in LEFT:
                    texts.setdefault(key, text)
    return texts


if __name__ == '__main__':
    kodi, folder = sys.argv[1:3]
    failed = checks = 0
    for file in sorted(os.listdir(os.path.join(folder, 'lang'))):
        language, path = file[:-5], os.path.join(folder, 'lang', file)
        if language == 'index':
            continue
        have, want = json.load(open(path, encoding='utf-8')), words(kodi, language)
        if 'write' in sys.argv[3:]:
            have = {**{k: v for k, v in have.items() if not k.startswith('f.') or k in OWN}, **{k: v for k, v in want.items() if k not in OWN}}
            with open(path, 'w', encoding='utf-8', newline='\n') as f:
                f.write('{\n' + ',\n'.join(' %s: %s' % (json.dumps(k), json.dumps(v, ensure_ascii=False)) for k, v in have.items()) + '\n}\n')
            continue
        for key in sorted(set(want) | {k for k in have if k.startswith('f.')}):
            checks += 1
            good = key in have and key in want and (key in OWN or have[key] == want[key]) and '$' not in want[key] and want[key]
            if not good:
                failed += 1
                print('FAIL: signal: %s: %s: the TV says %r and the page %r' % (language, key, want.get(key), have.get(key)), flush=True)
    script = open(os.path.join(folder, 'signal.js'), encoding='utf-8').read()
    listed = [set(re.findall(r"'(\w+)'", re.search(r'const %s = \[(.*?)\];' % n, script, re.S)[1])) for n in ('SCREEN', 'OUTPUT', 'SETTING', 'FILM')]
    for key in words(kodi, 'en_gb'):
        _, fact, code = key.split('.', 2)
        if fact in ('dv', 'hdr', 'audio') and code != 'else':
            checks += 1
            if sum(code in one for one in listed) != 1:
                failed += 1
                print('FAIL: signal: whose doing is %s is not said, or twice' % key, flush=True)
    print('%s: signal: %d failed of %d checks' % ('FAILED' if failed else 'PASSED', failed, checks))
    sys.exit(1 if failed else 0)
