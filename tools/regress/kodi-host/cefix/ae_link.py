#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""ae_link.py <kodi tree> <build folder> <stubs>: the soft clip of the audio engine, linked as the
image links Kodi: the compiler of the image, LTO and gold. A builtin that needs an object of libgcc compiles, passes
every test of this bench, which has no LTO, and leaves the image without its kodi.bin."""
import os, re, subprocess as sp, sys, tempfile

tree, build, stubs = map(os.path.abspath, sys.argv[1:4])
cxx = build + '/toolchain/bin/x86_64-libreelec-linux-gnu-g++'
flags = ['-std=c++20', '-march=x86-64', '-O3', '-DNDEBUG', '-DHAVE_SSE=1', '-DTARGET_POSIX', '-DTARGET_LINUX', '-flto=4',
         '-fno-fat-lto-objects']
main = '''#include "cores/AudioEngine/Utils/AEUtil.h"
int main(int argc, char** argv)
{
  static float samples[4096];
  for (float& sample : samples)
    sample = static_cast<float>(argc) * 1.5f;
  CAEUtil::ClampArray(samples, 200u * static_cast<unsigned int>(argc));
  return samples[argc] > 1.0f;
}
'''
failed = 0


def say(ok, what, detail=''):
    global failed
    failed += not ok
    print('%s: %s%s' % ('ok' if ok else 'FAIL', what, '' if ok else '\n' + detail))


with tempfile.TemporaryDirectory() as d:
    with open(d + '/main.cpp', 'w') as f:
        f.write(main)
    inc = ['-I', stubs, '-I', tree + '/xbmc', '-I', tree + '/xbmc/platform/posix']
    made = [sp.run([cxx, *flags, *inc, '-c', src, '-o', d + obj], capture_output=True, text=True)
            for src, obj in ((d + '/main.cpp', '/main.o'), (tree + '/xbmc/cores/AudioEngine/Utils/AEUtil.cpp', '/util.o'))]
    say(not any(m.returncode for m in made), 'compiled for the image', ''.join(m.stderr[-1500:] for m in made))
    if not failed:
        r = sp.run([cxx, *flags, '-Wl,--as-needed', '-fuse-ld=gold', '-Wl,-z,now', d + '/main.o', d + '/util.o', '-o',
                    d + '/t'], capture_output=True, text=True)
        say(r.returncode == 0, 'linked with LTO and gold', r.stderr[-1500:])
    if not failed:
        # the loop with AVX is in the program: what was linked is what the image runs
        code = sp.run([cxx[:-3] + 'objdump', '-d', '--no-show-raw-insn', d + '/t'], capture_output=True, text=True).stdout
        say(bool(re.search(r'\bvdivps\b.*%ymm', code)) and 'xgetbv' in code, 'the loop with AVX and its question')
print('AE-LINK PASSED' if not failed else 'AE-LINK FAILED')
sys.exit(failed != 0)
