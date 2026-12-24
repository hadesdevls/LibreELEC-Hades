#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Extract from Kodi what reads an optical disc, works its tray, asks the drive for its state
and unmounts a removable drive.

usage: disc_reads_gen.py <tree> <folder>"""

from pathlib import Path
import sys


def method(text, signature):
    if text.count(signature) != 1:
        raise ValueError(signature)
    start = text.index(signature)
    return text[start:text.index('\n}', start) + 2]


def constant(text, name):
    start = text.index('constexpr auto %s{' % name)
    return text[start:text.index(';', start) + 1]


def main(tree, output):
    storage = tree / 'xbmc/storage'
    manager = (storage / 'MediaManager.cpp').read_text(encoding='utf-8')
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
