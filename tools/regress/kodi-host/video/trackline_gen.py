#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The line of the log of a sound track, cut out of Kodi, for trackline_test.cpp."""
import re
import sys
from pathlib import Path

root, out = Path(sys.argv[1]), Path(sys.argv[2])
s = (root / 'xbmc/cores/VideoPlayer/VideoPlayerAudio.cpp').read_text(encoding='utf-8')


def cut(start, end):
    assert s.count(start) == 1, start
    a = s.index(start)
    return s[a:s.index(end, a)]


code = cut('const char* PassthroughCodecName(AVCodecID codec, int profile)\n{', 'std::string PassthroughRefusal(')
code += cut('bool IsDtsHd(int profile)\n{', '// Hades: a DTS track that is not sent')
code += cut('void LogSoundTrack(const CDVDStreamInfo& hints, bool passes, const std::string& why)\n{', '} // namespace\n')
# both ways to a new codec say it: a stream that opens, and one that is looked at again
assert s.count('  LogSoundTrack(hints, codec->NeedPassthrough(), why);\n') == 1
assert s.count('  LogSoundTrack(info, m_pAudioCodec->NeedPassthrough(),\n') == 1
# why a stream that opens is decoded, for a name that is said, and its value for each case
why = cut('      why = streamType == CAEStreamInfo::STREAM_TYPE_NULL\n', '      CLog::Log(')
code += ('static std::string Why(CAEStreamInfo::DataType streamType, bool decodeForDiscPip, bool syncKeeps, bool allowpassthrough)\n'
         '{\n  const CDVDStreamInfo hints{};\n  std::string why;\n' + why + '  return why;\n}\n')
settings = (root / 'xbmc/settings/Settings.h').read_text(encoding='utf-8')
names = re.findall(r'static constexpr auto (SETTING_(?:AUDIOOUTPUT|VIDEOPLAYER)\w+)\s*=\s*("[^"]*");', settings)
(out / 'trackline_cut.h').write_text(code, encoding='utf-8')
(out / 'trackline_settings.h').write_text(''.join('static constexpr auto %s = %s;\n' % n for n in names), encoding='utf-8')
print('ok')
