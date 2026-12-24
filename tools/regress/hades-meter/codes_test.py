#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
"""without_codes.py and codes_gate.py: codes_test.py <the archive of the recipe, as it was downloaded> <work folder>
With codes_reader (codes_reader.cpp) after them, only what the player reads of that archive.

Everything that has a code in it is made here from that archive, in the work folder, and goes when it ends. No code is
written in this file, in what it says or in what it leaves.
"""
import atexit
import bz2
import gzip
import hashlib
import importlib.util
import io
import lzma
import os
import shutil
import subprocess
import sys
import tarfile
import zipfile

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
TOP = os.path.join(HERE, '../../..')
WITHOUT = os.path.join(TOP, 'packages/graphics/argyll/without_codes.py')
GATE = os.environ.get('CODES_TEST_GATE', os.path.join(HERE, 'codes_gate.py'))
ORIGINAL, WORK = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
failed = checks = 0


def check(what, good, more=''):
    global failed, checks
    checks += 1
    if not good:
        failed += 1
        print('FAIL: %s %s' % (what, more))


def module(path):
    spec = importlib.util.spec_from_file_location('one', path)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def run(*args):
    p = subprocess.run([sys.executable, '-I', '-B', *args], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    return p.returncode, p.stdout.decode(errors='replace')


shutil.rmtree(WORK, ignore_errors=True)
os.makedirs(WORK)
atexit.register(shutil.rmtree, WORK, True)
os.chdir(WORK)
without = module(WITHOUT)

# ---------------------------------------------------------------------------- the copy that is published
check('the copy is made', run(WITHOUT, ORIGINAL, 'copy.tar.xz') == (0, ''))
copy = open('copy.tar.xz', 'rb').read()
check('... the one that is written in it', hashlib.sha256(copy).hexdigest() == without.COPY)
check('... the same again', run(WITHOUT, ORIGINAL, 'again.tar.xz')[0] == 0 and open('again.tar.xz', 'rb').read() == copy)
os.remove('again.tar.xz')
before = lzma.decompress(open(ORIGINAL, 'rb').read())
after = lzma.decompress(copy)
at, size = without.member(before, without.DRIVER)
page, size_of_page = without.member(before, without.PAGE)
source, empty = before[at:at + size], after[at:at + size]
first, last = min(at, page), max(at, page)
size_first = size if first == at else size_of_page
size_last = size if last == at else size_of_page
check('... with every byte that is not of those two files as it was',
      len(before) == len(after) and before[:first] == after[:first] and before[first + size_first:last] == after[first + size_first:last]
      and before[last + size_last:] == after[last + size_last:])
was, now = before[page:page + size_of_page], after[page:page + size_of_page]
check('... and of the page, the example alone', sum(x != y for x, y in zip(was.split(b'\n'), now.split(b'\n'))) == 1 and
      b'I1D3_ESCAPE=0000000000000000<br>' in now and len(was) == len(now))
lines = list(zip(source.split(b'\n'), empty.split(b'\n')))
changed = [i for i, (a, b) in enumerate(lines) if a != b]
top = source[:source.index(without.HEAD)].count(b'\n') + 1
free = next(line for line in source.split(b'\n') if line.startswith(b'\t{ NULL, {'))
check('... and of the driver, the rows of the table alone, line for line',
      len(source.split(b'\n')) == len(lines) == len(empty.split(b'\n')) and len(changed) == 11 and
      top <= changed[0] and changed[-1] < top + 30 and {b.rstrip(b' ') for _, b in map(lines.__getitem__, changed)} == {free})
codes = [row[2:] for row in without.rows(source)]
check('there were eleven codes, and there is none', len(codes) == 11 and without.rows(empty) == [])
if sys.argv[3:]:
    def read(archive):
        p = subprocess.run([os.path.join(HERE, sys.argv[3]), archive], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        return p.returncode, p.stdout.decode(errors='replace')

    kind = 'i1d3_'  # (before the name of each, in the driver)
    expected = ''.join('%s %s %08x %08x\n' % (row[0][len(kind):], row[1][len(kind):], *row[2:]) for row in without.rows(source))
    code, text = read(ORIGINAL)
    check('the player reads them', code == 0 and text == expected, code)
    check('... and in the copy there are none for it', read('copy.tar.xz') == (0, ''))
    print('%s: %d failed of %d checks' % ('FAILED' if failed else 'PASSED', failed, checks))
    sys.exit(failed != 0)

# what a build has, from either archive
for name, archive in (('original', ORIGINAL), ('copy', 'copy.tar.xz')):
    with tarfile.open(archive) as t:
        t.extractall(name, filter='tar')
    folder = os.path.join(name, 'Argyll_V3.5.0')
    check('the source of a build is emptied, from the ' + name, run(WITHOUT, '--tree', folder, archive, without.ORIGINAL) == (0, ''))
    check('... and again it stays as it is', run(WITHOUT, '--tree', folder, archive, without.ORIGINAL) == (0, ''))
check('both are the same, every file', subprocess.run(['diff', '-r', '--no-dereference', 'original', 'copy']).returncode == 0)
shutil.rmtree('original')


# what is not what it was: it stops, and does not say what it saw
def shown(text):
    return any(t in text.lower() for a, b in codes for w in (a, b) for t in ('%x' % w, '%d' % w))


def refused(what, *args):
    code, text = run(*args)
    check('it stops at ' + what, code == 1 and text.startswith('without_codes.py: ') and not shown(text), (code, text[:200]))


row = next(line for line in source.split(b'\n') if line.startswith(b'\t{ "'))
tree = os.path.join('copy', 'Argyll_V3.5.0')
for what, changed_source in {
        'a driver with a row more': source.replace(row, row + b'\n' + row, 1),
        'a driver with a code changed': source.replace(b'0x', b'0x1', 1),
        'a driver with another table': source.replace(without.HEAD, without.HEAD.replace(b'i1d3_', b'i1d4_')),
        'an empty driver': b''}.items():
    open(os.path.join(tree, without.DRIVER), 'wb').write(changed_source)
    refused(what, WITHOUT, '--tree', tree, ORIGINAL, without.ORIGINAL)
    check('... and leaves it', open(os.path.join(tree, without.DRIVER), 'rb').read() == changed_source)
refused('another version in the recipe', WITHOUT, '--tree', tree, ORIGINAL, '0' * 64)
open('cut.tar.xz', 'wb').write(copy[:-9])
refused('an archive that is neither', WITHOUT, '--tree', tree, 'cut.tar.xz', without.ORIGINAL)
refused('an archive that is not the original', WITHOUT, 'copy.tar.xz', 'no.tar.xz')
refused('one that is not there', WITHOUT, 'nothing.tar.xz', 'no.tar.xz')
check('... and writes nothing', not os.path.exists('no.tar.xz') and not os.path.exists('no.tar.xz.part'))
for what, bad in {
        'two tables': source + source,
        'a table without its end': source[:source.index(row)],
        'a row that is not as the others': source.replace(row, row.replace(b'{ "', b'{ L"'), 1),
        'a code after the free places': source.replace(without.LAST, row + b'\n' + without.LAST),
        'a free place that is not as the others': source.replace(free, free.replace(b'0x', b'0x1', 1), 1),
        'another last row': source.replace(without.LAST, b'\t{ NULL }')}.items():
    try:
        without.emptied(bad)
        check('it stops at ' + what, False)
    except without.Unexpected as e:
        check('... without showing it', not shown(str(e)))
shutil.rmtree('copy')

# ---------------------------------------------------------------------------- the gate
a, b = codes[3]
c, d = codes[10]


def le(*words):
    return b''.join(w.to_bytes(4, 'little') for w in words)


def be(*words):
    return b''.join(w.to_bytes(4, 'big') for w in words)


def tar_of(files):
    out = io.BytesIO()
    with tarfile.open(fileobj=out, mode='w', format=tarfile.PAX_FORMAT) as t:
        for name, data in files.items():
            info = tarfile.TarInfo(name)
            info.size = len(data)
            t.addfile(info, io.BytesIO(data))
    return out.getvalue()


def zip_of(files):
    out = io.BytesIO()
    with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as z:
        for name, data in files.items():
            z.writestr(name, data)
    return out.getvalue()


NOISE = b''.join(hashlib.sha256(b'%d' % i).digest() for i in range(9000))
TEXT = b'one line\nanother\n'
both = {
    'the row of the table': TEXT + b'{ 0x%x, 0x%x }' % (a, b),
    'in capitals': TEXT + b'%08X-%08X' % (a, b),
    'the other way round': TEXT + b'%08x %08x' % (b, a),
    'all together': TEXT + b'%08x%08x' % (a, b),
    'in decimal': TEXT + b'%d, %d' % (c, d),
    'as one number': TEXT + b'%d' % (a << 32 | b),
    'as its bytes': TEXT + b', '.join(b'0x%02x' % v for v in be(c, d)),
    'as its bytes, the least first': TEXT + b' '.join(b'%02X' % v for v in le(a, b)),
    'as the bytes of a string': TEXT + b''.join(b'\\x%02x' % v for v in le(a, b)),
    'in a program': NOISE + le(a, b) + NOISE,
    'in a program, the most first': NOISE + be(c, d) + NOISE,
    'in a program that has it in two instructions': NOISE + b'\xc7\x44\x24\x10' + le(a) + b'\xc7\x44\x24\x14' + le(b) + NOISE,
    'far in a big one': NOISE * 80 + le(a, b),
    'between two parts of what is read': b'\0' * ((16 << 20) - 3) + le(a, b) + b'\0' * 99,
}
half = {
    'half of one': TEXT + b'x = 0x%08x;' % a,
    'half of one in decimal': TEXT + b'%d' % d,
}
row_of = both['the row of the table']
others = {
    'gz': gzip.compress(row_of), 'bz2': bz2.compress(row_of), 'xz': lzma.compress(row_of), 'zip': zip_of({'a/b.c': row_of}),
    'tar': tar_of({'a/b.c': TEXT, 'a/c.c': row_of}), 'tar.xz in a tar': tar_of({'s/a.tar.xz': lzma.compress(tar_of({'a/b.c': row_of}))}),
    'jar in a tar.gz': gzip.compress(tar_of({'lib/a.jar': zip_of({'A.class': NOISE + be(a, b)})})),
    'library': b'!<arch>\n' + b'one.o/'.ljust(48) + b'%-10d`\n' % len(NOISE + le(a, b)) + NOISE + le(a, b),
}
clean = {
    'nothing': b'', 'text': TEXT, 'numbers': NOISE, 'the copy': copy, 'hashes with half of one': TEXT + b'ab%08xcd' % a,
    'a longer number': TEXT + b'1%d0' % c,
}
try:
    from compression import zstd
    others['zst'] = zstd.compress(row_of)
except ImportError:
    print('(this Python has no zstd)')


def gate(*args):
    code, text = run(GATE, ORIGINAL, *args)
    check('it says no code', not shown(text), 'in the answer to ' + str(args)[:200])
    return code, text


def folder(name, files):
    os.makedirs(name)
    for i, data in enumerate(files.values()):
        open(os.path.join(name, 'f%02d' % i), 'wb').write(data)
    return name


def every(option, name, files, line=None):
    """each of them is found, and nothing else is said"""
    code, text = gate(option, folder(name, files))
    for i, what in enumerate(files):
        found = [t for t in text.split('\n') if t.startswith('FOUND %s/f%02d' % (name, i))]
        check('%s: it finds a code %s' % (option, what), code == 1 and found, (code, found))
        if line and files[what].startswith(TEXT):
            check('... and says the line', any(t.endswith(':3') for t in found), found)


every('--ours', 'ours', {**both, **half}, True)
every('--others', 'others', {**both, **others}, True)
code, text = gate('--ours', folder('clean', clean))
check('nothing in what has none', code == 0 and 'codes of the meters: none in ' in text and 'FOUND' not in text, (code, text[-300:]))
code, text = gate('--others', folder('halves', {**half, 'far from each other': le(a) + NOISE + le(b)}))
check('in the work of others half of one is a number', code == 0, (code, text[-300:]))
code, text = gate('--others', ORIGINAL)
check('the original has them', code == 1 and text.count('FOUND /') == 2 and '!Argyll_V3.5.0/spectro/i1d3.c:' in text and
      '!Argyll_V3.5.0/doc/Environment.html:' in text, (code, text[-300:]))
big = tar_of({'sources/argyll/argyll.tar.xz': open(ORIGINAL, 'rb').read(), 'big': bytes(65 << 20), 'other': TEXT})
open('sources.tar', 'wb').write(big)
code, text = gate('--others', 'sources.tar')
check('and in the archive of the sources of a release', code == 1 and 'FOUND sources.tar!sources/argyll/argyll.tar.xz!Argyll' in text, text[-300:])
open('sources.tar', 'wb').write(tar_of({'sources/argyll/argyll.tar.xz': copy, 'big': bytes(65 << 20), 'other': TEXT}))
code, text = gate('--others', 'sources.tar')
check('... not with the copy in its place', code == 0, (code, text[-300:]))
os.makedirs('named/%08x' % a)
open('named/%08x/a' % a, 'wb').write(TEXT)
code, text = gate('--ours', 'named')
check('in the name of a folder', code == 1 and 'FOUND named/(the name of something in it)' in text, code)

# (the voices of espeak-ng are in a folder that is called !v, and what is in an archive is written with that mark)
os.makedirs('voices/!v')
for name, data in {'a': row_of, 'b': TEXT}.items():
    open('voices/!v/' + name, 'wb').write(data)
code, text = gate('--others', 'voices')
check('in a folder with the mark of an archive in its name', code == 1 and 'FOUND voices/!v/a:3' in text and 'NOT LOOKED' not in text, (code, text))

# a file with holes, as tar keeps it: what it has is read, and not the holes (1 GB here; there are of 2 TB)
os.makedirs('holes')
for name, data in {'found': row_of, 'clean': TEXT}.items():
    with open('holes/' + name, 'wb') as f:
        f.write(TEXT)
        f.seek(1 << 29)
        f.write(data)
        f.truncate(1 << 30)
    for how in 'gnu', 'posix':
        subprocess.run(['tar', '--sparse', '--format=' + how, '-C', 'holes', '-cf', '%s-%s.tar' % (name, how), name], check=True)
        check('a tar of a file with holes is small', os.path.getsize('%s-%s.tar' % (name, how)) < 1 << 20)
shutil.rmtree('holes')
for how in 'gnu', 'posix':
    code, text = gate('--others', 'found-%s.tar' % how)
    check('in a file with holes (%s)' % how, code == 1 and 'FOUND found-%s.tar!found:' % how in text, (code, text))
    code, text = gate('--others', 'clean-%s.tar' % how)
    check('... of which the holes are not read', code == 0 and '(0.00 GB)' in text, (code, text))

# what cannot be looked at is said
open('broken.gz', 'wb').write(others['gz'][:-9])
code, text = gate('--others', 'broken.gz')
check('an archive that is broken', code == 2 and 'NOT LOOKED AT broken.gz' in text, (code, text))
code, text = gate('--others', folder('tests', {'one': tar_of({'t/bad.gz': others['gz'][:-9]})}))
check('... in the tests of a source, a note', code == 0 and 'note: it does not open' in text, (code, text))
bad = {}
for name, press in {'gz': gzip.compress, 'bz2': bz2.compress, 'xz': lzma.compress, 'zip': lambda data: zip_of({'a': data}),
                    **({'zst': zstd.compress} if 'zst' in others else {})}.items():
    data = press(NOISE[:9000].hex().encode())
    bad['t/bad.' + name] = data[:24] + bytes(v ^ 0xff for v in data[24:-24]) + data[-24:]
code, text = gate('--others', folder('broken', {'one': tar_of(bad)}))
check('... of every kind', code == 0 and text.count('note: it does not open') == len(bad), (code, text))
code, text = gate('--others', folder('after', {'one': tar_of({**bad, 't/z.c': row_of})}))
check('... and what comes after them is looked at', code == 1 and '!t/z.c:3' in text, (code, text))
for what, args in {'nothing there': ('--others', 'nowhere'), 'an empty folder': ('--others', os.path.join(WORK, 'none')),
                   'no repository': ('--tree', WORK, 'HEAD')}.items():
    os.makedirs('none', exist_ok=True)
    check(what + ' is not a yes', gate(*args)[0] == 2)
code, text = run(GATE, 'copy.tar.xz', '--ours', 'clean')
check('without the original it does not say that there are none', code == 2, (code, text))
check('without what to look at, neither', run(GATE, ORIGINAL)[0] == 1)

# commits: what was there once is there
env = dict(os.environ, GIT_AUTHOR_NAME='a', GIT_AUTHOR_EMAIL='a@a', GIT_COMMITTER_NAME='a', GIT_COMMITTER_EMAIL='a@a',
           GIT_CONFIG_GLOBAL='/dev/null')


def git(*args):
    subprocess.run(['git', '-C', 'repo', *args], check=True, stdout=subprocess.DEVNULL, env=env)


os.makedirs('repo/dir')
git('init', '-q')
for name, message, data in (('zero', 'one', TEXT), ('one', 'two', TEXT * 2), ('two', 'three', row_of), ('three', 'four', TEXT),
                            ('four', 'five %08x' % c, TEXT * 3), ('five', 'six', TEXT * 4)):
    open('repo/dir/file', 'wb').write(data)
    git('add', '.')
    git('commit', '-q', '-m', message)
    git('tag', name)
check('a commit that has them', gate('--tree', 'repo', 'two') [0] == 1)
check('... and its file and line', 'FOUND dir/file:3' in gate('--tree', 'repo', 'two')[1])
check('... one that has them no more', gate('--tree', 'repo', 'three')[0] == 0)
check('the commits before', gate('--commits', 'repo', 'zero..one')[0] == 0)
check('the commits that had them once', 'FOUND dir/file:3' in gate('--commits', 'repo', 'one..three')[1])
code, text = gate('--commits', 'repo', 'three..four')
check('the message of one', code == 1 and 'FOUND commit ' in text, (code, text))
check('a range with nothing in it is not a yes', gate('--commits', 'repo', 'four..four')[0] == 2)
check('several at once', gate('--tree', 'repo', 'three', '--commits', 'repo', 'zero..one', '--ours', 'clean')[0] == 0)

print('%s: %d failed of %d checks' % ('FAILED' if failed else 'PASSED', failed, checks))
sys.exit(bool(failed))
