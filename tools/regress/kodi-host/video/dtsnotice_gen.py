#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""What the player says of a DTS track that is not passed through, cut out of Kodi, for dtsnotice_test.cpp."""
import re
import sys
from pathlib import Path

root, out = Path(sys.argv[1]), Path(sys.argv[2])
s = (root / 'xbmc/cores/VideoPlayer/VideoPlayerAudio.cpp').read_text(encoding='utf-8')
start, end = 'std::string PassthroughRefusal(AVCodecID codec, int profile)\n{', '// Hades: all that decides how the track goes out'
assert s.count(start) == 1 and s.count(end) == 1
# both ways to a new codec say it: a stream that opens, and one that is looked at again
assert re.search(r'if \(hints\.codec == AV_CODEC_ID_DTS\)\n\s*TellDtsRefused\(hints\.profile, allowpassthrough, codec->NeedPassthrough\(\)\);', s)
assert re.search(r'if \(info\.codec == AV_CODEC_ID_DTS\)\n\s*TellDtsRefused\(info\.profile, allowpassthrough, m_pAudioCodec->NeedPassthrough\(\)\);', s)
settings = (root / 'xbmc/settings/Settings.h').read_text(encoding='utf-8')
names = re.findall(r'static constexpr auto (SETTING_AUDIOOUTPUT\w+)\s*=\s*("[^"]*");', settings)
(out / 'dtsnotice_cut.h').write_text(s[s.index(start):s.index(end)], encoding='utf-8')
(out / 'dtsnotice_settings.h').write_text(''.join('static constexpr auto %s = %s;\n' % n for n in names), encoding='utf-8')
# the texts that are shown have their strings
po = (root / 'addons/resource.language.en_gb/resources/strings.po').read_text(encoding='utf-8')
texts = dict(re.findall(r'msgctxt "#(\d+)"\nmsgid "((?:[^"\\]|\\.)*)"', po))
(out / 'dtsnotice_texts.h').write_text('static std::map<int, std::string> TEXTS{%s};\n' % ','.join(
    '{%d, "%s"}' % (n, texts.get(str(n), '')) for n in range(67547, 67553)), encoding='utf-8')
print('ok')
