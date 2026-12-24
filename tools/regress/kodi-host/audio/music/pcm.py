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


def opening(tree, work, player, audio, methods):
    """Check allocation and stream changes without exhausting memory."""
    utils = tree / 'cores/AudioEngine/Utils'
    video = (player / 'VideoPlayerCodec.cpp').read_text()
    methods += ['bool CAudioDecoder::Create', 'bool CAudioDecoder::CreatePcmBuffer',
                'void CAudioDecoder::UpdateStartThreshold', 'bool CAudioDecoder::SetStream',
                'bool CAudioDecoder::IsUsable', 'int CAudioDecoder::GetStreamIndex',
                'int64_t CAudioDecoder::TotalTime', 'void CAudioDecoder::SetTotalTime']
    select = ['CDemuxStreamAudio* VideoPlayerCodec::GetAudioStream',
              'std::vector<CDemuxStreamAudio*> VideoPlayerCodec::GetAudioStreams',
              'int VideoPlayerCodec::GetStreamCount',
              'std::optional<std::pair<int64_t, int>> VideoPlayerCodec::GetStreamId',
              'bool VideoPlayerCodec::SetStream']
    info = (utils / 'AEStreamInfo.h').read_text()
    stream, = re.findall(r'^class CAEStreamInfo\n.*?^};', info, re.M | re.S)
    (work / 'AEStreamInfo.h').write_text('#pragma once\n' + stream + '\n')
    (work / 'AEAudioFormat.h').write_text((utils / 'AEAudioFormat.h').read_text())
    ring = (tree / 'utils/RingBuffer.cpp').read_text()
    if ring.count('malloc(size)') != 1:
        raise ValueError("Expected one allocation in CRingBuffer")
    (work / 'open.inc').write_text(
        ring.replace('malloc(size)', 'RingAllocation(size)') + '\n' +
        method((utils / 'AEUtil.cpp').read_text(), 'unsigned int CAEUtil::DataFormatToBits') +
        method((utils / 'AEStreamInfo.cpp').read_text(), 'bool CAEStreamInfo::operator==') +
        ''.join(method(video, m) for m in select) + ''.join(method(audio, m) for m in methods))
    exe = work / 'pcm_open'
    subprocess.run(['g++', '-std=c++20', '-O1', '-Wall', '-Wextra', '-Werror',
                    '-fno-sanitize-recover=all', '-fsanitize=address,undefined',
                    '-I', work, '-I', tree, '-I', tree / 'utils', '-I', utils,
                    Path(__file__).resolve().with_name('pcm_open.cpp'),
                    utils / 'AEChannelInfo.cpp', '-o', exe], check=True, cwd=work)
    return exe


def build(tree, work, test_open=False):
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
    if test_open:
        return opening(tree, work, player, audio, methods)
    (work / 'decoder.inc').write_text(''.join(method(audio, m) for m in methods))
    (work / 'queue.inc').write_text(method(pa, 'bool PAPlayer::QueueData'))
    exe = work / 'pcm'
    subprocess.run(['g++', '-std=c++20', '-O1', '-Wall', '-Wextra', '-Werror',
                    '-fno-sanitize-recover=all', '-fsanitize=address,undefined',
                    '-I', work, '-I', tree, Path(__file__).resolve().with_name('pcm.cpp'),
                    tree / 'utils/RingBuffer.cpp', '-o', exe], check=True, cwd=work)
    return exe


if __name__ == '__main__':
    for test_open in (False, True):
        with tempfile.TemporaryDirectory() as name:
            binary = build(Path(sys.argv[1]).resolve() / 'xbmc', Path(name), test_open)
            subprocess.run([binary], check=True, timeout=30)
