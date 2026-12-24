#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Exercise the PCM queue with the tree's decoder and ring buffer."""
import re
import subprocess
import sys
import tempfile
from pathlib import Path


def method(text, signature):
    matches = re.findall(r'^' + re.escape(signature) + r'\(.*?^}', text, re.M | re.S)
    if len(matches) != 1:
        raise ValueError(signature)
    return matches[0] + '\n'


def build(tree, work):
    player = tree / 'cores/paplayer'
    audio = (player / 'AudioDecoder.cpp').read_text()
    header = (player / 'AudioDecoder.h').read_text()
    pa = (player / 'PAPlayer.cpp').read_text()
    reads = re.findall(r'^#define READ_\w+ .*$', (player / 'ICodec.h').read_text(), re.M)
    if len(reads) != 3 or header.count('\nprivate:') != 1:
        raise ValueError("Unexpected decoder declarations")
    (work / 'AudioDecoder.h').write_text(header.replace('\nprivate:', '\npublic:') +
                                         '\n' + '\n'.join(reads) + '\n')
    (work / 'threads').mkdir()
    (work / 'threads/CriticalSection.h').write_text(
        '#pragma once\n#include <mutex>\nusing CCriticalSection = std::recursive_mutex;\n')
    methods = ['CAudioDecoder::CAudioDecoder', 'CAudioDecoder::~CAudioDecoder',
               'void CAudioDecoder::Destroy', 'int CAudioDecoder::ReadSamples',
               'unsigned int CAudioDecoder::GetDataSize', 'AEAudioFormat CAudioDecoder::GetFormat',
               'int64_t CAudioDecoder::Seek', 'uint8_t *CAudioDecoder::GetRawData',
               'const uint8_t* CAudioDecoder::PeekData', 'bool CAudioDecoder::ConsumeData']
    (work / 'decoder.inc').write_text(''.join(method(audio, m) for m in methods))
    (work / 'queue.inc').write_text(method(pa, 'bool PAPlayer::QueueData'))
    exe = work / 'pcm'
    subprocess.run(['g++', '-std=c++20', '-O1', '-Wall', '-Wextra', '-Werror',
                    '-fno-sanitize-recover=all', '-fsanitize=address,undefined',
                    '-I', work, '-I', tree, Path(__file__).resolve().with_name('pcm.cpp'),
                    tree / 'utils/RingBuffer.cpp', '-o', exe], check=True, cwd=work)
    return exe


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as name:
        binary = build(Path(sys.argv[1]).resolve() / 'xbmc', Path(name))
        subprocess.run([binary], check=True, timeout=30)
