/*
 *  Copyright (C) 2026 LibreELEC Hades
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  VC-1 in Matroska: where the segments of a disc were joined, the first picture carries the time of the second one
 *  (SharedPacketTime.h). Files as they are written, in whole milliseconds, through the code of CVideoPlayerVideo that
 *  takes a packet (sharedtime_gen.py): every picture has its own time, and no other time is touched.
 */
#include "cores/VideoPlayer/SharedPacketTime.h"

#include <cmath>
#include <cstdio>
#include <memory>
#include <set>
#include <string>
#include <vector>

static int failures = 0, checks = 0;
static void Check(const std::string& what, bool ok)
{
  ++checks;
  if (!ok)
  {
    std::printf("FAIL: %s\n", what.c_str());
    ++failures;
  }
}

struct DemuxPacket
{
  double pts{DVD_NOPTS_VALUE}, dts{DVD_NOPTS_VALUE};
  double film{0}; // the time that this picture has in the film, ms
};
struct CDVDMsgDemuxerPacket
{
  DemuxPacket* packet;
  DemuxPacket* GetPacket() { return packet; }
};
struct CLog
{
  static inline int said = 0;
  template<class... A>
  static void Log(int, const char*, A&&...)
  {
    ++said;
  }
};
constexpr int LOGDEBUG = 0;

struct Player
{
  KODI::VIDEOPLAYER::CSharedPacketTime m_sharedTime;
  bool m_bFpsInvalid{false};
  double m_fFrameRate{24000.0 / 1001};
  std::shared_ptr<CDVDMsgDemuxerPacket> next;
  struct Codec
  {
    bool full{false};
    std::vector<DemuxPacket> given;
    bool AddData(const DemuxPacket& packet)
    {
      if (!full)
        given.push_back(packet);
      return !full;
    }
  } codec, *m_pVideoCodec{&codec};

  std::shared_ptr<CDVDMsgDemuxerPacket>* Asks();
  bool Decode(DemuxPacket* pPacket);
};
#include "sharedtime_cut.h"

struct File
{
  std::vector<DemuxPacket> packets;
  double rate{24000.0 / 1001};
  int picture{0};
  double At(int n) const { return std::round(n * 1000.0 / rate); }
  void Add(double ms, double film, bool pts)
  {
    DemuxPacket p;
    p.film = film;
    (pts ? p.pts : p.dts) = DVD_MSEC_TO_TIME(ms);
    if (pts)
      p.dts = p.pts;
    packets.push_back(p);
  }
  void Pictures(int n, bool pts = false)
  {
    for (int i = 0; i < n; ++i, ++picture)
      Add(At(picture), At(picture), pts);
  }
  // the first picture of the next segment has the time of the second one
  void Join(bool pts = false)
  {
    Add(At(picture + 1), At(picture), pts);
    ++picture;
  }
};

// \param busy every so many packets the decoder gives one back once; \param behind the queue has nothing more then
static std::vector<DemuxPacket> Play(Player& p, std::vector<DemuxPacket> packets, int busy = 0, int behind = 0)
{
  for (size_t i = 0; i < packets.size(); ++i)
  {
    for (int turn = busy && i % busy == 0 ? 0 : 1; turn < 2; ++turn)
    {
      p.next.reset();
      auto* asked = p.Asks();
      if (asked && i + 1 < packets.size() && !(behind && i % behind == 0))
        *asked = std::make_shared<CDVDMsgDemuxerPacket>(CDVDMsgDemuxerPacket{&packets[i + 1]});
      p.codec.full = turn == 0;
      p.Decode(&packets[i]);
    }
  }
  return p.codec.given;
}
static double Worst(const std::vector<DemuxPacket>& given, size_t* times = nullptr)
{
  double worst = 0;
  std::set<double> all;
  for (const auto& g : given)
  {
    worst = std::max(worst, std::fabs(g.dts / DVD_TIME_BASE * 1000 - g.film));
    all.insert(g.dts);
  }
  if (times)
    *times = all.size();
  return worst;
}

int main()
{
  for (const double rate : {24000.0 / 1001, 24.0, 25.0, 30000.0 / 1001, 50.0, 60000.0 / 1001})
    for (const int busy : {0, 1, 7})
    {
      const std::string at = " (" + std::to_string(rate) + " pictures a second" +
                             (busy ? ", the decoder full every " + std::to_string(busy) + ")" : ")");
      File f;
      f.rate = rate;
      f.Pictures(100);
      for (int join = 0; join < 5; ++join)
      {
        f.Join();
        f.Pictures(join == 2 ? 1 : 60); // (a segment of two pictures too)
      }
      size_t times = 0;
      Check("as they are written, a picture of each join has another's time" + at,
            Worst(f.packets, &times) > 0.9 * 1000 / rate && times == f.packets.size() - 5);
      CLog::said = 0;
      Player p;
      p.m_fFrameRate = rate;
      const auto given = Play(p, f.packets, busy);
      const double worst = Worst(given, &times);
      Check("every picture has its time" + at, given.size() == f.packets.size() && worst < 1.01);
      Check("and none the time of another" + at, times == f.packets.size());
      Check("said once for each join" + at, CLog::said == 5);
    }
  {
    // nothing else is touched
    const auto same = [](const char* what, const File& f, Player p = {})
    {
      p.m_pVideoCodec = &p.codec;
      const auto given = Play(p, f.packets);
      bool equal = given.size() == f.packets.size();
      for (size_t i = 0; equal && i < given.size(); ++i)
        equal = given[i].dts == f.packets[i].dts && given[i].pts == f.packets[i].pts;
      Check(what, equal);
    };
    File gap;
    gap.Pictures(20);
    gap.picture += 3;
    gap.Pictures(20);
    same("a file with pictures missing", gap);
    File twins;
    twins.Pictures(20);
    twins.Add(twins.At(19), twins.At(19), false);
    twins.Pictures(20);
    same("two pictures with one time and none missing", twins);
    File pts;
    pts.Pictures(20, true);
    pts.Join(true);
    pts.Pictures(20, true);
    same("a stream with times to show its pictures at", pts);
    File first;
    first.picture = 50;
    first.Join();
    first.Pictures(20);
    same("the first pictures of a stream, with nothing before them", first);
    File join;
    join.Pictures(20);
    join.Join();
    join.Pictures(20);
    Player unknown;
    unknown.m_bFpsInvalid = true;
    same("a stream whose rate is not known", join, unknown);
  }
  {
    // the packet after it has not come yet: it goes as it is, and what follows is right
    File f;
    f.Pictures(20);
    f.Join();
    f.Pictures(20);
    Player p;
    Check("the next packet not there yet", Worst(Play(p, f.packets, 0, 20)) > 40);
    Player q;
    Check("only the packets of a stream with no other times ask for the next one", !q.Asks());
    q.Decode(&f.packets[0]);
    Check("which then do", q.Asks() == &q.next);
    File shown;
    shown.Pictures(1, true);
    q.Decode(&shown.packets[0]);
    Check("until they have others", !q.Asks());
  }
  Check("nothing of it is kept for another stream", RESET_AT_OPEN);
  Check("nor after a seek", RESET_AT_FLUSH);
  std::printf("SHARED TIME %s: %d checks, %d failed\n", failures ? "FAILED" : "PASSED", checks, failures);
  return failures != 0;
}
