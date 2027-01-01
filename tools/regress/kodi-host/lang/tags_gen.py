# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# tags_gen.py <Kodi tree> <folder>: for lang/tags_test.cpp, as they are in the tree: what xbmc/Util.cpp reads of the name
# of a subtitle (util.inc), the names of its own test (names.inc) and what the demuxer takes for the language of a track
# (track.inc)
import pathlib
import sys

tree, to = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])


def piece(name, start, end, of=1):
    source = (tree / name).read_text(encoding='utf-8')
    if source.count(start) != of:
        sys.exit(f'tags_gen.py: {name}: {source.count(start)} of {start!r}, not {of}')
    at = source.index(start)
    return source[at:source.index(end, at) + len(end)]


util = piece('xbmc/Util.cpp', 'namespace\n{\n//! Matched case-insensitively against filename tokens', '\n  return info;\n}\n')
(to / 'util.inc').write_text(util, encoding='utf-8')
(to / 'names.inc').write_text(piece('xbmc/test/TestUtil.cpp', 'const TestExternalStreamData ExternalStreams[] = {', '\n};\n'),
                              encoding='utf-8')
track = piece('xbmc/cores/VideoPlayer/DVDDemuxers/DVDDemuxFFmpeg.cpp',
              '    if (langTag)\n    {\n      // A transport stream can carry', '\n    if (stream->type != StreamType::NONE &&')
(to / 'track.inc').write_text(track[:track.rindex('\n    if (')] + '\n', encoding='utf-8')
if '    track["g"] = info.language.WithoutExtlangPrefix();\n' not in (tree / 'xbmc/network/hadesweb/WebFilm.cpp').read_text(
        encoding='utf-8'):
    sys.exit('tags_gen.py: WebFilm.cpp: the page is not given the tag that Intl.DisplayNames knows')
