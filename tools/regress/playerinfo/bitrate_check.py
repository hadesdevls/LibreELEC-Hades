#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Check the divisors at the display sites. Never evaluate Kodi source."""
from pathlib import Path
import sys


def correct(source, prefix, divisor):
    return source.count(prefix) == 1 and prefix + divisor in source


def check():
    tree = Path(sys.argv[1]) / 'xbmc'
    label = (tree / 'guilib/guiinfo/PlayerGUIInfo.cpp').read_text()
    page = (tree / 'windowing/gbm/WinSystemGbmGLESContext.cpp').read_text()
    player = tree / 'cores/VideoPlayer'
    audio = (player / 'VideoPlayerAudio.cpp').read_text()
    video = (player / 'VideoPlayerVideo.cpp').read_text()
    sites = [
        (label, 'GetAudioLiveBitRate() / ', '1000);'),
        (label, 'GetVideoLiveBitRate() / ', '1000000.0);'),
        (page, 'info["hades.audio.bitrate"] = std::to_string(bitrate / ', '1000);'),
        (page, 'info["hades.video.bitrate"] = StringUtils::Format("{:.1f}", bitrate / ', '1000000.0);'),
        (page, 'info["hades.video.avgbitrate"] = StringUtils::Format("{:.1f}", bitrate / ', '1000000.0);'),
        (audio, 'm_audioStats.GetBitrate() / ', '1000.0;'),
        (video, 'static_cast<double>(GetVideoBitrate()) / ', '1000000.0;'),
    ]
    for source, prefix, divisor in sites:
        text = prefix + divisor
        binary = text.replace('1000000', '1048576').replace('1000', '1024')
        if not correct(source, prefix, divisor) or correct(source.replace(text, binary), prefix, divisor):
            sys.exit('FAIL: expected one decimal conversion at ' + prefix)
    print(f'BITRATES PASSED: {len(sites)} decimal conversions, {len(sites)} binary substitutions rejected')


if __name__ == '__main__':
    check()
