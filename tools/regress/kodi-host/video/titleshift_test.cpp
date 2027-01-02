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
// And the lines of a subtitle file of pictures (VobSub, PGS .sup: SubtitleFileTime.h), which the player reads ahead
// while it holds fewer than five, each with the offset it takes off the packets then, keeps on the file's time
// (CDVDOverlay::ToFileTime()), deletes once they ended and shows by the picture's time in the title
// (CDVDOverlayContainer::TimeFor() with the shift of the clock, as the player sets it): the line shown with each
// picture must be the line of its time in the title (a line starts 1 s + 4 k s + 0.37 frame in, and lasts 2 s):
//  - from the menus, the jumps read 1, 3 and 8 s ahead, the steps, seeks in time and to a chapter;
//  - the disc's menu (a playlist of its own) and then the film, whose title's time starts again: the file is read
//    again once, from the film's start; never at a join or a step of the same playlist (after a seek it may be:
//    the player keeps the offset it had);
//  - played directly, as before; a file that is not a Blu-ray, with a jump the player corrects, exactly as before
//    (the line at its time less the offset of its packet), also after a Blu-ray.
// The model is shown to need each part: the latest shift alone is wrong while a join read ahead is not shown yet, a
// picture before the IN time would be told where played directly, and without Forget() the next file keeps the
// shift. And the source of the tree: where the shift is set, told, asked for, drawn with, heard by the speech sync
// of subtitles and forgotten.
// Built with -DOLD_RULE the lines are drawn at the player's time, as before, which must fail.
// Prints FAIL lines, then "TITLE-SHIFT PASSED|FAILED (<n> failed)".
// (DVDOverlay.h as Kodi has it: an unused parameter)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "cores/VideoPlayer/DVDCodecs/Overlay/DVDOverlay.h"
#pragma GCC diagnostic pop
#include "cores/VideoPlayer/DVDInputStreams/BlurayTitleTime.h"
#include "cores/VideoPlayer/OverlayFrameMatch.h"
#include "cores/VideoPlayer/PtsOffsetHistory.h"
#include "cores/VideoPlayer/SubtitleFileTime.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <memory>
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
namespace F = KODI::VIDEOPLAYER::SUBTITLE_FILE_TIME;

constexpr double TB = 1000000.0; // DVD_TIME_BASE
constexpr double MS = TB / 1000.0;
constexpr double FD = TB * 1001.0 / 24000.0; // a frame at 23.976
constexpr int64_t WRAP = INT64_C(1) << 33;

enum class Mode
{
  MENUS, // from the disc's menus: the clock of the clip
  DIRECT, // played directly: the title's time
  NOT_BLURAY, // a file whose times are its own (its play items: where its clock jumps)
};

//! a play item: its IN time on the clock of its clip and its length (s); at a jump the player corrects, what the
//! correction puts after the end of the last packet (the end of the audio, a few ms later)
struct Item
{
  double in;
  double len;
  double after{0.0};
  bool newPlaylist{false}; // the first play item of another playlist: the title's time starts again
};

struct Packet
{
  size_t item{0};
  double title{0.0}; // its time in the title
  double dts{0.0}; // the player's time
  double shift{NAN}; // CVideoPlayer::TitleShiftOf(): DemuxPacket::titleShift plus m_ptsOffset
  bool decodeOnly{false}; // before the IN time
  double slack{0.0}; // in the overlap before a backward step the player keeps: the step
  double offset{0.0}; // m_offset_pts once the packet is read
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
    size_t first = 0; // the first play item of the playlist of item i
    for (size_t k = 1; k <= i; ++k)
      if (items[k].newPlaylist)
        first = k;
    double s = 0.0;
    for (size_t k = first; k < i; ++k)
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
            given = static_cast<double>(ts) * TB / 90000.0; // its own clock, which may jump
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
        p.offset = offset;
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

//! A subtitle file of pictures (VobSub, PGS): its lines on the title's time, the demuxer that reads them and the
//! lines the player holds (CDVDOverlayContainer), which it reads while it holds fewer than five
struct FileLines
{
  struct Line
  {
    double start;
    double stop;
  };
  std::vector<Line> lines;
  size_t pos{0}; // the next line the demuxer gives
  struct Held
  {
    std::shared_ptr<CDVDOverlay> overlay;
    size_t line;
    double oldStart; // Kodi before: the line's time less the offset of its packet
    double oldStop;
  };
  std::vector<Held> held;

  explicit FileLines(double length)
  {
    for (int k = 0; (1.0 + 4.0 * k + 2.0) * TB < length * TB; ++k)
    {
      const double start = (1.0 + 4.0 * k) * TB + 0.37 * FD;
      lines.push_back({start, start + 2.0 * TB});
    }
  }

  //! CDVDDemux*::SeekTime(title, backward): the line at or before it
  void Seek(double title)
  {
    pos = 0;
    for (size_t k = 0; k < lines.size(); ++k)
      if (lines[k].start <= title)
        pos = k;
  }

  //! CVideoPlayer::ReadPacket() and CVideoPlayerSubtitle::DecodePacket(): the lines read while fewer than five are
  //! held, with the offset the player takes off them now (UpdateCorrection())
  void Fill(double offset)
  {
    while (held.size() < 5 && pos < lines.size())
    {
      auto overlay = std::make_shared<CDVDOverlay>(DVDOVERLAY_TYPE_IMAGE);
      overlay->iPTSStartTime = lines[pos].start - offset;
      overlay->iPTSStopTime = lines[pos].stop - offset;
#ifndef OLD_RULE
      overlay->ToFileTime(offset);
#endif
      held.push_back({overlay, pos, lines[pos].start - offset, lines[pos].stop - offset});
      ++pos;
    }
  }

  //! CDVDOverlayContainer::TimeFor()
  static double TimeFor(const CDVDOverlay& o, double pts, std::optional<double> shift)
  {
    if (!o.OnFileTime())
      return pts;
    return F::TimeFor(pts, shift, o.FileOffset());
  }

  //! CDVDOverlayContainer::CleanUp() and CVideoPlayerVideo::ProcessOverlays(): the line the picture shows (-1: none)
  //! and the one Kodi showed before (its line's time less the offset, at the player's time)
  std::pair<int, int> Show(double pts, std::optional<double> shift)
  {
    std::erase_if(held, [&](const Held& h) {
      return h.overlay->iPTSStopTime <= TimeFor(*h.overlay, pts, shift);
    });
    int shown = -1;
    int old = -1;
    for (const Held& h : held)
    {
      if (shown < 0 && KODI::VIDEOPLAYER::OverlayShownAt(h.overlay->iPTSStartTime, h.overlay->iPTSStopTime,
                                                         TimeFor(*h.overlay, pts, shift)))
        shown = static_cast<int>(h.line);
      if (old < 0 && KODI::VIDEOPLAYER::OverlayShownAt(h.oldStart, h.oldStop, pts))
        old = static_cast<int>(h.line);
    }
    return {shown, old};
  }

  //! the line of a time of the title, and how near it is to the start or the end of a line
  std::pair<int, double> LineOf(double title) const
  {
    double nearest = INFINITY;
    int line = -1;
    for (size_t k = 0; k < lines.size(); ++k)
    {
      nearest = std::min({nearest, std::abs(title - lines[k].start), std::abs(title - lines[k].stop)});
      if (lines[k].start <= title && title < lines[k].stop)
        line = static_cast<int>(k);
    }
    return {line, nearest};
  }
};

struct FileResult
{
  int frames{0};
  int wrong{0};
  int unlikeBefore{0}; // shown otherwise than Kodi showed it before
  int reread{0};
  int lines{0}; // pictures with a line
  std::string Describe() const
  {
    char b[160];
    std::snprintf(b, sizeof(b), "%d of %d pictures with the wrong line (%d with a line), %d read again", wrong,
                  frames, lines, reread);
    return b;
  }
};

//! the player with a subtitle file of pictures: as Show(), and each picture shown sets the shift of the clock and
//! reads the file again where it jumped (CVideoPlayer::UpdateSubtitleFileTime()), reads its lines, and shows one;
//! the pictures before the item `countFrom` are not counted (the disc's menu)
void ShowFile(const std::vector<Packet>& packets,
              double ahead,
              P::CTitleShift& shifts,
              FileLines& file,
              std::optional<double>& placed,
              double offsetBefore,
              FileResult& r,
              double until = INFINITY,
              size_t countFrom = 0)
{
  const size_t aheadN = static_cast<size_t>(std::llround(ahead * TB / FD));
  size_t read = 0;
  file.Fill(offsetBefore);
  for (size_t i = 0; i < packets.size(); ++i)
  {
    if (packets[i].title >= until * TB && packets[i].item >= countFrom)
      break;
    while (read < packets.size() && read <= i + aheadN)
    {
      const Packet& p = packets[read++];
      if (!std::isnan(p.shift) && !p.decodeOnly)
        shifts.Note(p.dts, p.shift, MS);
    }
    const Packet& p = packets[i];
    if (p.decodeOnly)
      continue;
    const double clock = p.dts;
    const std::optional<double> shift =
        shifts.Told() ? std::optional<double>(shifts.At(clock)) : std::nullopt;
    if (shift)
    {
      if (F::Moved(placed, *shift))
      {
        file.held.clear();
        file.Seek(clock + *shift);
        ++r.reread;
      }
      placed = shift;
    }
    file.Fill(packets[read - 1].offset);
    const auto [shown, old] = file.Show(clock, shift);
    if (p.item < countFrom)
      continue;
    const auto [line, nearest] = file.LineOf(p.title);
    ++r.frames;
    if (line >= 0)
      ++r.lines;
    if (shown != line && nearest > 0.5 * MS + p.slack)
      ++r.wrong;
    if (shown != old)
      ++r.unlikeBefore;
  }
}

//! a whole playback with a subtitle file, from the start of a new file
FileResult PlayFile(Reader reader, double ahead, P::CTitleShift& shifts, size_t countFrom = 0)
{
  shifts.Forget();
  std::optional<double> placed;
  FileLines file(200.0);
  FileResult r;
  ShowFile(reader.ReadFrom(0.0), ahead, shifts, file, placed, 0.0, r, INFINITY, countFrom);
  return r;
}

//! CVideoPlayer::SubtitleFileTimeOf()
double FileTimeOf(const P::CTitleShift& shifts, double pts)
{
  return shifts.Told() ? pts + shifts.At(pts) : pts;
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

  // a subtitle file of pictures: from the menus
  {
    Reader reader;
    reader.items = ONE;
    reader.preroll = 12;
    const FileResult r = PlayFile(reader, 3.0, shifts);
    check(r.frames > 1400 && r.lines > 600 && r.wrong == 0 && r.reread == 0,
          "a file of pictures from the menus, IN at 601.4 s: " + r.Describe());
  }
  for (const double ahead : {1.0, 3.0, 8.0})
  {
    Reader reader;
    reader.items = Jumps(0.021);
    reader.preroll = 12;
    const FileResult r = PlayFile(reader, ahead, shifts);
    check(r.frames > 3500 && r.lines > 1500 && r.wrong == 0 && r.reread == 0,
          "a file of pictures from the menus, jumps read " + std::to_string(static_cast<int>(ahead)) +
              " s ahead: " + r.Describe());
  }
  {
    Reader reader;
    reader.items = STEPS;
    reader.preroll = 12;
    const FileResult r = PlayFile(reader, 3.0, shifts);
    check(r.frames > 3500 && r.lines > 1500 && r.wrong == 0 && r.reread == 0,
          "a file of pictures from the menus, steps kept: " + r.Describe());
  }
  // the disc's menu, a playlist of its own (its clip from 100 s), and then the film: the title's time starts again
  {
    Reader reader;
    reader.items = {{100.0, 20.0}, {601.4, 60.0, 0.0, true}, {10.0, 60.0, 0.021}};
    reader.preroll = 12;
    const FileResult r = PlayFile(reader, 3.0, shifts, 1);
    check(r.frames > 2800 && r.lines > 1300 && r.wrong == 0 && r.reread == 1,
          "a file of pictures, the disc's menu and then the film: " + r.Describe());
  }
  // seeks in time (to the title's time) and to a chapter (to the title's time of the player's), over the jumps
  {
    Reader reader;
    reader.items = Jumps(0.021);
    reader.preroll = 12;
    shifts.Forget();
    std::optional<double> placed;
    FileLines file(200.0);
    FileResult r;
    ShowFile(reader.ReadFrom(0.0), 3.0, shifts, file, placed, 0.0, r, 70.0);
    // a seek in time back to 30 s: the file to the title's time, the lines held flushed
    shifts.Anew();
    file.held.clear();
    file.Seek(30.0 * TB);
    const double before = reader.offset;
    ShowFile(reader.ReadFrom(30.0), 3.0, shifts, file, placed, before, r, 50.0);
    // a chapter forward at 130 s: the file to the title's time of the first picture
    const std::vector<Packet> chapter = reader.ReadFrom(130.0);
    shifts.Anew();
    file.held.clear();
    for (const Packet& p : chapter)
      if (!p.decodeOnly)
      {
        file.Seek(FileTimeOf(shifts, p.dts));
        break;
      }
    ShowFile(chapter, 3.0, shifts, file, placed, reader.offset, r);
    // (after a seek the player keeps the offset of the jumps read before: the title's time is another from the
    // player's, and the first picture shown reads the file again from its own time)
    check(r.frames > 2500 && r.lines > 1100 && r.wrong == 0,
          "a file of pictures, seeks in time and to a chapter over the jumps: " + r.Describe());
  }
  // played directly
  {
    Reader reader;
    reader.items = Jumps(0.021);
    reader.mode = Mode::DIRECT;
    reader.preroll = 12;
    const FileResult r = PlayFile(reader, 3.0, shifts);
    check(r.frames > 3500 && r.lines > 1500 && r.wrong == 0 && r.reread == 0,
          "a file of pictures, the Blu-ray played directly: " + r.Describe());
  }
  // not a Blu-ray, its times jumping forward (the player corrects it): as before, also after a Blu-ray
  {
    Reader menus;
    menus.items = ONE;
    (void)PlayFile(menus, 3.0, shifts);
    Reader other;
    other.items = {{0.0, 60.0}, {700.0, 60.0}};
    other.mode = Mode::NOT_BLURAY;
    const FileResult r = PlayFile(other, 3.0, shifts);
    check(r.frames > 2800 && r.unlikeBefore == 0 && r.reread == 0,
          "a file of pictures with a file that is not a Blu-ray, after one: as before (" +
              std::to_string(r.unlikeBefore) + " pictures otherwise)");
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
  check(Count(dmx, "  const uint64_t readPos = BlurayPacketPos(*m_blurayItemInput);\n\n"
                   "  const auto item = m_blurayItemInput->GetPlayItemTime(readPos);\n") == 1,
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
  const auto timing = Body(vp, "void CVideoPlayer::UpdateSubtitleFileTime()");
  check(Count(timing, "m_clock.GetClock()") == 1 &&
            Count(timing, "const double clock{m_clock.GetClock()};") == 1 &&
            Count(timing, "m_titleShift.Told() ? std::optional<double>(m_titleShift.At(clock))") == 1 &&
            Count(timing, "  if (m_VideoPlayerSubtitle->HasFileParser())\n  {\n"
                          "    const double pts = clock + m_State.time_offset - m_VideoPlayerVideo->GetSubtitleDelay();\n"
                          "    m_VideoPlayerSubtitle->Process(pts, m_State.time_offset, shift.value_or(0.0));\n  }") == 1 &&
            Count(Body(vps, "bool CVideoPlayerSubtitle::HasFileParser()"),
                  "  std::unique_lock lock(m_section);\n  return m_pSubtitleFileParser != nullptr;") == 1,
        "text files take their time and shift from the same clock sample (UpdateSubtitleFileTime())");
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

  // the lines of a subtitle file of pictures
  const std::string ovh = Read("xbmc/cores/VideoPlayer/DVDCodecs/Overlay/DVDOverlay.h");
  const std::string cont = Read("xbmc/cores/VideoPlayer/DVDOverlayContainer.cpp");
  const std::string vpv = Read("xbmc/cores/VideoPlayer/VideoPlayerVideo.cpp");
  const std::string hist = Read("xbmc/cores/VideoPlayer/PtsOffsetHistory.h");
  check(!ovh.empty() && !cont.empty() && !vpv.empty() && !hist.empty(), "the sources of the lines of a file are read");
  check(Count(Body(vps, "bool CVideoPlayerSubtitle::DecodePacket("),
              "        overlay->SetSubtitleStream(m_subtitleStream);\n        overlay->SetOfHdrVideo(m_hdrVideo);\n"
              "        if (m_fromFile)\n"
              "          overlay->ToFileTime(pPacket->m_ptsOffset);") == 1 &&
            Count(Body(vps, "bool CVideoPlayerSubtitle::DecodePacket("),
                  "      overlay->SetSubtitleStream(m_subtitleStream);\n      overlay->SetOfHdrVideo(m_hdrVideo);\n"
                  "      // Hades: a line of a subtitle file is kept "
                  "on the file's time\n      // (KODI::VIDEOPLAYER::SUBTITLE_FILE_TIME)\n      if (m_fromFile)\n"
                  "        overlay->ToFileTime(pPacket->m_ptsOffset);\n"
                  "      const bool externalPgs = m_fromFile && m_streaminfo.codec == AV_CODEC_ID_HDMV_PGS_SUBTITLE;\n"
                  "      auto group{InitialiseNewOverlayGroup(overlay, externalPgs)};") == 1 &&
            Count(vps, "  group->TakeFileTime(*overlay); // (Hades)") == 1,
        "every line of a subtitle file is put on the file's time, and its group with it (VideoPlayerSubtitle.cpp)");
  check(Count(vp, "      m_VideoPlayerSubtitle->SetFromFile(STREAM_SOURCE_MASK(source) == STREAM_SOURCE_DEMUX_SUB);\n"
                  "      // (Hades: picture subtitles have a light and a saturation of their own in an HDR video)\n") == 1 &&
            Count(vp, "      res = OpenSubtitleStream(hint);") == 1,
        "a stream is from a file where its source is a subtitle file (OpenStream())");
  check(Count(Body(cont, "void CDVDOverlayContainer::CleanUp("), "pOverlay->iPTSStopTime <= TimeFor(*pOverlay, pts)") == 1 &&
            Count(Body(cont, "void CDVDOverlayContainer::CleanUp("), "pOverlay2->iPTSStartTime <= TimeFor(*pOverlay2, pts))") == 1 &&
            Count(Body(cont, "double CDVDOverlayContainer::TimeFor("), "if (!overlay.OnFileTime() || pts == DVD_NOPTS_VALUE)\n    return pts;") == 1 &&
            Count(Body(cont, "double CDVDOverlayContainer::TimeFor("), "KODI::VIDEOPLAYER::SUBTITLE_FILE_TIME::TimeFor(") == 1,
        "the container deletes the lines by their time (CleanUp(), TimeFor())");
  // (2.0: the overlays of a picture picked in OverlaySelection.h, for ProcessOverlays() and for a pause)
  check(Count(Body(Read("xbmc/cores/VideoPlayer/OverlaySelection.h"), "inline bool OnScreenWith("),
              "  return OverlayShownAt(overlay.iPTSStartTime, overlay.iPTSStopTime,\n"
              "                        container.TimeFor(overlay, matchTime, usedTitleShift));") == 1,
        "a picture shows the lines by their time (OverlaySelection.h, OnScreenWith())");
  check(Count(Body(vp, "void CVideoPlayer::PlayLoop()"),
              "    UpdateSubtitleFileTime();\n    // Hades: the lines a search after the latest seek found\n"
              "    DeliverFoundSubtitles();") == 1 &&
            Count(timing, "  }\n\n  m_overlayContainer.SetTitleShift(shift);\n  if (!shift)") == 1,
        "picture subtitles get the shift even without a text parser (PlayLoop())");
  {
    const std::string u = Body(vp, "void CVideoPlayer::UpdateSubtitleFileTime()");
    check(Count(u, "m_titleShift.Told() ? std::optional<double>(m_titleShift.At(clock))") == 1 &&
              Count(u, "  m_overlayContainer.SetTitleShift(shift);") == 1 &&
              Count(u, "  if (m_pSubtitleDemuxer && F::Moved(m_subtitleFilePlaced, *shift))") == 1 &&
              Count(u, "    const double title{clock + *shift};") == 1 &&
              Count(u, "    m_VideoPlayerSubtitle->ReadFileAgain();\n    if (!m_pSubtitleDemuxer->SeekTime(DVD_TIME_TO_MSEC(title), true))") == 1 &&
              Count(u, "  m_subtitleFilePlaced = shift;") == 1,
          "and reads the file again where the title's time jumped (UpdateSubtitleFileTime())");
  }
  check(Count(Body(vp, "double CVideoPlayer::SubtitleFileTimeOf("), "  return pts + m_titleShift.At(pts);") == 1 &&
            Count(vp, "!m_pSubtitleDemuxer->SeekTime(DVD_TIME_TO_MSEC(SubtitleFileTimeOf(start)), true))") == 1 &&
            Count(vp, "    if (m_titleShift.Told())\n      pts = SubtitleFileTimeOf(pts);\n    else\n") == 1,
        "a chapter and a file opened during the playback are sought on the title's time");
  check(Count(Body(vp, "void CVideoPlayer::Prepare()"), "  m_subtitleFilePlaced.reset(); // (Hades)") == 1 &&
            Count(Body(hist, "  void Forget()"), "    m_told = false;") == 1,
        "a new file forgets where the file was read and that a title told a shift");
  check(Count(Body(vps, "void CVideoPlayerSubtitle::ReadFileAgain()"), "  m_seen.Clear();") == 1 &&
            Count(Body(vps, "void CVideoPlayerSubtitle::ReadFileAgain()"), "  m_pOverlayContainer->ClearFileLines();") == 1,
        "reading the file again drops its lines held and what was seen of them (ReadFileAgain())");

  if (failures == 0)
    std::printf("TITLE-SHIFT PASSED\n");
  else
    std::printf("TITLE-SHIFT FAILED (%d failed)\n", failures);
  return failures == 0 ? 0 : 1;
}
