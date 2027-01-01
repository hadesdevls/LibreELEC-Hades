#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Extract from Kodi what reads an optical disc, works its tray, asks the drive for its state
and unmounts a removable drive.

usage: disc_reads_gen.py <tree> <folder>"""

from itertools import product
from pathlib import Path
import re
import subprocess
import sys


def method(text, signature):
    if text.count(signature) != 1:
        raise ValueError(signature)
    start = text.index(signature)
    return text[start:text.index('\n}', start) + 2]


def constant(text, name):
    start = text.index('constexpr auto %s{' % name)
    return text[start:text.index(';', start) + 1]


def check_options(xbmc, manager):
    # Extracting a method loses its outer guards. Keep the conditionals, replacing declarations
    # and includes with markers so the host preprocessor never needs the target headers.
    markers = {
        'std::unique_ptr<PROJECTOR::CProjectorControl> m_projectorControl;': 'projector',
        '#include "filesystem/HttpSourceMemory.h"': 'http',
        'static void SendSourcesUpdate();': 'declaration',
        'void CMediaManager::SendSourcesUpdate()': 'notification',
        'std::unique_ptr<MEDIA_DETECT::CDetectDVDMedia> m_DetectDVDType;': 'detector',
        '#include "filesystem/BlurayDirectory.h"': 'bluray',
        'std::shared_ptr<IDiscDriveHandler> CMediaManager::GetDiscDriveHandler()': 'drive',
    }
    files = ('ServiceManager.h', 'utils/URIUtils.cpp', 'storage/MediaManager.h')
    sources = {name: (xbmc / name).read_text(encoding='utf-8') for name in files}
    sources['storage/MediaManager.cpp'] = manager
    body = []
    for name, source in sources.items():
        for line in map(str.strip, source.splitlines()):
            if line.startswith('#include') and name != 'utils/URIUtils.cpp':
                continue
            if line in markers:
                body.append(markers[line])
            elif re.match(r'#\s*(if|ifdef|ifndef|else|elif|endif)\b', line):
                body.append(line)

    program, expected = [], {}
    options = ('HAS_OPTICAL_DRIVE', 'HAVE_LIBBLURAY', 'TARGET_WINDOWS')
    for flags in product((False, True), repeat=3):
        program.append('CASE')
        for name, on in zip(options, flags):
            program.append(f'#undef {name}')
            if on:
                program.append(f'#define {name} 1')
        program.extend(body)
        drive, bluray, windows = flags
        optional = {'drive': drive, 'detector': drive and not windows, 'bluray': bluray}
        expected[flags] = sorted(name for name in markers.values() if optional.get(name, True))

    output = subprocess.run(['g++', '-E', '-P', '-x', 'c++', '-nostdinc', '-undef', '-'],
                            input='\n'.join(program) + '\n', text=True, check=True,
                            stdout=subprocess.PIPE).stdout.split('CASE')
    if len(output) != len(expected) + 1:
        raise ValueError('Missing disc configurations')
    for (flags, wanted), result in zip(expected.items(), output[1:]):
        if sorted(result.split()) != wanted:
            raise ValueError(f'Optical, Blu-ray, Windows {flags}: expected {wanted}, got {result.split()}')


def main(tree, output):
    storage = tree / 'xbmc/storage'
    manager = (storage / 'MediaManager.cpp').read_text(encoding='utf-8')
    check_options(tree / 'xbmc', manager)
    detect = (storage / 'DetectDVDType.cpp').read_text(encoding='utf-8')
    with (output / 'manager.inc').open('w', encoding='utf-8') as out:
        for name in ('MOUNTING_DISC_RETRY_INTERVAL', 'UNIDENTIFIED_DISC_RETRY_INTERVAL',
                     'DISC_MOUNT_TIMEOUT', 'DISC_READ_TIMEOUT', 'DISC_WAIT_INTERVAL'):
            print(constant(manager, name), file=out)
        for signature in (
                'std::string DriveKey(',
                'CMediaManager::DiscInfoCacheEntry CMediaManager::GetCachedDiscInfo(',
                'void CMediaManager::CacheDiscInfo(',
                'std::string CMediaManager::GetDiskUniqueId(',
                'bool CMediaManager::HasMediaBlurayPlaylist(',
                'void CMediaManager::FillBlurayPlaylistStatus(',
                'void CMediaManager::DiscGone()',
                'void CMediaManager::DiscArrived()',
                'void CMediaManager::SendSourcesUpdate()',
                'void CMediaManager::ResetBlurayPlaylistStatus()',
                'std::vector<std::string> CMediaManager::GetDiscMountPoints(',
                'bool CMediaManager::Eject(',
                'void CMediaManager::OperateTray(\n',
                'void CMediaManager::ProcessEvents()',
                'uint64_t CMediaManager::BumpDiscGeneration(',
                'uint64_t CMediaManager::DiscGeneration('):
            print(method(manager, signature), file=out)
    (output / 'detect.inc').write_text(
        method(detect, 'void CDetectDVDMedia::UpdateDvdrom()') + '\n' +
        method(detect, 'void CDetectDVDMedia::WaitMediaReady()') + '\n', encoding='utf-8')


if __name__ == '__main__':
    main(Path(sys.argv[1]), Path(sys.argv[2]))
