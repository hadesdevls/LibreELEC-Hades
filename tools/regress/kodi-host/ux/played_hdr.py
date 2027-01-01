#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""played_hdr.py <kodi>: what is shown of the HDR of the video that plays (VideoPlayer.HdrType) is what its pictures say, as
the library keeps it: HDR10+ is in the pictures of a stream that says HDR10. With OfPlayback() (utils/LibraryHdr.h) and
CProcessInfo, which learns it and has the labels read again, and with the source of who asks. What the stream itself says
(VideoStreamInfo::hdrType), which decides how it is played, stays as it is. Each change listed below has to be seen."""
from pathlib import Path
import re
import subprocess
import sys
import tempfile

KODI = Path(sys.argv[1])
CODE = r'''
#include "utils/LibraryHdr.h"
#include <cstdio>
#include <mutex>
struct Cache { int told = 0; void SignalVideoInfoChange() { ++told; } };
struct CProcessInfo
{
  void NoteVideoDVELType(const std::string& elType);
  void NoteVideoHdr10Plus();
  void NoteVideoTransfer(int transfer);
  std::mutex m_videoCodecSection;
  std::string m_videoDVELType;
  bool m_videoHdr10Plus = false;
  int m_videoTransfer = -1;
  Cache* m_dataCache = nullptr;
};
//KODI
int main()
{
  int bad = 0;
  const auto is = [&](bool ok, const char* what) { if (!ok) { ++bad; std::printf("  %s\n", what); } };
  const struct { const char* stream; bool plus; int transfer; const char* said; } OF[] = {
    {"hdr10", false, 16, "hdr10"}, {"hdr10", true, 16, "hdr10plus"}, {"hdr10plus", false, 16, "hdr10plus"}, {"hlg", false, 18, "hlg"},
    {"dolbyvision", true, 16, "dolbyvision"}, {"", false, -1, ""}, {"", false, 1, ""}, {"", false, 16, "hdr10"}, {"", true, 16, "hdr10plus"},
    {"", false, 18, "hlg"}, {"hdr10", false, -1, "hdr10"}};
  for (const auto& one : OF)
    is(KODI::UTILS::LIBRARYHDR::OfPlayback(one.stream, "", false, one.plus, one.transfer).type == one.said, one.said);
  Cache cache;
  CProcessInfo info;
  info.m_dataCache = &cache;
  // (each picture tells it, and the labels are read again only when something is new)
  for (int picture = 0; picture < 50; ++picture)
  {
    info.NoteVideoTransfer(16);
    if (picture >= 10)
      info.NoteVideoHdr10Plus();
    if (picture >= 20)
      info.NoteVideoDVELType(picture < 30 ? "MEL" : picture < 40 ? "FEL" : "MEL");
  }
  is(cache.told == 4, "told more or less than once each");
  is(info.m_videoHdr10Plus && info.m_videoTransfer == 16 && info.m_videoDVELType == "FEL", "what is known at the end");
  std::printf("Wrong: %d\n", bad);
  return bad != 0;
}
'''
CHANGES = [('info', '    if (m_videoHdr10Plus)\n      return;\n', ''), ('info', '    m_videoHdr10Plus = true;\n', ''),
           ('info', 'if (m_videoTransfer >= 0 || transfer < 0)\n      return;', ''), ('info', 'm_videoDVELType == "FEL" || ', ''),
           ('hdr', 'hdr10Plus || streamType == HDR10_PLUS ? HDR10_PLUS', 'streamType == HDR10_PLUS ? HDR10_PLUS'),
           ('hdr', 'hdr.type = hdr10Plus ? HDR10_PLUS : HDR10;', 'hdr.type = HDR10;')]


def read(path):
    return (KODI / 'xbmc' / path).read_text(encoding='utf-8')


def body(text, start):
    at = text.index(start)
    return text[at:text.index('\n}\n', at) + 3]


def run(change, folder):
    text = {'info': ''.join(body(read('cores/VideoPlayer/Process/ProcessInfo.cpp'), 'void CProcessInfo::NoteVideo' + one)
                            for one in ('DVELType(', 'Hdr10Plus(', 'Transfer(')), 'hdr': read('utils/LibraryHdr.h')}
    if change:
        assert text[change[0]].count(change[1]) == 1, change
        text[change[0]] = text[change[0]].replace(*change[1:])
    (folder / 'utils').mkdir(parents=True)
    (folder / 'utils/LibraryHdr.h').write_text(text['hdr'], encoding='utf-8')
    subprocess.run(['g++', '-std=c++20', '-O0', '-w', '-I', folder, '-x', 'c++', '-', '-o', folder / 't'], text=True, check=True,
                   input=CODE.replace('//KODI', text['info']))
    return subprocess.run([folder / 't'], text=True, capture_output=True, timeout=20)


def asked():
    """Who asks: the label with all of it, and the player that gives it without touching what the stream says"""
    wrong = []
    label = read('guilib/guiinfo/VideoGUIInfo.cpp')
    label = label[label.index('    case VIDEOPLAYER_HDR_TYPE:'):label.index('    case VIDEOPLAYER_HDR_DETAIL:')]
    if not re.search(r'LIBRARYHDR::OfPlayback\(.*hdrType\), .*av\.video\.hdr10Plus,\s*av\.video\.transfer\)\s*\.type;', label, re.S):
        wrong.append('the label does not ask what the pictures said')
    player = body(read('cores/VideoPlayer/VideoPlayer.cpp'), 'void CVideoPlayer::ReadVideoStream(')
    for part in ('if (streamId == m_content.m_videoIndex)', 'info.hdr10Plus = m_processInfo->GetVideoHdr10Plus();',
                 'info.transfer = m_processInfo->GetVideoTransfer();'):
        if part not in player:
            wrong.append('the player does not say: ' + part)
    if re.findall(r'info\.hdrType = (.*);', player) != ['s.hdrType']:
        wrong.append('what the stream says is no longer as it says it')
    # (the badge of the player information and the readers of its picture, on a display that is not sent HDR10+ too)
    panel = read('windowing/gbm/WinSystemGbmGLESContext.cpp')
    known = 'const bool hdr10Plus = stream.hdr10Plus || info["hades.video.hdr10plus"] == "yes";'
    if 'player->GetVideoStreamInfo(CURRENT_STREAM, stream);\n    ' + known not in panel or \
            len(re.findall(r'(?:VideoBadge|PictureDetails)\(\s*hdrType, hdr10Plus, profile, compat, ', panel)) != 2:
        wrong.append('the player information does not say HDR10+ as the label does')
    return wrong


with tempfile.TemporaryDirectory() as work:
    whole = run(None, Path(work) / 'whole')
    print(whole.stdout, end='')
    wrong = asked()
    for line in wrong:
        print('  ' + line)
    caught = sum(run(one, Path(work) / str(n)).returncode == 1 for n, one in enumerate(CHANGES))
    print(f'Changes caught: {caught}/{len(CHANGES)}')
    sys.exit(bool(whole.returncode or wrong or caught != len(CHANGES)))
