#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
"""autorun_test.py <folder of the package hades-autorun> <system tree of an image> <tree of LibreELEC> [<group or mutation>...]

What of the storage starts by itself (hades-autorun, hades-autorun-sum and their table). hades-autorun-sum is compiled for
this computer, with the checks of the compiler for memory and undefined behavior. The groups:
  table    every line says what it must
  walk     every path of the storage that a file of the image names, or one of the recipes, scripts and patches of Generic
           in the tree, has a line in the table: a program that begins to read a new place cannot go by unseen
  source   every place of the source of Kodi (the one of that build) that runs a program or loads a library, every text of
           its advanced settings, every setting that chooses an add-on and every kind of add-on is known here, with what of
           the table tells of it or why it runs nothing by itself: a new one cannot go by unseen either
  rows     each line, in a storage of its own: what can run is told when it is new and when it changes, once, and the sum
           of the starts notices it; what cannot is never told; "odd" files only with more in them than settings
  addons   an add-on is told when it is new and starts by itself, and when it is turned on; never for being updated,
           nor one that is opened by a person; without a database of Kodi, and with one that cannot be read
  kodi     what Kodi runs from its settings, in each profile: the commands of the advanced settings and the one of
           guisettings.xml, the add-ons that are chosen there, what a key runs; and what is not told of them
  modules  what Python takes before its own modules
  named    the files that the scripts, units, tasks and settings of the storage run or read, and the ones that those name;
           what they only write is not told
  units    a unit, the link that turns it on and its pieces are one thing
  update   a table with a new line: what was there on that day counts as seen
  switch   each one turned off and on again: nothing of it is deleted, and it is byte for byte as it was
  refuse   what nobody allowed: off, not told again until it changes, and an add-on as Kodi itself turns it off
  names    names made to deceive or that are no text at all, a pipe, a link, a folder in the place of a file, a list too long, a damaged one
  hostile  files made to hide something from this, or to make a start wait: a database of Kodi that is a pipe, a link or
           an endless query, one with a higher number; advanced settings and an addon.xml that this and Kodi read in
           another way; what a pattern could take minutes over; a file of 1 TB; a folder that leads out of the storage
Then each mutation (MUTANTS) must fail a check of its group, or not end: each runs in a process of its own, with a limit.
The last line: ALL PASSED, or N FAILED."""
import contextlib
import faulthandler
import glob
import importlib.util
import io
import json
import os
import re
import shutil
import signal
import sqlite3
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ElementTree
from concurrent.futures import ThreadPoolExecutor

PROG, SYS, TREE = map(os.path.abspath, sys.argv[1:4])
ONLY = sys.argv[4:]
FILES = 'hades-autorun', 'hades-autorun.table', 'hades-autorun-sum.c', 'hades-sha256.h'
WHERE = {f: os.path.join(PROG, d, f) for f, d in zip(FILES, ('scripts', 'scripts', 'src', '../hades-verity/src'))}
SUM = FILES[2][:-2]
CHECKED = '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=all'
work = tempfile.mkdtemp(prefix='autorun-test-')
bad = good = 0
quiet = False


class Caught(Exception):
    pass


def check(ok, text):
    global bad, good
    if ok:
        good += not quiet
    elif quiet:
        raise Caught(text)
    else:
        bad += 1
    if not quiet:
        print(('ok   ' if ok else 'FAIL ') + text, flush=True)


# ---- the program, and a storage
class Program:
    def __init__(self, folder):
        self.folder = folder
        spec = importlib.util.spec_from_loader('hades_autorun', loader=None)
        self.mod = importlib.util.module_from_spec(spec)
        self.mod.__file__ = os.path.join(folder, FILES[0])
        exec(compile(open(self.mod.__file__, encoding='utf-8').read(), self.mod.__file__, 'exec'), self.mod.__dict__)
        self.rows = self.mod.table(self.mod.TABLE)

    @classmethod
    def of(cls, folder, flags=(), changed=None):
        """the program of the package in that folder, or one with a text changed: (file, old, new)"""
        for f in FILES:
            text = open(WHERE[f], encoding='utf-8').read()
            if changed and changed[0] == f:
                text = text.replace(*changed[1:])
            with open(os.path.join(folder, f), 'w', encoding='utf-8') as out:
                out.write(text)
        subprocess.run(['gcc', '-O1', '-std=gnu11', '-Wall', '-Wextra', *([] if changed else ['-Werror']), *flags, '-o',
                        os.path.join(folder, SUM), os.path.join(folder, FILES[2])], check=True, capture_output=bool(changed))
        return cls(folder)

    def run(self, store, *args, given=''):
        """(exit status, output): no more than 10 s"""
        out, status = io.StringIO(), 0
        stdin, sys.stdin = sys.stdin, io.StringIO(given)
        signal.alarm(10)
        try:
            with contextlib.redirect_stdout(out):
                self.mod.main(['--root', store.root, *args])
        except (self.mod.Failed, OSError, ValueError) as e:
            status = f'{type(e).__name__}: {e}'
        finally:
            signal.alarm(0)
            sys.stdin = stdin
        return status, out.getvalue()


def late(*a):
    raise Caught('it waits for something that never comes') if quiet else SystemExit('FAIL it waits for something')


signal.signal(signal.SIGALRM, late)


class Store:
    made = 0

    def __init__(self, prog):
        Store.made += 1
        self.prog, self.root, self.dir = prog, os.path.join(work, f's{Store.made}'), os.path.join(work, f'd{Store.made}')
        os.makedirs(self.root)
        self.kept, self.last = None, None

    def at(self, name):
        return os.path.join(self.root, name)

    def put(self, name, data=b'one\n'):
        os.makedirs(os.path.dirname(self.at(name)), exist_ok=True)
        with open(self.at(name), 'wb') as f:
            f.write(data)

    def link(self, name, to):
        os.makedirs(os.path.dirname(self.at(name)), exist_ok=True)
        os.symlink(to, self.at(name))

    def drop(self, name):
        shutil.rmtree(self.at(name)) if os.path.isdir(self.at(name)) and not os.path.islink(self.at(name)) else os.remove(self.at(name))

    def sum(self):
        """hades-autorun-sum, with the list that is kept; "" where there is none"""
        try:
            run = subprocess.run([os.path.join(self.prog.folder, SUM), self.root], input=(self.kept or '').encode(),
                                 capture_output=True, env={}, timeout=20)
        except subprocess.TimeoutExpired:
            late()
        if run.returncode not in (0, 1, 3):
            raise Caught(f'the sum ends with {run.returncode}') if quiet else SystemExit(f'FAIL the sum: {run.returncode}: {run.stderr.decode()[:2000]}')
        return run.stdout.decode().strip()

    def start(self, how=''):
        """what a start tells, as the init does it: [(what happened, key)], or None where the sum says that nothing
        changed; the list is kept, and the next sum looks at what it says"""
        total = self.sum()
        if not how and self.kept is not None and total and total == self.last:
            return None
        shutil.rmtree(self.dir, ignore_errors=True)
        os.mkdir(self.dir)
        with open(os.path.join(self.dir, 'kept'), 'w') as f:
            f.write('' if how in ('first', 'damaged') else self.kept or '')   # (as the init: a list that cannot be read is none)
        how = how or ('first' if self.kept is None else '')
        status, _ = self.prog.run(self, 'check', self.dir, total, *([how] if how else []))
        if status:
            return status
        self.kept = open(os.path.join(self.dir, 'list')).read()
        self.last = self.sum()
        try:
            new = json.load(open(os.path.join(self.dir, 'new')))
        except FileNotFoundError:
            return []
        return [(n['is'], n['key']) for n in new]

    def screen(self):
        return open(os.path.join(self.dir, 'names'), encoding='utf-8').read()

    def refuse(self):
        status, _ = self.prog.run(self, 'refuse', self.dir)
        self.kept = open(os.path.join(self.dir, 'list')).read()
        self.last = self.sum()
        return status

    def listed(self):
        status, out = self.prog.run(self, 'list', given=self.kept or '')
        return {i['key']: i for i in json.loads(out)} if not status else status

    def turn(self, how, key):
        return self.prog.run(self, how, key)[0]

    def files(self):
        """{name: what it holds}, the database of Kodi by its rows"""
        out = {}
        for d, ds, fs in os.walk(self.root):
            for f in fs + [x for x in ds if os.path.islink(os.path.join(d, x))]:
                p = os.path.join(d, f)
                name = os.path.relpath(p, self.root)
                if name.endswith('.db'):
                    with contextlib.closing(sqlite3.connect(p)) as con:
                        out[name] = sorted(con.execute('SELECT addonID, enabled, disabledReason FROM installed'))
                else:
                    out[name] = os.readlink(p) if os.path.islink(p) else open(p, 'rb').read()
        return out

    def kodi(self, profile='.kodi/userdata', **enabled):
        """the database of add-ons, as Kodi has it"""
        name = self.at(profile + '/Database/Addons33.db')
        os.makedirs(os.path.dirname(name), exist_ok=True)
        with contextlib.closing(sqlite3.connect(name)) as con, con:
            con.execute('CREATE TABLE IF NOT EXISTS installed (id INTEGER PRIMARY KEY, addonID TEXT UNIQUE, enabled BOOLEAN, '
                        'installDate TEXT, lastUpdated TEXT, lastUsed TEXT, origin TEXT, disabledReason INTEGER NOT NULL DEFAULT 0)')
            for ident, on in enabled.items():
                con.execute('INSERT OR REPLACE INTO installed (addonID, enabled, installDate, disabledReason) VALUES (?, ?, "2026", ?)',
                            (ident.replace('_', '.'), int(on), 0 if on else 1))

    def addon(self, ident, *points, name=None, more='', version='1.0.0'):
        self.put(f'.kodi/addons/{ident}/addon.xml', (f'<addon id="{ident}" name="{name or ident}" version="{version}">' + ''.join(
            f'<extension point="{p}" library="a.py"/>' for p in points) + more + '</addon>').encode())


def settings(*values, top='<settings version="2">'):
    """guisettings.xml as Kodi writes it: (setting, value), or (setting, value, True) where it is the default"""
    return (top + '\n' + ''.join(f'    <setting id="{v[0]}"{" default=" + chr(34) + "true" + chr(34) if v[2:] else ""}>{v[1]}</setting>\n' if v[1]
                                 else f'    <setting id="{v[0]}" />\n' for v in (('general.x', '1'), *values, ('z.last', 'a &amp; b')))
            + '</settings>\n').encode()


# ---- the image and the tree
REF = re.compile(rb'(?<![A-Za-z0-9_}*.-])/storage(?![A-Za-z0-9_.-])((?:/[A-Za-z0-9_.@+%{}$*-]*)*)')
# (and one that is put together from the name of the home folder, in what is written here: "/storage" + "/.cache/x")
BUILT = re.compile(rb'(?<=["\'`}])((?:/\.(?:cache|config|kodi|local|ssh|update))(?:/[A-Za-z0-9_.@+%{}$*-]+)+)')
# (what of the tree is not in the images of Generic, or is no path of the storage of this system, and why)
NOT_OURS = (
    ('config/', 'the add-ons of the repository'), ('distributions/', 'the build'), ('docs/', 'texts'), ('scripts/', 'the build'),
    ('tools/', 'tests, and tools for another computer'), ('build.', 'a build'), ('sources', 'the build'), ('target', 'the build'),
    ('packages/addons/', 'add-ons of the repository: each says what it reads in its own folder'),
    ('packages/wayland/', 'no compositor in these images'), ('packages/x11/', 'no X11 in these images'),
    ('projects/Generic/devices/', 'other images'), ('packages/tools/rpi-eeprom/', 'Raspberry Pi'),
    ('packages/security/optee_client/', 'ARM'), ('packages/packages.mk.', 'examples of a recipe'),
    ('packages/sysutils/busybox/patches/busybox-9905-', 'its message has an example'),
    ('packages/mediacenter/kodi/brand/README.md', 'the pictures of Kodi in the tree'),
    ('packages/mediacenter/kodi-theme-Hades/tests/', 'the tests of the theme'),
    ('packages/sysutils/busybox/scripts/update-bootloader-edid-extlinux', 'the image has the one of GRUB'),
)
FOREIGN = {'emulated/0/*': 'the storage of Android (texturecache.py)', 'x': 'an example in a message (Kodi)'}


def as_pattern(path):
    path = re.sub(r'\$\{[^}]*\}?|\$[A-Za-z_0-9@*]+|%[a-zA-Z]|\{[^}]*\}?', '*', path)
    return re.sub('/+', '/', re.sub(r'\*+', '*', path).replace('}', '')).strip('/').rstrip('.')


def same(a, b):
    """whether two patterns can name the same path"""
    a, b = a.split('/'), b.split('/')

    def one(x, y):
        return any(re.fullmatch(''.join('.*' if c == '*' else re.escape(c) for c in p), q) for p, q in ((x, y), (y, x)))
    return len(a) == len(b) and all(one(x, y) for x, y in zip(a, b))


def known(path, rows):
    if path in ('', '*') or path in FOREIGN:
        return True
    n = path.count('/') + 1
    for _, _, _, row in rows:
        parts = row.rstrip('/').split('/')
        # (the path of the line, a folder that leads to it, or what is below one that ends in /)
        if len(parts) >= n and same('/'.join(parts[:n]), path) or \
                row.endswith('/') and n > len(parts) and same(row.rstrip('/'), '/'.join(path.split('/')[:len(parts)])):
            return True
    # (a number after it, in the script: iptables_helper)
    return path == '.config/iptables/rules.v'


def references(top, skip=(), built=False):
    """{path: the files that name it}, and how many files there are"""
    found, files = {}, 0
    for d, ds, fs in os.walk(top):
        for f in fs + [x for x in ds if os.path.islink(os.path.join(d, x))]:
            p = os.path.join(d, f)
            name = os.path.relpath(p, top)
            if any(name.startswith(s) for s, _ in skip) or not os.path.islink(p) and not os.path.isfile(p):
                continue
            files += 1
            data = os.readlink(p).encode() if os.path.islink(p) else open(p, 'rb').read()
            for m in REF.finditer(data):
                word, at = m[0], m.start()
                if name.endswith('.pyc') and at > 1 and data[at - 2] in b'zZ\xda\xfa' and data[at - 1] >= 8:
                    # (a text of compiled Python has its length before it, and the next one behind it)
                    word = re.match(rb'[A-Za-z0-9_.@+%{}$*/-]*', data[at:at + data[at - 1]])[0]
                found.setdefault(as_pattern(word[8:].decode()), set()).add(name)
            for m in BUILT.finditer(data) if built else ():
                found.setdefault(as_pattern(m[1].decode()), set()).add(name)
    return found, files


SEEN = {}


def walk(p):
    for what, top, skip, least in (('image', SYS, (), 5000), ('tree', TREE, NOT_OURS, 1000)):
        if what not in SEEN:
            SEEN[what] = references(top, skip, what == 'tree')
        found, files = SEEN[what]
        new = sorted(r for r in found if not known(r, p.rows))
        check(files >= least and len(found) > 100, f'walk: the {what}: {files} files, {len(found)} paths of the storage')
        check(not new, f'walk: the {what}: each path has a line in the table' +
              ''.join(f'\n       /storage/{r} ({", ".join(sorted(found[r])[:2])})' for r in new[:12]))
    if not quiet:
        whole = {os.path.relpath(p_, TREE) for t in ('packages', 'projects') for p_ in glob.glob(os.path.join(TREE, t, '**'), recursive=True)}
        check(all(any(n.startswith(s) for n in whole) for s, _ in NOT_OURS if s.startswith('p')), 'walk: every part of the packages that is left out is there')
        kodi = glob.glob(os.path.join(os.path.dirname(os.path.dirname(SYS)), 'build/kodi-*/xbmc/addons/AddonDatabase.cpp'))
        said = [re.search(r'::GetSchemaVersion\(\) const\s*\{\s*return (\d+);', open(k, encoding='utf-8').read())[1] for k in kodi]
        check(said == [str(p.mod.ADDONS_DB)], f'walk: the database of the add-ons is the one of this Kodi ({said})')


def table(p):
    how = {r[0] for r in p.rows}
    check(how == {'tell', 'odd', 'addon', 'module', 'names', 'some', 'value', 'look', 'list', 'sealed', 'data'}, 'table: what each line says is one of eleven')
    check(all((r[1] == '-') == (r[0] in ('sealed', 'data', 'look')) and r[1] in ('script', 'service', 'rule', 'job', 'setting', 'key', 'addon', '-')
              for r in p.rows), 'table: the settings can name every kind that they show')
    paths = [r[3] for r in p.rows]
    check(len(set(paths)) == len(paths) and not any(x.startswith('/') or '//' in x or '..' in x for x in paths), 'table: each path once, from /storage')
    check(all(not r[3].endswith('/') for r in p.rows if r[0] not in ('sealed', 'data')), 'table: what is told is a file, never all of a folder')
    # (what the program takes from the settings of Kodi, and what the sum looks at in them)
    m = p.mod
    used = {*m.CHOOSE, *(n[0] for _, _, n in m.CHOOSE.values() if n), *m.LIBRARY, m.WAKEUP, m.WAKEUP_ON}
    check(used == {r[3] for r in p.rows if r[0] == 'value'} and all('/' not in r[3] and '*' not in r[3] for r in p.rows if r[0] == 'value'),
          'table: the settings of Kodi that count are the same for the program and for the sum')
    # (every folder that a profile has as the first one has them)
    first = {(r[0], r[1], r[3][len(m.USERDATA) + 1:]) for r in p.rows if r[0] in ('tell', 'some') and re.match(m.USERDATA + '/(?!profiles/)', r[3])}
    others = {(r[0], r[1], r[3][len(m.USERDATA + '/profiles/*/'):]) for r in p.rows if r[3].startswith(m.USERDATA + '/profiles/*/')}
    check(first == others and len(first) > 4, 'table: what counts in the first profile of Kodi counts in each of them')


# Every place of Kodi that runs a program or loads a library by a name: what of the table or of the program tells what it
# runs, or why nobody's file runs there by itself. (The files for other systems are left out: OTHERS)
CALLS = re.compile(r'(?<![A-Za-z0-9_])(?:::|std::)?(system|popen|posix_spawnp?|v?fork|exec[vl][pe]*|dlopen)\s*\(')
OTHERS = re.compile(r'(^|/)(tests?|win10|win32|windows|darwin|android|freebsd|webos|osx|ios|tvos|X11)(/|$)|Win32|Win10|Android|Darwin')
IMAGE, OPENED = 'a program or a library of the image', 'a person asks for it'
RUN_BY_KODI = {
    'cores/ExternalPlayer/ExternalPlayer.cpp': 'playercorefactory.xml',
    'platform/linux/powermanagement/CustomPowerSyscall.cpp': 'POWER_COMMANDS',
    'platform/posix/CPUInfoPosix.cpp': 'COMMANDS', 'platform/posix/GPUInfoPosix.cpp': 'COMMANDS',
    'pvr/PVRManager.cpp': 'WAKEUP',
    'cores/DllLoader/SoLoader.cpp': 'POINTS', 'cores/DllLoader/exports/emu_msvcrt.cpp': 'POINTS', 'cores/DllLoader/exports/wrapper.c': 'POINTS',
    'Util.cpp': 'KEY',   # (System.Exec: a key, a skin or an add-on asks for it)
    'addons/Addon.cpp': IMAGE, 'cores/AudioEngine/Utils/GpuClockHold.h': IMAGE, 'cores/VideoPlayer/DVDCodecs/Video/VDPAU.cpp': IMAGE,
    'cores/VideoPlayer/DVDInputStreams/DiscSoftTelecineScan.cpp': IMAGE, 'filesystem/BlurayJava.cpp': IMAGE,
    'platform/linux/HadesFirmwareBoot.cpp': IMAGE, 'platform/linux/network/NetworkLinux.cpp': IMAGE,
    'platform/linux/storage/UDevProvider.cpp': IMAGE, 'platform/posix/PosixMountProvider.cpp': IMAGE, 'utils/SystemInfo.cpp': IMAGE,
    'windowing/gbm/BootOptions.cpp': IMAGE, 'windowing/gbm/GPUSensors.h': IMAGE, 'windowing/gbm/WinSystemGbmGLESContext.cpp': IMAGE,
    'interfaces/builtins/SystemBuiltins.cpp': 'the words of a help text', 'windowing/gbm/drm/DRMOutputChoice.h': 'the words of a message',
    'addons/kodi-dev-kit/include/kodi/tools/DllHelper.h': 'of the add-ons, not of Kodi',
    'network/hadesweb/WebPc.cpp': IMAGE,
}
# (how many of them a file has, where that is not one: one more in it is a new one too)
CALLS_IN = {'addons/Addon.cpp': 3, 'Util.cpp': 3, 'interfaces/builtins/SystemBuiltins.cpp': 2, 'platform/linux/network/NetworkLinux.cpp': 2,
            'platform/posix/PosixMountProvider.cpp': 5}
# The texts of its advanced settings that are no command: an address, a name, a pattern for names of files, a way to do it
TEXTS = set('add albumformat ca capath catrustfile cddbaddress cert ciphers cleandatetime defaultplayer doscodepage filenameattributepairs '
            'host imagescalingalgorithm itemseparator key name pass port ppffmpegpostprocessing remove seeksteps smbmaxconnections sortmethod sortorder '
            'stereoscopicregex3d stereoscopicregexsbs stereoscopicregextab tvmultipartmatching type user'.split())
# The settings that choose an add-on which does not run by that alone, and the kinds of add-ons that do not, and why
LIBRARY_ONLY = 'runs when the library looks for new things: told by its kind where every start does that'
NOT_CHOSEN = {'subtitles.tv': 'runs when somebody looks for subtitles', 'subtitles.movie': 'runs when somebody looks for subtitles',
              'lookandfeel.soundskin': 'sounds', 'locale.language': 'texts', 'musiclibrary.albumsscraper': LIBRARY_ONLY,
              'musiclibrary.artistsscraper': LIBRARY_ONLY, 'scrapers.moviesdefault': LIBRARY_ONLY, 'scrapers.tvshowsdefault': LIBRARY_ONLY,
              'scrapers.musicvideosdefault': LIBRARY_ONLY}
NO_POINT = {
    '': 'none', 'unknown': 'none', 'xbmc.metadata.scraper.library': 'a part of a scraper', 'xbmc.python.pluginsource': OPENED, 'xbmc.python.script': OPENED,
    'xbmc.python.lyrics': OPENED, 'xbmc.python.library': 'a part of another add-on', 'xbmc.python.module': 'a part of another add-on',
    'xbmc.subtitle.module': 'runs when somebody looks for subtitles', 'kodi.context.item': OPENED, 'kodi.game.controller': 'pictures and names',
    'xbmc.addon.repository': 'an address of add-ons: what they start is told of each', 'kodi.gameclient': OPENED, 'kodi.shader.presets': OPENED,
    'xbmc.addon.video': OPENED, 'xbmc.addon.audio': OPENED, 'xbmc.addon.image': OPENED, 'xbmc.addon.executable': OPENED, 'kodi.addon.game': OPENED,
    'kodi.resource.images': 'pictures', 'kodi.resource.language': 'texts', 'kodi.resource.uisounds': 'sounds', 'kodi.resource.games': 'data',
    'kodi.resource.font': 'letters', 'kodi.resource.skin': 'pictures',
}


def source(p):
    m = p.mod
    here = glob.glob(os.path.join(os.path.dirname(os.path.dirname(SYS)), 'build/kodi-*/xbmc'))
    check(len(here) == 1, f'source: the source of the Kodi of this image ({here})')
    if 'kodi' not in SEEN:
        found, files = {}, 0
        for d, ds, fs in os.walk(here[0]):
            for f in fs:
                name = os.path.relpath(os.path.join(d, f), here[0])
                if name.endswith(('.cpp', '.c', '.h', '.hpp')) and not OTHERS.search(name):
                    files += 1
                    text = open(os.path.join(d, f), encoding='utf-8', errors='replace').read()
                    text = re.sub(r'/\*.*?\*/|//[^\n]*', '', text, flags=re.S)
                    if m_ := CALLS.findall(text):
                        found[name] = m_
        SEEN['kodi'] = found, files
    found, files = SEEN['kodi']
    check(files > 3000 and len(found) > 15, f'source: {files} files, {len(found)} run a program or load a library')
    # (one that this Kodi does not have, or no longer, runs nothing: only a new one is a failure)
    new = {n: c for n, c in found.items() if len(c) > (CALLS_IN.get(n, 1) if n in RUN_BY_KODI else 0)}
    check(not new, f'source: each is known here (new: {new}; not in this one: {sorted(set(RUN_BY_KODI) - set(found))})')
    paths = [r[3] for r in p.rows if r[0] == 'tell']
    check(all('.kodi/userdata/' + why in paths if why.endswith('.xml') else hasattr(m, why)
              for why in RUN_BY_KODI.values() if ' ' not in why), 'source: ... with what of the table or of the program tells of it')
    read = lambda name: open(os.path.join(here[0], name), encoding='utf-8').read()
    texts = set(re.findall(r'GetString\(\s*\w+\s*,\s*"([^"]*)"', read('settings/AdvancedSettings.cpp')))
    commands = {*m.COMMANDS, *m.POWER_COMMANDS}
    check(commands <= texts <= TEXTS | commands, f'source: each text of the advanced settings is a command that is told, or is known here (new: {sorted(texts - TEXTS - commands)}; '
          f'not in this one: {sorted((TEXTS | commands) - texts)})')
    check(f'FirstChildElement("{m.POWER}")' in read('settings/AdvancedSettings.cpp') and f'FirstChildElement("{m.PLACES}")' in read('settings/AdvancedSettings.cpp'),
          'source: ... and so are their parts')
    kodi = {}
    for f in 'settings.xml', 'linux.xml':
        for e in ElementTree.parse(os.path.join(os.path.dirname(here[0]), 'system/settings', f)).iter('setting'):
            kodi.setdefault(e.get('id'), e)
    ours = [e for f in glob.glob(os.path.join(SYS, 'usr/share/kodi/system/settings/appliance.xml')) for e in ElementTree.parse(f).iter('setting')]
    default = {k: (e.findtext('default') or '') for k, e in kodi.items()} | {e.get('id'): e.findtext('default') for e in ours if e.find('default') is not None}
    chosen = {k: e.findtext('constraints/addontype') for k, e in kodi.items() if e.get('type') == 'addon'}
    check(set(chosen) == {*m.CHOOSE, *NOT_CHOSEN}, f'source: each setting that chooses an add-on is told, or is known here ({sorted(set(chosen) ^ {*m.CHOOSE, *NOT_CHOSEN})})')
    check(all((default[k], chosen[k]) == v[:2] for k, v in m.CHOOSE.items()), f'source: ... with what Kodi has there where nothing is chosen, and its kind '
          f'({[(k, default[k], chosen[k]) for k, v in m.CHOOSE.items() if (default[k], chosen[k]) != v[:2]]})')
    needs = {n[0]: n[1] for _, _, n in m.CHOOSE.values() if n} | {k: 'true' for k in m.LIBRARY} | {m.WAKEUP_ON: 'true'}
    check(all(k in kodi and default[k] != v for k, v in needs.items()), f'source: ... and what it needs is not so by default ({ {k: default.get(k) for k in needs} })')
    check(default[m.WAKEUP] == m.WAKEUP_OURS, f'source: the command of the image for the wakeup ({default[m.WAKEUP]})')
    points = {x for pair in re.findall(r'^\s*\{"([^"]*)",\s*"([^"]*)",\s*AddonType::', read('addons/addoninfo/AddonInfo.cpp'), re.M) for x in pair}
    told = {x for x in points if m.POINTS.fullmatch(x)} | {m.INPUT} | {v[1] for v in m.CHOOSE.values()} | {x for v in m.LIBRARY.values() for x in v}
    check(len(points) > 35 and points == told | set(NO_POINT) and not told & set(NO_POINT),
          f'source: each kind of add-on is told, or is known here (new: {sorted(points - told - set(NO_POINT))}, no longer: {sorted((told | set(NO_POINT)) - points)})')


def example(pattern, n=1):
    pattern += {'.kodi/userdata': '.xml', '.local/lib/pyt': '.py'}.get(pattern[:14], '') if pattern.endswith('*') else ''
    return pattern.replace('python*', 'python3.14').replace('profiles/*', 'profiles/Ann').replace('/*/*', f'/x{n}.wants/y').replace('*', f'x{n}')


ODD = {'.cache/timezone': (b'TIMEZONE=Europe/Madrid\n', b'TIMEZONE=$(reboot)\n'),
       '.cache/regdomain.conf': (b'REGDOMAIN=ES\n', b'REGDOMAIN=ES; reboot\n')}
ADVANCED = b'<advancedsettings><loglevel>1</loglevel>%s</advancedsettings>\n'
TELLS = {'.kodi/userdata/advancedsettings.xml': (ADVANCED % b'<gputempcommand>/storage/t.sh</gputempcommand>',
                                                 ADVANCED % b'<gputempcommand>/storage/u.sh</gputempcommand>'),
         '.cache/shadow': (b'root:one:1:::::::\n', b'root:two:1:::::::\n')}
KEYMAP = b'<keymap><global><keyboard><f1>%s</f1><f2>Stop</f2></keyboard></global></keymap>\n'


def tells(pattern):
    """what a file of that line holds, and what it holds once it changes"""
    if '/keymaps/' in pattern:
        return KEYMAP % b'RunScript(script.a)', KEYMAP % b'RunScript(script.b)'
    return TELLS.get(pattern.replace('profiles/*/', ''), (b'one\n', b'two\n'))


def rows(p):
    for how, kind, since, pattern in p.rows:
        if how in ('addon', 'names', 'value'):
            continue
        s = Store(p)
        s.put('.config/autostart.sh', b'echo as always\n')
        name = example(pattern) if not pattern.endswith('/') else example(pattern) + 'x'
        if name == '.config/autostart.sh':
            s.drop(name)
        s.start()
        one, two = tells(pattern)
        if how == 'odd':
            plain, one = ODD.get(pattern, (b'# as the settings write it\nNAME="yes"\nexport OTHER=1\n', b'NAME=$(id)\n'))
            two = b'NAME=yes\nLD_PRELOAD=/storage/a.so\n'
            s.put(name, plain)
            check(s.start() == [], f'rows: {pattern}: as the system writes it: noticed, and not told')
        if how == 'some':
            one, two = settings(('lookandfeel.skin', 'skin.estuary', True)), settings(('videoscreen.x', '7'), ('lookandfeel.skin', 'skin.estuary', True))
            s.put(name, one)
            check(s.start() == [], f'rows: {pattern}: new: noticed, and not told, as nothing in it runs')
            s.put(name, two)
            check(s.start() is None, f'rows: {pattern}: other settings of it change, as at almost every use: the start does not look')
            continue
        s.put(name, one)
        got = s.start()
        if how == 'look':
            check(got == [] and name not in s.listed(), f'rows: {pattern}: noticed, as it says where others are; not told ({got})')
            continue
        if how in ('tell', 'odd', 'module'):
            check(got == [('new', name)], f'rows: {pattern}: new: told ({got})')
            check(s.start() is None, f'rows: {pattern}: ... once, and the next start does not even look')
            got = s.start('again')
            check(got == [('new', name)], f'rows: {pattern}: ... and again where nobody could read it ({got})')
            check(s_look(s) == [] and s.start('again') == [], f'rows: {pattern}: ... not once somebody could')
            s.put(name, two)
            got = s.start()
            check(got == [('changed', name)], f'rows: {pattern}: it changes: told ({got})')
            s.drop(name)
            check(s.start() == [], f'rows: {pattern}: gone: not told')
        else:
            check(got is None, f'rows: {pattern}: nothing runs from it: the start does not look ({got})')
            check(s.start('first') == [] and (name in s.listed()) == (how == 'list'), f'rows: {pattern}: {"shown in the settings" if how == "list" else "not shown"}')
    s = Store(p)
    s.start()
    s.put('.kodi/userdata/advancedsettings.xml', ADVANCED % b'')
    s.put('.config/system.d/README', b'read me')
    s.put('.config/sleep.d/power.sample', b'a sample')
    s.put('.config/modprobe.d/hades-drivers-off.conf', b'# from the settings\nblacklist nouveau\n')
    check(s.start() == [], 'rows: advanced settings without a command, a README, a sample, the drivers left out in the settings: not told')
    s.put('.config/modprobe.d/hades-drivers-off.conf', b'blacklist nouveau\ninstall usbhid /storage/x\n')
    check(s.start() == [('new', '.config/modprobe.d/hades-drivers-off.conf')], 'rows: ... that file with a command in it: told')
    s = Store(p)
    s.start()
    outside = os.path.join(work, f'outside{Store.made}')
    os.mkdir(outside)
    s.link('.config/system.d', outside)
    check(s.start() == [('new', '.config/system.d')], 'rows: a folder of the table that is a link to somewhere else: told')
    for folder in '.kodi/addons', '.kodi/userdata/profiles/Ann', '.local/lib/python3.14', '.local/lib/python3.14/site-packages':
        s = Store(p)
        s.start()
        s.link(folder, outside)
        check(s.start() == [('new', folder)] and s.listed()[folder]['switch'] is False, f'rows: ... {folder} too')


def addons(p):
    s = Store(p)
    s.kodi(service_old=True, plugin_video_x=True, service_off=False)
    s.addon('service.old', 'xbmc.service')
    s.addon('service.off', 'xbmc.service')
    s.addon('plugin.video.x', 'xbmc.python.pluginsource')
    check(s.start() == [], 'addons: the ones that there are count as seen')
    s.addon('service.old', 'xbmc.service', version='2.0.0', more='<!-- all new -->')
    s.put('.kodi/addons/service.old/service.py', b'print()\n')
    check(s.start() in ([], None), 'addons: one that started by itself, updated: not told')
    s.addon('plugin.video.y', 'xbmc.python.pluginsource', 'xbmc.python.script')
    s.kodi(plugin_video_y=True)
    check(s.start() in ([], None), 'addons: a new one that a person opens: not told')
    for point in 'xbmc.service', 'kodi.pvrclient', 'xbmc.pvrclient', 'kodi.peripheral':
        ident = 'x.' + point.replace('.', '')
        s.addon(ident, point, name='The Lamp')
        s.kodi(**{ident.replace('.', '_'): True})
        got = s.start()
        check(got == [('new', 'addon:' + ident)] and s.screen() == f'The Lamp ({ident})\n', f'addons: a new one of {point}: told by its name ({got})')
    s.addon('plugin.video.x', 'xbmc.python.pluginsource', 'xbmc.service', version='2')
    check(s.start() == [('new', 'addon:plugin.video.x')], 'addons: one that starts by itself since an update: told')
    s.addon('service.quiet', 'xbmc.service')
    s.kodi(service_quiet=False)
    check(s.start() == [], 'addons: a new one that Kodi has turned off: not told')
    s.kodi(service_quiet=True, service_off=True)
    check(sorted(s_look(s)) == [('new', 'addon:service.off'), ('new', 'addon:service.quiet')],
          'addons: ... both, once they are turned on in Kodi')
    for part, file in ('profile.d', 'a.profile'), ('sleep.d', 'a.power'), ('lib', 'a.so.1'):
        ident = 'tool.' + part.replace('.', '')
        s.addon(ident, 'xbmc.python.library')
        s.start()
        s.put(f'.kodi/addons/{ident}/{part}/{file}')
        check(s.start() == [('new', 'addon:' + ident)], f'addons: one with {part}/{file}, which runs without Kodi: told')
    s.addon('service.unit', 'xbmc.python.script')
    s.put('.kodi/addons/service.unit/system.d/unit.service')
    s.kodi(service_unit=True)
    s.start()
    s.link('.config/system.d/unit.service', '/storage/.kodi/addons/service.unit/system.d/unit.service')
    got = s.start()
    check(got == [('new', 'addon:service.unit')], f'addons: one whose unit is turned on: told as the add-on ({got})')
    s = Store(p)
    s.start()
    s.addon('service.new', 'xbmc.service')
    check(s.start() == [], 'addons: before the first start of Kodi, which finds them turned off: not told')
    s.kodi(service_new=True)
    check(s_look(s) == [('new', 'addon:service.new')], 'addons: ... and once it has it on: told')
    s.put('.kodi/userdata/Database/Addons33.db', b'not a database, by any means' * 200)
    s.addon('service.newer', 'xbmc.service')
    check(s.start() == [('new', 'addon:service.newer')], 'addons: the database cannot be read: told, as it may run')
    s.put('.kodi/addons/service.odd/addon.xml', b'<addon id="service.odd" name="x"><extension point="xbmc.service">')
    check(s.start() == [('new', 'addon:service.odd')], 'addons: an addon.xml that is not whole: told by what it says')


def kodi(p):
    adv, gui, db = '.kodi/userdata/advancedsettings.xml', '.kodi/userdata/guisettings.xml', '.kodi/userdata/Database/Addons33.db'
    # the commands of the advanced settings
    for tag in p.mod.POWER_COMMANDS:
        word = b'<%s>/storage/x</%s>' % (tag.encode(), tag.encode())
        s = Store(p)
        s.start()
        s.put(adv, ADVANCED % word)
        check(s.start() == [], f'kodi: <{tag}> out of <powermanagement>, where nothing reads it: not told')
        data = ADVANCED % (word + b'<powermanagement>\n<a>1</a>' + word + b'</powermanagement>')
        s.put(adv, data)
        check(s.start() == [('new', adv)], f'kodi: ... and in it: told')
        check(s.refuse() == 0 and s.files().get(adv) == data.replace(word, b'<!--hades-off ' + word + b' hades-off-->').replace(
            b'<!--hades-off ' + word + b' hades-off-->', word, 1), 'kodi: ... and without a yes only that is off')
        check(s.turn('on', adv) == 0 and s.files().get(adv) == data, 'kodi: ... on again, byte for byte')
    for places, told in ((b'special://home/addons/', True), (b'/', True), (b'/storage/.kodi/addons/x', True), (b's', True), (b'smb://nas/films/', False), (b'/storage/videos/', False)):
        s = Store(p)
        s.start()
        data = ADVANCED % (b'<pathsubstitution><substitute><from>%s</from><to>/storage/videos/</to></substitute></pathsubstitution>' % places)
        s.put(adv, data)
        got = s.start()
        check(got == ([('new', adv)] if told else []), f'kodi: another place for {places.decode()}: {"told" if told else "not told"} ({got})')
        check(not told or s.refuse() == 0 and b'<!--hades-off <pathsub' in (s.files().get(adv) or b'') and s.turn('on', adv) == 0 and s.files().get(adv) == data, 'kodi: ... off and on')
    # what is chosen in its settings
    for folder in '.kodi/userdata', '.kodi/userdata/profiles/Ann', 'elsewhere/ann':
        gui_ = folder + '/guisettings.xml'
        for name, (default, point, needs) in p.mod.CHOOSE.items():
            s = Store(p)
            s.put('.kodi/userdata/profiles.xml', b'<profiles><profile><name>Ann</name><directory pathversion="1">../../elsewhere/ann/</directory></profile>'
                                                 b'</profiles>') if folder[0] == 'e' else None
            s.kodi(folder, x_y=True)
            s.addon('x.y', point, name='The Lamp')
            s.put('.kodi/addons/x.y/addon.xml', s.files()['.kodi/addons/x.y/addon.xml'].replace(b' library=', b' type="wsgi" library='))
            both = [(name, 'x.y')] + ([needs] if needs else [])
            s.put(gui_, settings((name, default, True), *both[1:]))
            check(s.start('first') == [] and 'addon:x.y' not in s.listed(), f'kodi: {folder}: {name}: another one is chosen: not in the list')
            s.put(gui_, settings(('a.b', '3'), (name, default, True), *both[1:]))
            check(s.start() == (None if folder[0] == '.' else []), 'kodi: ... another setting changes: the start does not look')
            s.put(gui_, settings(*both))
            got = s.start()
            check(got == [('new', 'addon:x.y')] and s.screen() == 'The Lamp (x.y)\n', f'kodi: ... it is chosen: told ({got})')
            if needs:
                s.put(gui_, settings(both[0], (needs[0], '0' if needs[1] != 'true' else 'false')))
                s.start()
                check('addon:x.y' not in s.listed(), 'kodi: ... not where nothing uses it')
                s.put(gui_, settings(*both))
                check(s.start('again') == [], 'kodi: ... and once was enough')
            check(s.refuse() == 0, 'kodi: ... off without a yes') if s.start('damaged') == [('new', 'addon:x.y')] else check(False, 'kodi: ... told with a list that is damaged')
            check(s.files()[folder + '/Database/Addons33.db'] == [('x.y', 0, 1)] and s.files().get(gui_) == settings(*both), 'kodi: ... in Kodi, in the database of that profile')
    # (how Kodi wrote them long ago, and how somebody could write them)
    addon = '.kodi/addons/weather.x/addon.xml'
    for how, data in (('as Kodi wrote it long ago', b'<settings><weather><addon>weather.x</addon></weather></settings>'),
                      ('with a letter as a number', settings(('weather.addon', 'weather&#46;x'))),
                      ('in CDATA', settings(('weather.addon', '<![CDATA[weather.x]]>'))),
                      ('with its name as a number', settings(('weather.addon', 'weather.x')).replace(b'"weather.addon"', b'"weather&#46;addon"')),
                      ('with a comment before it', settings(('weather.addon', 'weather.x')).replace(b'>weather.x', b'><!-- a -->weather.x')),
                      ('with another quote', settings(('weather.addon', 'weather.x')).replace(b'"weather.addon"', b"'weather.addon'")),
                      ('with another attribute', settings(('weather.addon', 'weather.x')).replace(b'id="weather.addon"', b'a="b" id="weather.addon"')),
                      ('after what says that nothing is', settings(('weather.addon', 'weather.x')).replace(b'    <', b'  <!-- <setting id="weather.addon"></setting> -->  <', 1)),
                      ('in a file that is not whole', settings(('weather.addon', 'weather.x'))[:-20])):
        s = Store(p)
        s.kodi(weather_x=True)
        s.addon('weather.x', 'xbmc.python.weather')
        s.put(gui, settings(('a.b', '')))
        s.start()
        s.put(gui, data)
        got = s.start()
        check(got == [('new', 'addon:weather.x')], f'kodi: an add-on chosen {how}: told ({got})')
    s = Store(p)
    s.kodi(weather_x=True)
    s.addon('weather.x', 'xbmc.python.weather')
    s.addon('weather.z', 'xbmc.python.weather')
    s.put(gui, settings(('weather.addon', ''), ('weather.addon', 'weather.x')))
    check(s.start('first') == [] and not s.listed(), 'kodi: two of a setting: the first one counts, as in Kodi')
    s.put(gui, settings(('lookandfeel.skin', 'weather.x')))
    check(s.start() == [] and not s.listed(), 'kodi: an add-on of another kind is chosen, which Kodi does not take: not told')
    s.put('elsewhere/g.xml', settings(('weather.addon', 'weather.x')))
    s.drop(gui)
    s.link(gui, '../../elsewhere/g.xml')
    got = s.start()
    check(got == [('new', gui), ('new', 'addon:weather.x')], f'kodi: the settings are a link: told, and what they choose there ({got})')
    s.kodi(weather_z=True)
    s.put('elsewhere/g.xml', settings(('weather.addon', 'weather.z'), ('x.y', '4')))
    got = s.start()
    check(got == [('new', 'addon:weather.z')], f'kodi: ... which counts when it changes ({got})')
    s.put('elsewhere/g.xml', settings(('weather.addon', 'weather.z'), ('x.y', '5')))
    check(s.start() is None, 'kodi: ... and nothing else of them')
    s.drop(gui)
    s.link(gui, '/nowhere/g.xml')
    got = s.start()
    check(got == [('changed', gui)] and {k for k, i in s.listed().items() if i['on']} == {gui, 'addon:weather.x', 'addon:weather.z'},
          f'kodi: ... a link to somewhere else: all that they could choose counts ({got})')
    # the folder of a profile, from the one of the first on, as Kodi takes it
    for said, folder in (('special://masterprofile/', None), ('', None), ('profiles/Bob/', '.kodi/userdata/profiles/Bob'), ('/b', '.kodi/userdata/b'),
                         ('special://masterprofile/b/', '.kodi/userdata/special:/masterprofile/b'), ('../../..b', '..b'), ('../../../b', None)):
        s = Store(p)
        s.put('.kodi/userdata/profiles.xml', f'<profiles><profile><directory pathversion="1">{said}</directory></profile></profiles>'.encode())
        got = p.mod.Storage(s.root).profiles
        check(got == ['.kodi/userdata'] + [folder] * bool(folder), f'kodi: a profile in {said!r}: {folder or "the first one"} ({got})')
    # the skin that Kodi shows
    s = Store(p)
    s.kodi(skin_x=True)
    s.addon('skin.x', 'xbmc.gui.skin')
    s.put(gui, settings(('lookandfeel.skin', 'skin.x')))
    s.start()
    it = {i['key']: i for i in p.mod.listed(p.mod.Storage(s.root), {}, True)}['addon:skin.x']
    check(s.listed()['addon:skin.x']['switch'] and it['switch'] is False and it['on'], 'kodi: the skin that Kodi shows is not turned off here, as Kodi does not; in a clean start it is')
    # the library, what takes any file, a page
    for name, points in p.mod.LIBRARY.items():
        for point in points:
            s = Store(p)
            s.kodi(x_y=True)
            s.addon('x.y', point)
            s.put(gui, settings((name, 'false', True)))
            check(s.start('first') == [] and not s.listed(), f'kodi: {point}: runs when somebody asks for it: not in the list')
            s.put(gui, settings((name, 'true')))
            check(s.start() == [('new', 'addon:x.y')], f'kodi: ... at every start: told ({name})')
    for more, told in ('', False), (' protocols="smb"', True), (' extension=".x"', True):
        s = Store(p)
        s.kodi(input_x=True)
        s.start()
        s.put('.kodi/addons/input.x/addon.xml', service('input.x', b'<extension point="kodi.inputstream" library="a.so"%s/>' % more.encode()))
        check(s.start() == ([('new', 'addon:input.x')] if told else []), f'kodi: an input that says that it takes{more or " nothing"}: {"told" if told else "not told"}')
    s = Store(p)
    s.kodi(web_x=True)
    s.addon('web.x', 'xbmc.webinterface')
    s.put(gui, settings(('services.webskin', 'web.x'), ('services.webserver', 'true')))
    check(s.start('first') == [] and not s.listed(), 'kodi: pages for another computer, which runs them: not in the list')
    # the command for the computer that turns off
    for folder in '.kodi/userdata', '.kodi/userdata/profiles/Ann':
        gui_ = folder + '/guisettings.xml'
        s = Store(p)
        on, off, ours = (p.mod.WAKEUP_ON, 'true'), (p.mod.WAKEUP_ON, 'false', True), (p.mod.WAKEUP, p.mod.WAKEUP_OURS, True)
        s.put(gui_, settings(on, ours))
        check(s.start('first') == [] and not s.listed(), f'kodi: {folder}: the wakeup of the image: not in the list')
        s.put(gui_, settings(off, (p.mod.WAKEUP, '/storage/w.sh')))
        check(s.start() == [] and s.listed().get(gui_, {}).get('on') is False, 'kodi: ... another command, which is off: not told')
        s.put(gui_, settings(on, (p.mod.WAKEUP, '/storage/w.sh')))
        check(s.start() == [('new', gui_)], 'kodi: ... and on: told')
        s.put(gui_, settings(on, (p.mod.WAKEUP, '/storage/v.sh')))
        check(s.start() == [('changed', gui_)], 'kodi: ... and when it is another one')
        check(s.refuse() == 0 and p.mod.document(s.files().get(gui_) or b'') is not None and p.mod.Storage(s.root).wakeup(folder) == (False, '/storage/v.sh') and
              b'a &amp; b' in (s.files().get(gui_) or b'') and set(s.files()) == {gui_}, 'kodi: ... off without a yes, and the rest of the settings as they were')
        check(s.start() is None and s.turn('on', gui_) == 0 and s.start() == [('new', gui_)], 'kodi: ... on again: asked about')
        s.put(gui_, b'<settings><pvrpowermanagement><enabled>true</enabled><setwakeupcmd>/storage/z</setwakeupcmd></pvrpowermanagement></settings>')
        check(s.start() == [('changed', gui_)] and s.refuse() == 0 and p.mod.Storage(s.root).wakeup(folder) == (False, '/storage/z'), 'kodi: ... as Kodi wrote it long ago too')
        s.put(gui_, settings(on, (p.mod.WAKEUP, '/storage/v.sh'))[:-20])
        got = s.start()
        check(got == [('new', gui_)] and s.refuse() == 0 and s.files().get(gui_) == settings((on[0], 'false'), (p.mod.WAKEUP, '/storage/v.sh'))[:-20],
              f'kodi: ... and in a file that is not whole: that word, and nothing else of it ({got})')
        check(s.turn('on', gui_) == 0 and s.files().get(gui_) == settings(on, (p.mod.WAKEUP, '/storage/v.sh'))[:-20], 'kodi: ... on again')
    # the last good copy of the settings, which Kodi takes where they are not whole
    default = settings(('lookandfeel.skin', 'skin.estuary', True), (p.mod.WAKEUP_ON, 'false', True), (p.mod.WAKEUP, p.mod.WAKEUP_OURS, True))
    for folder in '.kodi/userdata', '.kodi/userdata/profiles/Ann', 'elsewhere/ann':
        gui_ = folder + '/guisettings.xml'
        good_ = gui_ + p.mod.GOOD

        def store(data):
            s = Store(p)
            if folder[0] == 'e':
                s.put('.kodi/userdata/profiles.xml', b'<profiles><profile><name>Ann</name><directory>../../elsewhere/ann/</directory></profile></profiles>')
            s.kodi(folder, weather_x=True, weather_z=True)
            s.addon('weather.x', 'xbmc.python.weather')
            s.addon('weather.z', 'xbmc.python.weather')
            s.put(gui_, default)
            s.put(good_, data)
            s.start('first')
            return s
        bad_one = settings(('weather.addon', 'weather.x'), (p.mod.WAKEUP_ON, 'true'), (p.mod.WAKEUP, '/storage/w.sh'))
        for how, data in (('without its last letters', default.rstrip()[:-11]), ('cut in the middle of a word', default[:-40]), ('with zeros', default[:60] + bytes(40) + default[100:]),
                          ('with zeros from the middle of a value', default.replace(b'estuary</setting>\n    <s', bytes(25))), ('cut in the middle of a value', default[:default.index(b'.estuary')]),
                          ('of zeros', bytes(len(default))), ('empty', b''),
                          ('with something after its end', default + b'<settings version="2">')):
            s = store(bad_one)
            check(not s.listed(), f'kodi: {folder}: a copy of the settings with a command, and the settings are whole: nobody takes it')
            s.put(gui_, data)
            got = s.start()
            check(set(got or ()) == {('new', gui_), ('new', 'addon:weather.x')}, f'kodi: ... and once they are {how}: told ({got})')
            check(s.refuse() == 0 and p.mod.Storage(s.root).wakeup(folder) == (False, '/storage/w.sh') and p.mod.settings_of(s.files().get(good_) or b'')['general.x'] == ['1'],
                  'kodi: ... off without a yes, with the rest of both')
            s = store(default)
            s.put(gui_, data)
            got = s.start()
            check(got == [] and not s.listed(), f'kodi: ... the same with a copy that has nothing of its own: nothing to tell ({got})')
            s.put(good_, bad_one)
            got = s.start()
            check(set(got or ()) == {('new', gui_), ('new', 'addon:weather.x')}, f'kodi: ... which counts when it changes ({got})')
        s = store(default)
        s.put(good_, settings(('lookandfeel.skin', 'skin.estuary', True), ('weather.addon', 'weather.z')))
        check(s.start() == (None if folder[0] == '.' else []), 'kodi: the copy changes, and the settings are whole: the start does not look')
        s.put(gui_, settings(('weather.addon', 'weather.x'))[:-20])
        got = s.start()
        check(set(got or ()) == {('new', 'addon:weather.x'), ('new', 'addon:weather.z')}, f'kodi: settings that are cut: what they have whole counts, and the copy too ({got})')
        # (where more could be read than what this sees: the whole file away, and the copy in its place)
        for data in default[:-40] + b'<a>', default.replace(b'settings', b'things'):
            s = store(bad_one)
            s.put(gui_, data)
            got = s.start()
            check(set(got or ()) == {('new', gui_), ('new', 'addon:weather.x'), ('new', 'addon:weather.z')}, f'kodi: settings that only Kodi could read: all that they could choose ({got})')
            check(s.refuse() == 0 and gui_ + '.off' in s.files() and good_ not in s.files() and p.mod.settings_of(s.files().get(gui_) or b'')['general.x'] == ['1'] and
                  p.mod.Storage(s.root).wakeup(folder) == (False, '/storage/w.sh'), 'kodi: ... off without a yes: the last good copy in their place')
    s = store(default)
    s.put(gui_, settings(('lookandfeel.skin', 'skin.estuary', True), (p.mod.WAKEUP_ON, 'true'), (p.mod.WAKEUP, '/storage/w<setting id="a">b</setting>'))[:-20])
    got = s.start()
    check(('new', gui_) in (got or []), f'kodi: a command with a setting inside it, in settings that are cut: told ({got})')
    for how, said in ('a letter of its name as a number', b'pvrpowermanagement&#46;setwakeupc&#x6d;d'), ('a space', b' pvrpowermanagement.setwakeupcmd '):
        s = store(default)
        s.drop(good_)  # (which has that name too)
        s.put(gui_, b'<settings version="2"><setting id="pvrpowermanagement.enabled">true</setting><setting id="%s">/storage/w</setting></settings> & ' % said)
        got = s.start()
        check(('new', gui_) in (got or []), f'kodi: a command with {how}, in settings that are less strict than XML: told ({got})')
    # and the one of its list of profiles
    there = b'<profiles>\n    <profile>\n        <name>Ann</name>\n        <directory pathversion="1">../../elsewhere/ann/</directory>\n    </profile>\n</profiles>\n'
    for how, name, data in (('the last good copy of the list', '.kodi/userdata/profiles.xml' + p.mod.GOOD, there),
                            ('a list that is cut', '.kodi/userdata/profiles.xml', there[:-12]),
                            ('a list that is cut, in CDATA', '.kodi/userdata/profiles.xml', there[:-12].replace(b'../../', b'<![CDATA[../..]]>/')),
                            ('a list that is cut, with a comment', '.kodi/userdata/profiles.xml', there[:-12].replace(b'ann/<', b'ann/<!-- a -->b<')),
                            ('a list that is cut, with a letter as a number', '.kodi/userdata/profiles.xml', there[:-12].replace(b'../../', b'..&#47;../')),
                            ('a list that is cut, with more in its tag', '.kodi/userdata/profiles.xml', there[:-12].replace(b'pathversion="1"', b'a=">"')),
                            ('a list with a type of its own', '.kodi/userdata/profiles.xml', b'<!DOCTYPE a [<!-- > ' + there + b' -->]><profiles/>'),
                            ('a list of another name', '.kodi/userdata/profiles.xml', there.replace(b'profiles>', b'Profiles>'))):
        s = Store(p)
        s.put('elsewhere/ann/guisettings.xml', settings((p.mod.WAKEUP_ON, 'true'), (p.mod.WAKEUP, '/storage/w.sh')))
        s.start()
        s.put(name, data)
        got = s.start()
        check(got == [('new', 'elsewhere/ann/guisettings.xml')], f'kodi: a profile of {how}: looked at ({got})')
    # an add-on that is on in one profile only, and one turned off while another profile is open
    s = Store(p)
    s.kodi(service_x=False)
    s.kodi('.kodi/userdata/profiles/Ann', service_x=True)
    s.start()
    s.addon('service.x', 'xbmc.service')
    check(s.start() == [('new', 'addon:service.x')], 'kodi: an add-on that is on in another profile: told')
    ann = '.kodi/userdata/profiles/Ann/Database/Addons33.db'
    check(p.run(s, 'off', 'addon:service.x', s.at('.kodi/userdata/Database'))[0] == 0 and s.files()[ann] == [('service.x', 0, 1)] and
          s.files()[db] == [('service.x', 0, 1)], 'kodi: ... turned off there while Kodi has the first one open')
    s.kodi('.kodi/userdata/profiles/Ann', service_x=True)
    s.kodi(service_x=True)
    check(p.run(s, 'off', 'addon:service.x', s.at('.kodi/userdata/Database'))[0] == 0 and s.files()[db] == [('service.x', 1, 0)], 'kodi: ... whose database is left to it')
    # the keys
    for words, told in (('Stop', False), ('RunScript(script.x)', True), ('runaddon(x)', True), ('RunPlugin(plugin://x)', True), ('System.Exec(reboot)', True),
                        ('ActivateWindow(Videos,plugin://x,return)', True), ('ActivateWindow(Home)', False), ('PlayMedia(plugin&#58;//x)', True)):
        for name in '.kodi/userdata/keymaps/a.xml', '.kodi/userdata/keymaps/dev/A.XML', '.kodi/userdata/profiles/Ann/keymaps/a.xml':
            s = Store(p)
            s.start()
            s.put(name, KEYMAP % words.encode())
            got = s.start()
            check(got == ([('new', name)] if told else []), f'kodi: a key that does {words} ({name[-20:]}): {"told" if told else "not told"} ({got})')
    s.put('.kodi/userdata/keymaps/a.txt', KEYMAP % b'RunScript(x)')
    s.put('.kodi/userdata/keymaps/b.xml', b'<keymap><!-- <f1>RunScript(x)</f1> --></keymap>')
    check(s.start() == [], 'kodi: a file that Kodi does not take for a keymap, and a key in a comment: not told')


def modules(p):
    here = '.local/lib/python3.14/site-packages/'
    s = Store(p)
    s.put(here + 'seen/__init__.py')
    s.start()
    for name, key in ('dbus.py', None), ('a.pth', None), ('usercustomize.py', None), ('b.cpython-314-x86_64-linux-gnu.so', None), ('c.pyc', None), ('xbmc/__init__.py', 'xbmc'), ('empty/x.txt', 'empty'):
        s.put(here + name)
        got = s.start()
        check(got == [('new', here + (key or name))], f'modules: {name}: told ({got})')
    s.link(here + 'linked', '/storage/lib')
    check(s.start() == [('new', here + 'linked')], 'modules: a link: told')
    s.put(here + 'seen/other.py')
    check(s.start() is None, 'modules: what changes in a module that was seen: the start does not look')
    s.put(here + 'dbus.py', b'other\n')
    check(s.start() == [('changed', here + 'dbus.py')], 'modules: a file that changes: told')
    for name in 'x-1.0.dist-info/METADATA', 'x.egg-info/PKG-INFO', '__pycache__/a.pyc', 'README.txt', 'LICENSE':
        s.put(here + name)
        check(s.start() == [], f'modules: {name}, which nothing takes for a module: not told')
    s = Store(p)
    s.start()
    s.put(here + 'dbus/__init__.py')
    s.start()
    check(s.refuse() == 0 and list(s.files()) == [here + 'dbus.off/__init__.py'] and s.turn('on', here + 'dbus.off') == 0 and list(s.files()) == [here + 'dbus/__init__.py'],
          'modules: a folder: off without a yes, and on again')


def named(p):
    sh = b'#!/bin/sh\nexit\n'
    start = '.config/autostart.sh'

    def one(words, by, text, path, data=b'exit\n', told=True, x=False, kind='script'):
        s = Store(p)
        s.put(by, text)
        s.start()
        s.put(path, data)
        os.chmod(s.at(path), 0o755 if x else 0o644)
        got = s.start()
        check(got in ([('new', path)],) if told else got in ([], None), f'named: {words}: {"told" if told else "not told"} ({got})')
        if told:
            check(s.screen() == f'{p.mod.printable(path)} ({p.mod.printable(by)})\n' and s.listed()[path]['kind'] == kind, f'named: ... with what names it ({s.screen()!r}, {s.listed()[path]["kind"]})')
            check(s.start() is None, 'named: ... once')
            s.put(path, data + b'# more\n')
            check(s.start() == [('changed', path)], 'named: ... and when it changes')
            check(s.refuse() == 0 and s.start() is None and path not in s.files() and s.listed()[path + '.off']['on'] is False and
                  s.turn('on', path + '.off') == 0 and s.files()[path] == data + b'# more\n' and s.start() == [('new', path)], 'named: ... off, in the list, and on again')
        return s
    one('a script', start, b'/storage/x &\n', 'x', sh)
    one('one that is run by its name alone', start, b'/storage/x.sh\n', 'x.sh')
    one('one that can run', start, b'/storage/bin/tool -a\n', 'bin/tool', x=True)
    one('one that a shell is given', start, b'(\n  sleep 9; sh -x /storage/setup now\n)&\n', 'setup')
    one('one that is read', start, b'[ -f ~/env ] && . ~/env\n', 'env')
    one('one between quotes, with blanks', start, b'nohup "$HOME/my tools/run me.sh" > /dev/null\n', 'my tools/run me.sh')
    one('... with something after it', start, b"su -c '/storage/a.py --now'\n", 'a.py')
    one('... with a blank that is escaped', start, b'python3 /storage/my\\ tool\n', 'my tool')
    one('one in a folder with its way back', start, b'sh ${HOME}/a/../b/c\n', 'b/c')
    one('a unit', '.config/system.d/a.service', b'[Service]\nExecStart=-/storage/run me\n', 'run')
    one('... that has a shell run it', '.config/system.d/a.service', b"[Service]\nExecStart=/bin/sh -c '%h/run'\n", 'run')
    one('... that reads its environment', '.config/system.d/a.service', b'[Service]\nEnvironmentFile=-/storage/env\n', 'env')
    one('a piece of a unit', '.config/system.d/kodi.service.d/a.conf', b'[Service]\nExecStartPre=/storage/run\n', 'run')
    one('a task', '.cache/cron/crontabs/root', b'0 4 * * * /storage/nightly\n', 'nightly', x=True)
    one('a rule', '.config/udev.rules.d/9.rules', b'ACTION=="add", RUN+="/storage/plug.sh %k"\n', 'plug.sh')
    one('a command of Kodi', '.kodi/userdata/advancedsettings.xml', ADVANCED % b'<cputempcommand>/storage/t</cputempcommand>', 't', sh)
    one('... that turns the computer off', '.kodi/userdata/guisettings.xml', settings((p.mod.WAKEUP_ON, 'true'), (p.mod.WAKEUP, '/storage/t')), 't', sh)
    one('a player', '.kodi/userdata/playercorefactory.xml', b'<a><filename>/storage/pl</filename></a>', 'pl', x=True)
    one('a file of Samba in another one', '.config/samba.conf', b'[global]\n  include = /storage/more.conf\n', 'more.conf', kind='setting')
    one('one of ALSA', '.config/asound.conf', b'</storage/pcm.conf>\n', 'pcm.conf', kind='setting')
    one('... as a list', '.config/asound.conf', b'  files [ "/storage/pcm.conf" ]\n', 'pcm.conf', kind='setting')
    one('a script that a file of settings names', '.config/openvpn.config', b'up /storage/up\n', 'up', sh)
    one('one through a script that was seen', start, b'/storage/a.sh\n', 'z', told=False)
    for words, text, more in (('a log', b'date >> /storage/log\n', {}), ('... of a script that anybody may run', b'date >/storage/log\n', {'x': True}),
                              ('a file that is only looked at', b'[ -e /storage/log ] && exit\n', {}), ('a film', b'kodi-send -a "PlayMedia(/storage/log)"\n', {}),
                              ('one of an add-on', b'/storage/.kodi/addons/x/bin/a\n', {'path': '.kodi/addons/x/bin/a', 'data': sh})):
        one(words, start, text, more.get('path', 'log'), more.get('data', b'today\n'), False, more.get('x', False))
    one('the memory of the swap', '.config/swap.conf', b'SWAPFILE="/storage/log"\n', 'log', told=False)
    one('the log of a unit', '.config/system.d/a.service', b'[Service]\nStandardOutput=append:/storage/log\n', 'log', x=True, told=False)
    # from one to the next, in a circle, and through links
    s = Store(p)
    s.start()
    s.put(start, b'/storage/a.sh\n')
    s.put('a.sh', b'. /storage/b\n')
    s.put('b', b'/storage/a.sh; /storage/c.py\n')
    s.put('c.py')
    s.link('d.sh', 'e/f')
    s.put('e/f', b'one\n')
    s.put('.config/shutdown.sh', b'/storage/d.sh\n')
    got = s.start()
    check(got == [('new', n) for n in (start, '.config/shutdown.sh', 'a.sh', 'd.sh', 'b', 'e/f', 'c.py')], f'named: each one of a chain that comes back, and what a link points to ({got})')
    for name in 'a.sh', 'b', 'c.py', 'e/f':
        s.put(name, s.files()[name] + b'#\n')
        check(s.start() == [('changed', name)], f'named: ... {name} changes')
    s.drop('d.sh')
    s.link('d.sh', 'b')
    check(s.start() == [('changed', 'd.sh')], 'named: ... the link points to another one')
    # what could not run before
    s = Store(p)
    s.put(start, b'[ -x /storage/tool ] && /storage/tool\n')
    s.put('tool', b'only text\n')
    s.start()
    s.put('tool', b'other text\n')
    check(s.start() is None, 'named: a file that does not run changes: the start does not look')
    os.chmod(s.at('tool'), 0o755)
    check(s.start() == [('new', 'tool')], 'named: ... it can run now: told')
    s = Store(p)
    s.put(start, b'/storage/tool\n')
    s.put('tool', b'only text\n')
    s.start()
    s.put('tool', sh)
    check(s.start() == [('new', 'tool')], 'named: ... it is a script now: told')
    s = Store(p)
    s.put('.config/other.sh', sh)
    s.start()
    s.link(start, '/storage/.config/other.sh')
    check(s.start() == [('new', start), ('new', '.config/other.sh')], 'named: what runs is a link: what it points to counts')
    s.put('.config/other.sh', sh + b'#\n')
    check(s.start() == [('changed', '.config/other.sh')], 'named: ... and its changes')
    # on another drive
    s = Store(p)
    outside = os.path.join(work, f'outside{Store.made}')
    os.mkdir(outside)
    open(os.path.join(outside, 'x.sh'), 'wb').write(sh)
    s.link('drive', outside)
    s.put(start, b'/storage/drive/x.sh; /media/x.sh\n')
    check(s.start('first') == [] and set(s.listed()) == {start}, 'named: one on another drive: not looked at')
    # more than the list has room for
    s = Store(p)
    s.put(start, b''.join(b'/storage/a%d.sh\n' % n for n in range(1000)))
    s.put('a999.sh', sh)
    s.start()
    check('look\n' in s.kept and not re.search('^(file|name) ', s.kept, re.M), 'named: a thousand names: every start looks')
    s.put('a999.sh', sh + b'#\n')
    check(s.start() == [('changed', 'a999.sh')] and s.start() == [], 'named: ... and tells')
    s.put(start, b''.join(b'/storage/a%d.sh\n' % n for n in range(3000)))
    check(str(s.start()).startswith('Failed'), 'named: three thousand: it says that it cannot')


def s_look(s):
    """a start that the settings asked to look, for an add-on turned on in Kodi (the request "autorun")"""
    s.last = ''
    return s.start()


def units(p):
    s = Store(p)
    s.start()
    s.put('.config/system.d/lamp.service')
    s.link('.config/system.d/multi-user.target.wants/lamp.service', '/storage/.config/system.d/lamp.service')
    s.put('.config/system.d/lamp.service.d/10.conf')
    check(s.start() == [('new', '.config/system.d/lamp.service')], 'units: a unit, its link and a piece of it: one thing')
    s.put('.config/system.d/lamp.service.d/10.conf', b'two\n')
    check(s.start() == [('changed', '.config/system.d/lamp.service')], 'units: a change of the piece is one of the unit')
    s.put('.config/system.d/kodi.service.d/10.conf')
    check(s.start() == [('new', '.config/system.d/kodi.service.d/10.conf')], 'units: a piece of a unit of the system: told by itself')
    before = s.files()
    check(s.turn('off', '.config/system.d/lamp.service') == 0 and
          not [n for n in s.files() if 'lamp' in n and not re.search(r'\.off$', n)], 'units: turned off: all of it')
    status = s.turn('on', '.config/system.d/lamp.service.off')
    check(status == 0 and s.files() == before, f'units: turned on: as it was ({status}, {sorted(s.files())})')


def update(p):
    folder = os.path.join(work, 'newer')
    if not os.path.isdir(folder):
        os.mkdir(folder)
    for f in (*FILES, SUM):
        shutil.copy2(os.path.join(p.folder, f), folder)
    with open(os.path.join(folder, FILES[1]), 'a') as f:
        f.write('tell script 9 .config/new-place/*\n')
    s = Store(p)
    s.put('.config/new-place/a')
    s.put('.config/autostart.sh')
    s.start()
    s.prog = Program(folder)
    s.put('.config/autostart.sh', b'two\n')
    check(s.start() == [('changed', '.config/autostart.sh')], 'update: a table with a new line: what was in that place counts as seen, and the rest is told')
    s.put('.config/new-place/b')
    check(s.start() == [('new', '.config/new-place/b')], 'update: ... and from then on it is told')


def switch(p):
    for how, kind, since, pattern in p.rows:
        if how not in ('tell', 'odd', 'module', 'list'):
            continue
        s = Store(p)
        name = example(pattern)
        s.put(name, tells(pattern)[0] if tells(pattern)[0] != b'one\n' else b'NAME=$(id)\n')
        s.put(name + '.other', b'another\n') if how == 'tell' and '*' not in pattern else None
        s.start()
        before = s.files()
        if how == 'list' or pattern == '.cache/shadow':
            check(not s.listed()[name]['switch'] and str(s.turn('off', name)).startswith('Failed') and s.files() == before,
                  f'switch: {pattern}: only shown, and off does nothing')
            continue
        check(s.turn('off', name) == 0 and s.listed().get(name, s.listed().get(name + '.off', {})).get('on') is False,
              f'switch: {pattern}: off, and said so')
        off = s.files()
        if pattern.endswith('advancedsettings.xml'):
            check(set(off) == set(before) and b'<loglevel>1</loglevel>' in off[name] and b'<!--hades-off <gputemp' in off[name], f'switch: {pattern}: only its commands')
            key = name
        else:
            check(sorted(map(repr, off.values())) == sorted(map(repr, before.values())) and off.get(name + '.off') == before[name],
                  f'switch: {pattern}: nothing deleted')
            key = name + '.off'
        check(s.start() in ([], None), f'switch: {pattern}: ... and nothing to tell')
        check(s.turn('on', key) == 0 and s.files() == before, f'switch: {pattern}: on again, byte for byte as it was')
        check(s.start() == [], f'switch: {pattern}: ... and it was seen already')
    s = Store(p)
    s.put('.config/autostart.sh', b'new\n')
    s.put('.config/autostart.sh.off', b'old\n')
    check(s.turn('off', '.config/autostart.sh') == 0 and sorted(s.files().values()) == [b'new\n', b'old\n'], 'switch: one of that name is off already: both are kept')
    s.put('.config/autostart.sh', b'newest\n')
    check(str(s.turn('on', '.config/autostart.sh.off')).startswith('Failed') and s.files()['.config/autostart.sh'] == b'newest\n',
          'switch: one of that name is on: it is not written over')
    check(str(s.turn('off', '../../etc/passwd')).startswith('Failed'), 'switch: a path that is not in the list: nothing')
    # (an add-on: in a clean start, where the Kodi that has it does not run)
    s = Store(p)
    s.addon('service.lamp', 'xbmc.service')
    s.put('.kodi/addons/service.lamp/system.d/lamp.service')
    s.put('.kodi/addons/service.lamp/lib/lamp.so')
    s.link('.config/system.d/lamp.service', '/storage/.kodi/addons/service.lamp/system.d/lamp.service')
    s.kodi(service_lamp=True)
    before = s.files()
    check(s.turn('off', 'addon:service.lamp') == 0, 'switch: an add-on: off')
    off = s.files()
    db = '.kodi/userdata/Database/Addons33.db'
    check(off[db] == [('service.lamp', 0, 1)] and '.kodi/addons/service.lamp/addon.xml' in off and
          not any(re.search(r'service\.lamp/(system\.d|lib)/|system\.d/lamp\.service$', n) for n in off), f'switch: ... as Kodi turns it off, and what runs without Kodi too ({sorted(off)})')
    check(s.turn('on', 'addon:service.lamp') == 0 and s.files() == before, 'switch: ... on again: as it was')


def refuse(p):
    s = Store(p)
    s.kodi(service_old=True)
    s.addon('service.old', 'xbmc.service')
    s.start()
    s.put('.config/system.d/lamp.service')
    s.addon('service.lamp', 'xbmc.service')
    s.kodi(service_lamp=True)
    s.addon('service.unseen', 'xbmc.service')
    s.put('.kodi/addons/service.unseen/lib/a.so')
    got = s.start()
    check(sorted(got) == [('new', '.config/system.d/lamp.service'), ('new', 'addon:service.lamp'), ('new', 'addon:service.unseen')], f'refuse: three new ones ({got})')
    before = s.files()
    check(s.refuse() == 0, 'refuse: done')
    now = s.files()
    db = '.kodi/userdata/Database/Addons33.db'
    check('.config/system.d/lamp.service.off' in now and '.kodi/addons/service.unseen/lib.off/a.so' in now, 'refuse: turned off')
    check(now[db] == [('service.lamp', 0, 1), ('service.old', 1, 0)], f'refuse: in Kodi, as Kodi does it, and only that one ({now[db]})')
    check(len(now) == len(before) and sorted(map(repr, (v for k, v in now.items() if k != db))) == sorted(map(repr, (v for k, v in before.items() if k != db))),
          'refuse: nothing deleted')
    check(s.start() is None and s_look(s) == [], 'refuse: not told again')
    s.turn('on', '.config/system.d/lamp.service.off')
    check(s.start() == [('new', '.config/system.d/lamp.service')], 'refuse: turned on again by a person: asked about')
    s.kodi(service_lamp=True)
    check(s_look(s) == [('new', 'addon:service.lamp')], 'refuse: ... and the add-on, turned on in Kodi')
    s.put(db, b'no database' * 100)
    s.addon('service.more', 'xbmc.service')
    s.start()
    s.refuse()
    check(os.path.lexists(s.at('.kodi/addons/service.more/addon.xml.off')), 'refuse: with a database that cannot be written, Kodi does not find the add-on')


def names(p):
    s = Store(p)
    s.start()
    s.put('.config/system.d/a\nsum 0.service')
    s.put('.config/system.d/[COLOR red]b.service')
    s.put('.config/system.d/' + 'c' * 200 + '.service')
    s.put('.config/system.d/d é.service')
    got = s.start()
    check(len(got) == 4 and s.screen().count('\n') == 1 and '[' not in s.screen() and len(s.screen()) < 400 and s.screen().endswith(' (+1)\n'),
          f'names: a line in a name, a label of Kodi, a long one: one line, the first three ({s.screen()!r})')
    check(all(re.fullmatch(LIST, x) for x in s.kept.splitlines()), 'names: the list holds no name')
    check(s.start() is None, 'names: ... each was seen')
    # (names that are no text: a file system takes any byte in them)
    for n, name in enumerate((b'x\xff\xe6\xbc\xa2.service', b'\xff', b'\xed\xa0\x80.service', b'\x1b[2J.service', b'"\'$(id)`id`\\.service', b'\n\r\t',
                              b'%s%n%00%', b'\xe2\x80\xae.service', b' ', b'-rf')):
        s = Store(p)
        s.start()
        key = '.config/system.d/' + os.fsdecode(name)
        s.put(key)
        s.put('.config/autostart.sh', b"sh '/storage/" + name + b"'\n")
        s.put(os.fsdecode(name), b'#!/bin/sh\n')
        got = s.start()
        check(got == [('new', '.config/autostart.sh'), ('new', key), ('new', os.fsdecode(name))][:2 if b'\n' in name or b"'" in name else 3],
              f'names: {name}: told as any other ({got})')
        check(all(re.fullmatch(LIST, x) for x in s.kept.splitlines()) and s.start() is None, 'names: ... and kept')
        said = s.listed()
        check(said[key]['name'].isprintable() and said[key]['name'] and s.screen().count('\n') == 1 and s.screen()[:-1].isprintable() and
              s.turn('off', json.loads(json.dumps(key))) == 0 and os.path.lexists(s.at(key + '.off')) and
              s.turn('on', key + '.off') == 0 and os.path.lexists(s.at(key)), f'names: ... shown, turned off and on ({s.screen()!r})')
        s.put(f'.kodi/addons/{os.fsdecode(name)}/addon.xml', b'<addon><extension point="xbmc.service"/></addon>') if n < 3 else None
        s.kodi(service_x=True)
        s.put(key, b'two\n')
        s.start()
        check(s.refuse() == 0 and os.path.lexists(s.at(key + '.off')), 'names: ... and off without a yes')
    s = Store(p)
    s.start()
    s.kodi(**{'service.kino': 1})
    s.addon('service.kino', 'xbmc.service', name='Кино')
    s.start()
    check('service.kino' in s.screen() and 'К' not in s.screen(), f'names: letters that the console does not have: its name in the storage ({s.screen()!r})')
    s = Store(p)
    s.start()
    os.makedirs(s.at('.config/system.d'))
    os.mkfifo(s.at('.config/system.d/pipe.service'))
    check(s.start() == [('new', '.config/system.d/pipe.service')], 'names: a pipe: told, and nothing waits for it')
    s.link('.config/autostart.sh', '/storage/downloads/a.sh')
    check(s.start() == [('new', '.config/autostart.sh')], 'names: a link: told')
    s.drop('.config/autostart.sh')
    s.link('.config/autostart.sh', '/storage/downloads/b.sh')
    check(s.start() == [('changed', '.config/autostart.sh')], 'names: ... and when it points to something else')
    s.link('.config/system.d/l.service', '/storage/downloads/a.service')
    s.start()
    s.drop('.config/system.d/l.service')
    s.link('.config/system.d/l.service', '/storage/downloads/b.service')
    check(s.start() == [('changed', '.config/system.d/l.service')], 'names: ... of a unit too')
    s.put('.config/kodi.conf/x')
    check(s.start() in ([], None), 'names: a folder in the place of a file: nothing')
    s.put('.config/shutdown.sh', b'x' * ((4 << 20) + 5))
    s.start()
    with open(s.at('.config/shutdown.sh'), 'ab') as f:
        f.write(b'y')
    check(s.start() == [('changed', '.config/shutdown.sh')], 'names: a file larger than what is read of it: told when it changes')
    s = Store(p)
    for n in range(1500):
        s.put(f'.config/system.d/u{n}.service', b'%d\n' % n)
    check(s.start() == [] and len(s.kept) <= 60000, f'names: 1500 units: the list fits in what the init keeps ({len(s.kept)} bytes)')
    s = Store(p)
    s.put('.config/autostart.sh')
    s.start()
    check(s.start('damaged') == [('new', '.config/autostart.sh')], 'names: a list that cannot be read: everything is told as new')
    # (the defaults of the image, which a start copies into the storage)
    s = Store(p)
    s.start()
    ours = sorted(f for f in glob.glob(os.path.join(SYS, 'usr/config/**'), recursive=True) if os.path.isfile(f) and not os.path.islink(f))
    for f in ours:
        s.put('.config/' + os.path.relpath(f, os.path.join(SYS, 'usr/config')), open(f, 'rb').read())
    s.prog.mod.Storage.__init__.__defaults__ = ('/storage', None, os.path.join(SYS, 'usr'))
    try:
        check(len(ours) > 5 and s.start() in ([], None), f'names: the {len(ours)} files that the image puts in the storage: not told')
    finally:
        s.prog.mod.Storage.__init__.__defaults__ = ('/storage', None, '/usr')


# (the lines of the list)
LIST = r'sum [0-9a-f]{64}|table \d+|(file|name) [A-Za-z0-9%_.~/-]+|look|[0-9a-f]{16} [0-9a-f]{32} [stnigd] (\d{6}|-)'


def service(ident, text):
    return b'<addon id="%s" name="A">%s</addon>' % (ident.encode(), text)


def hostile(p):
    db = '.kodi/userdata/Database/Addons33.db'

    def one(how, put):
        s = Store(p)
        s.kodi(service_old=True)
        s.start()
        s.addon('service.new', 'xbmc.service')
        put(s)
        check(s.start() == [('new', 'addon:service.new')], f'hostile: {how}: told, and nothing waits')
        status = s.refuse()
        check(status == 0 and os.path.lexists(s.at('.kodi/addons/service.new/addon.xml.off')), f'hostile: ... and without a yes Kodi does not find it ({status})')

    def pipe(s):
        s.drop(db)
        os.mkfifo(s.at(db))

    def link(s):
        os.rename(s.at(db), s.at('elsewhere.db'))
        s.link(db, 'nowhere.db')

    def endless(s):
        with contextlib.closing(sqlite3.connect(s.at(db))) as con, con:
            con.execute('DROP TABLE installed')
            con.execute('CREATE VIEW installed AS WITH RECURSIVE c(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM c) '
                        'SELECT x AS addonID, 1 AS enabled, 0 AS disabledReason FROM c WHERE x < 0')

    def many(s):
        with contextlib.closing(sqlite3.connect(s.at(db))) as con, con:
            con.execute('DROP TABLE installed')
            con.execute('CREATE VIEW installed AS WITH RECURSIVE c(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM c) '
                        "SELECT printf('%d-%.16000c', x, 'a') AS addonID, 1 AS enabled, 0 AS disabledReason FROM c")

    one('the database of Kodi is a pipe', pipe)
    one('its journal is a pipe', lambda s: os.mkfifo(s.at(db + '-journal')))
    one('it is a link', link)
    one('a query without an end', endless)
    one('one that fills the memory', many)
    s = Store(p)
    s.kodi(service_old=True, service_new=True)
    shutil.copy2(s.at(db), s.at(db.replace('33', '99')))
    s.start()
    with contextlib.closing(sqlite3.connect(s.at(db.replace('33', '99')))) as con, con:
        con.execute('UPDATE installed SET enabled=0')
    s.addon('service.new', 'xbmc.service')
    check(s.start() == [('new', 'addon:service.new')], 'hostile: a database with a number that this Kodi does not read, where the add-on is off: told')
    # (an addon.xml that Kodi takes for a service)
    point = b'<extension point="xbmc.service" library="a.py"/>'
    for n, (how, data) in enumerate((
            ('a namespace', b'<addon id="x" xmlns="http://a"><extension point="xbmc.service"/></addon>'),
            ('an encoding', b'<?xml version="1.0" encoding="cp037"?>' + service('x', point)),
            ('entities, in a file that is not whole', service('x', b'<extension point="xbmc&#46;service">')),
            ('entities', service('x', b'<extension point="xbmc&#46;service"/>')),
            ('entities of its own', b'<!DOCTYPE a [<!ENTITY a "xbmc.python.script"><!ENTITY b \'<extension point="xbmc.service"/>\'>]>'
                                    b'<addon id="x"><extension point="&a;"/></addon>'),
            ('a million of elements, one in another', b'<a>' * 1000000 + point))):
        s = Store(p)
        s.kodi(service_old=True)
        s.start()
        s.put(f'.kodi/addons/service.x{n}/addon.xml', data)
        s.kodi(**{f'service_x{n}': True})
        got = s.start()
        check(got == [('new', f'addon:service.x{n}')], f'hostile: an addon.xml with {how}: told ({got})')
    s = Store(p)
    s.kodi(plugin_x=True)
    s.start()
    s.put('.kodi/addons/plugin.x/addon.xml', service('plugin.x', b'<extension point="xbmc.python.script"/><!-- ' + point + b' -->'))
    check(s.start() == [], 'hostile: a service that is in a comment: not told, as it does not start')
    # (advanced settings)
    name, word = '.kodi/userdata/advancedsettings.xml', b'<gputempcommand>/storage/x</gputempcommand>'
    for how, data in (('in CDATA', ADVANCED % b'<gputempcommand><![CDATA[/storage/x]]></gputempcommand>'),
                      ('after a comment that is none', ADVANCED % (b'<a><![CDATA[<!--]]></a>' + word + b'<a><![CDATA[-->]]></a>')),
                      ('with a namespace', b'<advancedsettings xmlns="http://a">' + word + b'</advancedsettings>'),
                      ('in a file that is not whole', b'<advancedsettings>' + word),
                      ('in capitals', ADVANCED % word.replace(b'gputempcommand', b'GPUTempCommand')),
                      ('after a mebibyte of openings', ADVANCED % (b'<gputempcommand ' * 65536 + word)),
                      ('after a mebibyte of blanks', ADVANCED % (b'<gputempcommand>' + b' ' * (1 << 20) + b'x</gputempcommand>'))):
        s = Store(p)
        s.start()
        s.put(name, data)
        got = s.start()
        check(got == [('new', name)], f'hostile: a command {how}: told ({got})')
        status = s.refuse()
        s2 = s.prog.mod.Storage(s.root)
        check(status == 0 and data in (*s.files().values(), s.files().get(name, b'').replace(b'<!--hades-off ', b'').replace(b' hades-off-->', b'')) and
              not [i for i in s2.items() if i.key == name], f'hostile: ... and without a yes it is off, with nothing lost ({status})')
        key = next((k for k, i in s.listed().items() if k.startswith(name)), None)
        check(s.turn('on', key) == 0 and s.files() == {name: data}, 'hostile: ... on again, byte for byte')
    s = Store(p)
    s.start()
    s.put(name, ADVANCED % (b'<!-- ' + word + b' -->'))
    check(s.start() == [], 'hostile: a command that is in a comment: not told, as nothing runs it')
    for what, data in ('<!--', b'<!--' * (1 << 18)), ('a name', b'<gputempcommand' * (1 << 18)), ('blanks', b'<' + b' ' * (4 << 20)):
        s.put(name, data)
        s.put('.cache/services/a.conf', data.replace(b'\n', b' ') + b'=')
        check(isinstance(s.start(), list), f'hostile: 4 MiB of {what}: nothing waits')
    # (the sum)
    s = Store(p)
    s.start()
    s.put('.config/system.d/large.service')
    os.truncate(s.at('.config/system.d/large.service'), 1 << 40)
    check(s.start() == [('new', '.config/system.d/large.service')], 'hostile: a file of 1 TB: told, and not read to its end')
    os.truncate(s.at('.config/system.d/large.service'), (1 << 40) + 1)
    check(s.start() == [('changed', '.config/system.d/large.service')], 'hostile: ... and when it changes')
    s = Store(p)
    s.start()
    outside = os.path.join(work, f'outside{Store.made}')
    os.mkdir(outside)
    open(os.path.join(outside, 'a.service'), 'w').write('one')
    s.link('.config/system.d', outside)
    s.start()
    before = s.sum()
    open(os.path.join(outside, 'a.service'), 'w').write('two')
    check(s.sum() == before, 'hostile: what a link has out of the storage is not read by the sum, which would wait at some of /proc')
    s.drop('.config/system.d')
    s.link('.config/system.d', s.at('units'))
    s.put('units/a.service')
    s.start()
    s.put('units/a.service', b'two\n')
    check(('changed', '.config/system.d/a.service') in (s.start() or []), 'hostile: ... and what it has in the storage is')
    alone = os.path.join(work, 'alone')
    os.makedirs(alone, exist_ok=True)
    shutil.copy2(os.path.join(p.folder, SUM), alone)
    for table_ in None, b'':
        if table_ is not None:
            open(os.path.join(alone, FILES[1]), 'wb').write(table_)
        run = subprocess.run([os.path.join(alone, SUM), s.root], input=b'', capture_output=True, env={}, timeout=20)
        check(run.returncode == 1 and not run.stdout, 'hostile: the sum without its table, or with an empty one: none, never one that says that nothing changed')
    for given in b'file ../x\nfile /etc/passwd\n', b'file %zz\n', b'file %4\n', b'name a%00b\n', b'file ' + b'a/' * 5000 + b'b\n', b'file ' + b'a' * 300 + b'\n', b'x' * 300000:
        run = subprocess.run([os.path.join(p.folder, SUM), s.root], input=given, capture_output=True, env={}, timeout=20)
        check(run.returncode in (0, 1) and b'root:' not in run.stdout and len(run.stdout) in (0, 65), f'hostile: a list that is none ({given[:20]}): the sum ends ({run.returncode})')
    # (more than a start could read)
    s = Store(p)
    s.start()
    for n in range(7000):
        s.put(f'.config/sleep.d/n{n}', b'%d' % n)
    s.start('first')
    s.put('.config/sleep.d/n6999', b'other')
    check(isinstance(s.start(), list), 'hostile: 7000 scripts: a change of any of them is noticed')


GROUPS = {f.__name__: f for f in (table, walk, source, rows, addons, kodi, modules, named, units, update, switch, refuse, names, hostile)}
P, T, S, _ = FILES
# (its name, the file, the group that must fail, what is wrong, the text and what is in its place)
MUTANTS = (
    ('T1', T, 'walk', 'a place that the image reads has no line', 'tell     setting  1  .config/asound.conf\n', ''),
    ('T2', T, 'walk', 'a place that only a script of the tree names has no line', 'data     -        1  your-storage/\n', ''),
    ('T8', T, 'walk', 'a place that is put together from the home folder has no line', 'data     -        1  .cache/swapfile\n', ''),
    ('T3', T, 'table', 'all of a folder is told', '.config/sleep.d/*\n', '.config/sleep.d/\n'),
    ('P29', P, 'rows', 'what nobody could read is not told again', '        elif again and old[1] == TOLD:', '        elif False:'),
    ('P30', P, 'rows', 'told again for ever', '            now[i.id] = (i.what, IMAGE if old[1] == IMAGE else SEEN, since)', '            now[i.id] = (i.what, old[1], since)'),
    ('P1', P, 'rows', 'what changed is not told', "                told.append(('changed', i))\n", '                pass\n'),
    ('P2', P, 'rows', 'a file of settings with a command is one of settings', "                if how == 'odd' and not self.odd(name):", "                if how == 'odd':"),
    ('P3', P, 'rows', 'the drivers left out in the settings hide a command', '    def only_blacklist(self, name):\n', '    def only_blacklist(self, name):\n        return True\n'),
    ('P4', P, 'rows', 'a folder that leads somewhere else is not told', 'if os.path.islink(self.at(name)) and name not in out:', 'if False:'),
    ('P5', P, 'addons', 'an update of an add-on is told', "label, digest('addon'),", "label, self.what(path),"),
    ('P6', P, 'addons', 'one that is turned off is told', '        if i.idle or not i.sure', '        if not i.sure'),
    ('P7', P, 'addons', 'one that was turned on is not told', 'elif old is None or old[1] in (REFUSED, IDLE):', 'elif old is None:'),
    ('P8', P, 'addons', 'with a database that cannot be read, nothing starts', 'starts and (on is None or ident in on)', 'starts and ident in (on or ())'),
    ('P9', P, 'units', 'each piece is told by itself', '        out = self.grouped(out)\n', ''),
    ('P20', P, 'units', 'its pieces stay off', "d[1] + ('' if i.on else OFF)", 'd[1]'),
    ('P21', P, 'hostile', 'a pipe in the place of the database', "if os.path.lexists(name) and not stat.S_ISREG(", "if False and not stat.S_ISREG("),
    ('P22', P, 'hostile', 'a query without an end', '        con.set_progress_handler(lambda: time.monotonic() > end, 10000)\n', ''),
    ('P23', P, 'hostile', 'a database that this Kodi does not read', ' and int(m[1]) <= ADDONS_DB]', ']'),
    ('P24', P, 'hostile', 'its own entities hide a service', r"""re.search(rb'<!(?!--|\[CDATA\[)|""", r"""re.search(rb'"""),
    ('P25', P, 'hostile', 'and so do its entities', '[(html.unescape(p), None)', '[(p, None)'),
    ('P26', P, 'hostile', 'and a namespace', "    return element.tag.rpartition('}')[2]\n", '    return element.tag\n'),
    ('P27', P, 'hostile', 'a command that is in a comment is told', "        if top is None:\n            return data\n        # (without", '        return data\n        # (without'),
    ('P28', P, 'hostile', 'a command that could not be put in a comment runs', '        if document(new) is None or self.commands_of(new) is not None:\n            return False\n', ''),
    ('P10', P, 'update', 'a new line of the table tells what there was', 'elif first or not damaged and i.since > version:', 'elif first:'),
    ('P11', P, 'switch', 'turned off is deleted', "                to = f'{name}{OFF}.{n}'\n            self.renamed(name, to)", "                to = f'{name}{OFF}.{n}'\n            os.remove(self.at(name))"),
    ('P12', P, 'switch', 'one of that name is written over', '            while os.path.lexists(self.at(to)):\n', '            while False:\n'),
    ('P13', P, 'switch', 'the whole of the advanced settings is turned off', "        elif item.key.endswith('/advancedsettings.xml'):\n            if self.comment(item.key):\n                return\n            names = [item.key]\n", ''),
    ('P14', P, 'refuse', 'an add-on is not turned off in Kodi', "            if i.kind == 'addon':\n                store.addon_off", "            if False:\n                store.addon_off"),
    ('P15', P, 'refuse', 'what was refused counts as seen', "        now[i.id] = (i.what, REFUSED,", "        now[i.id] = (i.what, SEEN,"),
    ('P16', P, 'names', 'a pipe is waited for', 'os.O_NOFOLLOW | os.O_NONBLOCK |', 'os.O_NOFOLLOW |'),
    ('P17', P, 'names', 'a label of Kodi in a name', ".replace('[', '(').replace(']', ')')", ''),
    ('P18', P, 'names', 'the list grows without end', '    if len(lines) > room:\n', '    if False:\n'),
    ('P31', P, 'names', 'letters that the console does not have', "i.name if i.name.encode('cp437', 'ignore').decode('cp437') == i.name else printable(i.key, 100)", 'i.name'),
    ('P32', P, 'names', 'a name that is no text ends it', 'else printable(i.key, 100)', 'else i.key'),
    ('P34', P, 'source', 'a command of the advanced settings is not known', "'suspend', 'hibernate')", "'suspend')"),
    ('T7', T, 'source', 'a file that Kodi takes a command from has no line', 'tell     setting  1  .kodi/userdata/playercorefactory.xml\n', ''),
    ('P61', P, 'source', 'a kind of add-on that runs by itself is not known', 'peripheral|vfs|audiodecoder|imagedecoder', 'peripheral|vfs|audiodecoder'),
    ('P35', P, 'kodi', 'a command counts where Kodi does not take it', '            elif name == POWER:\n', '            elif name in POWER_COMMANDS:\n                found.append(e)\n            elif False:\n'),
    ('P36', P, 'kodi', 'and takes all of the settings with it', '        new = POWER_PART.sub(lambda m: POWER_COMMAND.sub(away, m[0]), new)\n', ''),
    ('P37', P, 'kodi', 'another place for everything hides the files of Kodi', 'any(p.startswith(place) or place.startswith(p) for p in OWN)', 'any(place.startswith(p) for p in OWN)'),
    ('P38', P, 'kodi', 'what nothing uses is told', '                if needs and needs[1] not in', '                if False and needs[1] not in'),
    ('P39', P, 'kodi', 'only the first profile counts', '        for folder in self.profiles:\n            settings = self.settings(folder)\n', '        for folder in self.profiles[:1]:\n            settings = self.settings(folder)\n'),
    ('P40', P, 'kodi', 'settings that cannot be read choose nothing', '{point for _, point, _ in CHOOSE.values()} |', 'set() |'),
    ('P41', P, 'kodi', 'nor the ones of long ago', "        for sub in e if tag(e) != 'setting' else ():", '        for sub in ():'),
    ('P42', P, 'kodi', 'an add-on stays on in the other profiles', '        paths = self.addons_dbs(running)\n', '        paths = [] if running else self.addons_dbs(running)\n'),
    ('P43', P, 'kodi', 'one that is on in another profile is not told', '        for path in self.addons_dbs():\n', '        for path in self.addons_dbs()[:1]:\n'),
    ('P44', P, 'kodi', 'the command of the wakeup is not told', '            if command and (on or off):\n', '            if False:\n'),
    ('P45', P, 'kodi', 'and stays on', "        e.text = 'true' if on else 'false'\n", "        e.text = 'true'\n"),
    ('P46', P, 'kodi', 'what a key runs is not told', "        found = [(e.text or '').strip() for e in top.iter() if KEY", "        found = [(e.text or '').strip() for e in () if KEY"),
    ('P47', P, 'kodi', 'a profile in a folder of its own is not looked at', '                self.look = True\n', '                pass\n'),
    ('P48', P, 'kodi', 'the skin that Kodi shows can be chosen', "'switch': i.switch and not (live and i.skin and i.on)", "'switch': i.switch"),
    ('P49', P, 'kodi', 'what looks for new things at every start is not told', '                    self.points |= set(points)\n', '                    pass\n'),
    ('P50', P, 'modules', 'a module that is a folder is not told', "if re.search(r'\\.(dist|egg)-info$|^__pycache__$', base) if folder else (", 'if True if folder else ('),
    ('P51', P, 'named', 'what another file names is not told', '        return out + self.named(out, off)\n', '        return out\n'),
    ('P52', P, 'named', 'what is only written is told', 'bool(st.st_mode & 0o111) and not written', 'bool(st.st_mode & 0o111)'),
    ('P53', P, 'named', 'what a shell is given is not', 'name.endswith(RUNS) or read or bool(', 'name.endswith(RUNS) or bool('),
    ('P54', P, 'named', 'nor what a named one names', '                    todo.append((found[name], name))\n', ''),
    ('P55', P, 'named', 'nor where a link points', '                yield self.inside(to), True, False\n', '                yield None, True, False\n'),
    ('P56', P, 'named', 'nor what could not run before', "                self.watch.setdefault(name, 'name')\n", ''),
    ('P57', P, 'named', 'nor its changes', "                    self.watch[name] = 'file'\n", ''),
    ('P58', P, 'named', 'another drive is read', 'if not stat.S_ISREG(st.st_mode) or not os.path.realpath(path).startswith(here):', 'if not stat.S_ISREG(st.st_mode):'),
    ('P59', P, 'named', 'more than the list has room for is forgotten', "and not look else 'look\\n'", "and not look else ''"),
    ('P60', P, 'named', 'and goes by unsaid', '                if len(seen) > NAMED_MAX:\n', '                if False:\n'),
    ('P75', P, 'kodi', 'the last good copy of the settings does not count', '            if os.path.lexists(self.at(name + GOOD)):\n', '            if False:\n'),
    ('P62', P, 'kodi', 'nor its changes', "            self.watch[name + GOOD] = 'some'\n", ''),
    ('P63', P, 'kodi', 'a command in what is not whole is told and stays', '        return None if pieces(data) is None else SETTING.sub(', '        return None if pieces(data) is None else data or SETTING.sub('),
    ('P64', P, 'kodi', 'what only Kodi could read of it is not told', "    return None if re.search(rb'<[^<>\\0]*>|<!', rest) else found\n", '    return found\n'),
    ('P73', P, 'kodi', 'what is cut in a value chooses everything', r"""(?=\0|\Z|<[^<>\0]*(?:\0|\Z|<))', b'',""", r"""(?=x\Ax)', b'',"""),
    ('P74', P, 'kodi', 'a command with more in it is taken for one that is cut', r"""(?=\0|\Z|<[^<>\0]*(?:\0|\Z|<))', b'',""", r"""', b'',"""),
    ('P65', P, 'kodi', 'a file that is cut chooses everything', '        return pieces(data)\n    found = {}\n', '        return None\n    found = {}\n'),
    ('P66', P, 'kodi', 'and without a yes all of the settings are lost', '            self.renamed(name + GOOD, name)\n', '            pass\n'),
    ('P67', P, 'kodi', 'a list of profiles that is cut has none', '            for said in re.findall(', '            for said in () and re.findall('),
    ('P68', P, 'kodi', 'nor what is in CDATA there', 'for t in (text, bare)', 'for t in (text,)'),
    ('P69', P, 'kodi', 'nor what has something after it', 'for t in (text, bare)', 'for t in (bare,)'),
    ('P70', P, 'kodi', 'the last good copy of the list does not count', "for end in ('', GOOD)", "for end in ('',)"),
    ('P71', P, 'kodi', 'a type of its own hides what Kodi reads', "    if b'\\0' in data or re.search(rb'<!(?!--|\\[CDATA\\[)|<\\?(?!xml\\s)', data):\n", "    if b'<!ENTITY' in data:\n"),
    ('P72', P, 'kodi', 'a name with a letter as a number hides the command', "            text = html.unescape('\\n'.join(", "            text = str('\\n'.join("),
    ('T4', T, 'table', 'the sum does not look at a setting that chooses', 'value    addon    1  weather.addon\n', ''),
    ('T5', T, 'table', 'a file of the other profiles has no line', 'tell     setting  1  .kodi/userdata/profiles/*/playercorefactory.xml\n', ''),
    ('T6', T, 'kodi', 'the sum does not look at the settings of Kodi', 'some     setting  1  .kodi/userdata/guisettings.xml\n', 'data     -        1  .kodi/userdata/guisettings.xml\n'),
    ('T9', T, 'kodi', 'nor at the last good copy of the list of profiles', 'look     -        2  .kodi/userdata/profiles.xml.good\n', ''),
    ('P19', P, 'names', 'a file of the image is told', 'elif old is None and i.image:', 'elif False:'),
    ('S1', S, 'rows', 'the sum does not notice a new file', '{ "tell", HOLDS }, ', ''),
    ('S2', S, 'addons', 'nor what of an add-on runs without Kodi', '{ "names", NAME }, ', ''),
    ('S3', S, 'names', 'nor where a link points', "add('l', to, n < 0 ? 0 : n);", ';'),
    ('S4', S, 'rows', 'nor a folder that is a link', '\t\t\t\tadd_path(path, NAME, true);\n', ''),
    ('S5', S, 'hostile', 'of a large file only its beginning counts', '\t\t\tif (st.st_size > FILE_MAX)\n\t\t\t\tadd_times(&st);\n', ''),
    ('S6', S, 'hostile', 'what is out of the storage is read', 'how != NAME && !away', 'how != NAME'),
    ('S7', S, 'hostile', 'without its table it says that nothing changed', '\tif (!n)\n\t\treturn 1;\n', ''),
    ('S8', S, 'rows', 'every use of Kodi has the start look', 'how != SOME || st.st_size > FILE_MAX || !add_settings(b, n)', 'true'),
    ('S9', S, 'kodi', 'settings written in another way are not noticed', '\t\tif (strncmp(p, "<setting id=\\"", 13))\n\t\t\treturn false;\n', '\t\tif (strncmp(p, "<setting id=\\"", 13))\n\t\t\tcontinue;\n'),
    ('S13', S, 'kodi', 'nor settings without their end', '\tfor (p = SPACE(p + 22); strncmp(p, "</settings>", 11); p = SPACE(p)) {\n', '\tfor (p = SPACE(p + 22); strncmp(p, "</settings>", 11); p = SPACE(p)) {\n\t\tif (!*p)\n\t\t\tbreak;\n'),
    ('S14', S, 'kodi', 'nor what comes after it', '\tif (*SPACE(p + 11))\n\t\treturn false;\n', ''),
    ('S10', S, 'named', 'nor what can run now', '!!(st.st_mode & 0111), ', '0, '),
    ('S11', S, 'named', 'the list says to look, and it does not', '\t\tif (!strcmp(line, "look"))\n\t\t\treturn 3;\n', ''),
    ('S12', S, 'hostile', 'after thousands of files their changes are not noticed', 'all > ALL_MAX) {\n\t\tadd_times(&st);\n', 'all > ALL_MAX) {\n'),
)



def mutant(name, file, group, words, old, new):
    """What came of a mutation, in this process"""
    global quiet
    quiet = True
    folder = tempfile.mkdtemp(prefix='mutant-', dir=work)
    text = open(WHERE[file], encoding='utf-8').read()
    if text.count(old) != 1:
        return f'MUTATION {name} not caught: its text is {text.count(old)} times in {file}'
    try:
        GROUPS[group](Program.of(folder, changed=(file, old, new)))
    except Caught as e:
        return f'mutation {name} caught ({words}): {str(e).splitlines()[0][:120]}'
    except Exception as e:
        return f'MUTATION {name} not caught: {type(e).__name__}: {e}'
    return f'MUTATION {name} not caught ({words})'


def alone(m):
    try:
        run = subprocess.run([sys.executable, '-I', '-B', os.path.abspath(__file__), PROG, SYS, TREE, '--mutant', m[0]],
                             capture_output=True, text=True, timeout=240)
    except subprocess.TimeoutExpired:
        return f'mutation {m[0]} caught ({m[3]}): it never ends'
    return (run.stdout.strip().splitlines() or [f'MUTATION {m[0]} not caught: it ended with {run.returncode}: {run.stderr.strip()[-200:]}'])[-1]


try:
    if ONLY[:1] == ['--mutant']:
        print(mutant(*next(m for m in MUTANTS if m[0] == ONLY[1])))
        sys.exit()
    wanted = [g for g in ONLY if g in GROUPS] or list(GROUPS)
    os.mkdir(os.path.join(work, 'real'))
    real = Program.of(os.path.join(work, 'real'), CHECKED)
    for name in wanted if not ONLY or ONLY[0] in GROUPS else ():
        faulthandler.dump_traceback_later(900, exit=True)
        try:
            GROUPS[name](real)
        except Exception as e:  # (a group that breaks is a failure of its own)
            check(False, f'{name}: {type(e).__name__}: {e}')
    faulthandler.cancel_dump_traceback_later()
    named = [o for o in ONLY if o not in GROUPS]
    with ThreadPoolExecutor(min(4, int(os.environ.get('REGRESS_JOBS', '4')))) as pool:
        for said in pool.map(alone, [m for m in MUTANTS if (m[0] in named if named else m[2] in wanted)]):
            print(said, flush=True)
            good, bad = good + said.startswith('mutation'), bad + said.startswith('MUTATION')
finally:
    subprocess.run(['chmod', '-R', 'u+w', work], check=False)
    shutil.rmtree(work, ignore_errors=True)
print(f'{bad} FAILED of {bad + good}' if bad else f'ALL PASSED: {good} checks')
sys.exit(1 if bad else 0)
