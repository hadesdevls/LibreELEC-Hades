# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Exercise the actual decoding loop, stream matching and list entry formatting.
# The host supplies decoded pictures, the resource service and the overlay sink.
from pathlib import Path
import sys


def function(text, signature, indent=''):
    if text.count(signature) != 1:
        raise ValueError('expected one ' + signature)
    start = text.index(signature)
    return text[start:text.index('\n' + indent + '}\n', start) + len(indent) + 2] + '\n'


def main(tree, output):
    x = tree / 'xbmc'
    v = x / 'cores/VideoPlayer'
    vh = (v / 'VideoPlayer.h').read_text()
    vp = (v / 'VideoPlayer.cpp').read_text()
    sub = (v / 'VideoPlayerSubtitle.cpp').read_text()
    ui = (x / 'video/VideoStreamSelect.cpp').read_text()
    identity = function(vh, '  bool IsCurrent(const CCurrentStream& current) const', '  ')
    body = [function(sub, 'bool CVideoPlayerSubtitle::DecodePacket('),
            function(vp, 'bool CSelectionStreams::MarkForcedPgs('),
            function(ui, 'SubtitleStreamInfoExt::SubtitleStreamInfoExt(')]
    with (output / 'identity.inc').open('w') as file:
        file.write(identity)
    with (output / 'pgs.inc').open('w') as file:
        file.write('\n'.join(body))


if __name__ == '__main__':
    main(Path(sys.argv[1]), Path(sys.argv[2]))
