#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""What Kodi says of the streams and of the items of a folder, cut out of it for streamsaid_test.cpp: the layout of the
speakers, the codec of an external VobSub, and when "Information" does nothing in a source of TV shows; and that the
skins are given the first two, and that a wake gives the remote back before the video that goes on."""
import re
import sys
from pathlib import Path

root, out = Path(sys.argv[1]) / 'xbmc', Path(sys.argv[2])


def read(name):
    return (root / name).read_text(encoding='utf-8')


def cut(s, start, end):
    assert s.count(start) == 1, (start, s.count(start))
    i = s.index(start)
    return s[i:s.index(end, i + len(start))]


utils = read('utils/StreamUtils.cpp')
database = read('video/VideoDatabase.cpp')
window = read('video/windows/GUIWindowVideoBase.cpp')
lookup = database[database.index('ScraperPtr CVideoDatabase::GetScraperForPath(const std::string& strPath,\n'
                                 '                                             SScanSettings& settings,\n'
                                 '                                             bool& foundDirectly,\n'
                                 '                                             ScraperCache*'):]
lookup = lookup[:lookup.index('\n}\n')]
vobsub = re.search(r'std::string GetStreamCodecName\(int iStreamId\) override \{ return ("\w+"); \}',
                   read('cores/VideoPlayer/DVDDemuxers/DVDDemuxVobsub.h'))
# the layout goes with the count, from the stream to the skin
player = read('cores/VideoPlayer/VideoPlayer.cpp')
label = cut(read('guilib/guiinfo/VideoGUIInfo.cpp'), '    case VIDEOPLAYER_AUDIO_CHANNELS:\n', '    case VIDEOPLAYER_AUDIO_BITRATE:')
told = (all('        s.channels = %s->iChannels;\n        s.channelLayout = %s->iChannelLayout;\n' % (a, a) in player
            for a in ('astream', 'aStream')) and
        '  info.channels = s.channels;\n  info.channelLayout = s.channelLayout;\n' in player and
        re.search(r'av\.audio\.channels,\s*av\.audio\.channelLayout\)', label) is not None and
        'StreamUtils::GetLayout(static_cast<unsigned int>(channels), layout)' in read('guilib/guiinfo/GUIInfoUtils.cpp'))
# a video that goes on after a sleep may ask something: the keyboard, the remote and HDMI-CEC, which come back when the
# wake is told, before it
wake = cut(read('powermanagement/PowerManager.cpp'), 'void CPowerManager::OnWake()\n', '\n}\n')
first = (wake.count('"OnWake"') == 1 and wake.index('"OnWake"') < wake.index('  RestorePlayerState();') and
         all('"OnWake"' in read(name) for name in
             ('platform/linux/input/LibInputHandler.cpp', 'peripherals/devices/PeripheralCecAdapter.cpp')))
(out / 'streamsaid_cut.h').write_text(
    cut(utils, 'std::string StreamUtils::GetDefaultLayout(', 'std::string StreamUtils::GetLayout(unsigned int channels)\n') +
    cut(utils, 'std::string StreamUtils::GetLayout(unsigned int channels, uint64_t layout)', 'bool StreamUtils::') +
    'static const char* const VOBSUB = %s;\n' % (vobsub.group(1) if vobsub else '""') +
    # (depth: 1 where the folder of the item is the one whose content was set, 2 where that one is above it...)
    'static bool DoesNothing(const CFileItem& fileItem, bool singleShow, int iFound)\n{\n'
    '  Settings settings;\n  settings.parent_name = singleShow;\n  auto scraper = std::make_shared<Scraper>();\n'
    '  bool foundDirectly = false;\n' +
    cut(lookup, '    if (scraper->Content() == ContentType::TVSHOWS)\n', '    else if (scraper->Content() == ContentType::MOVIES ||') +
    cut(lookup, '    foundDirectly = (iFound == 1);', '\n') + '\n' +
    cut(window, '  if (scraper && scraper->Content() == ContentType::TVSHOWS && foundDirectly &&\n', '  CFileItem item(fileItem);\n') +
    '  return false;\n}\n' +
    'constexpr bool LAYOUT_TOLD = %s, REMOTE_FIRST = %s;\n' % (str(told).lower(), str(first).lower()), encoding='utf-8')
print('ok')
