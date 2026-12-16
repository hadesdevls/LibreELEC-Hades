// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// titleshift_test.cpp (2.0, issue #52: "a subtitle file runs early on a Blu-ray played from its menus"): the lines
// of a subtitle file drawn at the time of the title, with the parts of the tree that do it: the play item of each
// byte read (BlurayTitleTime.h, CClipSpans), the time of a packet on the title less the time it was given
// (TitleShift()) and the shift of each part of the player's time (PtsOffsetHistory.h, CTitleShift); around them, a
// model of the player as CVideoPlayer has them: the demuxer gives the packets on the clock of their clip (from the
// disc's menus: ConvertTimestamp() takes no start off) or on the title's (played directly: ConvertBlurayTimestamps(),
// a picture just before the start put at it); the player takes an offset off where the times jump by more than a
// second (CheckContinuity(): the packet put at the end of the last one, plus what the audio adds), reads 1, 3 or 8 s
// ahead of what is shown and tells the shift of each video packet it reads (not of a picture before the IN time,
// which is not presented); each picture shown asks for its shift with the time of the clock (PlayLoop()) and libass
// draws the file at the picture's time plus that shift (CDVDSubtitlesLibass::RenderImage()). The line drawn must be
// the line of the picture's time in the title, within half a millisecond:
//  - from the menus, a play item whose IN time is 601.4 s on the clock of its clip (the disc of the QEMU run, where
//    the lines came 601.4 s early): the log tells the shift once;
//  - three play items whose clocks jump back and forward (the player corrects the jumps), with and without a few ms
//    more at a join; two joins the player does not correct (steps under a second: +0.332 and -0.159 s, where a
//    picture of the overlap before the backward step may take the step);
//  - a seek back and one forward after the jumps were read; a clip whose clock wraps at 2^33, unwrapped by FFmpeg
//    or not;
//  - played directly (packets on the title's time already): no shift and nothing told, as before;
//  - a file that is not a Blu-ray after one from the menus: no shift.
// The model is shown to need each part: the latest shift alone is wrong while a join read ahead is not shown yet, a
// picture before the IN time would be told where played directly, and without Forget() the next file keeps the
// shift. And the source of the tree: where the shift is set, told, asked for, drawn with, heard by the speech sync
// of subtitles and forgotten.
// Built with -DOLD_RULE the lines are drawn at the player's time, as before, which must fail.
// Prints FAIL lines, then "TITLE-SHIFT PASSED|FAILED (<n> failed)".
#include "cores/VideoPlayer/DVDInputStreams/BlurayTitleTime.h"
#include "cores/VideoPlayer/PtsOffsetHistory.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace
{
int failures = 0;
void check(bool ok, const std::string& what)
{
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  if (!ok)
    ++failures;
}
std::string Read(const std::string& rel)
{
  std::ifstream in(std::string(KODI_TREE) + "/" + rel);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}
int Count(const std::string& text, const std::string& what)
{
  int n = 0;
  for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + 1))
    ++n;
  return n;
}
//! the body of a function of a file: from its definition to the first line that closes it
std::string Body(const std::string& text, const std::string& definition)
{
  const size_t at = text.find(definition);
  if (at == std::string::npos)
    return {};
  const size_t end = text.find("\n}\n", at);
  return text.substr(at, end == std::string::npos ? std::string::npos : end - at);
}

namespace T = KODI::BLURAYTIMELINE;
namespace P = KODI::VIDEOPLAYER::PTS_OFFSET;

constexpr double TB = 1000000.0; // DVD_TIME_BASE
constexpr double MS = TB / 1000.0;
constexpr double FD = TB * 1001.0 / 24000.0; // a frame at 23.976
constexpr int64_t WRAP = INT64_C(1) << 33;

enum class Mode
{
  MENUS, // from the disc's menus: the clock of the clip
  DIRECT, // played directly: the title's time
  NOT_BLURAY, // a file whose times are its own
};

//! a play item: its IN time on the clock of its clip and its length (s); at a jump the player corrects, what the
//! correction puts after the end of the last packet (the end of the audio, a few ms later)
struct Item
{
  double in;
  double len;
  double after{0.0};
};

struct Packet
{
  size_t item{0};
  double title{0.0}; // its time in the title
  double dts{0.0}; // the player's time
  double shift{NAN}; // CVideoPlayer::TitleShiftOf(): DemuxPacket::titleShift plus m_ptsOffset
  bool decodeOnly{false}; // before the IN time
  double slack{0.0}; // in the overlap before a backward step the player keeps: the step
};

//! the input stream, the demuxer and the reading side of the player
struct Reader
{
  std::vector<Item> items;
  Mode mode{Mode::MENUS};
  bool unwrapped{true}; // FFmpeg unwraps the 33-bit clock of the stream (pts_wrap_reference)
  int preroll{0}; // pictures before the IN time of each play item (decoded, not presented)
  double offset{0.0}; // m_offset_pts
  T::CClipSpans spans; // CDVDInputStreamBluray::m_playItemTimes
  uint64_t pos{0};

  double Start(size_t i) const
  {
    double s = 0.0;
    for (size_t k = 0; k < i; ++k)
      s += items[k].len;
    return s;
  }

  //! every packet from the time `from` of the title on (the start, or a seek: what was read before is flushed) as
  //! the player has it after CheckContinuity()
  std::vector<Packet> ReadFrom(double from)
  {
    std::vector<Packet> out;
    double lastEnd = NAN;
    bool first = true;
    for (size_t i = 0; i < items.size(); ++i)
    {
      const double start = Start(i);
      const double end = start + items[i].len;
      if (end <= from)
        continue;
      const int64_t in90 = std::llround(items[i].in * 90000.0);
      const int64_t start90 = std::llround(start * 90000.0);
      std::optional<T::ClipTime> time;
      if (mode != Mode::NOT_BLURAY)
        time = T::ClipTime{static_cast<uint64_t>(in90), static_cast<uint64_t>(start90)};
      if (first)
        spans.Restart(pos, time);
      else
        spans.Begin(pos, time);
      const int k0 = first && from > start ? static_cast<int>(std::ceil((from - start) * TB / FD - 1e-9)) : -preroll;
      first = false;
      const size_t itemFirst = out.size();
      for (int k = k0; start * TB + k * FD < end * TB - 1.0; ++k)
      {
        // its timestamp on the clock of its clip (90 kHz, rounded as a muxer rounds) and its time in the title
        const int64_t rel = std::llround(k * FD * 90000.0 / TB);
        int64_t ts = in90 + rel;
        if (!unwrapped)
          ts &= WRAP - 1;
        Packet p;
        p.item = i;
        p.title = (static_cast<double>(start90) + static_cast<double>(rel)) * TB / 90000.0;
        p.decodeOnly = k < 0;
        double given = 0.0;
        switch (mode)
        {
          case Mode::MENUS:
            given = static_cast<double>(ts) * TB / 90000.0;
            break;
          case Mode::DIRECT:
            given = p.title;
            if (given < 0.0 && given + 0.5 * TB > 0.0)
              given = 0.0;
            break;
          case Mode::NOT_BLURAY:
            given = p.title;
            break;
        }
        // the demuxer: the play item of the packet's bytes
        double titleShift = NAN;
        if (const auto clip = spans.At(pos); clip && mode != Mode::NOT_BLURAY)
          titleShift = T::TitleShift(ts, given, static_cast<int64_t>(clip->inTime),
                                     static_cast<int64_t>(clip->startTime), 1, 90000, 33, TB);
        ++pos;
        // the player: UpdateCorrection() with the offset, then CheckContinuity()
        double ptsOffset = offset;
        p.dts = given - offset;
        if (!std::isnan(lastEnd) && (p.dts > lastEnd + 1000.0 * MS || p.dts + 1000.0 * MS < lastEnd))
        {
          const double correction = p.dts - (lastEnd + items[i].after * TB);
          offset += correction;
          ptsOffset += correction;
          p.dts -= correction;
        }
        lastEnd = p.dts + FD;
        if (!std::isnan(titleShift))
          p.shift = titleShift + ptsOffset;
        out.push_back(p);
      }
      // a backward step the player keeps: the pictures of the play item before, at the times of this one
      if (itemFirst > 0)
      {
        double firstDts = NAN;
        for (size_t k = itemFirst; k < out.size(); ++k)
          if (!out[k].decodeOnly)
          {
            firstDts = out[k].dts;
            break;
          }
        const double prevEnd = out[itemFirst - 1].dts + FD;
        if (!std::isnan(firstDts) && firstDts < prevEnd)
          for (size_t k = itemFirst; k-- > 0 && out[k].item == i - 1;)
            if (out[k].dts >= firstDts)
              out[k].slack = prevEnd - firstDts;
      }
    }
    return out;
  }
};

struct Result
{
  int frames{0};
  int wrong{0};
  int latestWrong{0}; // with the latest shift alone
  int overlap{0};
  double worst{0.0};
  std::vector<double> told; // the shifts the log told
};

//! The player shows the packets, reading `ahead` seconds ahead, up to the time `until` of the title (or all)
void Show(const std::vector<Packet>& packets,
          double ahead,
          P::CTitleShift& shifts,
          double& told,
          Result& r,
          double until = INFINITY,
          bool guard = true)
{
  const size_t aheadN = static_cast<size_t>(std::llround(ahead * TB / FD));
  size_t read = 0;
  double latest = 0.0;
  for (size_t i = 0; i < packets.size(); ++i)
  {
    if (packets[i].title >= until * TB)
      break;
    while (read < packets.size() && read <= i + aheadN)
    {
      const Packet& p = packets[read++];
      if (!std::isnan(p.shift) && (!guard || !p.decodeOnly))
      {
        shifts.Note(p.dts, p.shift, MS);
        latest = p.shift;
        if (std::abs(p.shift - told) >= 40.0 * MS)
        {
          told = p.shift;
          r.told.push_back(p.shift);
        }
      }
    }
    const Packet& p = packets[i];
    if (p.decodeOnly)
      continue;
    const double clock = p.dts;
#ifdef OLD_RULE
    const double drawn = clock;
#else
    const double drawn = clock + shifts.At(clock);
#endif
    const double error = std::abs(drawn - p.title);
    ++r.frames;
    if (p.slack > 0.0)
      ++r.overlap;
    if (error > 0.5 * MS + p.slack)
      ++r.wrong;
    r.worst = std::max(r.worst, error - p.slack);
    if (std::abs(clock + latest - p.title) > 0.5 * MS + p.slack)
      ++r.latestWrong;
  }
}

std::string Describe(const Result& r)
{
  char b[200];
  std::snprintf(b, sizeof(b), "%d of %d pictures with the wrong line (worst %.3f s off)", r.wrong, r.frames,
                r.worst / TB);
  return b;
}

//! a whole playback from the start, as a new file
Result Play(Reader reader, double ahead, P::CTitleShift& shifts, bool guard = true)
{
  shifts.Forget();
  double told = 0.0;
  Result r;
  Show(reader.ReadFrom(0.0), ahead, shifts, told, r, INFINITY, guard);
  return r;
}

const std::vector<Item> ONE{{601.4, 60.0}};
// three clips whose clocks jump: back (10 s) and forward (3600 s)
std::vector<Item> Jumps(double after) { return {{601.4, 60.0}, {10.0, 60.0, after}, {3600.0, 30.0, after}}; }
// the same clip on: a step of +0.332 s, then one of -0.159 s, both kept by the player
const std::vector<Item> STEPS{{601.4, 60.0}, {661.4 + 0.332, 60.0}, {661.4 + 0.332 + 60.0 - 0.159, 30.0}};

} // namespace

int main()
{
#ifdef OLD_RULE
  std::printf("the rule before (OLD_RULE: the lines at the player's time): it must fail\n");
#endif
  P::CTitleShift shifts;

  // from the menus, one play item
  {
    Reader reader;
    reader.items = ONE;
    reader.preroll = 12;
    const Result r = Play(reader, 3.0, shifts);
    check(r.frames > 1400 && r.wrong == 0, "from the menus, IN at 601.4 s of its clip: " + Describe(r));
    check(r.told.size() == 1 && std::abs(r.told[0] + 601.4 * TB) < 0.5 * MS,
          "the log tells the shift once, -601.4 s (" + std::to_string(r.told.size()) + " told)");
  }

  // from the menus, three clips whose clocks jump, read 1, 3 and 8 s ahead
  for (const double after : {0.0, 0.021})
    for (const double ahead : {1.0, 3.0, 8.0})
    {
      Reader reader;
      reader.items = Jumps(after);
      reader.preroll = 12;
      const Result r = Play(reader, ahead, shifts);
      char what[120];
      std::snprintf(what, sizeof(what), "from the menus, jumps back and forward (+%.0f ms at the joins), read %.0f s ahead: ",
                    after * 1000.0, ahead);
      check(r.frames > 3500 && r.wrong == 0, what + Describe(r));
      if (after > 0.0 && ahead == 3.0)
        check(r.latestWrong > 0, "(the model needs the history: the latest shift alone, " +
                                     std::to_string(r.latestWrong) + " pictures wrong)");
    }

  // from the menus, two steps the player keeps
  {
    Reader reader;
    reader.items = STEPS;
    reader.preroll = 12;
    const Result r = Play(reader, 3.0, shifts);
    check(r.frames > 3500 && r.wrong == 0, "from the menus, steps of +0.332 and -0.159 s kept: " + Describe(r));
    check(r.overlap > 0 && r.overlap <= 5,
          "only the overlap before the backward step may take it (" + std::to_string(r.overlap) + " pictures)");
  }

  // seeks: back into the first clip and forward into the third, after the jumps were read
  {
    Reader reader;
    reader.items = Jumps(0.021);
    reader.preroll = 12;
    shifts.Forget();
    double told = 0.0;
    Result r;
    Show(reader.ReadFrom(0.0), 3.0, shifts, told, r, 70.0);
    shifts.Anew(); // the flush of the seek
    Show(reader.ReadFrom(30.0), 3.0, shifts, told, r, 50.0);
    shifts.Anew();
    Show(reader.ReadFrom(130.0), 3.0, shifts, told, r);
    check(r.frames > 2500 && r.wrong == 0, "seeks back and forward over the jumps: " + Describe(r));
  }

  // a clip whose clock wraps at 2^33 within the play item, unwrapped by FFmpeg or not
  for (const bool unwrapped : {true, false})
  {
    Reader reader;
    reader.items = {{static_cast<double>(WRAP) / 90000.0 - 10.0, 60.0}};
    reader.unwrapped = unwrapped;
    const Result r = Play(reader, 3.0, shifts);
    check(r.frames > 1400 && r.wrong == 0,
          std::string("a clock that wraps at 2^33 (") + (unwrapped ? "unwrapped" : "not unwrapped") + "): " + Describe(r));
  }

  // played directly: on the title's time already
  {
    Reader reader;
    reader.items = Jumps(0.021);
    reader.mode = Mode::DIRECT;
    reader.preroll = 12;
    const Result r = Play(reader, 3.0, shifts);
    check(r.frames > 3500 && r.wrong == 0 && r.told.empty(),
          "played directly: " + Describe(r) + ", " + std::to_string(r.told.size()) + " told");
    const Result unguarded = Play(reader, 3.0, shifts, false);
    check(!unguarded.told.empty(), "(the model needs the guard: the pictures before IN, put at the start, would be told " +
                                       std::to_string(unguarded.told.size()) + " times)");
  }

  // a file that is not a Blu-ray after one from the menus
  {
    Reader menus;
    menus.items = ONE;
    (void)Play(menus, 3.0, shifts);
    Reader other;
    other.items = {{0.0, 60.0}};
    other.mode = Mode::NOT_BLURAY;
    const Result r = Play(other, 3.0, shifts);
    check(r.frames > 1400 && r.wrong == 0, "a file that is not a Blu-ray after it: " + Describe(r));
    // (Anew() alone, as a seek has it, keeps the shift of the file before)
    (void)Play(menus, 3.0, shifts);
    shifts.Anew();
    double told = 0.0;
    Result kept;
    Show(other.ReadFrom(0.0), 3.0, shifts, told, kept);
    check(kept.wrong > 0, "(the model needs Forget(): with Anew() alone, " + Describe(kept) + ")");
  }

  // the source of the tree
  const std::string dmx = Read("xbmc/cores/VideoPlayer/DVDDemuxers/DVDDemuxFFmpeg.cpp");
  const std::string bd = Read("xbmc/cores/VideoPlayer/DVDInputStreams/DVDInputStreamBluray.cpp");
  const std::string vp = Read("xbmc/cores/VideoPlayer/VideoPlayer.cpp");
  const std::string vph = Read("xbmc/cores/VideoPlayer/VideoPlayer.h");
  const std::string vps = Read("xbmc/cores/VideoPlayer/VideoPlayerSubtitle.cpp");
  const std::string ass = Read("xbmc/cores/VideoPlayer/DVDSubtitles/DVDSubtitlesLibass.cpp");
  const std::string speech = Read("xbmc/cores/VideoPlayer/SubtitleSpeech/SubtitleSpeechSync.cpp");
  check(!dmx.empty() && !bd.empty() && !vp.empty() && !vph.empty() && !vps.empty() && !ass.empty() && !speech.empty(),
        "the sources are read");
  check(Count(dmx, "packet->titleShift = KODI::BLURAYTIMELINE::TitleShift(") == 1 &&
            Count(dmx, "          if (m_blurayItemInput)\n            SetBlurayTitleShift(pPacket, stream);") == 1 &&
            Count(dmx, "        m_blurayItemInput = bluray.get();") == 1,
        "the demuxer sets the shift of every packet of a Blu-ray (DVDDemuxFFmpeg.cpp)");
  check(Count(dmx, "m_blurayItemInput->GetPlayItemTime(readPos->second)") == 1,
        "from the play item of the packet's bytes");
  check(Count(Body(bd, "void CDVDInputStreamBluray::NavPlayItem("), "m_playItemTimes.Begin(m_readPos,") == 1 &&
            Count(Body(bd, "void CDVDInputStreamBluray::NavRestart()"), "m_playItemTimes.Restart(m_readPos,") == 2 &&
            Count(Body(bd, "void CDVDInputStreamBluray::BeginClipSpan("), "m_playItemTimes.Restart(m_readPos, time);") == 1 &&
            Count(Body(bd, "void CDVDInputStreamBluray::BeginClipSpan("), "m_playItemTimes.Begin(m_readPos, time);") == 1,
        "the input notes where each play item begins, from the menus and played directly (DVDInputStreamBluray.cpp)");
  check(Count(vp, "  if (pPacket->titleShift != DVD_NOPTS_VALUE && pPacket->dts != DVD_NOPTS_VALUE &&\n"
                  "      !pPacket->decodeOnly)\n  {\n    const double shift = TitleShiftOf(*pPacket);\n"
                  "    m_titleShift.Note(pPacket->dts, shift, DVD_MSEC_TO_TIME(1));") == 1 &&
            Count(Body(vp, "void CVideoPlayer::ProcessVideoData("), "m_titleShift.Note(") == 1,
        "the player tells the shift of each video packet presented (ProcessVideoData())");
  check(Count(vph, "return packet.titleShift != DVD_NOPTS_VALUE ? packet.titleShift + packet.m_ptsOffset : 0.0;") == 1,
        "with the offset it took off the packet (TitleShiftOf())");
  check(Count(vp, "m_titleShift.At(m_clock.GetClock())); // (Hades)") == 1 &&
            Count(vp, "m_VideoPlayerSubtitle->Process(m_clock.GetClock() + m_State.time_offset - "
                      "m_VideoPlayerVideo->GetSubtitleDelay(), m_State.time_offset,\n") == 1,
        "the subtitles ask for the shift of the picture of the clock (PlayLoop())");
  check(Count(Body(vps, "void CVideoPlayerSubtitle::Process("), "    m_fileLibass->SetTimeShift(titleShift);") == 1,
        "the file's lines are drawn with it (CVideoPlayerSubtitle::Process())");
  check(Count(ass, "return ass_render_frame(m_renderer, m_track, DVD_TIME_TO_MSEC(pts + m_timeShift.load()), changes);") == 1,
        "at the picture's time plus the shift (CDVDSubtitlesLibass::RenderImage())");
  check(Count(vp, "m_speechSync->AddAudio(*pPacket, TitleShiftOf(*pPacket));") == 1 &&
            Count(speech, "  if (pts != DVD_NOPTS_VALUE)\n    pts += titleShift;") == 1,
        "the speech sync of subtitles hears the audio on the title's time");
  check(Count(Body(vp, "void CVideoPlayer::OffsetReadAnew()"), "  m_titleShift.Anew();") == 1,
        "a seek or a flush tells the shift again (OffsetReadAnew())");
  check(Count(Body(vp, "void CVideoPlayer::Prepare()"), "  m_titleShift.Forget(); // (Hades)") == 1,
        "a new file forgets it (Prepare())");

  if (failures == 0)
    std::printf("TITLE-SHIFT PASSED\n");
  else
    std::printf("TITLE-SHIFT FAILED (%d failed)\n", failures);
  return failures == 0 ? 0 : 1;
}
