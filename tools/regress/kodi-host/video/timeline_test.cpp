// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Hades, host test: a seek in a file with jumps in its timestamps (xbmc/cores/VideoPlayer/TimelineMap.h,
// CVideoPlayer::CheckContinuity(), the seek in time, SeekIntoPart(), CDVDDemuxFFmpeg::SeekTimeWithin()).
// Real files made with FFmpeg 9.1 (the base's sources): transport streams with a forward jump of 970 s, a forward jump
// of 5 s, a restart (the second part has the times of the first) and three parts with the same times. They are read
// through with FFmpeg as CDVDDemuxFFmpeg reads them; the jumps are made continuous as CheckContinuity() does (a packet
// more than 1 s after the last end, or more than 1 s before it: the offset grows by the difference) and put into the
// real CTimelineMap; then every seek of a list (forward and back, into each part) is made as Kodi makes it: as before
// (the player's time handed to the demuxer as its own; the start compared with packets on the player's time) or, without
// -DOLD_RULE, as now (the part's offset; a landing in another part sought again within the part's bytes, by halving them
// as SeekTimeWithin() does). Where the seek lands is known from the byte position of the packet (each part's bytes are
// known from the reading). A seek must land in the part that holds its target, on a picture no later than the target and
// no more than 1.6 s before it (the key picture before it: 12 pictures at 25 fps) and no more than 0.25 s after it
// (FFmpeg seeks on the audio stream: the first video packet after it comes up to 0.18 s later, measured in the
// first part, where nothing changes), and the start must be on the player's
// time (an accurate seek drops what is before it).
// usage: timeline_test <dir of the files>
#include "TimelineMap.h"

#ifndef TIMELINE_NO_FFMPEG
extern "C"
{
#include <libavformat/avformat.h>
}
#endif

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace TM = KODI::VIDEOPLAYER::TIMELINE_MAP;

namespace
{
int g_checks = 0, g_failures = 0;
void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

constexpr double US = 1000000.0; // DVD time base

#ifndef TIMELINE_NO_FFMPEG

struct File
{
  AVFormatContext* fc = nullptr;
  int audio = -1, video = -1;
  double startTime = 0; // CDVDDemuxFFmpeg::m_startTime (s)
  bool Open(const std::string& path)
  {
    if (avformat_open_input(&fc, path.c_str(), nullptr, nullptr) < 0 || avformat_find_stream_info(fc, nullptr) < 0)
      return false;
    for (unsigned i = 0; i < fc->nb_streams; ++i)
    {
      if (fc->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO && audio < 0)
        audio = static_cast<int>(i);
      if (fc->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && video < 0)
        video = static_cast<int>(i);
    }
    AVPacket* p = av_packet_alloc();
    while (av_read_frame(fc, p) >= 0)
    {
      const bool got = p->stream_index == audio && p->dts != AV_NOPTS_VALUE;
      if (got)
        startTime = p->dts * av_q2d(fc->streams[audio]->time_base) - 0.000001;
      av_packet_unref(p);
      if (got)
        break;
    }
    av_packet_free(&p);
    return true;
  }
  ~File() { avformat_close_input(&fc); }
  // ConvertTimestamp() of a transport stream: DVD time from the start
  double Dvd(const AVPacket* p) const
  {
    return (p->dts * av_q2d(fc->streams[p->stream_index]->time_base) - startTime) * US;
  }
  // SeekTime() of a transport stream (ms of the demuxer)
  bool SeekTime(double ms)
  {
    AVStream* st = fc->streams[audio];
    return av_seek_frame(fc, audio,
                         av_rescale(static_cast<int64_t>((startTime + ms / 1000) * 1000000), st->time_base.den,
                                    static_cast<int64_t>(st->time_base.num) * 1000000),
                         AVSEEK_FLAG_BACKWARD) >= 0;
  }
  // the first video packet read: its demuxer time and position
  bool FirstVideo(double& dvd, int64_t& pos)
  {
    AVPacket* p = av_packet_alloc();
    bool got = false;
    for (int n = 0; n < 4000 && av_read_frame(fc, p) >= 0; ++n)
    {
      got = p->stream_index == video && p->dts != AV_NOPTS_VALUE;
      if (got)
      {
        dvd = Dvd(p);
        pos = p->pos;
      }
      av_packet_unref(p);
      if (got)
        break;
    }
    av_packet_free(&p);
    return got;
  }
  // the first timed packet read (any stream), as SeekTimeWithin()'s timeAt()
  double FirstTimed()
  {
    AVPacket* p = av_packet_alloc();
    double t = NAN;
    for (int n = 0; n < 2000 && av_read_frame(fc, p) >= 0; ++n)
    {
      if (p->dts != AV_NOPTS_VALUE)
        t = Dvd(p);
      av_packet_unref(p);
      if (!std::isnan(t))
        break;
    }
    av_packet_free(&p);
    return t;
  }
  // SeekTimeWithin(), as CDVDDemuxFFmpeg does it
  bool SeekTimeWithin(double ms, int64_t first, int64_t end)
  {
    if (end < 0)
      end = avio_size(fc->pb);
    const double target = ms * 1000 - US;
    int64_t lo = first, hi = end;
    for (int step = 0; step < 48 && hi - lo > 64 * 1024; ++step)
    {
      const int64_t mid = lo + (hi - lo) / 2;
      double at = NAN;
      if (av_seek_frame(fc, -1, mid, AVSEEK_FLAG_BYTE) >= 0)
        at = FirstTimed();
      if (std::isnan(at) || at > target)
        hi = mid;
      else
        lo = mid;
    }
    return av_seek_frame(fc, -1, lo, AVSEEK_FLAG_BYTE) >= 0;
  }
};

struct Part
{
  int64_t firstByte;
  double offset; // ground truth: demuxer = player + offset
  double fromPlayer;
};

// reads the file through as the player does; returns the parts (ground truth) and fills the map as CheckContinuity()
std::vector<Part> ReadThrough(File& f, TM::CTimelineMap& map)
{
  std::vector<Part> parts{{0, 0.0, -INFINITY}};
  double offset = 0, lastEnd = NAN;
  AVPacket* p = av_packet_alloc();
  while (av_read_frame(f.fc, p) >= 0)
  {
    if (p->dts == AV_NOPTS_VALUE)
    {
      av_packet_unref(p);
      continue;
    }
    double dts = f.Dvd(p) - offset; // UpdateCorrection() with the offset so far
    if (!std::isnan(lastEnd) && (dts > lastEnd + US || dts + US < lastEnd))
    {
      double correction = dts - lastEnd;
      // as CheckContinuity() now: the map keeps a jump met again
      correction = map.Found(dts - correction, offset + correction, correction, p->pos) - offset;
      offset += correction;
      dts -= correction;
      parts.push_back({p->pos, offset, dts});
    }
    const double dur = p->duration > 0 ? p->duration * av_q2d(f.fc->streams[p->stream_index]->time_base) * US : 0;
    lastEnd = std::isnan(lastEnd) ? dts + dur : std::max(lastEnd, dts + dur);
    av_packet_unref(p);
  }
  av_packet_free(&p);
  return parts;
}

const Part& PartOfByte(const std::vector<Part>& parts, int64_t pos)
{
  size_t i = 0;
  while (i + 1 < parts.size() && parts[i + 1].firstByte <= pos)
    ++i;
  return parts[i];
}

void TestFile(const std::string& dir, const std::string& name, const std::vector<double>& targetsSec, int partsWanted)
{
  File f;
  if (!f.Open(dir + "/" + name))
  {
    Check(false, name + ": opens");
    return;
  }
  TM::CTimelineMap map;
  const auto parts = ReadThrough(f, map);
  Check(static_cast<int>(parts.size()) == partsWanted && static_cast<int>(map.Parts()) == partsWanted,
        name + ": " + std::to_string(partsWanted) + " parts found (" + std::to_string(parts.size()) + ", map " +
            std::to_string(map.Parts()) + ")");
  // a second reading through (after a seek back to the start) finds the same jumps and keeps their offsets
  {
    av_seek_frame(f.fc, -1, 0, AVSEEK_FLAG_BYTE);
    TM::CTimelineMap again = map;
    const auto parts2 = ReadThrough(f, again);
    bool same = parts2.size() == parts.size() && again.Parts() == map.Parts();
    for (size_t i = 0; same && i < parts.size(); ++i)
      same = parts2[i].offset == parts[i].offset;
    Check(same, name + ": read again, the jumps keep their offsets");
  }
  double current = 0; // the offset of where playback is (m_offset_pts): the last part, after reading through
  current = parts.back().offset;
  for (double sec : targetsSec)
  {
    const double target = sec * US; // player time
    double demuxMs;
    [[maybe_unused]] double partOffset = current;
#ifdef OLD_RULE
    demuxMs = sec * 1000;
#else
    partOffset = map.At(target).offset;
    demuxMs = sec * 1000 + partOffset / 1000;
#endif
    bool ok = f.SeekTime(demuxMs);
    double landedDvd = NAN;
    int64_t pos = -1;
    // SeekTime() reads after the seek: the position of what it read is LastPacketPosition()
    ok = ok && f.FirstVideo(landedDvd, pos);
    double start = demuxMs * 1000; // the start SeekTime() gives back
#ifndef OLD_RULE
    if (ok && map.HasJumps())
    {
      const auto bytes = map.Locate(target);
      if (bytes && (pos < bytes->first || (bytes->second >= 0 && pos >= bytes->second)))
      {
        ok = f.SeekTimeWithin(demuxMs, bytes->first, bytes->second) && f.FirstVideo(landedDvd, pos);
      }
    }
    start -= partOffset; // SeekIntoPart(): on the player's time
    current = partOffset; // m_offset_pts
#endif
    if (!ok)
    {
      Check(false, name + ": seek to " + std::to_string(sec) + " s");
      continue;
    }
    const Part& landedPart = PartOfByte(parts, pos);
    const double landedPlayer = landedDvd - landedPart.offset; // where the picture really is
    const double shownPlayer = landedDvd - current; // the time the player gives it (UpdateCorrection())
    char what[256];
    std::snprintf(what, sizeof(what), "%s: seek to %.1f s lands at %.2f s (shown %.2f s, start %.2f s)", name.c_str(),
                  sec, landedPlayer / US, shownPlayer / US, start / US);
    Check(landedPlayer <= target + 0.25 * US && landedPlayer >= target - 1.6 * US, std::string(what) + ": in place");
    Check(std::fabs(shownPlayer - landedPlayer) < 0.01 * US, std::string(what) + ": its time shown right");
    Check(std::fabs(start - target) < 0.01 * US, std::string(what) + ": the start on the player's time");
  }
}

#endif // TIMELINE_NO_FFMPEG

void TestMapUnit()
{
  TM::CTimelineMap m;
  Check(!m.HasJumps() && m.At(5 * US).offset == 0.0, "no jump: offset 0 everywhere");
  Check(m.Found(20 * US, -20 * US, -20 * US, 1000) == -20 * US, "a jump found");
  Check(m.Found(20.4 * US, -19.5 * US, -19.5 * US, 1100) == -20 * US, "the same jump met again keeps its offset");
  Check(m.Found(40 * US, -40 * US, -20 * US, 2000) == -40 * US, "a second jump");
  Check(m.At(10 * US).offset == 0.0 && m.At(25 * US).offset == -20 * US && m.At(45 * US).offset == -40 * US,
        "each time in its part");
  Check(m.AtDemuxTime(5 * US).offset == 0.0, "a demuxer time: the first part that has it");
  const auto b = m.Locate(25 * US);
  Check(b && b->first == 1000 && b->second == 2000, "the bytes of a part");
  const auto e = m.Locate(45 * US);
  Check(e && e->first == 2000 && e->second == -1, "the last part runs to the end of the file");
  m.Reset();
  Check(!m.HasJumps(), "a new file: no jump");
}


std::string ReadAll(const std::string& path)
{
  std::FILE* f = std::fopen(path.c_str(), "rb");
  std::string s;
  if (!f)
    return s;
  char buf[65536];
  size_t n;
  while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0)
    s.append(buf, n);
  std::fclose(f);
  return s;
}

void TestSource()
{
#ifdef KODI_TREE
  const std::string vp = ReadAll(std::string(KODI_TREE) + "/xbmc/cores/VideoPlayer/VideoPlayer.cpp");
  const std::string dx = ReadAll(std::string(KODI_TREE) + "/xbmc/cores/VideoPlayer/DVDDemuxers/DVDDemuxFFmpeg.cpp");
  auto count = [](const std::string& s, const std::string& t)
  {
    size_t n = 0;
    for (size_t at = s.find(t); at != std::string::npos; at = s.find(t, at + 1))
      ++n;
    return n;
  };
  Check(count(vp, "m_timeline.Reset();") == 3, "the map starts again where the offset does (3)");
  Check(count(vp, "correction = m_timeline.Found(pPacket->dts - correction, m_offset_pts + correction,") == 1,
        "CheckContinuity() puts each jump into the map");
  Check(count(vp, "partOffset = m_timeline.At(targetPlayer).offset;") == 1, "the seek takes the part of its target");
  Check(count(vp, "start = SeekIntoPart(targetPlayer, time, start, partOffset);") == 1,
        "the seek checks its landing and puts the start on the player's time");
  Check(count(vp, "if (ffmpeg->SeekTimeWithin(demuxMs, bytes->first, bytes->second, &within))") == 1,
        "a landing in another part is sought again within its part");
  Check(count(vp, "if (!ffmpeg->SeekTimeWithin(demuxMs, bytes->first, bytes->second, &within))") == 1,
        "a seek of an internet source halves the bytes of its part (SeekPartBytes())");
  Check(count(dx, "m_lastPacketPos = m_pkt.pkt.pos;") == 1, "the demuxer keeps the position of its last packet");
  Check(count(dx, "bool CDVDDemuxFFmpeg::SeekTimeWithin(") == 1, "SeekTimeWithin()");
#endif
}

} // namespace

int main(int argc, char** argv)
{
  TestMapUnit();
  TestSource();
#ifndef TIMELINE_NO_FFMPEG
  if (argc > 1)
  {
    const std::string d = argv[1];
    // parts: A demuxer 0-20 s; second part as said; the player has them one after the other (0-20, 20-40, 40-60)
    TestFile(d, "fwd.ts", {5, 15, 25, 35, 15, 2}, 2);
    TestFile(d, "small.ts", {5, 15, 22, 26, 35, 10}, 2);
    TestFile(d, "restart.ts", {5, 15, 25, 35, 12, 30}, 2);
    TestFile(d, "three.ts", {5, 25, 45, 15, 35, 55, 3}, 3);
  }
#else
  (void)argc;
  (void)argv;
#endif
  std::printf("%d checks, %d failures\n", g_checks, g_failures);
  std::printf(g_failures ? "TIMELINE FAILED\n" : "TIMELINE PASSED\n");
  return g_failures ? 1 : 0;
}
