#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""document_build.py <tree> <folder> <reference tree> <shared folder> <jobs> [test]: a test of Kodi's music compiled
with the commands of the build folder's compile_commands.json and run with its C library. By default "cuedocument",
Kodi's TestCueDocument with the real items, lists, tags and archives; "opusgain" (opus_gain.cpp), the real reader of
the tags of files; or "logkodi" (log/log_kodi.cpp), Kodi's own log. What the test does not use is not linked: a call to it ends the program, and build.log names
them all.

A mutant (its files are links to those of the reference tree, but the one it changes: a source, not a header) takes
the other objects from the shared folder."""
import concurrent.futures
import glob
import json
import os
import pathlib
import shlex
import subprocess
import sys

CUE = '''CueDocument FileItem FileItemList ServiceBroker URL XBDateTime cores/AudioEngine/Utils/AEChannelInfo
cores/AudioEngine/Utils/AEUtil cores/paplayer/AudioDecoder guilib/GUIListItem
music/MusicFileItemClassify music/Song music/tags/MusicInfoTag music/tags/ReplayGain
platform/posix/XTimeUtils platform/posix/threads/RecursiveMutex settings/AdvancedSettings test/TestCueDocument
utils/Archive utils/CharsetConverter utils/EmbeddedArt utils/Mime utils/RingBuffer utils/StringUtils utils/URIUtils utils/UrlOptions
utils/Utf8Utils utils/Variant'''.split()
OPUS = '''music/tags/MusicInfoTag music/tags/ReplayGain music/tags/TagLibVFSStream music/tags/TagLoaderTagLib ServiceBroker
XBDateTime platform/posix/XTimeUtils platform/posix/threads/RecursiveMutex settings/AdvancedSettings utils/Archive
utils/CharsetConverter utils/EmbeddedArt utils/Mime utils/RegExp utils/StringUtils utils/Utf8Utils utils/Variant
utils/URIUtils URL utils/UrlOptions'''.split()
LOG = '''utils/log platform/linux/LogQueue platform/posix/utils/PosixInterfaceForCLog utils/StringUtils utils/UrlOptions
utils/Variant'''.split()
TESTS = {'cuedocument': (CUE, ('document_world.cpp', 'song_gain.cpp'), ()),
         'opusgain': (OPUS, ('opus_gain.cpp',), ('-ltag', '-lz', '-lpcre2-8', '-lavformat', '-lavcodec', '-lavutil')),
         'logkodi': (LOG, ('../../log/log_kodi.cpp',), ())}
LEFT_OUT = ('_ZN12CApplicationC1Ev', '_ZN9CLangInfoC1Ev')  # constructors of globals

tree, folder, reference, shared = map(pathlib.Path, sys.argv[1:5])
kodi, of_the_test, libraries = TESTS[sys.argv[6] if len(sys.argv) > 6 else 'cuedocument']
build = os.environ['REGRESS_LE_BUILD']
here = pathlib.Path(__file__).resolve().parent
commands = sorted(glob.glob(build + '/build/kodi-*/.x86_64-libreelec-linux-gnu/compile_commands.json'))
gtest = sorted(glob.glob(build + '/build/libfmt-*/test/gtest'))
if not commands or not gtest:
    sys.exit('FAIL: no compile_commands.json of Kodi or no googletest in ' + build)
command = next(c for c in json.load(open(commands[-1])) if c['file'].endswith('/xbmc/CueDocument.cpp'))
built = str(pathlib.Path(commands[-1]).parent.parent)  # the sources of the build folder


def compile_command(source_tree):
    words, line = iter(shlex.split(command['command'])), []
    for word in words:
        if word == '-o':
            next(words)
        elif word not in ('-c', '-s', '-O3', command['file']) and not word.startswith(('-flto', '-fno-fat')):
            # (the generated files stay those of the build folder)
            line.append(word if '/.x86_64' in word else word.replace(built, str(source_tree)))
    return line + ['-O1', '-w', '-ffunction-sections', '-fdata-sections', '-I' + gtest[-1], '-c']


def compiled(source):
    """the object of a file of the tree, or of one of the test's own"""
    own = source.is_absolute()
    path = source if own else tree / 'xbmc' / source
    base = reference if own or os.path.samefile(path, reference / 'xbmc' / source) else tree
    target = (shared if base == reference else folder) / (str(source).strip('/').replace('/', '_') + '.o')
    if base == tree or not target.exists():
        subprocess.run([*compile_command(base), str(path), '-o', f'{target}.{os.getpid()}'], cwd=command['directory'],
                       env={**os.environ, 'CCACHE_DISABLE': '1'}, check=True)
        os.replace(f'{target}.{os.getpid()}', target)
    return str(target)


shared.mkdir(parents=True, exist_ok=True)
sources = [pathlib.Path(s + '.cpp') for s in kodi]
sources += [*(here / name for name in of_the_test), pathlib.Path(gtest[-1]) / 'gmock-gtest-all.cc']
with concurrent.futures.ThreadPoolExecutor(int(sys.argv[5])) as pool:
    objects = list(pool.map(compiled, sources))
program = folder / 'program'
subprocess.run([compile_command(tree)[0], '-no-pie', '-Wl,--gc-sections', '-Wl,--unresolved-symbols=ignore-all',
                *(f'-Wl,--defsym={name}=LeftOut' for name in LEFT_OUT), *objects, *libraries, '-lfmt', '-lspdlog',
                '-ltinyxml', '-o', program], check=True)
missing = subprocess.run(f'nm -u {shlex.quote(str(program))} | grep -v @ | c++filt', shell=True, capture_output=True,
                         text=True).stdout
print('not linked:', missing, sep='\n')
root = build + '/toolchain/x86_64-libreelec-linux-gnu/sysroot/usr/lib'
script = folder / 't'
script.write_text('#!/bin/sh\nexec ' + shlex.join([root + '/ld-linux-x86-64.so.2', '--library-path', root, str(program)])
                  + ' "$@"\n')
script.chmod(0o755)
