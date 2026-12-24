#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
"""The source of ArgyllCMS without the codes of the i1Display meters.

The driver of those meters (spectro/i1d3.c) has a table of codes, i1d3_codes, that the meters ask for before they read, and
the page of the manual about its settings (doc/Environment.html) has one of them as an example. LibreELEC Hades publishes
none of them: not in its images, nor in the archives of its sources. This empties the table and puts zeros in the example,
and changes nothing else: every row becomes one of the free places that the table has already, as long as it was, so every
line and every byte after it stay where they were, and the driver takes codes as it did (I1D3_ESCAPE). No code is ever printed, whatever happens.

    without_codes.py <the archive of the recipe> <copy>      writes the archive without them (what is published)
    without_codes.py --tree <folder> <archive> <sha256>      takes them out of the source that was unpacked from that archive,
                                                             which is the one of the recipe (its SHA-256) or the copy

Everything is known beforehand (the archive, both files before and after, the copy), and it stops at whatever is not what it
was: another version of ArgyllCMS has to be read first, and these sums written again.
"""
import hashlib
import os
import re
import sys

ORIGINAL = '34144953b2d33133f95955d2a2c13402a879cc9361925bc478910ed5e72d9598'
COPY = '9561351038f2e8ab1d3ed7987d2e0881fd1c6c3de1936864a8c3b6c7d939abf7'
DRIVER, PAGE = 'spectro/i1d3.c', 'doc/Environment.html'
FILES = {  # before and after
    DRIVER: ('65839017319d335ae4de270fd9c882ca0d504afe4863f5cd72cf08df5d0c1a6a',
             '56223c4018c608f26a2cd6ebfdee41fe450d7cec8a2e3c7623152ad5b753f7e6'),
    PAGE: ('240d71815a056b96babadb6a87d84c9387b8dd979dbde6cdd7a4ec2d264f9539',
           '1e7b1e3a98b2ce8bb07a19be0ee3e85c95a329ca2e0f361f758b0c39822df456'),
}
MOST = 256 << 20  # bytes of the archive once opened

HEAD, END = b'} i1d3_codes[] = {\n', b'\n};\n'
WORD = rb'0x[0-9a-fA-F]{1,8}'
ROW = re.compile(rb'\t\{ (NULL|"[ -~]{1,31}"),[ ]*\{ (' + WORD + rb'), (' + WORD + rb') \}, (i1d3_\w+),[ ]*(i1d3_\w+) \},')
LAST = b'\t{ NULL, { 0.0, 0.0 }, 0, 0 }'


class Unexpected(Exception):
    """What was found is not what was expected. It says what, and never shows it"""


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def table(source):
    """Where the table is in the driver: its first byte, its lines"""
    if source.count(HEAD) != 1:
        raise Unexpected('the driver has not one table i1d3_codes')
    first = source.index(HEAD) + len(HEAD)
    end = source.find(END, first)
    if end < 0:
        raise Unexpected('the table has no end')
    return first, source[first:end].split(b'\n')


def rows(source):
    """(base type, sub type, first word, second word) of each code: for the gate, and for the tests of the meter"""
    out, free = [], set()
    lines = table(source)[1]
    if lines[-1] != LAST:
        raise Unexpected('the table does not end as it did')
    for line in lines[:-1]:
        if re.fullmatch(rb'\t/\* [ -~]* \*/ ?', line):
            continue
        row = ROW.fullmatch(line.rstrip(b' '))
        if not row:
            raise Unexpected('a row of the table is not as the others')
        words = int(row[2], 16), int(row[3], 16)
        if row[1] == b'NULL':
            free.add(words)  # (no code: what says that it is free, the same in all of them)
        elif free or not all(words):
            raise Unexpected('a row of the table is not as the others')
        else:
            out.append((row[4].decode(), row[5].decode()) + words)
    if len(free) != 1:
        raise Unexpected('the free places of the table are not as they were')
    return out


def emptied(source):
    """The driver with every row a free place"""
    rows(source)
    first, lines = table(source)
    free = next(line.rstrip(b' ') for line in lines if line.startswith(b'\t{ NULL, '))
    out = [free.ljust(len(line)) if line.startswith(b'\t{ "') else line for line in lines]
    done = source[:first] + b'\n'.join(out) + source[first + len(b'\n'.join(lines)):]
    if len(done) != len(source) or done.count(b'\n') != source.count(b'\n') or rows(done):
        raise Unexpected('the table is not empty')
    return done


def example(page):
    """The page of the manual with zeros in its example"""
    done, times = re.subn(rb'(>I1D3_ESCAPE=)[0-9a-fA-F]{16}(<br>)', rb'\g<1>' + b'0' * 16 + rb'\2', page)
    if times != 1 or len(done) != len(page):
        raise Unexpected('the page has not one example')
    return done


def without(name, source):
    """One of FILES as it is published; it may be so already"""
    before, after = FILES[name]
    if sha256(source) == after:
        return source
    if sha256(source) != before:
        raise Unexpected(name + ' is not the one that was read')
    done = emptied(source) if name == DRIVER else example(source)
    if sha256(done) != after:
        raise Unexpected(name + ' is not what it has to be without them')
    return done


def member(tar, wanted):
    """Where a file is in the archive, once opened: byte by byte, for everything else to stay as it was"""
    at, found = 0, []
    while at + 512 <= len(tar) and any(tar[at:at + 512]):
        name = tar[at:at + 100].split(b'\0')[0]
        size = int(tar[at + 124:at + 135].split(b'\0')[0], 8)
        if name.count(b'/') >= 2 and name.split(b'/', 1)[1] == wanted.encode() and tar[at + 156:at + 157] in (b'0', b'\0'):
            found.append((at + 512, size))
        at += 512 + (size + 511) // 512 * 512
    if len(found) != 1:
        raise Unexpected('the archive has not one ' + wanted)
    return found[0]


def opened(archive):
    """The archive as it is inside; bytes that go on after it, or more than there should be, are refused"""
    import lzma  # (not for --tree: the Python of a build may be without it)
    try:
        one = lzma.LZMADecompressor(format=lzma.FORMAT_XZ, memlimit=1 << 30)
        tar = one.decompress(archive, MOST)
    except lzma.LZMAError:
        raise Unexpected('the archive is not whole') from None
    if not one.eof or one.unused_data:
        raise Unexpected('the archive is not whole')
    return tar


def make(original, copy):
    import lzma
    with open(original, 'rb') as f:
        archive = f.read()
    if sha256(archive) != ORIGINAL:
        raise Unexpected('that is not the archive of the recipe')
    tar = bytearray(opened(archive))
    for name in FILES:
        at, size = member(tar, name)
        tar[at:at + size] = without(name, bytes(tar[at:at + size]))
    made = lzma.compress(bytes(tar), format=lzma.FORMAT_XZ, check=lzma.CHECK_CRC64, preset=6)
    if sha256(made) != COPY:
        raise Unexpected('the copy does not come out as it has to. What is in it is right (%s once opened); the xz of this '
                         'computer writes it in other bytes' % sha256(bytes(tar)))
    with open(copy + '.part', 'wb') as f:
        f.write(made)
    os.replace(copy + '.part', copy)


def tree(folder, archive, recipe):
    if recipe != ORIGINAL:
        raise Unexpected('the recipe has another version of ArgyllCMS: read it first')
    with open(archive, 'rb') as f:
        if sha256(f.read()) not in (ORIGINAL, COPY):
            raise Unexpected('the archive is neither that of the recipe nor the copy without the codes')
    for name in FILES:
        path = os.path.join(folder, name)
        with open(path, 'rb') as f:
            source = f.read()
        done = without(name, source)
        if done != source:
            with open(path, 'wb') as f:
                f.write(done)


def main(args):
    try:
        if len(args) == 2 and not args[0].startswith('-'):
            make(*args)
        elif len(args) == 4 and args[0] == '--tree':
            tree(*args[1:])
        else:
            sys.exit(__doc__)
    except (Unexpected, OSError) as e:
        sys.exit('without_codes.py: %s' % e)


if __name__ == '__main__':
    main(sys.argv[1:])
