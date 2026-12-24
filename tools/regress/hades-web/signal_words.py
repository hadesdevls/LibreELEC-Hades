# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# What the player information of the TV says of the signal, and what its video analyser says of the light, for the page of
# a phone: the same facts, in the same words.
# The TV words the codes that Kodi gives (hades.sum.code and the rest) in system/hades/HadesIncludes.xml, with texts of
# its skin; the page has them in its own files as f.<fact>.<code>, for it cannot read those. This takes them from there:
# "write" puts them in the files of the page, and without it page_check.py compares them, so that a code that Kodi
# learns to give, or a word that is said better on the TV, does not stay out of the page. Those of the analyser are texts
# of Kodi (GUIDialogHadesScopes.cpp), and each one is listed here: with its name on the page, or as one that is only on
# the TV.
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
# The texts of the analyser of the TV, and their names on the page
LIGHT = {67200: 'meter.light', 67201: 'meter.wave', 67202: 'meter.chart', 67203: 'meter.film', 67204: 'meter.all',
         67205: 'light.title', 67207: 'meter.wave.why', 67210: 'light.film', 67211: 'light.shown', 67212: 'stat.peak',
         67213: 'stat.avg', 67214: 'curve.limit', 67217: 'light.down.above', 67218: 'light.same', 67219: 'light.down.all',
         67220: 'light.up.all', 67221: 'light.up.below', 67222: 'light.down.below', 67223: 'light.up.above', 67224: 'light.both',
         67225: 'light.tv', 67226: 'light.only', 67231: 'meter.chart.why', 67235: 'light.beyond', 67250: 'light.down.some',
         67251: 'light.up.some'}
# ... those of a name and its figure, that the page has apart: the name of each figure. English and Spanish say it before or
# after the figure and nothing else; in the other languages the figure may be inside ("{0} %-ը կորցնում է մանրամասներ"),
# and the name on the page has to be words that the TV says there
NAMES = {67215: ['stat.limit'], 67216: ['stat.lost'], 67229: ['light.shades', 'light.mids', 'light.highs']}
# ... and those of what the page draws in another way, or not at all: the titles of the graphs, the film by the second,
# where the shadows end, how much is inside each triangle, the keys, and the figures of a corner of the TV
TV_ONLY = {67206, 67208, 67209, 67227, 67228, 67230, 67232, 67233, 67234, 67236, 67237, 67238, 67239, 67240, 67241, 67242,
           67243, 67244, 67245, 67246, 67247, 67248, 67249}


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


def light(kodi, language, have):
    """What the analyser of the TV says, by the names of the page; the figures of a name are {0} there and {from} here"""
    said = {**strings(os.path.join(kodi, 'addons/resource.language.en_gb/resources/strings.po')),
            **strings(os.path.join(kodi, 'system/language-overlay/resource.language.%s/strings.po' % language))}
    texts = {key: said.get(n, '').replace('{0}', '{from}') for n, key in LIGHT.items()}
    for n, keys in NAMES.items():
        # ("At the limit: {0} % of the picture", "{0} % loses detail", "Shadows {0} %  ·  Midtones {1} %")
        parts = said.get(n, '').split('  ·  ')
        for i, key in enumerate(keys):
            name = re.sub(r':? ?\{\d\} %.*' if not re.match(r'(El )?\{', parts[i]) else r'(El )?\{\d\} % ', '', parts[i]) if i < len(parts) else ''
            texts[key] = name[:1].upper() + name[1:]
            own = have.get(key, '')
            if language[:2] not in ('en', 'es') and i < len(parts) and len(own) > 1 and own.lower() in parts[i].lower() and own[:1] == own[:1].upper():
                texts[key] = own
    return texts, {n for n in said if min(LIGHT) <= n <= max(LIGHT)}


if __name__ == '__main__':
    kodi, folder = sys.argv[1:3]
    failed = checks = 0
    for file in sorted(os.listdir(os.path.join(folder, 'lang'))):
        language, path = file[:-5], os.path.join(folder, 'lang', file)
        if language == 'index':
            continue
        have, want = json.load(open(path, encoding='utf-8')), words(kodi, language)
        lit, there = light(kodi, language, have)
        if 'write' in sys.argv[3:]:
            have.update(lit)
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
        for key, text in lit.items():
            checks += 1
            if not text or have.get(key) != text:
                failed += 1
                print('FAIL: light: %s: %s: the TV says %r and the page %r' % (language, key, text, have.get(key)), flush=True)
        # (one that is new on the TV: whether the page says it too is to be decided)
        checks += 1
        if there != set(LIGHT) | set(NAMES) | TV_ONLY:
            failed += 1
            print('FAIL: light: %s: not listed here, or no longer there: %s' % (language, sorted(there ^ (set(LIGHT) | set(NAMES) | TV_ONLY))), flush=True)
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
