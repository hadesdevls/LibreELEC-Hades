#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
# This file is part of LibreELEC Hades.

'''The texts of the installers of LibreELEC Hades and their catalogs.

Both installers write every text that a person reads in English, in calls that name it whole: L.T("..."), L.F("...", ...)
and L.P(n, "one", "other", ...) in the .cs files next to this one (the installer for Windows), T('...'), F('...', ...)
and P(n, 'one', 'other', ...) in ../hades-installer-linux/LibreELEC-Hades-Installer.py (the installer for Linux). That
English is the key of the translation in the catalog of each language, texts/<language>.po (gettext), the same catalogs
for both: the installer for Windows carries them as resources (build.ps1), the one for Linux as the TEXTS at its end,
which this program writes. A comment "Translators: ..." on the line of a call or just above it goes to the translators
with the text; "at most N characters" and "one word" in it are also checked.

  python3 texts.py check  [--linux FILE]          the sources, the catalogs and what the README.txt and the LEEME.txt of the
                                                  two installers quote of them: "TEXTS OK", or what is wrong
  python3 texts.py update [--linux FILE]          the catalogs to the sources: new texts in (untranslated), texts that no
                                                  source has any more out; then the TEXTS of the installer for Linux
  python3 texts.py export FILE.jsonl [--linux FILE]
                                                  the texts to translate, one JSON object a line: key, en, note
  python3 texts.py import FOLDER [--linux FILE] [LANGUAGE...]
                                                  the translations in FOLDER/<language>/*.json ({key: text}, keys of
                                                  export) into the catalogs; what does not pass the checks is left out
                                                  and said

What the checks hold, so that no translation can break a text on the screen: each translation has the markers of its
English ({0}, {1:N1}..., the same ones, as many times) and no other brace, the line breaks and the spaces at its start and
end of its English, the names that stay in every language (LibreELEC Hades, file names, options, addresses), and the
number of plural forms of its language; a text that is a format in C# or in Python is a valid one there. And that no
language is left with a text in English. README.txt and LEEME.txt go with each program: what they put between " " is a
text that the person finds in it, letter by letter, or one of QUOTED.
'''

import ast
import hashlib
import json
import os
import re
import string
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
TEXTS_DIR = os.path.join(HERE, 'texts')
LINUX = os.path.join(HERE, '..', 'hades-installer-linux', 'LibreELEC-Hades-Installer.py')

# The languages (English is the key, and has no catalog), as in Texts.cs and the installer for Linux, with their names
# and the Plural-Forms of gettext that their catalogs say, which Plural() in Texts.cs and plural() in the installer for
# Linux follow (checked here against the latter for every number up to 1000).
LANGUAGES = ('es', 'de', 'fr', 'it', 'pt_br', 'pt_pt', 'nl', 'pl', 'ru', 'tr', 'zh_cn', 'zh_tw', 'ja', 'ko', 'ar', 'he', 'fa')
NAMES = {'es': 'Spanish', 'de': 'German', 'fr': 'French', 'it': 'Italian', 'pt_br': 'Portuguese (Brazil)',
         'pt_pt': 'Portuguese (Portugal)', 'nl': 'Dutch', 'pl': 'Polish', 'ru': 'Russian', 'tr': 'Turkish',
         'zh_cn': 'Chinese (Simplified)', 'zh_tw': 'Chinese (Traditional)', 'ja': 'Japanese', 'ko': 'Korean',
         'ar': 'Arabic', 'he': 'Hebrew', 'fa': 'Persian'}
TWO = 'nplurals=2; plural=(n != 1);'
PLURAL_FORMS = {
    'fr': 'nplurals=2; plural=(n > 1);',
    'pt_br': 'nplurals=2; plural=(n > 1);',
    'ru': 'nplurals=3; plural=(n%10==1 && n%100!=11 ? 0 : n%10>=2 && n%10<=4 && (n%100<10 || n%100>=20) ? 1 : 2);',
    'pl': 'nplurals=3; plural=(n==1 ? 0 : n%10>=2 && n%10<=4 && (n%100<10 || n%100>=20) ? 1 : 2);',
    'zh_cn': 'nplurals=1; plural=0;', 'zh_tw': 'nplurals=1; plural=0;', 'ja': 'nplurals=1; plural=0;',
    'ko': 'nplurals=1; plural=0;',
    'ar': 'nplurals=6; plural=(n==0 ? 0 : n==1 ? 1 : n==2 ? 2 : n%100>=3 && n%100<=10 ? 3 : n%100>=11 ? 4 : 5);',
    'fa': 'nplurals=2; plural=(n > 1);'}
# The forms of a plural text that export asks for, and which of them each language keeps (in the order of its catalog)
FORMS_OF = {'ru': ('one', 'few', 'many'), 'pl': ('one', 'few', 'many'), 'zh_cn': ('other',), 'zh_tw': ('other',),
            'ja': ('other',), 'ko': ('other',), 'ar': ('zero', 'one', 'two', 'few', 'many', 'other')}
FORM_NOTES = {
    'zero': 'only Arabic uses this form: 0; other languages: write the same as the other form',
    'one': 'the form for the number 1 (in French and Brazilian Portuguese: for 0 and 1; in Russian: for 1, 21, 31... '
           'but not 11; in Polish: for 1 alone; in Persian: for 0 and 1)',
    'two': 'only Arabic uses this form: 2; other languages: write the same as the other form',
    'few': 'only Russian, Polish and Arabic use this form: numbers that end in 2, 3 or 4, but not 12, 13 or 14 (2, 3, 4, '
           '22, 23...), and in Arabic those that end in 03 to 10; other languages: write the same as the other form',
    'many': 'only Russian, Polish and Arabic use this form: 0, 5 to 20, 25 to 30... (and in Polish also 11, 21, 31...), '
            'and in Arabic those that end in 11 to 99; other languages: write the same as the other form',
    'other': 'the form for every other number (in Chinese, Japanese and Korean: the one form for every number)'}

# What stays the same in every language: names, options, files, addresses (re.A: in Arabic, "and" is a letter written against
# the name that follows it)
KEPT = re.compile(r'LibreELEC Hades|LibreELEC|https?://[^\s)]*[^\s).,;:]|--[a-z][a-z-]*|\b[\w.-]+\.(?:txt|TXT|json|sig|img|gz|tar|'
                  r'exe|py|cmd|efi|EFI|cfg|conf|log|po)\b|\b[A-Z][A-Z0-9_-]*\.[A-Z]{2,3}\b|SHA256SUMS|SHA-256', re.A)
TOKEN = re.compile(r'\{\{|\}\}|\{[^{}]*\}')


class Problem(Exception):
    pass


def norm(text):
    return text.replace('\r\n', '\n')


# ------------------------------------------------------------------------------------------- the sources: C#

def cs_end(s, i):
    '''i at the start of a literal ("...", @"..." or '...'): the index after it.'''
    if s[i] == '@':
        i += 2
        while True:
            if s[i] == '"':
                if s[i + 1:i + 2] == '"':
                    i += 2
                    continue
                return i + 1
            i += 1
    q = s[i]
    i += 1
    while s[i] != q:
        if s[i] == '\n':
            raise Problem('a literal without its end')
        i += 2 if s[i] == '\\' else 1
    return i + 1


def cs_unescape(lit):
    if lit.startswith('@'):
        return lit[2:-1].replace('""', '"')
    body, out, i = lit[1:-1], [], 0
    simple = {'n': '\n', 'r': '\r', 't': '\t', '0': '\0', '\\': '\\', '"': '"', "'": "'"}
    while i < len(body):
        c = body[i]
        if c != '\\':
            out.append(c)
            i += 1
        elif body[i + 1] in simple:
            out.append(simple[body[i + 1]])
            i += 2
        elif body[i + 1] == 'u':
            out.append(chr(int(body[i + 2:i + 6], 16)))
            i += 6
        else:
            raise Problem('an escape that is not read here: \\' + body[i + 1])
    return ''.join(out)


def cs_skip(s, i):
    '''The index after a literal or a comment at i, or None.'''
    if s[i] == '"' or s[i] == "'" or (s[i] == '@' and s[i + 1:i + 2] == '"'):
        return cs_end(s, i)
    if s.startswith('//', i):
        j = s.find('\n', i)
        return len(s) if j < 0 else j
    if s.startswith('/*', i):
        return s.index('*/', i) + 2
    return None


def cs_args(s, i):
    '''i just after "(": [(start, end)] of the arguments.'''
    args, depth, start = [], 0, i
    while True:
        j = cs_skip(s, i)
        if j is not None:
            i = j
            continue
        c = s[i]
        if c in '([{':
            depth += 1
        elif c in ')]}':
            if depth == 0:
                if s[start:i].strip():
                    args.append((start, i))
                return args
            depth -= 1
        elif c == ',' and depth == 0:
            args.append((start, i))
            start = i + 1
        i += 1


def cs_literal(text):
    '''The value of a literal or a sum of literals ("a" + "b"), or None.'''
    t = re.sub(r'//[^\n]*', '', text).strip()
    parts, i = [], 0
    while i < len(t):
        if t[i].isspace() or t[i] == '+':
            i += 1
        elif t[i] == '"' or (t[i] == '@' and t[i + 1:i + 2] == '"'):
            j = cs_end(t, i)
            parts.append(cs_unescape(t[i:j]))
            i = j
        else:
            return None
    return ''.join(parts) if parts else None


CS_METHOD = re.compile(r'^\s+(?:(?:public|private|internal|protected|static|override|virtual|sealed|readonly)\s+)*'
                       r'(?!(?:if|for|foreach|while|switch|return|new|using|catch|lock|else|throw)\b)'
                       r'[\w<>\[\],.]+\s+(\w+)\s*\(')


def test_files(folder):
    '''The sources of the tests of the installer for Windows ($tests in build.ps1), which are not in the program that is
    published: their texts are not translated, but each has to be one of the program.'''
    with open(os.path.join(folder, 'build.ps1'), encoding='utf-8') as f:
        m = re.search(r'^\$tests = ((?:.*\n)(?:[ \t]+.*\n)*)', f.read(), re.M)
    if not m:
        raise Problem('build.ps1 has no list $tests')
    return set(re.findall(r"'([\w.]+\.cs)'", m.group(1)))


def scan_cs(folder):
    uses = []
    tests = test_files(folder)
    for name in sorted(os.listdir(folder)):
        if not name.endswith('.cs'):
            continue
        with open(os.path.join(folder, name), encoding='utf-8') as f:
            s = f.read()
        lines = s.split('\n')
        i = 0
        while i < len(s):
            j = cs_skip(s, i)
            if j is not None:
                i = j
                continue
            if s.startswith(('L.T(', 'L.F(', 'L.P('), i) and not (s[i - 1].isalnum() or s[i - 1] in '_.'):
                kind, line = s[i + 2], s.count('\n', 0, i) + 1
                where = '%s:%d' % (name, line)
                args = cs_args(s, i + 4)
                texts = [s[a:b].strip() for a, b in args]
                if kind == 'P':
                    keys = [cs_literal(t) for t in texts[1:3]] if len(texts) >= 3 else [None]
                    given = len(texts) - 1
                else:
                    keys = [cs_literal(texts[0])] if texts else [None]
                    given = len(texts) - 1
                if None in keys:
                    if name in tests:
                        # (a test may name a text that it made up)
                        i += 4
                        continue
                    raise Problem(where + ': a text that is not written whole in the call: ' + s[i:i + 80])
                if kind == 'T' and len(texts) != 1:
                    raise Problem(where + ': L.T with more than its text')
                values = [norm(k) for k in keys]
                markers = texts[1:] if kind == 'F' else (['the number'] + texts[3:] if kind == 'P' else [])
                uses.append(Use(kind, values, where, 'tests' if name in tests else 'windows', given, markers,
                                method_of(lines, line), code_line(lines, line), translators(lines, line, '//')))
                i += 4
                continue
            i += 1
    return uses


def method_of(lines, line):
    for k in range(line - 1, -1, -1):
        m = CS_METHOD.match(lines[k])
        if m and not lines[k].rstrip().endswith(';'):
            return m.group(1)
    return ''


def code_line(lines, line):
    return re.sub(r'\s+', ' ', lines[line - 1].strip())[:160]


def translators(lines, line, mark):
    '''The "Translators:" comment on the line of a call or in the comment lines just above it.'''
    found = []
    here = lines[line - 1]
    if mark + ' Translators:' in here:
        found.append(here.split(mark + ' Translators:', 1)[1].strip())
    k = line - 2
    block = []
    while k >= 0 and lines[k].strip().startswith(mark):
        block.insert(0, lines[k].strip()[len(mark):].strip())
        k -= 1
    text = ' '.join(block)
    if 'Translators:' in text:
        found.insert(0, text.split('Translators:', 1)[1].strip())
    return ' '.join(found)


# ------------------------------------------------------------------------------------------- the sources: Python

MACHINERY = ('T', 'F', 'P', 'fill')


def scan_py(path):
    with open(path, encoding='utf-8') as f:
        src = f.read()
    lines = src.split('\n')
    tree = ast.parse(src)
    uses = []

    def written(node):
        '''The source of an expression (ast.get_source_segment cuts the whole file into lines for each one).'''
        first, last = node.lineno - 1, node.end_lineno - 1
        cut = [x.encode() for x in lines[first:last + 1]]
        cut[-1] = cut[-1][:node.end_col_offset]
        cut[0] = cut[0][node.col_offset:]
        return b'\n'.join(cut).decode()

    def walk(node, function):
        for child in ast.iter_child_nodes(node):
            name = child.name if isinstance(child, (ast.FunctionDef, ast.ClassDef)) else function
            if isinstance(child, ast.Call) and isinstance(child.func, ast.Name) and child.func.id in ('T', 'F', 'P') \
                    and function not in MACHINERY:
                kind, a = child.func.id, child.args
                where = 'linux:%d' % child.lineno
                keys = a[1:3] if kind == 'P' else a[:1]
                if len(keys) != (2 if kind == 'P' else 1) or not all(
                        isinstance(k, ast.Constant) and isinstance(k.value, str) for k in keys) or child.keywords \
                        or any(isinstance(x, ast.Starred) for x in a):
                    raise Problem(where + ': a text that is not written whole in the call')
                if kind == 'T' and len(a) != 1:
                    raise Problem(where + ': T with more than its text')
                given = len(a) - 1
                exprs = [written(x) for x in a]
                markers = exprs[1:] if kind == 'F' else (['the number'] + exprs[3:] if kind == 'P' else [])
                uses.append(Use(kind, [k.value for k in keys], where, 'linux', given, markers, function,
                                code_line(lines, child.lineno), translators(lines, child.lineno, '#')))
            walk(child, name)

    walk(tree, '')
    return uses, src


class Use:
    def __init__(self, kind, keys, where, program, given, markers, function, code, note):
        self.kind, self.keys, self.where, self.program = kind, keys, where, program
        self.given, self.markers, self.function, self.code, self.note = given, markers, function, code, note


# ------------------------------------------------------------------------------------------- formats and markers

def cs_format(text):
    '''The markers of a composite format of .NET ({0}, {1,5}, {2:N1}); a Problem if it is not one.'''
    out, i = [], 0
    while i < len(text):
        c = text[i]
        if text.startswith('{{', i) or text.startswith('}}', i):
            i += 2
        elif c == '{':
            j = text.find('}', i)
            if j < 0 or not re.fullmatch(r'\d+(,-?\d+)?(:[^{}]*)?', text[i + 1:j]):
                raise Problem('not a format of C#: ' + text)
            out.append(int(re.match(r'\d+', text[i + 1:j]).group()))
            i = j + 1
        elif c == '}':
            raise Problem('a "}" alone in a format of C#: ' + text)
        else:
            i += 1
    return out


def py_format(text):
    out = []
    try:
        for _, field, spec, conv in string.Formatter().parse(text):
            if field is None:
                continue
            if not field.isdigit() or (spec and '{' in spec):
                raise Problem('a format of Python whose markers are not numbered: ' + text)
            out.append(int(field))
    except ValueError:
        raise Problem('not a format of Python: ' + text)
    return out


def tokens(text):
    '''The markers and doubled braces of a text, in a sorted list, and whether a brace is left outside them.'''
    found = TOKEN.findall(text)
    return sorted(found), ('{' in TOKEN.sub('', text) or '}' in TOKEN.sub('', text))


def kept(text):
    return sorted(KEPT.findall(text))


def edges(text):
    return (text[:len(text) - len(text.lstrip())], text[len(text.rstrip()):])


# ------------------------------------------------------------------------------------------- the entries

class Entry:
    '''A text to translate: msgid (and msgid_plural), and where the sources use it.'''

    def __init__(self, keys):
        self.keys = tuple(keys)
        self.uses = []

    @property
    def plural(self):
        return len(self.keys) == 2

    @property
    def formatted(self):
        return any(u.kind != 'T' for u in self.uses)

    def ident(self):
        return 't' + hashlib.sha256('\0'.join(self.keys).encode('utf-8')).hexdigest()[:10]

    def po_key(self):
        return '\0'.join(self.keys)


def entries_of(uses):
    '''The texts of the programs; and what the tests name that the programs do not have.'''
    found, strays = {}, []
    for u in uses:
        if u.program != 'tests':
            found.setdefault(tuple(u.keys), Entry(u.keys)).uses.append(u)
    for u in uses:
        if u.program == 'tests' and tuple(u.keys) not in found:
            strays.append('%s: a test names a text that the program does not have: %s' % (u.where, u.keys[0][:70]))
    return found, strays


# (nobody is told that their PC, their drive or their display is no good for this: it is said what they get, or what to do)
AWAY = re.compile(r"incompatib|not compatible|unsupported|not supported|(does not|doesn't|will not|won't) work (on|with|in)\b", re.I)


def check_sources(found):
    problems = []
    for e in found.values():
        where = e.uses[0].where
        try:
            for k in e.keys:
                if '\r' in k or '\t' in k:
                    raise Problem('a carriage return or a tab in a text')
                if k != k.strip():
                    raise Problem('a text that starts or ends with a space or a line break (it belongs outside it)')
                if not k:
                    raise Problem('an empty text')
                if AWAY.search(k):
                    raise Problem('a text that sends a person away')
                if tokens(k)[1]:
                    raise Problem('a brace that is not part of a marker')
            kinds = {u.kind for u in e.uses}
            if 'T' in kinds and len(kinds) > 1:
                raise Problem('the same text with L.T/T and with L.F/F: either it has markers or not')
            if e.plural and tokens(e.keys[0])[0] != tokens(e.keys[1])[0]:
                raise Problem('the singular and the plural of a text with different markers')
            notes = {u.note for u in e.uses if u.note}
            if len(notes) > 1:
                raise Problem('two different "Translators:" comments for the same text')
            for u in e.uses:
                if u.kind == 'T':
                    continue
                for k in e.keys:
                    numbers = cs_format(k) if u.program == 'windows' else py_format(k)
                    if numbers and max(numbers) >= u.given:
                        raise Problem('%s: marker {%d} but %d values given' % (u.where, max(numbers), u.given))
        except Problem as p:
            problems.append('%s: %s: %s' % (where, p, e.keys[0][:70]))
    return problems


def limits(note):
    m = re.search(r'at most (\d+) characters', note)
    return int(m.group(1)) if m else None, 'one word' in note


def check_translation(e, form, english):
    '''Why a translation of english (a form of the entry e) cannot be used, or None.'''
    if not form:
        return None
    if '\r' in form:
        return 'a carriage return'
    if any(ord(c) < 32 and c not in '\n\t' for c in form):
        return 'a control character'
    if tokens(form) != tokens(english) or tokens(form)[1]:
        return 'its markers or braces are not those of the English %s' % ' '.join(tokens(english)[0])
    if form.count('\n') != english.count('\n'):
        return 'it has %d line breaks, the English %d' % (form.count('\n'), english.count('\n'))
    if edges(form) != edges(english):
        return 'its spaces at the start or the end are not those of the English'
    if '\t' in form and '\t' not in english:
        return 'a tab'
    # (the installers come with README.txt, in English, and LEEME.txt, in Spanish, which the Spanish names)
    theirs = kept(form.replace('LEEME.txt', 'README.txt'))
    missing = [k for k in kept(english) if theirs.count(k) < kept(english).count(k)]
    if missing:
        return 'it does not keep %s' % ', '.join(sorted(set(missing)))
    note = next((u.note for u in e.uses if u.note), '')
    most, word = limits(note)
    if most is not None and len(form) > most:
        return 'longer than %d characters' % most
    if word and (not form or any(c.isspace() for c in form)):
        return 'not one word'
    for u in e.uses:
        if u.kind == 'T':
            continue
        try:
            (cs_format if u.program == 'windows' else py_format)(form)
        except Problem as p:
            return str(p)
    return None


# ------------------------------------------------------------------------------------------- the catalogs (.po)

def po_quote(text):
    return '"' + text.replace('\\', '\\\\').replace('"', '\\"').replace('\t', '\\t').replace('\n', '\\n') + '"'


def po_lines(word, text):
    if '\n' not in text[:-1]:
        return ['%s %s' % (word, po_quote(text))]
    parts = re.findall(r'[^\n]*\n|[^\n]+$', text)
    return ['%s ""' % word] + [po_quote(p) for p in parts]


def po_unquote(s, where):
    if len(s) < 2 or s[0] != '"' or s[-1] != '"':
        raise Problem(where + ': not a quoted string')
    out, i, body = [], 0, s[1:-1]
    while i < len(body):
        c = body[i]
        if c == '"':
            raise Problem(where + ': a quote that is not escaped')
        if c != '\\':
            out.append(c)
            i += 1
            continue
        if i + 1 >= len(body) or body[i + 1] not in 'nt"\\':
            raise Problem(where + ': an escape that the catalogs do not use')
        out.append({'n': '\n', 't': '\t', '"': '"', '\\': '\\'}[body[i + 1]])
        i += 2
    return ''.join(out)


def po_read(path):
    '''A catalog as Po.Read in Texts.cs reads it: header, {msgid or msgid NUL msgid_plural: [forms]}.'''
    with open(path, encoding='utf-8') as f:
        text = f.read()
    if '\r' in text:
        raise Problem(path + ': carriage returns (the catalogs have LF line ends)')
    out, header = {}, None
    state = {'id': None, 'plural': None, 'field': None, 'forms': []}

    def end(line):
        nonlocal header
        if state['id'] is None:
            return
        if not state['forms']:
            raise Problem('%s:%d: an entry without msgstr' % (path, line))
        if state['id'] == '':
            if header is not None:
                raise Problem('%s:%d: two headers' % (path, line))
            header = state['forms'][0]
        else:
            key = state['id'] if state['plural'] is None else state['id'] + '\0' + state['plural']
            if key in out:
                raise Problem('%s:%d: the same msgid twice' % (path, line))
            out[key] = list(state['forms'])
        state.update(id=None, plural=None, field=None, forms=[])

    n = 0
    for n, raw in enumerate(text.split('\n'), 1):
        s = raw.strip()
        where = '%s:%d' % (path, n)
        if not s or s[0] == '#':
            if not s:
                end(n)
            continue
        if s[0] == '"':
            more = po_unquote(s, where)
            if state['field'] == 'msgid':
                state['id'] += more
            elif state['field'] == 'msgid_plural':
                state['plural'] += more
            elif state['field'] == 'msgstr':
                state['forms'][-1] += more
            else:
                raise Problem(where + ': a string outside an entry')
            continue
        if ' ' not in s:
            raise Problem(where + ': not a line of a catalog')
        word, value = s.split(' ', 1)
        value = po_unquote(value, where)
        if word == 'msgid':
            end(n)
            state.update(id=value, field='msgid')
        elif word == 'msgid_plural' and state['id'] is not None and state['plural'] is None and not state['forms']:
            state.update(plural=value, field='msgid_plural')
        elif state['id'] is not None and (
                word == 'msgstr' if state['plural'] is None and not state['forms']
                else state['plural'] is not None and word == 'msgstr[%d]' % len(state['forms'])):
            state['forms'].append(value)
            state['field'] = 'msgstr'
        else:
            raise Problem('%s: %s is not expected here' % (where, word))
    end(n)
    return header, out


def header_of(language):
    return ('Language: %s\nMIME-Version: 1.0\nContent-Type: text/plain; charset=UTF-8\nContent-Transfer-Encoding: 8bit\n'
            'Plural-Forms: %s\n' % (language, PLURAL_FORMS.get(language, TWO)))


def nplurals(language):
    return int(re.match(r'nplurals=(\d)', PLURAL_FORMS.get(language, TWO)).group(1))


def po_write(path, language, found, translations):
    lines = ['# The texts of the installers of LibreELEC Hades in %s (tools/hades-installer/texts.py).' % NAMES[language],
             '# SPDX-License-Identifier: GPL-2.0-or-later', 'msgid ""']
    lines += ['msgstr ""'] + [po_quote(p) for p in re.findall(r'[^\n]*\n', header_of(language))]
    for e in sorted(found.values(), key=lambda e: (e.keys[0].casefold(), e.keys)):
        lines.append('')
        note = next((u.note for u in e.uses if u.note), '')
        if note:
            lines.append('#. Translators: ' + note)
        lines.append('#: ' + ' '.join(sorted({u.where.split(':')[0] for u in e.uses})))
        forms = translations.get(e.po_key())
        if e.plural:
            lines += po_lines('msgid', e.keys[0]) + po_lines('msgid_plural', e.keys[1])
            forms = forms if forms and len(forms) == nplurals(language) else [''] * nplurals(language)
            for i, f in enumerate(forms):
                lines += po_lines('msgstr[%d]' % i, f)
        else:
            lines += po_lines('msgid', e.keys[0]) + po_lines('msgstr', forms[0] if forms and len(forms) == 1 else '')
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')


def catalogs():
    out = {}
    for language in LANGUAGES:
        path = os.path.join(TEXTS_DIR, language + '.po')
        out[language] = po_read(path) if os.path.exists(path) else (None, {})
    return out


def check_catalog(language, header, entries, found, problems):
    if header != header_of(language):
        problems.append('%s: the header is not %r' % (language, header_of(language)))
    for key, forms in entries.items():
        e = found.get(tuple(key.split('\0')))
        if e is None:
            problems.append('%s: a text that no source has (texts.py update takes it out): %s' % (language, key[:70]))
            continue
        if len(forms) != (nplurals(language) if e.plural else 1):
            problems.append('%s: %d forms for %s' % (language, len(forms), key[:70]))
            continue
        for i, form in enumerate(forms):
            english = e.keys[min(i, 1)] if e.plural else e.keys[0]
            if e.plural and nplurals(language) == 1:
                english = e.keys[1]
            why = check_translation(e, form, english)
            if why:
                problems.append('%s: %s: %s' % (language, why, key.split('\0')[0][:70]))
            if language == 'fr' and re.search('\u00ab | [\u00bb:;?!]', form):  # (the mark would be alone in the next line, or in the one before)
                problems.append('fr: a space that breaks beside \u00ab \u00bb : ; ? or !, instead of U+00A0: %s' % key.split('\0')[0][:70])
    for e in found.values():
        if e.po_key() not in entries:
            problems.append('%s: a text missing from the catalog (texts.py update adds it): %s' % (language, e.keys[0][:70]))
    left = [e.keys[0] for e in found.values() if e.po_key() in entries and not all(entries[e.po_key()])]
    if left:
        problems.append('%s: %d texts with no translation, which would be in English: %s' % (language, len(left), left[0][:70]))


# ------------------------------------------------------------------------------------------- the installer for Linux

BEGIN = '# ---- TEXTS: the translations, written by tools/hades-installer/texts.py from its catalogs (not by hand)'
END = '# ---- end of TEXTS'


def linux_block(found, cats):
    used = [e for e in found.values() if any(u.program == 'linux' for u in e.uses)]
    out = [BEGIN, 'TEXTS = {']
    for language in LANGUAGES:
        rows = []
        for e in sorted(used, key=lambda e: (e.keys[0].casefold(), e.keys)):
            forms = cats[language][1].get(e.po_key())
            if not forms or not any(forms):
                continue
            if e.plural:
                rows.append('        (%r, %r): (%s),' % (e.keys[0], e.keys[1], ''.join(repr(f) + ', ' for f in forms).rstrip()))
            else:
                rows.append('        %r: %r,' % (e.keys[0], forms[0]))
        out += ['    %r: {' % language] + rows + ['    },']
    out += ['}', END]
    return '\n'.join(out)


def linux_with(src, block):
    a, b = src.find(BEGIN), src.find(END)
    if a < 0 or b < a:
        raise Problem('the installer for Linux has no TEXTS between "%s" and "%s"' % (BEGIN, END))
    return src[:a] + block + src[b + len(END):]


def linux_plural(path):
    '''plural() and plurals() of the installer for Linux, read from its source (not run as a program).'''
    with open(path, encoding='utf-8') as f:
        tree = ast.parse(f.read())
    space = {'abs': abs}
    for node in tree.body:
        if isinstance(node, ast.FunctionDef) and node.name in ('plural', 'plurals'):
            exec(compile(ast.Module(body=[node], type_ignores=[]), path, 'exec'), space)
    return space['plural'], space['plurals']


def c_eval(expression, n):
    '''A Plural-Forms expression of gettext (C: ?:, &&, ||, comparisons, %) for n.'''
    e = expression.strip()
    while e.startswith('(') and e.endswith(')') and top_level(e[1:-1]):
        e = e[1:-1].strip()
    depth, ask = 0, -1
    for i, c in enumerate(e):
        depth += (c == '(') - (c == ')')
        if c == '?' and depth == 0:
            ask = i
            break
    if ask < 0:
        return int(eval(e.replace('&&', ' and ').replace('||', ' or '), {}, {'n': n}))
    depth, inner = 0, 0
    for i in range(ask + 1, len(e)):
        c = e[i]
        depth += (c == '(') - (c == ')')
        if depth == 0 and c == '?':
            inner += 1
        elif depth == 0 and c == ':':
            if inner == 0:
                return c_eval(e[ask + 1:i], n) if c_eval(e[:ask], n) else c_eval(e[i + 1:], n)
            inner -= 1
    raise Problem('not a Plural-Forms expression: ' + expression)


def top_level(e):
    depth = 0
    for c in e:
        depth += (c == '(') - (c == ')')
        if depth < 0:
            return False
    return depth == 0


def gettext_plural(language, n):
    return c_eval(PLURAL_FORMS.get(language, TWO).split('plural=', 1)[1].rstrip(';'), n)


# ------------------------------------------------------------------------------------------- the commands

# What README.txt and LEEME.txt quote that is not a text of the installers: of Windows, of LibreELEC Hades itself (its boot menu, its settings), of the
# blue screen of MokManager, commands, and the folder of the licences
QUOTED = {
    'README.txt': ('Windows protected your PC', 'More info', 'Run anyway', 'Do you want to allow this app to make changes to your device?',
                   'Start and see the disks of the PC', 'Install on a disk', 'Choose the system at startup', 'Restart into Windows',
                   'Storage encryption', 'Restore Backup', 'Copy the diagnostics to a USB drive', 'shim', 'Delete MOK', 'mokutil --delete', 'licenses',
                   'remove --overwrite', 'phone-code --to <drive> --remove', 'go-back --to <drive> --cancel', 'remove', 'check', 'repair', 'move',
                   'download'),
    'LEEME.txt': ('Windows protegió su PC', 'Más información', 'Ejecutar de todas formas', '¿Quieres permitir que esta aplicación haga cambios?',
                  'Start and see the disks of the PC', 'Install on a disk', 'Elegir el sistema al arrancar', 'Reiniciar en Windows',
                  'Cifrado del almacenamiento', 'Restaurar copia de seguridad', 'Copiar el diagnóstico a una unidad USB', 'shim', 'Delete MOK',
                  'mokutil --delete', 'licenses',
                  'remove --overwrite', 'phone-code --to <unidad> --remove', 'go-back --to <unidad> --cancel', 'remove', 'check', 'repair', 'move',
                  'download'),
}


def check_readmes(found, spanish, folders):
    '''What README.txt (in English) and LEEME.txt (in Spanish) quote and the programs do not say so.'''
    problems = []
    texts = {'README.txt': [k for e in found.values() for k in e.keys], 'LEEME.txt': [f for forms in spanish.values() for f in forms]}
    for folder in folders:
        for name, said in texts.items():
            path = os.path.join(folder, name)
            where = os.path.basename(os.path.abspath(folder)) + '/' + name
            try:
                with open(path, encoding='utf-8') as f:
                    text = f.read()
            except OSError as e:
                problems.append('%s: %s' % (where, e.strerror))
                continue
            whole, inside, titles = set(said), '\n'.join(said), {line.split(' (')[0] for line in text.split('\n')}
            if text.count('"') % 2:
                problems.append('%s: a " without the other one' % where)
            for quoted in dict.fromkeys(re.findall('"([^"]*)"', ' '.join(text.split()))):
                plain = quoted.rstrip('.')
                # (a button without the "..." that it ends in; a text that another one names; a part of the file itself)
                if not (whole & {quoted, plain, plain + '...'} or re.search('[“«]%s[”»]' % re.escape(plain), inside) or quoted in QUOTED[name] or quoted in titles):
                    problems.append('%s: "%s" is not in the program' % (where, quoted))
    return problems


def load(linux):
    uses = scan_cs(HERE)
    src = None
    if linux:
        if not os.path.exists(linux):
            raise Problem('the installer for Linux is not at %s: give its path with --linux' % linux)
        py, src = scan_py(linux)
        uses += py
    found, strays = entries_of(uses)
    return found, strays, src


def command_check(linux):
    found, strays, src = load(linux)
    problems = strays + check_sources(found)
    cats = catalogs()
    for language in LANGUAGES:
        header, entries = cats[language]
        if header is None and not entries:
            problems.append('%s: no catalog texts/%s.po' % (language, language))
            continue
        check_catalog(language, header, entries, found, problems)
    if src is not None:
        try:
            if linux_with(src, linux_block(found, cats)) != src:
                problems.append('the TEXTS of the installer for Linux are not those of the catalogs (texts.py update)')
        except Problem as p:
            problems.append(str(p))
        plural, plurals = linux_plural(linux)
        for language in ('en',) + LANGUAGES:
            if plurals(language) != nplurals(language):
                problems.append('%s: plurals() of the installer for Linux is not that of its catalog' % language)
            if any(plural(language, n) != gettext_plural(language, n) for n in range(1001)):
                problems.append('%s: plural() of the installer for Linux is not the Plural-Forms of its catalog' % language)
    problems += check_readmes(found, cats['es'][1], [HERE] + ([os.path.dirname(os.path.abspath(linux))] if linux else []))
    for p in problems:
        print('PROBLEM ' + p)
    done = {lang: sum(1 for f in cats[lang][1].values() if all(f)) for lang in LANGUAGES}
    print('texts: %d (%d for Windows, %d for Linux, %d plural); translated: %s' % (
        len(found), sum(1 for e in found.values() if any(u.program == 'windows' for u in e.uses)),
        sum(1 for e in found.values() if any(u.program == 'linux' for u in e.uses)),
        sum(1 for e in found.values() if e.plural), ' '.join('%s %d' % (k, v) for k, v in done.items())))
    print('TEXTS OK' if not problems else 'TEXTS FAILED: %d problems' % len(problems))
    return 0 if not problems else 1


def command_update(linux):
    found, strays, src = load(linux)
    problems = strays + check_sources(found)
    if problems:
        for p in problems:
            print('PROBLEM ' + p)
        print('TEXTS FAILED: %d problems in the sources; nothing written' % len(problems))
        return 1
    cats = catalogs()
    os.makedirs(TEXTS_DIR, exist_ok=True)
    for language in LANGUAGES:
        po_write(os.path.join(TEXTS_DIR, language + '.po'), language, found, cats[language][1])
    if src is not None:
        cats = catalogs()
        new = linux_with(src, linux_block(found, cats))
        if new != src:
            with open(linux, 'w', encoding='utf-8', newline='\n') as f:
                f.write(new)
    print('texts: %d written to %d catalogs%s' % (len(found), len(LANGUAGES), '' if src is None else ' and the installer for Linux'))
    return 0


def note_of(e):
    '''What the translators are told of a text: where it is (the line of code, its text left out), what its markers
    are, and the comment for them in the source.'''
    where = []
    for u in e.uses[:2]:
        code = re.sub(r'(?:@?"(?:[^"\\\n]|\\.)*"\s*\+?\s*)+|(?:\'(?:[^\'\\\n]|\\.)*\'\s*)+', '…', u.code)
        code = code if len(code) <= 70 else code[:69] + '…'
        place = ('Windows window, %s' % u.where.split(':')[0]) if u.program == 'windows' else 'Linux terminal'
        where.append('%s%s: %s' % (place, ', ' + u.function if u.function else '', code))
    text = ' | '.join(where) + (' | and %d more places' % (len(e.uses) - 2) if len(e.uses) > 2 else '')
    for u in e.uses:
        if u.kind != 'T' and u.markers:
            text += '. Markers: ' + '; '.join('{%d} = %s' % (i, m[:50]) for i, m in enumerate(u.markers))
            break
    note = next((u.note for u in e.uses if u.note), '')
    return ('Translators: ' + note + '. ' if note else '') + text


def command_export(path, linux):
    found, strays, _ = load(linux)
    problems = strays + check_sources(found)
    if problems:
        for p in problems:
            print('PROBLEM ' + p)
        return 1
    n = 0
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        for e in sorted(found.values(), key=lambda e: (e.keys[0].casefold(), e.keys)):
            note = note_of(e)
            if not e.plural:
                f.write(json.dumps({'key': e.ident(), 'en': e.keys[0], 'note': note}, ensure_ascii=False) + '\n')
                n += 1
                continue
            for form in ('zero', 'one', 'two', 'few', 'many', 'other'):
                f.write(json.dumps({'key': e.ident() + '.' + form, 'en': e.keys[0] if form == 'one' else e.keys[1],
                                    'note': 'Plural, %s. %s' % (FORM_NOTES[form], note)}, ensure_ascii=False) + '\n')
                n += 1
    print('export: %d lines (%d texts) in %s' % (n, len(found), path))
    return 0


def command_import(folder, linux, wanted):
    found, _, src = load(linux)
    by_ident = {e.ident(): e for e in found.values()}
    cats = catalogs()
    taken, refused = 0, []
    for language in wanted or LANGUAGES:
        if language not in LANGUAGES:
            raise Problem('not a language of the installers: ' + language)
        got = {}
        d = os.path.join(folder, language)
        if not os.path.isdir(d):
            print('import: no folder %s' % d)
            continue
        for name in sorted(os.listdir(d)):
            if name.endswith('.json'):
                with open(os.path.join(d, name), encoding='utf-8') as f:
                    got.update(json.load(f))
        header, entries = cats[language]
        entries = dict(entries)
        for e in found.values():
            ident = e.ident()
            if e.plural:
                names = FORMS_OF.get(language, ('one', 'other'))
                forms = [got.get(ident + '.' + n) for n in names]
                if any(f is None for f in forms):
                    continue
            else:
                if ident not in got:
                    continue
                forms = [got[ident]]
            fixed, ok = [], True
            for i, form in enumerate(forms):
                english = (e.keys[1] if nplurals(language) == 1 else e.keys[min(i, 1)]) if e.plural else e.keys[0]
                if not isinstance(form, str):
                    ok = False
                    refused.append('%s %s: not a text' % (language, ident))
                    break
                start, end = edges(english)
                form = start + form.strip() + end
                why = check_translation(e, form, english)
                if why:
                    ok = False
                    refused.append('%s %s: %s: %s' % (language, ident, why, form[:80]))
                    break
                fixed.append(form)
            if ok:
                entries[e.po_key()] = fixed
                taken += 1
        cats[language] = (header, entries)
        po_write(os.path.join(TEXTS_DIR, language + '.po'), language, found, entries)
    if src is not None:
        cats = catalogs()
        new = linux_with(src, linux_block(found, cats))
        if new != src:
            with open(linux, 'w', encoding='utf-8', newline='\n') as f:
                f.write(new)
    for r in refused:
        print('REFUSED ' + r)
    print('import: %d translations taken, %d refused' % (taken, len(refused)))
    return 0 if not refused else 1


def main(argv):
    linux = LINUX if os.path.exists(LINUX) else None
    if '--linux' in argv:
        i = argv.index('--linux')
        linux = argv[i + 1] if i + 1 < len(argv) else None
        argv = argv[:i] + argv[i + 2:]
        if linux is None:
            print('--linux: the path of the installer for Linux')
            return 2
    try:
        if argv[:1] == ['check']:
            return command_check(linux)
        if argv[:1] == ['update']:
            return command_update(linux)
        if argv[:1] == ['export'] and len(argv) == 2:
            return command_export(argv[1], linux)
        if argv[:1] == ['import'] and len(argv) >= 2:
            return command_import(argv[1], linux, argv[2:])
    except Problem as p:
        print('PROBLEM ' + str(p))
        print('TEXTS FAILED')
        return 1
    print(__doc__.split('\n\n')[2] if len(__doc__.split('\n\n')) > 2 else __doc__)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
