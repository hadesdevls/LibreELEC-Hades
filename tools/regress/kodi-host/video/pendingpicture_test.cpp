// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Hades, host test: a picture that waits for the renderer goes out before another packet is taken
// (xbmc/cores/VideoPlayer/PendingPicture.h, CVideoPlayerVideo::Process()). With the real header, a simulation of the
// video thread as CVideoPlayerVideo writes it: the message queue (priority messages first, packets at priority 0), a
// decoder of numbered pictures, some of them held for a few packets, that takes a packet whenever it has handed out
// the picture it had, a renderer of a few buffers that lets one go at each frame while the clock runs, the wait for one
// (500 ms) and the picture kept when it runs out. Every way the clock stands (a pause of the speed, GENERAL_PAUSE, a
// clock held by the display), for 0 to 3 s, with 0 to 4 priority messages at its end and during it, at each of the first
// pictures: every picture is shown, once and in order; a flush lets the kept one go and packets are taken again; no
// message waits longer than the wait for a buffer.
// -DOLD_RULE: priority messages only for the message after the refusal, as before: must fail.
// And in the source (KODI_TREE): CVideoPlayerVideo asks the rule with the picture it keeps.
#include "PendingPicture.h"

#include <cstdio>
#include <deque>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace std::chrono_literals;
namespace PP = KODI::VIDEOPLAYER::PENDING_PICTURE;

namespace
{
int g_checks = 0, g_failures = 0;
void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok && ++g_failures <= 20)
    std::printf("FAIL: %s\n", what.c_str());
}

enum class Msg
{
  PACKET,
  SPEED0,
  SPEED1,
  PAUSE,
  RESUME,
  ASK,
  FLUSH
};
struct Item
{
  Msg msg;
  int number;
  double at; //!< when it comes, ms
};

constexpr int BUFFERS = 4;
constexpr double FRAME = 1000.0 / 24.0;
constexpr double WAIT = 500.0;

struct Result
{
  std::vector<int> shown;
  double latest = 0.0; //!< the longest a priority message waited
};

//! packets: how many; hold: pictures the decoder keeps before it gives the first; stand/run: when the clock stands
Result Run(int packets, int hold, double stand, double run, std::vector<Item> priority)
{
  Result r;
  std::deque<int> queue, decoder, renderer;
  for (int i = 0; i < packets; ++i)
    queue.push_back(i);
  double now = 0.0, nextFree = FRAME;
  int picture = -1; //!< m_picture
  bool again = false, paused = false, onlyPriority = false;
  // the renderer shows a picture at each frame while the clock runs
  const auto pass = [&](double until)
  {
    for (; nextFree <= until; nextFree += FRAME)
      if (!(nextFree >= stand && nextFree < run) && !renderer.empty())
      {
        r.shown.push_back(renderer.front());
        renderer.pop_front();
      }
    now = until;
  };
  const auto output = [&]
  {
    for (double waited = 0.0; renderer.size() >= BUFFERS; waited += 1.0)
    {
      if (waited >= WAIT)
        return false;
      pass(now + 1.0);
    }
    renderer.push_back(picture);
    return true;
  };
  //! GetPicture(&m_picture) and OutputPicture(): true when the picture is kept
  const auto decoded = [&](bool drain)
  {
    if (decoder.empty() || (!drain && static_cast<int>(decoder.size()) <= hold))
      return false;
    picture = decoder.front();
    decoder.pop_front();
    again = !output();
    return again;
  };
  for (int loops = 0; now < run + 3000.0 + packets * FRAME && loops < 200000; ++loops)
  {
    const bool waits = again && picture >= 0;
#ifdef OLD_RULE
    const PP::Take take = PP::NextMessage(false, paused, onlyPriority, false && waits, false, 417ms);
#else
    const PP::Take take = PP::NextMessage(false, paused, onlyPriority, waits, false, 417ms);
#endif
    onlyPriority = false;
    double until = now + static_cast<double>(take.timeout.count());
    Item item{Msg::PACKET, -1, -1.0};
    if (!priority.empty() && priority.front().at <= until)
    {
      item = priority.front();
      if (item.at > now && take.priority == 0 && !queue.empty())
        item.at = -1.0; // a packet is there before it
      else
      {
        priority.erase(priority.begin());
        r.latest = std::max(r.latest, now - item.at);
        pass(std::max(now, item.at));
      }
    }
    if (item.at < 0.0)
    {
      if (take.priority > 0 || queue.empty())
      {
        pass(until);
        if (waits)
        {
          again = !output();
          onlyPriority = again;
        }
        else if (!paused && decoded(queue.empty()))
          onlyPriority = true;
        continue;
      }
      decoder.push_back(queue.front());
      queue.pop_front();
      if (decoded(false))
        onlyPriority = true;
      continue;
    }
    if (item.msg == Msg::PAUSE || item.msg == Msg::RESUME)
      paused = item.msg == Msg::PAUSE;
    if (item.msg == Msg::FLUSH)
    {
      picture = -1;
      decoder.clear();
      renderer.clear();
    }
  }
  return r;
}
} // namespace

int main()
{
  constexpr int PACKETS = 40;
  for (const int hold : {0, 1, 3})
    for (int at = 3; at < 12; ++at)
      for (const double length : {0.0, 200.0, 900.0, 3000.0})
        for (int way = 0; way < 3; ++way)
          for (int more = 0; more < 5; ++more)
          {
            const double stand = at * FRAME + 7.0, run = stand + length;
            std::vector<Item> priority;
            if (way < 2)
              priority.push_back({way ? Msg::PAUSE : Msg::SPEED0, 0, stand});
            for (int i = 0; i < more / 2; ++i)
              priority.push_back({Msg::ASK, 0, stand + length * (i + 1) / 4});
            if (way < 2)
              priority.push_back({way ? Msg::RESUME : Msg::SPEED1, 0, run});
            for (int i = 0; i < more - more / 2; ++i)
              priority.push_back({Msg::ASK, 0, run + i * 2.0});
            const Result r = Run(PACKETS, hold, stand, run, priority);
            std::string lost;
            bool order = r.shown.size() == PACKETS;
            for (size_t i = 0; order && i < r.shown.size(); ++i)
              order = r.shown[i] == static_cast<int>(i);
            std::ostringstream s;
            s << "hold " << hold << ", clock stands " << length << " ms at " << stand << ", way " << way << ", "
              << more << " messages: " << r.shown.size() << " of " << PACKETS << " pictures shown, in order";
            Check(order, s.str());
            Check(r.latest <= WAIT + 2.0, s.str() + "; a message waited " + std::to_string(r.latest) + " ms");
          }
  // a flush while a picture is kept: let go, and the packets after it are taken
  {
    const Result r = Run(PACKETS, 0, 300.0, 2300.0, {{Msg::SPEED0, 0, 300.0}, {Msg::FLUSH, 0, 1500.0}, {Msg::SPEED1, 0, 2300.0}});
    bool order = !r.shown.empty() && r.shown.back() == PACKETS - 1;
    for (size_t i = 1; order && i < r.shown.size(); ++i)
      order = r.shown[i] > r.shown[i - 1];
    Check(order, "a flush while a picture is kept: the packets after it are shown");
  }
  // the rule itself: packets only when nothing holds them back
  Check(PP::NextMessage(false, false, false, false, false, 400ms).priority == 0, "nothing waits: a packet");
  Check(PP::NextMessage(false, false, false, false, false, 400ms).timeout == 400ms, "nothing waits: the wait asked for");
  Check(PP::NextMessage(false, false, false, true, false, 400ms).priority == 1, "a picture waits: no packet");
  Check(PP::NextMessage(false, false, false, true, false, 400ms).timeout == 1ms, "a picture waits: it is offered again soon");
  Check(PP::NextMessage(false, true, false, true, false, 400ms).timeout == 400ms, "paused: the wait asked for, as before");
  Check(PP::NextMessage(true, false, false, true, false, 400ms).timeout == 400ms, "the clock is waited for: as before");
  Check(PP::NextMessage(true, true, true, false, false, 400ms).timeout == 1ms, "priority only: soon, as before");
  // (a picture before the target of a seek was dropped)
  Check(PP::NextMessage(false, false, true, false, true, 400ms).timeout == 0ms &&
            PP::NextMessage(false, false, true, false, true, 400ms).priority == 1,
        "one dropped before the target of a seek: the messages looked at, and the next one at once");
  Check(PP::NextMessage(false, true, true, false, true, 400ms).timeout == 1ms &&
            PP::NextMessage(false, false, true, true, true, 400ms).timeout == 1ms,
        "... but not while paused, nor while a picture waits");
  Check(PP::NextMessage(false, false, false, false, true, 400ms).timeout == 400ms, "... nor once the decoder has no more");

  std::ifstream f(std::string(KODI_TREE) + "/xbmc/cores/VideoPlayer/VideoPlayerVideo.cpp");
  std::stringstream all;
  all << f.rdbuf();
  std::string text;
  for (const char c : all.str())
    if (c != ' ' && c != '\n')
      text += c;
  Check(text.find("NextMessage(m_syncState==IDVDStreamPlayer::SYNC_WAITSYNC,m_paused,onlyPrioMsgs,"
                  "m_outputSate==OUTPUT_AGAIN&&m_picture.videoBuffer,seekDropped,timeout)") != std::string::npos,
        "VideoPlayerVideo.cpp: the loop asks the rule with the picture it keeps");
  Check(text.find("constboolmore=ProcessDecoderOutput(frametime,pts);seekDropped=more&&m_seekDrop.Count()>before;"
                  "returnmore;") != std::string::npos &&
            text.find("onlyPrioMsgs=false;seekDropped=false;if(MSGQ_IS_ERROR(ret))") != std::string::npos,
        "VideoPlayerVideo.cpp: ... and with the picture just dropped, once");
  Check(text.find("GetMessage(pMsg,take.timeout,take.priority,m_sharedTime.Follows()?&next:nullptr)") != std::string::npos,
        "VideoPlayerVideo.cpp: the message is taken as the rule says");
  const std::string begin = "voidCVideoPlayerVideo::OutputDecodedPicture(){";
  const auto entry = text.find(begin);
  const auto last = text.find("CVideoPlayerVideo::EOutputStateCVideoPlayerVideo::OutputPicture(", entry);
  Check(entry != std::string::npos && last != std::string::npos, "one result path for a decoded picture");
  if (entry != std::string::npos && last != std::string::npos)
  {
    const auto result = text.substr(entry, last - entry);
    const auto keep = result.find("if(m_outputSate==OUTPUT_AGAIN||!m_startPicturePts)return;");
    const auto takeFirst = result.find("constdoublefirst=*m_startPicturePts;m_startPicturePts.reset();");
    const auto accepted = result.find("if(m_outputSate!=OUTPUT_NORMAL||(m_picture.iFlags&DVP_FLAG_DROPPED)||"
                                      "m_syncState!=IDVDStreamPlayer::SYNC_STARTING||m_bStop||m_bAbortOutput)return;");
    const auto wait = result.find("m_syncState=IDVDStreamPlayer::SYNC_WAITSYNC;");
    const auto post = result.find("CDVDMsg::PLAYER_STARTED,msg");
    Check(keep < takeFirst && takeFirst < accepted && accepted < wait && wait < post && post != std::string::npos,
          "a wait keeps the first timestamp and only an accepted picture starts the clock");
    Check(result.find("msg.timestamp=first==DVD_NOPTS_VALUE?first:first+DVD_MSEC_TO_TIME(m_renderManager.GetDelay());")
              < post,
          "one presentation delay and no invented timestamp");
  }
  Check(text.find("m_startPicturePts=hasTimestamp?m_picture.pts:DVD_NOPTS_VALUE;OutputDecodedPicture();")
            != std::string::npos,
        "the renderer's timestamp, not the decoder's next estimate");
  Check(text.find("if(m_outputSate==OUTPUT_AGAIN&&m_picture.videoBuffer){OutputDecodedPicture();")
            != std::string::npos &&
            text.find("constautoofferAgain=[this]{OutputDecodedPicture();") != std::string::npos,
        "both retry paths announce the first picture");
  std::printf("%s (%d checks, %d failed)\n", g_failures ? "PENDING-PICTURE FAILED" : "PENDING-PICTURE PASSED",
              g_checks, g_failures);
  return g_failures ? 1 : 0;
}
