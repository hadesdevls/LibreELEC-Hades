// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
//
// Hades, host test: the times of the pictures where one packet of the stream has a wrong one
// (xbmc/cores/VideoPlayer/DVDCodecs/Video/PictureTimes.h). With the real header, over streams of several orders of
// pictures, with more or less room between their two times, as a decoder gives them (in the order they are shown, each
// with the decoding time of the packet it came out with), and with the guess of FFmpeg 9.1 (guess_correct_pts(),
// written here again). -DOLD_RULE: that guess for every picture, as before: must fail. And in the source (KODI_TREE):
// the decoder asks for it once for each picture.
// (Measured beside this with FFmpeg 9.1 on two real HEVC files of Dolby Vision: with one wrong time and one picture of
// room, 67 of 70 pictures had another time than theirs, and none has now.)
#include "PictureTimes.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace
{
int g_checks = 0, g_failures = 0;
void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok && ++g_failures <= 20)
    std::printf("FAIL: %s\n", what.c_str());
}

constexpr int64_t NONE = AV_NOPTS_VALUE;

struct Packet
{
  int shown = 0; // its place among the pictures
  int64_t pts = 0, dts = 0, right = 0;
};
struct Picture
{
  int64_t pts = 0, dts = 0, right = 0;
};

// guess_correct_pts() of libavcodec/decode.c
struct Guess
{
  int64_t wrongPts = 0, wrongDts = 0, lastPts = INT64_MIN, lastDts = INT64_MIN;
  int64_t Of(int64_t pts, int64_t dts)
  {
    if (dts != NONE)
    {
      wrongDts += dts <= lastDts;
      lastDts = dts;
    }
    else if (pts != NONE)
      lastDts = pts;
    if (pts != NONE)
    {
      wrongPts += pts <= lastPts;
      lastPts = pts;
    }
    else if (dts != NONE)
      lastPts = dts;
    return (wrongPts <= wrongDts || dts == NONE) && pts != NONE ? pts : dts;
  }
};

// The orders in which the pictures of a group come: the place of each among those of the group
const std::map<std::string, std::vector<int>> ORDERS{{"no order of its own", {0}},
                                                     {"one between two", {1, 0}},
                                                     {"two between two", {2, 0, 1}},
                                                     {"three, one of them a reference", {3, 1, 0, 2}},
                                                     {"seven, in three levels", {7, 3, 1, 0, 2, 5, 4, 6}}};

int Held(const std::vector<int>& order) // how many pictures wait for one that is shown before them
{
  int most = 0;
  for (size_t i = 0; i < order.size(); ++i)
  {
    int before = 0;
    for (size_t k = 0; k < i; ++k)
      before += order[k] > order[i];
    most = std::max(most, before);
  }
  return most;
}

std::vector<Packet> Stream(const std::vector<int>& order, int room, int64_t step, int pictures, int64_t start = 0)
{
  std::vector<Packet> packets;
  const int held = Held(order);
  for (int i = 0; i < pictures; ++i)
  {
    const int shown = i == 0 ? 0 : 1 + (i - 1) / static_cast<int>(order.size()) * static_cast<int>(order.size()) +
                                       order[static_cast<size_t>((i - 1) % static_cast<int>(order.size()))];
    Packet packet;
    packet.shown = shown;
    packet.right = packet.pts = start + (shown + held + room) * step;
    packet.dts = start + i * step;
    packets.push_back(packet);
  }
  return packets;
}

// What a decoder gives: once more pictures wait than the order needs, the first of them
std::vector<Picture> Decoded(const std::vector<Packet>& packets, int held)
{
  std::vector<Picture> pictures;
  std::map<int, Packet> waiting;
  const auto give = [&](int64_t dts) {
    const Packet& packet = waiting.begin()->second;
    pictures.push_back({packet.pts, dts, packet.right});
    waiting.erase(waiting.begin());
  };
  for (const Packet& packet : packets)
  {
    waiting.emplace(packet.shown, packet);
    if (static_cast<int>(waiting.size()) > held)
      give(packet.dts);
  }
  while (!waiting.empty())
    give(NONE);
  return pictures;
}

struct Result
{
  int ours = 0, before = 0, moved = 0, differ = 0, back = 0;
  bool own = false;
};
Result Times(CPictureTimes& times, const std::vector<Picture>& pictures, int64_t step)
{
  Result result;
  Guess guess;
  int64_t last = NONE;
  for (const Picture& picture : pictures)
  {
    const int64_t before = guess.Of(picture.pts, picture.dts);
#ifdef OLD_RULE
    const int64_t ours = before;
    (void)times;
#else
    const int64_t ours = times.Next(picture.pts, picture.dts, before);
#endif
    result.ours += std::abs(ours - picture.right) > step / 4;
    result.before += std::abs(before - picture.right) > step / 4;
    result.differ += ours != before;
    result.moved += times.Moved();
    result.back += last != NONE && ours != NONE && ours <= last;
    last = ours;
  }
  result.own = times.Own();
  return result;
}
CPictureTimes Of(int64_t duration)
{
  CPictureTimes times;
  times.Configure(true, duration);
  return times;
}
void Spoil(std::vector<Packet>& packets, size_t at)
{
  packets[at].pts = packets[at].dts;
}
} // namespace

int main()
{
  int worse = 0;
  for (const auto& [name, order] : ORDERS)
    for (const int64_t step : {int64_t{41708}, int64_t{16683}, int64_t{20000}})
      for (int room = 0; room < 4; ++room)
        for (const int64_t duration : {step, int64_t{0}, 2 * step}) // (a stream that says the rate of its fields, or nothing)
        {
          const int held = Held(order);
          const std::string what = name + ", room for " + std::to_string(room) + ", " + std::to_string(step) + " us, said " +
                                   std::to_string(duration) + ": ";
          // a stream as it should be: nothing changes
          auto packets = Stream(order, room, step, 600);
          {
            CPictureTimes times = Of(duration);
            const Result r = Times(times, Decoded(packets, held), step);
            Check(r.ours == 0 && r.differ == 0 && r.moved == 0 && r.own, what + "a right stream keeps its times");
          }
          if (held == 0)
            continue;
          // the first reference after the first picture with its decoding time
          Spoil(packets, 1);
          {
            CPictureTimes times = Of(duration);
            const auto pictures = Decoded(packets, held);
            const Result r = Times(times, pictures, step);
            Check(r.ours == 0 && r.back == 0 && r.moved <= 1 && r.own,
                  what + std::to_string(r.ours) + " pictures without their time after a wrong one");
            worse += r.before > 500;
            // ... after a seek back to it, at once
            times.Flush();
            const Result again = Times(times, pictures, step);
            Check(again.ours == 0 && again.own, what + "... and again after a seek back");
            // ... also where few pictures went between both
            CPictureTimes soon = Of(duration);
            const std::vector<Picture> first(pictures.begin(), pictures.begin() + 60);
            Times(soon, first, step);
            soon.Flush();
            const Result once = Times(soon, pictures, step);
            Check(once.ours == 0 && once.own, what + "... and after one that comes soon");
          }
          // a wrong one in the middle, and another far from it
          packets = Stream(order, room, step, 1200);
          const size_t group = order.size();
          Spoil(packets, 1 + 30 * group);
          Spoil(packets, 1 + 30 * group + (CPictureTimes::ALONE / group + 2) * group);
          {
            CPictureTimes times = Of(duration);
            const Result r = Times(times, Decoded(packets, held), step);
            Check(r.ours == 0 && r.back == 0 && r.own, what + "two wrong ones far apart");
          }
          // without decoding times (Matroska)
          packets = Stream(order, room, step, 600);
          Spoil(packets, 1);
          {
            auto pictures = Decoded(packets, held);
            for (Picture& picture : pictures)
              picture.dts = NONE;
            CPictureTimes times = Of(duration);
            const Result r = Times(times, pictures, step);
            Check(r.ours == 0 && r.back == 0, what + "a stream without decoding times");
          }
          // a file whose presentation times are all its decoding times: FFmpeg's guess, as before
          for (size_t i = 0; i < packets.size(); ++i)
            Spoil(packets, i);
          {
            CPictureTimes times = Of(duration);
            const Result r = Times(times, Decoded(packets, held), step);
            Check(!r.own && r.differ <= 1 + static_cast<int>(group), what + "a file with all its times wrong: " +
                                                                         std::to_string(r.differ) + " not as before");
          }
        }
  Check(worse > 0, "FFmpeg's guess leaves the pictures after a wrong one without their time");

  // another part of the stream, whose times start again: both go back, and it is no wrong time
  {
    const auto& order = ORDERS.at("two between two");
    for (const int64_t start : {int64_t{0}, int64_t{400000}})
    {
      auto pictures = Decoded(Stream(order, 0, 40000, 31, 1000000), 1);
      const auto next = Decoded(Stream(order, 0, 40000, 31, start), 1);
      std::erase_if(pictures, [](const Picture& picture) { return picture.dts == NONE; });
      pictures.insert(pictures.end(), next.begin(), next.end());
      CPictureTimes times = Of(40000);
      const Result r = Times(times, pictures, 40000);
      Check(r.ours == 0 && r.moved == 0 && r.own, "times that start again at " + std::to_string(start));
    }
  }
#ifndef OLD_RULE
  // what nothing is known of stays as FFmpeg gives it
  {
    CPictureTimes times;
    times.Configure(false, 40000);
    Check(times.Next(100, 100, 7) == 7 && times.Next(50, 200, 8) == 8 && !times.Own(), "another format");
    times.Configure(true, 40000);
    Check(times.Next(0, 0, 0) == 0 && times.Next(NONE, 40000, 40000) == 40000 && !times.Own() &&
              times.Next(40000, 80000, 80000) == 80000,
          "a picture without a time");
    times.Configure(true, 0);
    Check(times.Next(40000, 0, 40000) == 40000 && times.Next(0, 40000, 41000) == 41000 && !times.Own(),
          "a wrong time where nothing says how long a picture lasts");
    times.Configure(true, -5);
    Check(times.Own() && times.Next(40000, NONE, 40000) == 40000 && times.Next(80000, NONE, 80000) == 80000 &&
              times.Next(60000, NONE, 60000) == 120000 && times.Moved() && times.Next(160000, NONE, 160000) == 160000 &&
              !times.Moved(),
          "... and where the pictures before it do");
    times.Configure(true, 40000);
    Check(times.Next(40000, 0, 40000) == 40000 && times.Next(20000, 40000, 20000) == 80000 && times.Moved(),
          "... and where only the stream does");
    Check(times.Next(60000, 80000, 90000) == 90000 && !times.Own() && !times.Moved(),
          "a picture that comes before the place of a wrong one is another wrong one");
  }
#endif

  std::ifstream in(std::string(KODI_TREE) + "/xbmc/cores/VideoPlayer/DVDCodecs/Video/DVDVideoCodecFFmpeg.cpp");
  std::string text;
  for (char c; in.get(c);)
    if (c != ' ' && c != '\n')
      text += c;
  const std::string asked = "m_pDecodedFrame->best_effort_timestamp=m_pictureTimes.Next(m_pDecodedFrame->pts,"
                            "m_pDecodedFrame->pkt_dts,m_pDecodedFrame->best_effort_timestamp);";
  const size_t at = text.find(asked);
  Check(at != std::string::npos && text.find("m_pictureTimes.Next(", at + asked.size()) == std::string::npos,
        "the decoder asks once for the time of a picture");
  Check(at < text.find("int64_tframePTS=m_pDecodedFrame->best_effort_timestamp;"), "... before it uses it");
  Check(text.find("m_dropCtrl.Reset(false);m_pictureTimes.Flush();") != std::string::npos, "... and says when it is flushed");
  Check(text.find("m_pictureTimes.Configure(m_pCodecContext->codec_id==AV_CODEC_ID_HEVC||"
                  "m_pCodecContext->codec_id==AV_CODEC_ID_H264,") != std::string::npos,
        "... for the formats with an order of their own");
  Check(text.find("m_pFrame->pts!=AV_NOPTS_VALUE&&!m_pictureTimes.Own()?m_pFrame->pts") != std::string::npos,
        "... and the time of Dolby Vision is the same one");
  std::printf("PICTURE-TIMES %s: %d checks, %d failed\n", g_failures ? "FAILED" : "PASSED", g_checks, g_failures);
  return g_failures ? 1 : 0;
}
