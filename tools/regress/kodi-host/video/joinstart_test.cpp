/*
 *  Copyright (C) 2026 LibreELEC Hades
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  A Blu-ray played from its menus, where the player opens its streams again for the next play item (joinstart_gen.py
 *  cuts the code out of Kodi). libbluray gives the sound of before a cut with the clip after it: with the streams that
 *  go on it is played in its place, and a demuxer opened for the play item begins at its IN time, as ever, and leaves out
 *  nothing else: no picture, nothing of the play items after it that the streams go on into, and nothing of a
 *  playlist played directly.
 */
#include "cores/VideoPlayer/DVDInputStreams/BlurayPreroll.h"
#include "cores/VideoPlayer/DVDInputStreams/BlurayTitleTime.h"

#include <cstdint>
#include <cstdio>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

static int failures = 0, checks = 0;
static void Check(bool ok, const std::string& what)
{
  ++checks;
  if (!ok)
    std::printf("FAIL: %s\n", what.c_str());
  failures += !ok;
}

struct Clip
{
  uint64_t in_time, start_time;
};
struct Title
{
  uint32_t clip_count;
  const Clip* clips;
};

class CDVDInputStreamBluray
{
public:
  uint64_t GetReadPos() const { return m_readPos; }
  std::optional<uint64_t> GetPresentationStart(uint64_t readPos) const;
  std::optional<uint64_t> GetOpenedStart(uint64_t readPos) const;
  void NavPlayItem(uint32_t item);

  bool m_navmode{true};
  uint64_t m_readPos{0};
  const Title* m_titleInfo{nullptr};
  mutable std::mutex m_navTimelineLock;
  KODI::BLURAYPREROLL::CPresentationStarts m_presentationStarts;
  KODI::BLURAYTIMELINE::CClipSpans m_playItemTimes, m_clipSpans;
  std::optional<KODI::BLURAYTIMELINE::ClipTime> m_navKept, m_navAnchor;
};

// of FFmpeg
constexpr int64_t AV_NOPTS_VALUE = INT64_MIN;
enum { AVMEDIA_TYPE_VIDEO, AVMEDIA_TYPE_AUDIO, AVMEDIA_TYPE_SUBTITLE };
struct AVRational
{
  int num, den;
};
struct AVCodecParameters
{
  int codec_type;
};
struct AVStream
{
  AVCodecParameters* codecpar;
  AVRational time_base;
};
static int64_t av_rescale_q(int64_t a, AVRational from, AVRational to)
{
  return a * from.num * to.den / (static_cast<int64_t>(from.den) * to.num);
}

class CDVDDemuxFFmpeg
{
public:
  bool IsBeforeBlurayStart(const AVStream* stream);
  uint64_t BlurayPacketPos(const CDVDInputStreamBluray& input);

  struct
  {
    struct
    {
      int stream_index{0};
      int64_t pos{-1}, pts{AV_NOPTS_VALUE};
    } pkt;
  } m_pkt;
  uint64_t m_blurayReadBase{0};
  std::map<int, uint64_t> m_blurayReadPos;
  CDVDInputStreamBluray* m_blurayItemInput{nullptr};
};

#include "joinstart_cut.h"

constexpr int64_t SECOND = 90000, MS = 90;
constexpr uint64_t IN_FIRST = 600 * SECOND, IN_SECOND = 604 * SECOND, IN_THIRD = 100 * SECOND;
constexpr uint64_t UNITS = 6144;

static AVCodecParameters video{AVMEDIA_TYPE_VIDEO}, sound{AVMEDIA_TYPE_AUDIO}, subtitles{AVMEDIA_TYPE_SUBTITLE};
static const Clip clips[] = {{IN_FIRST, 0}, {IN_SECOND, 4 * SECOND}, {IN_THIRD, 10 * SECOND}};
static const Title title{3, clips};

// a demuxer opened where the input is
struct Player
{
  CDVDInputStreamBluray input;
  CDVDDemuxFFmpeg demuxer;

  Player() { input.m_titleInfo = &title; }
  void Open()
  {
    demuxer = {};
    demuxer.m_blurayReadBase = input.m_readPos;
    demuxer.m_blurayItemInput = &input;
  }
  // a play item: its streams go on from the one before (kept) or are opened for it
  void Item(uint32_t item, bool kept)
  {
    if (kept)
      input.m_navKept = KODI::BLURAYTIMELINE::ClipTime{clips[item].in_time, clips[item].start_time};
    input.NavPlayItem(item);
    if (!kept)
      Open();
  }
  bool LeftOut(AVCodecParameters& of, int64_t pts, int64_t pos, AVRational base = {1, 90000})
  {
    const AVStream stream{&of, base};
    demuxer.m_pkt.pkt = {&of == &video ? 0 : &of == &sound ? 1 : 2, pos, pts};
    return demuxer.IsBeforeBlurayStart(&stream);
  }
};

int main()
{
  const int64_t in = static_cast<int64_t>(IN_SECOND);
  {
    Player p;
    p.input.m_readPos = UNITS;
    p.Item(0, false);
    Check(!p.LeftOut(sound, IN_FIRST, 192), "the first sound of the film is left out");
    p.input.m_readPos += 100 * UNITS;
    p.Item(1, false);
    Check(p.LeftOut(sound, in - 700 * MS, 192), "opened for it: the sound of 0.7 s before it is played");
    Check(p.LeftOut(sound, in - 1, 384), "opened for it: the sound just before it is played");
    Check(p.LeftOut(subtitles, in - 100 * MS, 384), "opened for it: a subtitle of before it is shown");
    Check(!p.LeftOut(sound, in, 576), "opened for it: its first sound is left out");
    Check(!p.LeftOut(sound, in + SECOND, 5760), "opened for it: its sound is left out");
    Check(!p.LeftOut(video, in - 80 * MS, 192), "opened for it: a picture for the ones after it is left out");
    Check(!p.LeftOut(sound, AV_NOPTS_VALUE, 576), "opened for it: a packet without a time is left out");
    Check(p.LeftOut(sound, in - 700 * MS, -1), "opened for it: a packet without a position is of another play item");
    Check(p.LeftOut(sound, (in - 700 * MS) * 300, 192, {1, 27000000}), "opened for it: the base of the time is not looked at");
    Check(!p.LeftOut(sound, (in + SECOND) / 90, 192, {1, 1000}), "opened for it: its sound is left out in a coarser base");
    // the third goes on from it: the first of its bytes are where the input read to
    p.input.m_readPos += 50 * UNITS;
    p.Item(2, true);
    const int64_t third = static_cast<int64_t>(IN_THIRD);
    Check(!p.LeftOut(sound, third - 700 * MS, 50 * UNITS + 192), "going on: the sound of before the cut is left out");
    Check(!p.LeftOut(subtitles, third - 700 * MS, 50 * UNITS + 192), "going on: a subtitle of before the cut is left out");
    Check(p.LeftOut(sound, in - 700 * MS, 192), "going on: a packet of the play item before is of the new one");
  }
  {
    Player p;
    p.input.m_navmode = false;
    p.Item(0, false);
    p.input.m_presentationStarts.Begin(UNITS, IN_SECOND);
    p.input.m_clipSpans.Begin(UNITS, std::nullopt);
    Check(!p.LeftOut(sound, in - 700 * MS, UNITS + 192), "played directly: the sound of before the cut is left out");
  }
  {
    // a clock that wraps between the sound and the cut
    static const Clip near[] = {{100, 0}};
    static const Title one{1, near};
    Player p;
    p.input.m_titleInfo = &one;
    p.Item(0, false);
    Check(p.LeftOut(sound, (INT64_C(1) << 33) - 200, 192), "the sound of before a clock that wraps is played");
    Check(!p.LeftOut(sound, (INT64_C(1) << 33) + 100, 192), "the sound after a clock that wraps is left out");
  }
  Check(ASKED, "the demuxer does not ask of every packet");
  std::printf("JOIN START %s: %d checks, %d failed\n", failures ? "FAILED" : "PASSED", checks, failures);
  return failures ? 1 : 0;
}
