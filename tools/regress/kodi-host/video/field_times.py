#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The two pictures that a deinterlacer makes of a frame, evenly apart (RepeatedField.h, CFieldTimes): the lines of Kodi
that time them, cut out of the decoder and of the player, over streams whose measured rate becomes the one of the fields.

usage: field_times.py <Kodi's tree>"""
import subprocess
import sys
import tempfile
from pathlib import Path

root = Path(sys.argv[1]) / 'xbmc/cores/VideoPlayer'


def between(path, first, last):
    text = (root / path).read_text(encoding='utf-8')
    assert text.count(first) == 1, (path, first, text.count(first))
    i = text.index(first)
    return text[i:text.index(last, i) + len(last)]


decoder = between('DVDCodecs/Video/DVDVideoCodecFFmpeg.cpp', '  int64_t bpts = m_pFrame->best_effort_timestamp;\n',
                  '    m_decoderPts = pVideoPicture->pts;\n')
player = between('VideoPlayerVideo.cpp', '    auto timing = KODI::VIDEOPLAYER::PictureTimeOf(\n',
                 '      pts += m_picture.iDuration * m_speed / abs(m_speed);\n')
header = (root / 'RepeatedField.h').read_text(encoding='utf-8')

TEST = r'''
#include "FilmTimer.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

constexpr int64_t AV_NOPTS_VALUE = INT64_MIN;
constexpr double DVD_NOPTS_VALUE = -4503599627370496.0;
constexpr int DVD_TIME_BASE = 1000000, AV_TIME_BASE = 1000000;
struct AVRational { int num, den; };
struct Link { AVRational time_base; };
struct Filter { Link link; Link* outputs[1] = {&link}; };
struct Frame { int64_t best_effort_timestamp, pts; };
struct VideoPicture { double pts, dts, iRepeatPicture, iDuration, fieldTime; };
static AVRational av_buffersink_get_time_base(const Filter* f) { return f->link.time_base; }
static int64_t av_rescale_q(int64_t a, AVRational from, AVRational to)
{
  return std::llround(static_cast<double>(a) * from.num * to.den / from.den / to.num);
}

struct Decoder
{
  Filter in{{{1, 1}}}, out{{{1, 2}}};
  Filter *m_pFilterIn = &in, *m_pFilterOut = &out;
  bool m_pFilterGraph = true;
  Frame frame{}, *m_pFrame = &frame;
  double m_decoderPts = DVD_NOPTS_VALUE;
  KODI::VIDEOPLAYER::CFieldTimes m_fieldTimes;
  void Picture(VideoPicture* pVideoPicture, int64_t effort, int64_t filtered)
  {
    frame = {effort, filtered};
    *pVideoPicture = {DVD_NOPTS_VALUE, DVD_NOPTS_VALUE, 0.0, 0.0, 0.0};
@DECODER@
  }
};

struct Player
{
  KODI::VIDEOPLAYER::CFilmTimer m_filmTimer;
  std::optional<double> m_framePts;
  double pts = 0.0, rate = 25.0;
  bool m_softTelecine = false, m_filmCadence = false;
  int m_speed = 1000;
  double Show(VideoPicture m_picture)
  {
    bool hasTimestamp = true, asFilm = false;
    const bool atFilmPace = false;
    m_picture.iDuration = DVD_TIME_BASE / rate;
    if (m_picture.dts == DVD_NOPTS_VALUE && m_picture.pts == DVD_NOPTS_VALUE)
      hasTimestamp = false;
    else
      pts = m_picture.pts;
@PLAYER@
    return m_picture.pts;
  }
};

static int checks = 0, failed = 0;
static void Check(bool ok, const std::string& what)
{
  ++checks;
  failed += !ok;
  if (!ok)
    std::printf("FAIL: %s\n", what.c_str());
}

// frames of `frame` us, each as two pictures; the player takes the rate for `before` and, from picture `from` on, for `after`
static double Worst(double frame, double before, double after, int from, bool timed = true, int gap = -1, double speed = 1)
{
  Decoder decoder;
  Player player;
  player.m_speed = static_cast<int>(1000 * speed);
  std::vector<double> times;
  double worst = 0.0, at = 7000000.0;
  for (int i = 0; i < 200; ++i)
  {
    const double next = at + (i == gap ? 40 * frame : frame);
    for (int second = 0; second < 2; ++second)
    {
      VideoPicture picture;
      const auto now = std::llround(at), then = std::llround(next);
      decoder.Picture(&picture, now, !timed && i > 3 ? AV_NOPTS_VALUE : second ? now + then : 2 * now);
      player.rate = static_cast<int>(times.size()) >= from ? after : before;
      times.push_back(player.Show(picture));
      const double ideal = at + second * frame / 2;
      worst = std::max(worst, std::abs(times.back() - ideal));
    }
    at = next;
  }
  return worst;
}

int main()
{
  Check(Worst(40000, 25, 25, 0) < 2, "25 frames: a field after the first");
  Check(Worst(40000, 25, 50, 170) < 2, "the rate measured is that of the fields: the same");
  Check(Worst(40000, 50, 50, 0) < 2, "the stream says that of the fields: the same");
  Check(Worst(1001000 / 30.0, 30000 / 1001.0, 60000 / 1001.0, 170) < 2, "29.97 frames");
  Check(Worst(1001000 / 24.0, 24000 / 1001.0, 48000 / 1001.0, 170) < 2, "23.976 frames");
  Check(Worst(40000, 25, 50, 170, false) < 2, "a deinterlacer that stops giving times: as the last ones");
  Check(Worst(40000, 25, 50, 170, true, 100) < 2, "a stretch missing: the second one does not wait for half of it");
  Check(Worst(40000, 25, 50, 170, true, -1, 2) < 2, "at another speed: the times of the stream");
  Check(Worst(40000, 25, 50, 170, true, -1, -2) < 2, "backwards: the times of the stream");
  // without a deinterlacer that times them, as before
  {
    Decoder decoder;
    decoder.m_pFilterGraph = false;
    Player player;
    VideoPicture picture;
    decoder.Picture(&picture, 80000, AV_NOPTS_VALUE);
    player.Show(picture);
    decoder.Picture(&picture, 80000, AV_NOPTS_VALUE);
    Check(picture.fieldTime == 0.0 && std::abs(player.Show(picture) - 100000.0) < 1, "no time of its own: half a picture");
  }
  std::printf("%d checks, %d failed\n", checks, failed);
  return failed ? 1 : 0;
}
'''

CHANGES = {
    'field-by-the-rate': ('player', '&& m_framePts)', '&& m_framePts && m_speed == 0)'),
    'field-of-the-gap': ('header', 'field <= MOST', 'field <= 1e9'),
    'field-forgotten': ('header', '    return m_field;\n', '    return time ? m_field : 0.0;\n'),
    'field-in-the-units-of-the-filter': ('decoder', 'm_pFilterIn->outputs[0]->time_base', 'AVRational{1, 2}'),
    'field-from-the-guess': ('player', '*m_framePts + m_picture.fieldTime,', 'timing.pts + m_picture.fieldTime,'),
}


def run(work, name=''):
    parts = {'decoder': decoder, 'player': player, 'header': header}
    if name:
        part, a, b = CHANGES[name]
        assert parts[part].count(a) == 1, (name, parts[part].count(a))
        parts[part] = parts[part].replace(a, b)
    folder = work / (name or 'as-it-is')
    folder.mkdir(exist_ok=True)
    (folder / 'RepeatedField.h').write_text(parts['header'], encoding='utf-8')
    (folder / 'FilmTimer.h').write_text((root / 'FilmTimer.h').read_text(encoding='utf-8'), encoding='utf-8')
    (folder / 't.cpp').write_text(TEST.replace('@DECODER@', parts['decoder']).replace('@PLAYER@', parts['player']), encoding='utf-8')
    subprocess.run(['g++', '-std=c++20', '-O1', '-Wall', '-Wextra', '-fsanitize=address,undefined', '-I', str(folder),
                    str(folder / 't.cpp'), '-o', str(folder / 't')], check=True)
    out = subprocess.run([str(folder / 't')], capture_output=True, text=True)
    return out.returncode, out.stdout


with tempfile.TemporaryDirectory() as folder:
    bad, said = run(Path(folder))
    if bad:
        sys.exit(said)
    for change in CHANGES:
        code, seen = run(Path(folder), change)
        if code != 1 or 'FAIL: ' not in seen:
            sys.exit('a change goes unseen: ' + change)
    print('the two pictures of a frame: %s; %d changes seen' % (said.strip(), len(CHANGES)))
