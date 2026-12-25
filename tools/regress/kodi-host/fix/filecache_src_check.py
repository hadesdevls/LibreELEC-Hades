# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# filecache_src_check.py <Kodi tree>: in the source, CFileCache follows the zones of its CDoubleCache (issue #51):
# the cache of a video is made with a least room ahead of two chunks for each zone, and after every Reset() of it the
# cache thread takes the room ahead of the zone in use as the bound of what it writes ahead (m_forwardCacheSize) and
# as the level it tells the player (m_maxForward), which IoControl() reads on another thread (an atomic); a cache on
# disk (no bound) is left as it is. A place of a video read by turns that goes on a little past the data of its zone
# (CDoubleCache::Seek(): CACHE_RC_WOULD_BLOCK) is waited for there, as at a read: up to 5 s, in slices of 100 ms
# that the reader can abort, seeking again after each. A cache that is being stopped does not seek its source when
# it finds the seek event that StopThread() sets. Prints FAIL lines and FILECACHE-SRC PASSED or FAILED (n) last.
import os
import re
import sys

K = sys.argv[1]
fails = []


def need(cond, text):
    if not cond:
        fails.append(text)
        print('FAIL: ' + text)


def read(rel):
    return open(os.path.join(K, rel), encoding='utf-8').read()


def body(text, signature):
    at = text.find(signature)
    if at < 0:
        return ''
    start = text.index('{', at)
    depth = 0
    for i in range(start, len(text)):
        if text[i] == '{':
            depth += 1
        elif text[i] == '}':
            depth -= 1
            if depth == 0:
                return text[start:i + 1]
    return ''


cpp = read('xbmc/filesystem/FileCache.cpp')
h = read('xbmc/filesystem/FileCache.h')

open_ = body(cpp, 'bool CFileCache::Open(')
need(re.search(r'std::make_unique<CDoubleCache>\(\s*m_pCache\.release\(\),\s*'
               r'static_cast<int64_t>\(m_chunkSize\)\s*\*\s*2\s*\)', open_),
     'the cache of a video is not made with two chunks ahead as the least room of a zone')

process = body(cpp, 'void CFileCache::Process(')
resets = list(re.finditer(r'm_pCache->Reset\([^;]*;', process))
need(len(resets) == 2, f'Process() resets the cache in {len(resets)} places, not the 2 known')
for r in resets:
    after = process[r.end():].lstrip()
    need(after.startswith('FollowForwardSize();'),
         f'after "{r.group(0)}" the cache thread does not follow the room ahead of the zone in use')

follow = body(cpp, 'void CFileCache::FollowForwardSize(')
need(re.search(r'const int64_t forward = m_pCache->GetForwardSize\(\);', follow),
     'FollowForwardSize() does not ask the cache for the room ahead of the zone in use')
need(re.search(r'if \(forward > 0 && m_forwardCacheSize != 0', follow),
     'FollowForwardSize() changes a cache with no bound (on disk)')
need(re.search(r'm_forwardCacheSize = forward;', follow), 'FollowForwardSize() leaves the bound of the writes')
need(re.search(r'm_maxForward = forward;', follow), 'FollowForwardSize() leaves the level told to the player')
seek = body(cpp, 'int64_t CFileCache::Seek(')
need(re.search(r'm_nSeekResult = m_pCache->Seek\(iTarget\);\s*(//[^\n]*\n\s*)*'
               r'if \(m_nSeekResult == CACHE_RC_WOULD_BLOCK && !sourcePositionInvalid\)\s*\{\s*'
               r'XbmcThreads::EndTime<> deadline\{5s\};\s*'
               r'while \(m_nSeekResult == CACHE_RC_WOULD_BLOCK && !deadline\.IsTimePast\(\)\)\s*\{\s*'
               r'bool aborted = false;\s*WaitForCacheData\(1, 100ms, aborted\);\s*'
               r'if \(aborted\)\s*\{.*?return -1;\s*\}\s*'
               r'm_nSeekResult = m_pCache->Seek\(iTarget\);\s*\}\s*\}', seek, re.S),
     'Seek() does not wait just past the data of the zone of a place read by turns (CACHE_RC_WOULD_BLOCK), up to 5 s '
     'in slices the reader can abort, seeking again after each')
need(re.search(r'seekRequested = m_seekEvent\.Wait\(0ms\);\s*(//[^\n]*\n\s*)*'
               r'if \(seekRequested && m_bStop\)\s*break;', process),
     'Process() seeks its source when the seek event it finds is the one StopThread() sets')
need(re.search(r'std::atomic<int64_t> m_maxForward\{0\};', h),
     'm_maxForward, written by the cache thread and read by IoControl(), is no atomic')

# The source also moves between zones without a seek from the reader. Both use the same total.
move = body(process, 'const auto moveSource =')
need('m_fillSeeks.fetch_add(1);' in move and 'm_sourceSeeks.fetch_add(' not in move and
     process.count('m_fillSeeks.fetch_add(') == 1 and process.count('m_sourceSeeks.fetch_add(') == 1 and
     'm_source->Seek(cacheMaxPos, SEEK_SET);\n        m_sourceSeeks.fetch_add(1);' in process,
     'reader and cache refill seeks are mixed')
io = body(cpp, 'int CFileCache::IoControl(')
need('status->sourceFillSeeks = m_fillSeeks.load();' in io and
     'status->sourceSeeks = m_sourceSeeks.load() + status->sourceFillSeeks;' in io,
     'cache status does not include the same refill count in its total')
watch = body(read('xbmc/cores/VideoPlayer/VideoPlayer.cpp'), 'void CVideoPlayer::WatchBuffering(')
need('m_buffering.startSeeks = status.sourceSeeks;' in watch and
     'm_buffering.startFillSeeks = status.sourceFillSeeks;' in watch and
     'seeks = counted ? status.sourceSeeks - m_buffering.startSeeks : 0;' in watch and
     'fills = counted ? status.sourceFillSeeks - m_buffering.startFillSeeks : 0;' in watch and
     re.search(r'for the reader, \{\} to refill cache zones",\s*seeks - fills, fills\)', watch),
     'log does not distinguish reader and refill seeks during the buffering interval')

# (3.0) a file of SMB: its moves are free, its reads grow while they go on and begin again at a seek of the reader
# (ReadSize.h, tested by cacheturns), unless the user chose their size
need(re.search(r'm_zones->AllowTurns\(\);\s*(//[^\n]*\n\s*)*'
               r'm_zones->FreeMoves\(url\.IsProtocol\("smb"\) \|\| url\.IsProtocol\("nfs"\)\);', open_),
     'the cache is not told that a move of SMB or NFS is free')
# (3.0.1, #51) the cache is told how fast the source sends, by turns or not, from each read that gave something
need(re.search(r'if \(m_zones && iRead > 0\)\s*\{.{0,600}?m_zones->SetSourceRate\(sentBytes / sentSeconds\);', process, re.S),
     'the cache is not told how fast the source sends')
need('std::max(m_source->GetLongChunkSize(), 0)' in open_ and
     re.search(r'std::min<int64_t>\(m_longChunkSize, m_forwardCacheSize / 16\)', open_),
     'the reads of the source do not grow to what it says, up to a part of the room ahead')
need(re.search(r'std::unique_ptr<char\[\]> buffer\(new char\[m_longChunkSize\]\);', process),
     'the buffer of the reads is not as long as the longest of them')
need(process.count('readSize.Sought();') == 1 and 'readSize.Moved();' in move and
     process.index('m_source->Seek(cacheMaxPos, SEEK_SET);') < process.index('readSize.Sought();') and
     process.index('readSize.Sought();') < process.index('readSize.Took(iRead, '),
     'the reads do not begin again at a seek of the reader, or at a move of the cache')
smb = body(read('xbmc/platform/posix/filesystem/SMBFile.cpp'), 'int CSMBFile::GetLongChunkSize()')
need('SETTING_SMB_MINPROTOCOL) <= 2)\n    return 0;' in smb and
     'return chunk && chunk->IsDefault() ? LONG_READ : 0;' in smb,
     'the reads of SMB grow with SMB 2.0, or over the size that the user chose')

if fails:
    print(f'FILECACHE-SRC FAILED ({len(fails)})')
    sys.exit(1)
print('FILECACHE-SRC PASSED')
