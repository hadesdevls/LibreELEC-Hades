#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""shell_names.py: the names that a runner of tools/regress gives its cases, read from its text.

Nothing of the runner is run. Its stages are followed command by command: the lists of the loops, the arguments of its
functions, the variables set from text and the lines given to "while read" are known; what a program prints is not, and
stands in a name as ANY. Both ways of an "if" are taken, so a name read here is one that the runner can give, and
"sure" says that nothing decides whether it is given. The tables of mutate.py are read by its own "list".
"""
import fnmatch
import glob
import itertools
import os
import re
import shlex
import subprocess
import sys

ANY = '\0'  # any text, in a value
NAME = re.compile(r'[A-Za-z_][A-Za-z0-9_]*')
OPS = (';;&', '<<<', '<<-', '&>>', ';;', ';&', '&&', '||', '|&', '<<', '>>', '>&', '<&', '&>', '>|', '<>', ';', '&', '|', '(', ')', '<', '>', '\n')
KEY = {'do', 'then', 'else', 'elif', 'if', 'while', 'until', '!', '{', 'time'}
LIMIT = 4000  # alternatives of one word
ROOM = 100000  # characters of all of them: a sentence that grows in a loop, never a name
TOOL = re.compile(r'\.(?:py|c|cpp|sh|java|patch)"?$')


class Unreadable(Exception):
    """The text has a form that this reader does not know. Never a guess."""


# ------------------------------------------------------------------------------------------------- words and operators
def closing(s, i, opened, close):
    """The index after the one that closes s[i], quotes and what is nested in them skipped."""
    depth = 0
    n = len(s)
    while i < n:
        c = s[i]
        if c == '\\':
            i += 2
            continue
        if c == "'":
            i = s.index("'", i + 1) + 1
            continue
        if c == '"':
            i = quoted(s, i)
            continue
        if s.startswith('$(', i) and opened != '(':
            i = closing(s, i + 1, '(', ')')
            continue
        if s.startswith('${', i) and opened != '{':
            i = closing(s, i + 1, '{', '}')
            continue
        if c == '#' and opened == '(' and s[i - 1] in ' \t\n;(':
            i = s.find('\n', i)
            if i < 0:
                break
            continue
        if opened == '(' and s.startswith('case', i) and s[i - 1] in ' \t\n;(' and s[i + 4:i + 5] in (' ', '\t'):
            # (its patterns end with a parenthesis that nothing opens)
            m = re.compile(r'\besac\b').search(s, i)
            if not m:
                raise Unreadable('a case without its esac')
            i = m.end()
            continue
        if c == opened:
            depth += 1
        elif c == close:
            depth -= 1
            if depth == 0:
                return i + 1
        i += 1
    raise Unreadable('%s without its %s' % (opened, close))


def quoted(s, i):
    """The index after the double quote that closes the one at s[i]."""
    i += 1
    while i < len(s):
        if s[i] == '\\':
            i += 2
        elif s[i] == '"':
            return i + 1
        elif s.startswith('$(', i):
            i = closing(s, i + 1, '(', ')')
        elif s.startswith('${', i):
            i = closing(s, i + 1, '{', '}')
        else:
            i += 1
    raise Unreadable('a double quote without its end')


def tokens(s):
    """(kind, value, line): 'w' a word as written, 'a' an array (name, its words), 'o' an operator, 'h' a here-document."""
    out, i, n, line, waiting = [], 0, len(s), 1, []
    test = False  # inside [[ ]]: no operators there
    while i < n:
        c = s[i]
        if c == '\\' and s[i + 1:i + 2] == '\n':
            i += 2
            line += 1
            continue
        if c in ' \t':
            i += 1
            continue
        if c == '#' and (i == 0 or s[i - 1] in ' \t\n;&|('):
            i = s.find('\n', i)
            if i < 0:
                break
            continue
        if c == '\n':
            out.append(('o', '\n', line))
            i += 1
            line += 1
            for tag, tabs, plain in waiting:
                body = []
                while True:
                    end = s.find('\n', i)
                    text = s[i:] if end < 0 else s[i:end]
                    if i >= n:
                        raise Unreadable('line %d: a here-document without its %s' % (line, tag))
                    i = n if end < 0 else end + 1
                    line += 1
                    if (text.lstrip('\t') if tabs else text) == tag:
                        break
                    body.append(text.lstrip('\t') if tabs else text)
                out.append(('h', (body, plain), line))
            waiting = []
            continue
        if not test:
            if s.startswith('((', i) and (not out or out[-1][0] == 'o' or out[-1][1] in KEY):
                j = closing(s, i, '(', ')')
                out.append(('w', '((', line))
                line += s.count('\n', i, j)
                i = j
                continue
            op = next((o for o in OPS if s.startswith(o, i)), None)
            if op and not (op in '<>' and s.startswith((op + '('), i)):
                i += len(op)
                out.append(('o', op, line))
                if op in ('<<', '<<-'):
                    m = re.compile(r'''[ \t]*(['"]?)([A-Za-z0-9_]+)\1''').match(s, i)
                    if not m:
                        raise Unreadable('line %d: a here-document without a name' % line)
                    waiting.append((m[2], op == '<<-', bool(m[1])))
                    i = m.end()
                continue
        # a word
        j = i
        if test and s.startswith(']]', i) and s[i + 2:i + 3] in ('', ' ', '\t', '\n', ';', '&', '|', ')'):
            out.append(('w', ']]', line))
            test = False
            i += 2
            continue
        while j < n:
            d = s[j]
            if d == '\\':
                j += 2
            elif d == "'":
                j = s.index("'", j + 1) + 1
            elif d == '"':
                j = quoted(s, j)
            elif s.startswith(("$'",), j):
                j += 2
                while s[j] != "'":
                    j += 2 if s[j] == '\\' else 1
                j += 1
            elif s.startswith('$(', j):
                j = closing(s, j + 1, '(', ')')
            elif s.startswith('${', j):
                j = closing(s, j + 1, '{', '}')
            elif d == '`':
                j = s.index('`', j + 1) + 1
            elif s.startswith(('<(', '>('), j) and not test:
                j = closing(s, j + 1, '(', ')')
            elif d in ' \t\n' or (not test and d in ';&|()<>'):
                break
            else:
                j += 1
        w = s[i:j]
        if not w:
            raise Unreadable('line %d: %r' % (line, s[i:i + 20]))
        if s.startswith('(', j) and re.fullmatch(r'[A-Za-z_][A-Za-z0-9_]*\+?=', w) and not test:
            k = closing(s, j, '(', ')')
            inner = [t for t in tokens(s[j + 1:k - 1] + '\n') if t[0] == 'w']
            out.append(('a', (w.rstrip('=').rstrip('+'), w.endswith('+='), [t[1] for t in inner]), line))
            line += s.count('\n', i, k)
            i = k
            continue
        out.append(('w', w, line))
        line += s.count('\n', i, j)
        test = w == '[[' or (test and w != ']]')
        i = j
    return out


# ------------------------------------------------------------------------------------------------- the commands
class Node:
    """One command, or a group with the commands in it."""

    def __init__(self, kind, line, **more):
        self.kind, self.line = kind, line
        self.__dict__.update(more)


class Parser:
    def __init__(self, toks):
        self.t, self.i = toks, 0

    def peek(self):
        return self.t[self.i] if self.i < len(self.t) else ('e', '', 0)

    def skip(self, ops=('\n', ';', '&')):
        while self.peek()[0] == 'h' or (self.peek()[0] == 'o' and self.peek()[1] in ops):
            self.i += 1

    def want(self, word):
        k, v, line = self.peek()
        if k != 'w' or v != word:
            raise Unreadable('line %d: %r where %s belongs' % (line, v, word))
        self.i += 1

    def block(self, ends):
        """Commands up to a word of ends (or an operator in it), which is left where it is."""
        out, link = [], ''
        while True:
            self.skip()
            k, v, line = self.peek()
            if k == 'e':
                if 'e' in ends:
                    return out
                raise Unreadable('the text ends where one of %s belongs' % ' '.join(ends))
            if (k in 'wo') and v in ends:
                return out
            node = self.command()
            node.link = link if link in ('&&', '||') else ''
            out.append(node)
            k, v, _ = self.peek()
            link = ''
            if k == 'o' and v in ('&&', '||', '|', '|&'):
                self.i += 1
                link = v
                node.pipe = v in ('|', '|&')
                self.skip(('\n',))

    def redirects(self, node):
        while True:
            k, v, line = self.peek()
            if k == 'w' and v.isdigit() and self.i + 1 < len(self.t) and self.t[self.i + 1][0] == 'o' \
                    and self.t[self.i + 1][1][0] in '<>':
                self.i += 1  # (the descriptor of the redirection)
                continue
            if k == 'o' and v in ('<<', '<<-'):
                self.i += 1
                j = self.i
                while self.t[j][0] != 'h' or self.t[j] in self.used:
                    j += 1
                    if j >= len(self.t):
                        raise Unreadable('line %d: here-document' % line)
                self.used.append(self.t[j])
                node.doc = self.t[j][1]
            elif k == 'o' and v in ('<', '>', '>>', '<<<', '>&', '<&', '&>', '&>>', '>|', '<>'):
                self.i += 1
                target = self.peek()[1]
                if self.peek()[0] != 'w':
                    raise Unreadable('line %d: a redirection to nothing' % line)
                self.i += 1
                if v == '<':
                    node.stdin = target
                elif v == '<<<':
                    node.string = target
                elif v in ('>', '>>', '>|'):
                    node.stdout = target
            else:
                return

    used = []

    def command(self):
        k, v, line = self.peek()
        node = None
        if k == 'w' and v in ('!', 'time'):
            self.i += 1
            return self.command()
        if k == 'w' and v == 'if':
            self.i += 1
            parts = [('cond', self.block(('then',)))]
            self.want('then')
            parts.append(('then', self.block(('elif', 'else', 'fi'))))
            while self.peek()[1] in ('elif', 'else'):
                word = self.peek()[1]
                self.i += 1
                if word == 'elif':
                    parts.append(('cond', self.block(('then',))))
                    self.want('then')
                parts.append(('then', self.block(('elif', 'else', 'fi'))))
            self.want('fi')
            node = Node('if', line, parts=parts)
        elif k == 'w' and v in ('while', 'until'):
            self.i += 1
            head = self.block(('do',))
            self.want('do')
            node = Node('while', line, head=head, body=self.block(('done',)))
            self.want('done')
        elif k == 'w' and v in ('for', 'select'):
            self.i += 1
            var = self.peek()[1]
            self.i += 1
            words = ['"$@"']
            if var == '((':
                var, words = None, None
            if self.peek()[:2] == ('w', 'in'):
                self.i += 1
                words = []
                while self.peek()[0] == 'w':
                    words.append(self.peek()[1])
                    self.i += 1
            self.skip()
            self.want('do')
            node = Node('for', line, var=var, words=words, body=self.block(('done',)))
            self.want('done')
        elif k == 'w' and v == 'case':
            self.i += 1
            word = self.peek()[1]
            self.i += 1
            self.skip(('\n',))
            self.want('in')
            arms = []
            while True:
                self.skip(('\n',))
                if self.peek()[:2] == ('w', 'esac'):
                    break
                if self.peek()[1] == '(':
                    self.i += 1
                pats = []
                while self.peek()[1] != ')':
                    if self.peek()[0] == 'w':
                        pats.append(self.peek()[1])
                    elif self.peek()[0] == 'e':
                        raise Unreadable('line %d: a case without its end' % line)
                    self.i += 1
                self.i += 1
                arms.append((pats, self.block((';;', ';&', ';;&', 'esac'))))
                if self.peek()[1] in (';;', ';&', ';;&'):
                    self.i += 1
            self.want('esac')
            node = Node('case', line, word=word, arms=arms)
        elif (k, v) in (('w', '{'), ('o', '(')):
            self.i += 1
            end = '}' if v == '{' else ')'
            node = Node('group', line, body=self.block((end,)))
            self.i += 1
        elif k == 'w' and self.i + 2 < len(self.t) and self.t[self.i + 1][:2] == ('o', '(') and self.t[self.i + 2][:2] == ('o', ')'):
            self.i += 3
            self.skip(('\n',))
            node = Node('function', line, name=v, body=[self.command()])
            node.last = max(self.t[self.i - 1][2], line)
            return self.finish(node)
        elif k == 'w' and v == 'function':
            name = self.t[self.i + 1][1]
            self.i += 2
            if self.peek()[1] == '(':
                self.i += 2
            self.skip(('\n',))
            node = Node('function', line, name=name, body=[self.command()])
            node.last = max(self.t[self.i - 1][2], line)
            return self.finish(node)
        else:
            node = Node('run', line, words=[], arrays=[])
            self.finish(node)
            while True:
                k, v, _ = self.peek()
                if k == 'w':
                    node.words.append(v)
                    self.i += 1
                elif k == 'a':
                    node.arrays.append(v)
                    self.i += 1
                elif k == 'o' and v in ('<', '>', '>>', '<<<', '>&', '<&', '&>', '&>>', '>|', '<>', '<<', '<<-'):
                    # (a number just before belongs to the redirection)
                    if node.words and node.words[-1].isdigit():
                        node.words.pop()
                    self.redirects(node)
                else:
                    break
            if not node.words and not node.arrays and node.stdin is None and node.stdout is None:
                raise Unreadable('line %d: %r where a command belongs' % (self.peek()[2], self.peek()[1]))
            return node
        self.finish(node)
        self.redirects(node)
        return node

    @staticmethod
    def finish(node):
        node.doc = node.stdin = node.string = node.stdout = None
        node.link, node.pipe = '', False
        return node


def parse(text):
    p = Parser(tokens(text + '\n'))
    p.used = []
    return p.block(('e',))


# ------------------------------------------------------------------------------------------------- following a stage
def glob_re(pattern):
    return re.compile(fnmatch.translate(pattern), re.S)


def strip_value(value, op, pattern):
    if ANY in value or ANY in pattern:
        return ANY
    r = glob_re(pattern)
    if op[0] == '#':
        cut = [i for i in range(len(value) + 1) if r.match(value[:i])]
        return value[(max(cut) if op == '##' else min(cut)):] if cut else value
    cut = [i for i in range(len(value) + 1) if r.match(value[i:])]
    return value[:(min(cut) if op == '%%' else max(cut))] if cut else value


class Follow:
    """The names of the cases of the stages of one runner."""

    def __init__(self, folder, runner):
        self.folder = folder
        self.runner = runner
        self.functions = {}
        self.asked = {}
        self.mutants_asked = set()  # the tests whose mutants a stage asks mutate.py for
        self.files_named = set()  # the files that a command of a stage names through a variable
        self.env = {'RG_PY': ['python3 -I -B']}
        self.files = {}
        self.found = []
        self.stage = None
        self.depth = 0
        self.steps = 0
        top = self.read(os.path.join(folder, runner))
        self.give = self.naming()
        self.args, self.status = [], None
        self.maybe = 0
        self.env['HERE'] = [folder]
        self.walk([n for n in top if n.kind != 'function'], top=True)
        self.env['HERE'] = [folder]
        self.base = dict(self.env)

    def read(self, path):
        with open(path, encoding='utf-8') as f:
            text = f.read()
        nodes = parse(text)
        rows = text.split('\n')
        out = []
        for n in nodes:
            if n.kind == 'function':
                n.text = '\n'.join(rows[n.line - 1:n.last])
        for n in nodes:
            m = None
            if n.kind == 'run' and len(n.words) == 2 and n.words[0] in ('.', 'source'):
                m = re.fullmatch(r'"\$HERE/((?:\.\./)*[A-Za-z0-9_./-]+)"', n.words[1])
            if m and '/lib/' not in '/' + m[1]:
                out += self.read(os.path.join(os.path.dirname(path), m[1]))
                continue
            out.append(n)
            self.define(n)
        return out

    def define(self, n):
        if n.kind == 'function':
            self.functions[n.name] = n
            self.inside(n.body)

    def inside(self, nodes):
        for n in nodes:
            self.define(n)
            for part in self.parts(n):
                self.inside(part)

    @staticmethod
    def parts(n):
        if n.kind == 'if':
            return [b for _, b in n.parts]
        if n.kind == 'case':
            return [b for _, b in n.arms]
        if n.kind == 'while':
            return [n.head, n.body]
        return [n.body] if n.kind in ('for', 'group', 'function') else []

    def naming(self):
        """The functions that give a case its name, by themselves or through another."""
        calls = {}

        def words(nodes):
            for n in nodes:
                if n.kind == 'run':
                    for w in n.words:
                        yield w
                for part in self.parts(n):
                    yield from words(part)
        for name, n in self.functions.items():
            calls[name] = set(words(n.body))
        give = {'rg_item'}
        while True:
            more = {f for f, c in calls.items() if f not in give and c & give}
            if not more:
                return give
            give |= more

    # ---- the values of a word: a list of texts, ANY where the text is not known
    def expand(self, word, split=False):
        out = [[('', False)]]  # alternatives, each a list of (text, whether it was quoted)
        i, n = 0, len(word)
        parts = []
        inq = False
        while i < n:
            c = word[i]
            if c == '\\' and i + 1 < n:
                parts.append(([word[i + 1]] if word[i + 1] != '\n' else [''], True))
                i += 2
            elif c == "'" and not inq:
                j = word.index("'", i + 1)
                parts.append(([word[i + 1:j]], True))
                i = j + 1
            elif c == '"':
                inq = not inq
                parts.append(([''], True))
                i += 1
            elif c == '`':
                parts.append(([ANY], inq))
                i = word.index('`', i + 1) + 1
            elif c == '$' and i + 1 < n:
                d = word[i + 1]
                if d == '(':
                    j = closing(word, i + 1, '(', ')')
                    parts.append((self.output(word[i + 2:j - 1]), inq))
                    i = j
                elif d == '{':
                    j = closing(word, i + 1, '{', '}')
                    parts.append((self.param(word[i + 2:j - 1]), inq))
                    i = j
                elif d == "'" and not inq:
                    j = i + 2
                    while word[j] != "'":
                        j += 2 if word[j] == '\\' else 1
                    parts.append(([word[i + 2:j].replace('\\n', '\n').replace('\\t', '\t').replace("\\'", "'")], True))
                    i = j + 1
                else:
                    m = NAME.match(word, i + 1)
                    name = m[0] if m else d
                    parts.append((self.value(name), inq))
                    i += 1 + len(name)
            else:
                j = i
                while j < n and word[j] not in '\\\'"`$':
                    j += 1
                if j == i:
                    j = i + 1
                parts.append(([word[i:j]], inq))
                i = j
        del out
        texts = ['']
        fields = [[]]
        total = 1
        for values, q in parts:
            total *= max(1, len(values))
        if total > LIMIT or (total > 1 and sum(sum(map(len, v)) * (total // len(v)) for v, _ in parts if v) > ROOM):
            return [ANY]
        if not split:
            return [''.join(p) for p in itertools.product(*[v for v, _ in parts])]
        # (a word of a list: what is not quoted is cut at its blanks, for every alternative)
        result = []
        for pick in itertools.product(*[[(x, q) for x in v] for v, q in parts]):
            texts, any_quoted, cur = [], False, None
            for x, q in pick:
                if q:
                    cur = (cur or '') + x
                    any_quoted = True
                    continue
                pieces = re.split(r'[ \t\n]+', x)
                for k, piece in enumerate(pieces):
                    if k:
                        if cur is not None:
                            texts.append(cur)
                        cur = None
                    if piece:
                        cur = (cur or '') + piece
            if cur is not None and (cur or any_quoted):
                texts.append(cur)
            result.append(texts)
        del fields
        return result

    def output(self, command):
        command = command.strip()
        m = re.fullmatch(r'''(?:echo|printf '%s'|printf %s) (.*)''', command, re.S)
        if m and not re.search(r'[|;&<>]', m[1]):
            return self.expand('"%s"' % m[1].strip('"') if '"' not in m[1].strip('"') else m[1])
        m = re.fullmatch(r'basename ("?\$\{?[A-Za-z_][A-Za-z0-9_]*\}?"?)( [.A-Za-z0-9_]+)?', command)
        if m:
            out = []
            for v in self.expand(m[1]):
                v = v.rsplit('/', 1)[-1]
                s = (m[2] or '').strip()
                out.append(v[:-len(s)] if s and v.endswith(s) else v)
            return out
        told = self.told(command)
        return [ANY] if told is None else [told]

    # what the runners take their lists from: programs that only read, on the files of the bench
    READERS = {'sed', 'grep', 'cut', 'awk', 'seq', 'cat', 'head', 'tail', 'tr', 'printf', 'echo', 'sort'}

    def told(self, command):
        """What a list of the bench says ("mutants.py list", "seq 1 9", "sed -n ..." of a file of the bench), or None
        for any other command. Nothing that a test makes or a tool under test says is read here."""
        text, vars_used = [], {}

        def look(source, inner):
            try:
                nodes = parse(source)
            except (Unreadable, ValueError, IndexError):
                return False
            flat = []
            for n in nodes:
                flat += n.body if n.kind == 'group' else [n]
            for n in flat:
                if n.kind != 'run' or n.arrays or n.stdout or n.stdin or not n.words:
                    return False
                first = n.words[0]
                if first in self.functions and not inner:
                    f = self.functions[first]
                    body = f.body[0].body if f.body[0].kind == 'group' else None
                    source = getattr(f, 'text', None)
                    if body is None or source is None or not all(look(b, True) for b in [source.split('{', 1)[1].rsplit('}', 1)[0]]):
                        return False
                    text.append(source)
                elif first in ('$MUT', '$RG_PY'):
                    k = 1 if first == '$MUT' else 2
                    if n.words[k:k + 1] != ['list'] or (k == 2 and not re.fullmatch(r'"?\$HERE/[A-Za-z0-9_/]*mutants\.py"?', n.words[1])):
                        return False
                elif first not in self.READERS:
                    return False
                elif first == 'sed' and (n.words[1:2] != ['-n'] or re.search(r'[;}/]\s*[we]\b|-i', ' '.join(n.words[2:]))):
                    return False
                elif first == 'awk' and re.search(r'system|getline|>|\|\s*"', ' '.join(n.words[1:])):
                    return False
            return True

        if ANY in command or not look(command, False):
            return None
        whole = '\n'.join(text + [command])
        for name in set(re.findall(r'\$\{?([A-Za-z_][A-Za-z0-9_]*)', whole)):
            if name not in self.env:
                return None
            v = self.value(name)
            if len(v) != 1 or ANY in v[0]:
                return None
            vars_used[name] = v[0]
        for k, v in enumerate(self.args, 1):
            if re.search(r'\$\{?%d(?![0-9])' % k, command) and (len(v) != 1 or ANY in v[0]):
                return None
        args = [v[0].replace(ANY, '') for v in self.args]
        key = (whole, tuple(sorted(vars_used.items())), tuple(args))
        if key not in self.asked:
            sets = ''.join('%s=%s\n' % (n, shlex.quote(v)) for n, v in sorted(vars_used.items()))
            r = subprocess.run(['/bin/bash', '-c', 'set -f -o pipefail\n' + sets + whole, self.runner, *args], cwd=self.folder, text=True,
                               env={'PATH': '/usr/bin:/bin', 'LC_ALL': 'C'}, stdin=subprocess.DEVNULL,
                               stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=False, timeout=60)
            if r.returncode or r.stderr:
                raise Unreadable('%s: %s: %s' % (self.runner, command[:100], (r.stderr or 'exit %d' % r.returncode).strip()[-200:]))
            self.asked[key] = r.stdout.rstrip('\n')
        return self.asked[key]

    def value(self, name):
        if name.isdigit():
            k = int(name)
            if k == 0:
                return [self.runner]
            return list(self.args[k - 1]) if k <= len(self.args) else ['']
        if name in '@*' and name:
            return [' '.join(p) for p in itertools.islice(itertools.product(*self.args), LIMIT)] if self.args else ['']
        if name in ('#', '?', '$', '!', '-'):
            return [ANY]
        if name in self.env:
            v = self.env[name]
            return [' '.join(v[1][:1])] if isinstance(v, tuple) else list(v)
        return [ANY]

    def array(self, name):
        v = self.env.get(name)
        return v[1] if isinstance(v, tuple) else None

    def param(self, body):
        m = re.fullmatch(r'([A-Za-z_][A-Za-z0-9_]*|[0-9]+|[@*])\[?([@*])?\]?', body)
        if m:
            a = self.array(m[1])
            return [' '.join(a)] if a is not None and m[2] else self.value(m[1])
        m = re.fullmatch(r'([A-Za-z_][A-Za-z0-9_]*|[0-9]+)(##|#|%%|%)(.*)', body, re.S)
        if m:
            pats = self.expand(m[3])
            return [strip_value(v, m[2], p) for v in self.value(m[1]) for p in pats][:LIMIT]
        m = re.fullmatch(r'([A-Za-z_][A-Za-z0-9_]*|[0-9]+)(:?[-=+?])(.*)', body, re.S)
        if m:
            known = m[1].isdigit() or m[1] in self.env
            out = []
            for v in self.value(m[1]):
                if m[2][-1] == '+':
                    out += self.expand(m[3]) if v else ['']
                elif v == ANY and not known:
                    # (a setting from outside: given, or the text here)
                    out += [ANY] + self.expand(m[3])
                elif v == '':
                    out += self.expand(m[3])
                else:
                    out.append(v)
            return out[:LIMIT]
        m = re.fullmatch(r'([A-Za-z_][A-Za-z0-9_]*|[0-9]+)(//|/)((?:[^/\\]|\\.)+)(?:/(.*))?', body, re.S)
        if m:
            out = []
            for v in self.value(m[1]):
                a, b = m[3].replace('\\', ''), (self.expand(m[4]) or [''])[0] if m[4] else ''
                out.append(ANY if ANY in v or re.search(r'[*?\[$]', a) else v.replace(a, b, -1 if m[2] == '//' else 1))
            return out
        return [ANY]

    def items(self, words):
        """The words of a list, one alternative (the first, and unsure, when there are more)."""
        out, sure = [], True
        for w in words:
            if re.search(r'[*?]', re.sub(r'''"[^"]*"|'[^']*\'''', '', w)):
                # (the files of the bench itself are there to be listed; those of a work folder are not)
                for path in self.expand(w):
                    if ANY in path or not path.startswith(self.folder + os.sep):
                        out.append(ANY)
                    else:
                        out += sorted(glob.glob(path)) or [ANY]
                continue
            m = re.fullmatch(r'"?\$\{([A-Za-z_][A-Za-z0-9_]*)\[@\]\}"?', w)
            if m:
                a = self.array(m[1])
                out += a if a is not None else [ANY]
                continue
            m = re.fullmatch(r'"\$(?:@|\{@(?::([0-9]+))?\})"', w)
            if m:
                rest = self.args[int(m[1] or 1) - 1:]
                for a in rest:
                    sure = sure and len(a) == 1
                    out += a
                continue
            m = re.fullmatch(r'([^{}$"\']*)\{([^{}$"\']+)\}([^{}$"\']*)', w)
            if m and (',' in m[2] or re.fullmatch(r'\d+\.\.\d+', m[2])):
                r = re.fullmatch(r'(\d+)\.\.(\d+)', m[2])
                mid = [str(x) for x in range(int(r[1]), int(r[2]) + 1)] if r else m[2].split(',')
                out += [m[1] + x + m[3] for x in mid]
                continue
            choices = self.expand(w, split=True)
            if choices == [ANY]:
                choices = [[ANY]]
            sure = sure and len(choices) == 1
            seen = []
            for c in choices:
                seen += [x for x in c if x not in seen]
            out += seen
        return out, sure

    # ---- the commands
    def assign(self, word, sure):
        m = re.match(r'([A-Za-z_][A-Za-z0-9_]*)(\+?)=', word)
        if not m:
            return False
        value = self.expand(word[m.end():])
        name = m[1]
        if TOOL.search(word):
            self.files_named.update(v.rsplit('/', 1)[-1] for v in value)
        if name == 'HERE' and value == [ANY]:
            value = [self.folder]
        old = self.env.get(name)
        old = [' '.join(old[1])] if isinstance(old, tuple) else old
        if m[2]:
            value = [a + b for a in (old or ['']) for b in value]
        if not sure and old is not None:
            value = list(dict.fromkeys(old + value))
        self.env[name] = value[:LIMIT]
        return True

    def walk(self, nodes, top=False):
        """Follow a list of commands. What ends it early ("continue", "break", "return", "exit"), or None.
        self.status: what the last command said, True or False where the text decides it, else None"""
        self.status = None
        for n in nodes:
            self.steps += 1
            if self.steps > 400000:
                raise Unreadable('%s: the stages do not end' % self.runner)
            if n.link and self.status is not None and self.status != (n.link == '&&'):
                continue
            unsure = bool(n.link) and self.status is None
            self.maybe += unsure
            self.status = None
            end = self.one(n, not self.maybe, top)
            self.maybe -= unsure
            if unsure:
                self.status = None
            if end:
                return end
        return None

    def branch(self, nodes):
        self.maybe += 1
        self.walk(nodes)
        self.maybe -= 1
        self.status = None

    def test(self, words):
        """What [ ... ] or [[ ... ]] says, where the text decides it"""
        words = words[1:-1]
        turn = words[:1] == ['!']
        words = words[turn:]
        if len(words) == 3 and words[1] in ('=', '==', '!='):
            a, b = self.expand(words[0]), self.expand(words[2])
            if len(a) != 1 or len(b) != 1 or ANY in a[0] + b[0] or re.search(r'[*?\[]', b[0]):
                return None
            return ((a[0] == b[0]) == (words[1] != '!=')) != turn
        if len(words) == 2 and words[0] in ('-n', '-z'):
            a = self.expand(words[1])
            if len({bool(x) for x in a}) != 1 or any(x.strip(ANY) != x for x in a):
                return None
            return (bool(a[0]) == (words[0] == '-n')) != turn
        return None

    def one(self, n, sure, top):
        if n.kind == 'function':
            self.functions[n.name] = n
        elif n.kind == 'if':
            decided = None
            for what, body in n.parts:
                if what == 'cond':
                    if decided is True:
                        break
                    end = self.walk(body)
                    decided, told = self.status, True
                elif told and decided is not None:
                    told = False
                    if decided:
                        return self.walk(body)
                else:
                    self.branch(body)
                    decided, told = None, False
        elif n.kind == 'case':
            texts = self.expand(n.word)
            for pats, body in n.arms:
                if ANY not in ''.join(texts):
                    ps = [p for w in pats for p in self.expand(w)]
                    if not any(ANY in p or glob_re(p).match(t) for p in ps for t in texts):
                        continue
                    if len(texts) == 1 and not any(ANY in p for p in ps):
                        return self.walk(body)
                self.branch(body)
        elif n.kind == 'group':
            end = self.walk(n.body)
            return None if end == 'exit' else end
        elif n.kind == 'for':
            if n.var is None:
                self.branch(n.body)
                return None
            values, known = self.items(n.words)
            if not known:
                self.maybe += 1
            end = None
            for v in values:
                self.env[n.var] = [v]
                end = self.walk(n.body)
                if end and end != 'continue':
                    break
            if not known:
                self.maybe -= 1
            self.status = None
            return end if end in ('return', 'exit') else None
        elif n.kind == 'while':
            return self.loop(n)
        else:
            return self.run(n, sure, top)
        return None

    def loop(self, n):
        reads = [h for h in n.head if h.kind == 'run' and 'read' in h.words[:2]]
        read, rows = reads[0] if reads else None, None
        if n.doc and read:
            rows = n.doc[0] if n.doc[1] else [(self.expand('"%s"' % x.replace('"', '\\"')) or [''])[0] for x in n.doc[0]]
        elif read and n.stdin is not None:
            m = re.fullmatch(r'<\((.*)\)', n.stdin, re.S)
            if m:
                told = self.told(m[1].strip())
                rows = None if told is None else told.split('\n')
            else:
                rows = self.files.get(self.same(n.stdin))
        if rows is None:
            for h in reads:
                for v in self.names_read(h):
                    self.env[v] = [ANY]
            self.branch(n.body)
            return None
        # (each "read" of the loop's head takes a line)
        for at in range(0, len(rows) - len(reads) + 1, len(reads)):
            for h, row in zip(reads, rows[at:]):
                self.take_row(h, row)
            end = self.walk(n.body)
            if end and end != 'continue':
                return end if end in ('return', 'exit') else None
        self.status = None
        return None

    def take_row(self, read, row):
        sep = None
        for w in read.words:
            if w.startswith('IFS='):
                sep = (self.expand(w[4:]) or [''])[0]
        names = self.names_read(read)
        if sep:
            f = row.split(sep, len(names) - 1)
        else:
            f = [row] if sep == '' else row.split(None, len(names) - 1)
        for k, v in enumerate(names):
            self.env[v] = [f[k].strip() if k < len(f) else '']

    @staticmethod
    def names_read(read):
        words = read.words[read.words.index('read') + 1:]
        return [w for w in words if NAME.fullmatch(w)] or ['REPLY']

    def same(self, word):
        return '|'.join(self.expand(word))

    def run(self, n, sure, top):
        words = list(n.words)
        for name, more, values in n.arrays:
            got, _ = self.items(values)
            old = self.array(name) or []
            self.env[name] = ('array', (old if more or not sure else []) + got)
        if words and words[0] in ('local', 'declare', 'export', 'readonly', 'typeset'):
            for w in words[1:]:
                if not self.assign(w, sure) and NAME.fullmatch(w) and words[0] == 'local':
                    self.env[w] = ['']
            return None
        k = 0
        while k < len(words) and re.match(r'[A-Za-z_][A-Za-z0-9_]*\+?=', words[k]):
            k += 1
        if k == len(words):
            for w in words:
                self.assign(w, sure)
            # (a value that a program gives can say that the program failed)
            self.status = None if any('$(' in w or '`' in w for w in words) else True
            return None
        first, rest = words[k], words[k + 1:]
        for w in rest:
            if '$' in w and TOOL.search(w) and ' ' not in w:
                self.files_named.update(v.rsplit('/', 1)[-1] for v in self.expand(w))
        if first in ('[', '[['):
            self.status = self.test(words[k:])
        elif first in ('true', ':', 'echo'):
            self.status = True
        elif first == 'false':
            self.status = False
        elif first == 'shift':
            by = int(rest[0]) if rest and rest[0].isdigit() else 1
            if sure:
                self.args = self.args[by:]
        elif first == 'set' and rest[:1] == ['--']:
            values, known = self.items(rest[1:])
            if sure and known:
                self.args = [[v] for v in values]
        elif first == 'read':
            for v in self.names_read(Node('run', n.line, words=words[k:])):
                self.env[v] = [ANY]
        elif first in ('return', 'exit', 'break', 'continue'):
            return None if self.maybe else first
        elif first == '$MUT' and rest[:1] == ['list'] and n.stdout is not None:
            self.files[self.same(n.stdout)] = self.table(self.items(rest[1:])[0])
        elif first == 'rg_item':
            self.item(rest, n.line)
            self.status = True
        elif first == 'rg_log' and len(rest) > 1 and rest[1] in self.functions and rest[1] in self.give and not top:
            self.call(rest[1], rest[2:])
        elif first in self.functions and first in self.give and not top:
            self.call(first, rest)
            self.status = None
        return None

    def call(self, name, words):
        if self.depth > 25:
            raise Unreadable('%s: %s calls itself' % (self.runner, name))
        args = []
        for w in words:
            if re.fullmatch(r'"\$(?:@|\{@(?::([0-9]+))?\})"', w) or re.fullmatch(r'"?\$\{[A-Za-z_][A-Za-z0-9_]*\[@\]\}"?', w):
                args += [[x] for x in self.items([w])[0]]
            elif re.fullmatch(r'\$[A-Za-z_][A-Za-z0-9_]*|\$\{[A-Za-z_][A-Za-z0-9_]*\}', w):
                args += [[x] for x in self.items([w])[0]]
            elif '{' in w and not re.search(r'[$"\']', w):
                args += [[x] for x in self.items([w])[0]]
            else:
                args.append(self.expand(w))
        old = self.args, dict(self.env)
        self.args = args
        self.depth += 1
        self.walk(self.functions[name].body)
        self.depth -= 1
        # (what a function sets without "local" stays; the names here are all of one runner, so all of it is kept
        # but what the caller had)
        self.args = old[0]
        self.env = {**self.env, **old[1]}

    def table(self, tests):
        if 'mutate.py' not in self.asked:
            out = subprocess.run([sys.executable, '-I', '-B', os.path.join(self.folder, 'mutate.py'), 'list'],
                                 capture_output=True, text=True, check=False)
            if out.returncode or not out.stdout or out.stderr:
                raise Unreadable('%s: mutate.py list: %s' % (self.runner, (out.stdout + out.stderr).strip()[-200:]))
            self.asked['mutate.py'] = [r.split() for r in out.stdout.splitlines()]
        rows = self.asked['mutate.py']
        self.mutants_asked.update(tests)
        return [' '.join(r) for r in rows if not tests or r[1] in tests]

    def item(self, words, line):
        if self.stage is None or not words:
            return
        verdict = self.expand(words[1]) if len(words) > 1 else [ANY]
        bad = all(v in ('FAILED', 'NOT-RUN') for v in verdict)
        names = self.expand(words[0])
        for name in names:
            self.found.append((self.stage, name, not self.maybe and len(names) == 1 and not bad, bad, line))

    def names(self, stage):
        """[(name, sure, only when it fails, line)] of one stage"""
        self.env, self.files, self.found = dict(self.base), {}, []
        self.args, self.stage, self.maybe, self.steps = [], stage, 0, 0
        f = self.functions.get('stage_' + stage)
        if f is None:
            raise Unreadable('%s: no function for the stage %s' % (self.runner, stage))
        self.walk(f.body)
        return [x[1:] for x in self.found]


def pattern(name):
    """The expression of a name with ANY in it."""
    return re.compile('[A-Za-z0-9._+/-]+'.join(re.escape(p) for p in re.split(ANY + '+', name)))


if __name__ == '__main__':
    path = sys.argv[1]
    f = Follow(os.path.dirname(os.path.abspath(path)), os.path.basename(path))
    for s in sys.argv[2:] or [x[6:] for x in f.functions if x.startswith('stage_')]:
        for name, sure, bad, line in f.names(s):
            print(s, line, 'sure' if sure else 'fails' if bad else 'maybe', name.replace(ANY, '*'))
