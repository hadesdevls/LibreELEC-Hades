/*
 *  Copyright (C) 2026 Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// The player's side of the question to a receiver (Kodi: xbmc/network/ReceiverLink.h, ReceiverPlan.h): what it makes of
// programs that say what they should not, whether what a receiver says is what Hades sends, and when it is asked.
//   player_test HOW-MANY-AT-RANDOM
//   player_test ask SOCKET BRAND ADDRESS | seek SOCKET MILLISECONDS     (for receivers_test.py, with hades-near itself)

#include "network/ReceiverPlan.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <thread>

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

using namespace RECEIVER;

namespace
{
int g_good = 0, g_bad = 0;
std::string g_path;

void Check(bool good, const std::string& what, const std::string& got = {})
{
  ++(good ? g_good : g_bad);
  if (!good)
    printf("FAIL: %s: %s\n", what.c_str(), got.c_str());
}

std::string Written(const Heard& heard)
{
  std::string speakers;
  for (const auto& name : heard.speakers)
    speakers += (speakers.empty() ? "" : ",") + name;
  char text[600];
  snprintf(text, sizeof text, "%s %s %u %d.%d.%d %d.%d.%d %s %u said=%s mode=%s", heard.standby ? "standby" : "on", heard.format.c_str(), heard.rate, heard.in[0], heard.in[1], heard.in[2], heard.out[0],
           heard.out[1], heard.out[2], speakers.empty() ? "-" : speakers.c_str(), heard.more, heard.said.c_str(), heard.mode.c_str());
  return text;
}

//! In the place of hades-near: it says all that at once, or a piece at a time, and stays or goes
class Program
{
public:
  Program(std::string says, bool stays = false, size_t piece = 0) : m_says(std::move(says)), m_stays(stays), m_piece(piece)
  {
    unlink(g_path.c_str());
    sockaddr_un at{};
    at.sun_family = AF_UNIX;
    std::strncpy(at.sun_path, g_path.c_str(), sizeof at.sun_path - 1);
    m_listen = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (bind(m_listen, reinterpret_cast<sockaddr*>(&at), sizeof at) != 0 || listen(m_listen, 4) != 0)
      abort();
    m_thread = std::thread(
        [this]
        {
          const int one = accept(m_listen, nullptr, nullptr);
          if (one < 0)
            return;
          const size_t most = m_piece ? m_piece : std::max<size_t>(m_says.size(), 1);
          for (size_t from = 0; from < m_says.size(); from += most)
          {
            if (send(one, m_says.data() + from, std::min(most, m_says.size() - from), MSG_NOSIGNAL) < 0)
              break;
            if (m_piece)
              std::this_thread::sleep_for(std::chrono::milliseconds(1));
          }
          if (!m_stays)
            shutdown(one, SHUT_WR);
          char part[512];
          for (ssize_t size; (size = recv(one, part, sizeof part, 0)) > 0;)
            asked.append(part, static_cast<size_t>(size));
          close(one);
        });
  }
  ~Program() { End(); }
  void End()
  {
    if (!m_thread.joinable())
      return;
    shutdown(m_listen, SHUT_RDWR);
    m_thread.join();
    close(m_listen);
  }
  std::string asked;

private:
  std::string m_says;
  bool m_stays;
  size_t m_piece;
  int m_listen;
  std::thread m_thread;
};

const std::string HELLO = "hades-near 1\n";

std::string Asked(const std::string& says, Heard& heard, size_t piece = 0)
{
  Program program(says, false, piece);
  CLink link(g_path);
  return link.Ask("denon", "192.168.1.20", heard);
}

void Words()
{
  Heard heard;
  {
    Program program(HELLO + "said Atmos/TrueHD\nmode Dolby Atmos\nheard on truehd-atmos 48000 7.1.0 5.1.4 FL,FR,FC,LFE 2\n");
    CLink link(g_path);
    const std::string wrong = link.Ask("denon", "192.168.1.20", heard);
    program.End();
    Check(wrong.empty() && Written(heard) == "on truehd-atmos 48000 7.1.0 5.1.4 FL,FR,FC,LFE 2 said=Atmos/TrueHD mode=Dolby Atmos", "an answer", wrong + " " + Written(heard));
    Check(program.asked == "ask denon 192.168.1.20\n", "what is asked", program.asked);
  }
  for (const size_t piece : {1u, 7u})
  {
    const std::string wrong = Asked(HELLO + "said PCM\nheard on pcm 192000 2.0.0 0.0.0 - 0\n", heard, piece);
    Check(wrong.empty() && Written(heard) == "on pcm 192000 2.0.0 0.0.0 - 0 said=PCM mode=", "an answer in pieces", wrong + " " + Written(heard));
  }
  Check(Asked(HELLO + "heard standby unknown 0 0.0.0 0.0.0 - 0\n", heard).empty() && heard.standby, "one that is off", Written(heard));
  for (const char* word : {"brand", "address", "unreachable", "silent", "other", "internal"})
    Check(Asked(HELLO + "error " + word + "\n", heard) == word && heard == Heard{}, std::string("error ") + word);
  // (each one is wrong in one thing)
  for (const std::string says : {
           "", "hades-near 2\n", "hades-near 1", "hades-meter 1\n", "\n", "hades-near 1\nerror\n", "hades-near 1\nerror x\n", "hades-near 1\nheard on\n",
           "hades-near 1\nheard off pcm 48000 2.0.0 0.0.0 - 0\n", "hades-near 1\nheard on mp3 48000 2.0.0 0.0.0 - 0\n", "hades-near 1\nheard on pcm 48000x 2.0.0 0.0.0 - 0\n",
           "hades-near 1\nheard on pcm -1 2.0.0 0.0.0 - 0\n", "hades-near 1\nheard on pcm 99999999 2.0.0 0.0.0 - 0\n", "hades-near 1\nheard on pcm 99999999999999999999 2.0.0 0.0.0 - 0\n",
           "hades-near 1\nheard on pcm 48000 2.0 0.0.0 - 0\n", "hades-near 1\nheard on pcm 48000 2.0.0.0 0.0.0 - 0\n", "hades-near 1\nheard on pcm 48000 99.0.0 0.0.0 - 0\n",
           "hades-near 1\nheard on pcm 48000 2.0.0 0.0.0 FL,XX 0\n", "hades-near 1\nheard on pcm 48000 2.0.0 0.0.0 FL,FL 0\n", "hades-near 1\nheard on pcm 48000 2.0.0 0.0.0 FL, 0\n",
           "hades-near 1\nheard on pcm 48000 2.0.0 0.0.0  0\n", "hades-near 1\nheard on pcm 48000 2.0.0 0.0.0 - 65\n", "hades-near 1\nheard on pcm 48000 2.0.0 0.0.0 - 0 0\n",
           "hades-near 1\nheard on pcm 48000 2.0.0 0.0.0 -\n", "hades-near 1\nsaid \nheard on pcm 48000 2.0.0 0.0.0 - 0\n", "hades-near 1\nsaid a\nsaid b\nheard on pcm 48000 2.0.0 0.0.0 - 0\n",
           "hades-near 1\nsaid [B]x\nheard on pcm 48000 2.0.0 0.0.0 - 0\n", "hades-near 1\nmode \x1b[2J\nheard on pcm 48000 2.0.0 0.0.0 - 0\n",
           "hades-near 1\nmode a\xe2\x80\xae""b\nheard on pcm 48000 2.0.0 0.0.0 - 0\n", "hades-near 1\nmode a\xe2\x80\nheard on pcm 48000 2.0.0 0.0.0 - 0\n",
           "hades-near 1\nmode a\xc0\xaf\nheard on pcm 48000 2.0.0 0.0.0 - 0\n", "hades-near 1\nmode a\xed\xa0\x80\nheard on pcm 48000 2.0.0 0.0.0 - 0\n",
           "hades-near 1\nmode a\x85\x85\nheard on pcm 48000 2.0.0 0.0.0 - 0\n", "hades-near 1\nmode a\xc2\x85\nheard on pcm 48000 2.0.0 0.0.0 - 0\n", "hades-near 1\nok\n", "hades-near 1\nfound denon 192.168.1.20 X\n"})
    Check(Asked(says, heard) == "nonsense" && heard == Heard{}, "nonsense: " + says.substr(0, 60), Written(heard));
  Check(Asked(HELLO + "said " + std::string(48, 'x') + "\nheard on pcm 48000 2.0.0 0.0.0 - 0\n", heard) == "nonsense", "a text that is too long", heard.said);
  Check(Asked(HELLO + "said " + std::string(47, 'x') + "\nheard on pcm 48000 2.0.0 0.0.0 - 0\n", heard).empty(), "one that is not");
  Check(Asked(HELLO + "said Sal\xc3\xb3n \xf0\x9f\x8e\xb5\nheard on pcm 48000 2.0.0 0.0.0 - 0\n", heard).empty() && heard.said == "Sal\xc3\xb3n \xf0\x9f\x8e\xb5", "a text of any language", heard.said);
  {
    // (a line that never ends: it is not kept)
    const auto start = std::chrono::steady_clock::now();
    Program program(HELLO + std::string(3000, 'x'), true);
    Check(CLink(g_path).Ask("denon", "192.168.1.20", heard) == "nonsense", "a line without end");
    Check(std::chrono::steady_clock::now() - start < std::chrono::seconds(1), "a line without end, and nobody waits for it");
  }
  Check(CLink("/nowhere/near.sock").Ask("denon", "192.168.1.20", heard) == "absent", "no program");
  Check(CLink(std::string(300, 'x')).Ask("denon", "192.168.1.20", heard) == "absent", "a socket that cannot be");
  for (const auto& [brand, address, word] : {std::tuple{"sony", "192.168.1.20", "brand"}, {"denon\nseek 9", "192.168.1.20", "brand"}, {"", "192.168.1.20", "brand"}, {"denon", "192.168.1.20\nseek 9", "address"},
                                             {"denon", "192.168.1", "address"}, {"denon", "192.168.1.256", "address"}, {"denon", "192.168.1.20.1", "address"}, {"denon", "", "address"}, {"denon", "tv.local", "address"}})
  {
    Program program(HELLO);
    Check(CLink(g_path).Ask(brand, address, heard) == word, std::string("nothing is asked: ") + brand + " " + address);
    program.End();
    Check(program.asked.empty(), "nothing is said to the program", program.asked);
  }

  std::vector<Found> found;
  const auto add = [&found](const Found& one) { found.push_back(one); };
  {
    Program program(HELLO + "found denon 192.168.1.20 Living room (AVR-X3800H)\nfound sonos 10.0.0.7 Sal\xc3\xb3n\nok\n");
    const std::string wrong = CLink(g_path).Seek(4000, add);
    program.End();
    Check(wrong.empty() && found == std::vector<Found>{{"denon", "192.168.1.20", "Living room (AVR-X3800H)"}, {"sonos", "10.0.0.7", "Sal\xc3\xb3n"}}, "who there is", wrong);
    Check(program.asked == "seek 4000\n", "how it is asked", program.asked);
  }
  std::string lots = HELLO;
  for (int i = 0; i < 33; ++i)
    lots += "found denon 192.168.1.20 X\n";
  for (const std::string& says : {HELLO + "found lg 192.168.1.20 X\nok\n", HELLO + "found denon 192.168.1.300 X\nok\n", HELLO + "found denon 192.168.1.20 \nok\n", HELLO + "found denon 192.168.1.20 " + std::string(64, 'x') + "\nok\n",
                                  HELLO + "found denon 192.168.1.20 [COLOR red]\nok\n", HELLO + "heard on pcm 48000 2.0.0 0.0.0 - 0\n", lots + "ok\n"})
  {
    Program program(says);
    Check(CLink(g_path).Seek(1000, add) == "nonsense", "nobody that cannot be: " + says.substr(13, 60));
  }
  {
    // the user goes away
    Program program(HELLO, true);
    CLink link(g_path);
    std::thread other(
        [&link]
        {
          std::this_thread::sleep_for(std::chrono::milliseconds(150));
          link.Cancel();
        });
    const auto start = std::chrono::steady_clock::now();
    Check(link.Seek(15000, add) == "stopped", "stopped");
    Check(std::chrono::steady_clock::now() - start < std::chrono::milliseconds(400), "... at once");
    other.join();
  }
}

//! Whatever it says, what comes out is one of the words, or an answer that can be
void AtRandom(int times)
{
  std::mt19937 rnd(31);
  const std::string good = "said Atmos/TrueHD\nmode Sal\xc3\xb3n\nheard on truehd-atmos 48000 7.1.0 5.1.4 FL,FR,FC,LFE 2\n";
  int kept = 0;
  for (int i = 0; i < times; ++i)
  {
    std::string says = good;
    for (unsigned k = 0; k <= rnd() % 3; ++k)
    {
      const size_t at = rnd() % says.size();
      if (rnd() % 3 == 0)
        says.erase(at, 1 + rnd() % 6);
      else if (rnd() % 2)
        says[at] = static_cast<char>(rnd());
      else
        says.insert(at, says.substr(rnd() % says.size(), rnd() % 20));
    }
    Heard heard;
    const std::string wrong = Asked(HELLO + says, heard);
    const bool known = wrong.empty() || wrong == "nonsense";
    bool fits = heard.said.size() <= 47 && heard.mode.size() <= 47 && heard.rate <= 768000 && heard.more <= 64 && (heard.said + heard.mode).find_first_of(std::string("[]\n\r\t\0\x1b\x7f", 8)) == std::string::npos;
    for (const int n : {heard.in[0], heard.in[1], heard.in[2], heard.out[0], heard.out[1], heard.out[2]})
      fits = fits && n >= 0 && n <= 32;
    kept += wrong.empty();
    Check(known && fits && (wrong.empty() ? !heard.format.empty() : heard == Heard{}), "at random, " + std::to_string(i), wrong + " " + Written(heard));
  }
  Check(times < 100 || (kept > times / 20 && kept < times), "some of them are still an answer, and some are not", std::to_string(kept));
}

void Same()
{
  using T = CAEStreamInfo;
  const auto sent = [](T::DataType type, const char* codec) { return SentOf(false, type, codec); };
  const Sent pcm = SentOf(true, T::STREAM_TYPE_NULL, "truehd_atmos"), dd = sent(T::STREAM_TYPE_AC3, "ac3"), ddp = sent(T::STREAM_TYPE_EAC3, "eac3"), joc = sent(T::STREAM_TYPE_EAC3, "eac3_ddp_atmos"),
             truehd = sent(T::STREAM_TYPE_TRUEHD, "truehd"), atmos = sent(T::STREAM_TYPE_TRUEHD, "truehd_atmos"), dts = sent(T::STREAM_TYPE_DTSHD_CORE, "dtshd_ma_x"), hr = sent(T::STREAM_TYPE_DTSHD, "dtshd_hra"),
             ma = sent(T::STREAM_TYPE_DTSHD_MA, "dtshd_ma"), dtsx = sent(T::STREAM_TYPE_DTSHD_MA, "dtshd_ma_x"), imax = sent(T::STREAM_TYPE_DTSHD_MA, "dtshd_ma_x_imax"), none = sent(T::STREAM_TYPE_NULL, "aac");
  for (const auto& [one, name] : {std::pair{pcm, "PCM"}, {dd, "Dolby Digital"}, {ddp, "Dolby Digital Plus"}, {joc, "Dolby Atmos (Dolby Digital Plus)"}, {truehd, "Dolby TrueHD"}, {atmos, "Dolby Atmos (Dolby TrueHD)"},
                                  {dts, "DTS"}, {hr, "DTS-HD"}, {ma, "DTS-HD Master Audio"}, {dtsx, "DTS:X"}, {imax, "DTS:X"}, {none, ""}})
    Check(NameOf(one) == name, std::string("the name of what is sent: ") + name, NameOf(one));
  struct Row
  {
    Sent sent;
    const char *format, *mode, *said;
    Told want;
  };
  const Row rows[] = {
      // what each receiver says of the same track
      {atmos, "truehd-atmos", "", "Dolby Atmos/TrueHD", Told::SAME},
      {atmos, "mat-atmos", "", "", Told::SAME},
      {atmos, "atmos", "", "Atmos", Told::SAME},
      {atmos, "truehd", "Dolby Atmos", "Dolby TrueHD", Told::SAME},
      {atmos, "truehd", "DOLBY ATMOS", "Dolby TrueHD", Told::SAME},
      {atmos, "truehd", "Dolby Surround", "Dolby TrueHD", Told::NO_OBJECTS},
      {atmos, "truehd", "Dolby Atmos Matrix", "Dolby TrueHD", Told::NO_OBJECTS},
      {atmos, "mat", "Dolby Surround", "", Told::NO_OBJECTS},
      {atmos, "ddp-atmos", "", "", Told::ANOTHER},
      {atmos, "dd", "", "", Told::ANOTHER},
      {atmos, "pcm", "", "", Told::ANOTHER},
      {atmos, "unknown", "Dolby Atmos", "Dolby", Told::SAME},
      {atmos, "unknown", "Dolby Surround", "Dolby", Told::SAYS},
      {atmos, "unknown", "", "", Told::NOT_SAID},
      {atmos, "none", "", "", Told::NO_SIGNAL},
      {truehd, "truehd", "", "", Told::SAME},
      {truehd, "dd", "", "", Told::ANOTHER},
      {truehd, "unknown", "Dolby Atmos", "Dolby", Told::SAYS},
      {joc, "ddp-atmos", "", "", Told::SAME},
      {joc, "atmos", "", "", Told::SAME},
      {joc, "ddp", "Dolby Atmos", "", Told::SAME},
      {joc, "ddp", "Dolby Surround", "", Told::NO_OBJECTS},
      {joc, "dd", "", "", Told::ANOTHER},
      {joc, "truehd-atmos", "", "", Told::ANOTHER},
      {ddp, "ddp", "", "", Told::SAME},
      {ddp, "dd", "", "", Told::ANOTHER},
      {dd, "dd", "Dolby Surround", "", Told::SAME},
      {dd, "ddp", "", "", Told::ANOTHER},
      {dts, "dts", "", "", Told::SAME},
      {dts, "dts-es", "", "", Told::SAME},
      {dts, "dtshd-ma", "", "", Told::ANOTHER},
      {hr, "dtshd-hr", "", "", Told::SAME},
      {ma, "dtshd-ma", "", "", Told::SAME},
      {ma, "dtshd", "", "", Told::SAME},
      {ma, "dts", "", "", Told::ANOTHER},
      {dtsx, "dtsx", "", "", Told::SAME},
      {dtsx, "dtshd-ma", "DTS:X", "", Told::SAME},
      {dtsx, "dtshd-ma", "DTS Neural:X", "", Told::NO_OBJECTS},
      {dtsx, "dtshd-ma", "Dolby Atmos", "", Told::NO_OBJECTS},
      {dtsx, "dts", "", "", Told::ANOTHER},
      {imax, "imax", "", "", Told::SAME},
      {pcm, "pcm", "Dolby Surround", "", Told::SAME},
      {pcm, "auro", "", "", Told::SAME},
      {pcm, "dd", "", "", Told::ANOTHER},
      {none, "pcm", "", "", Told::SAYS},
  };
  for (const Row& row : rows)
  {
    Heard heard;
    heard.format = row.format;
    heard.mode = row.mode;
    heard.said = row.said;
    const Told told = Compare(row.sent, heard);
    Check(told == row.want, std::string("sent ") + NameOf(row.sent) + ", heard " + row.format + " (" + row.mode + ")", std::to_string(static_cast<int>(told)));
    heard.standby = true;
    Check(Compare(row.sent, heard) == Told::STANDBY, "one that is off");
  }
  // every format has a name, but those that say nothing
  for (const char* format : {"pcm", "dd", "ddp", "ddp-atmos", "truehd", "truehd-atmos", "mat", "mat-atmos", "atmos", "dts", "dts-es", "dts-96", "dts-express", "dtshd", "dtshd-hr", "dtshd-ma", "dtsx", "imax", "auro", "aac", "dsd"})
  {
    Heard heard;
    heard.format = format;
    heard.said = "its own";
    Check(NameOf(heard) != "its own" && !NameOf(heard).empty(), std::string("the name of ") + format, NameOf(heard));
  }
  Heard heard;
  heard.format = "unknown";
  heard.said = "Dolby";
  Check(NameOf(heard) == "Dolby", "what has no name keeps its own", NameOf(heard));
  // the line of the report
  heard.format = "dd";
  heard.mode = "Dolby Surround";
  heard.out = {5, 1, 0};
  Check(InShort(Told::ANOTHER, heard) == "another, Dolby Digital, Dolby Surround, 5.1", "the line of the report", InShort(Told::ANOTHER, heard));
  Check(InShort(Told::UNREACHABLE, {}) == "unreachable" && InShort(Told::NOT_SAID, {}) == "notsaid", "... of one that says nothing");
}

Heard Of(const char* format)
{
  Heard heard;
  heard.format = format;
  return heard;
}

void When()
{
  const Sent atmos{Kind::TRUEHD, true}, dd{Kind::DD, false};
  // a player that looks often, and a receiver that says this at that moment: when it is asked, and what is shown
  const auto run = [&](double from, double to, CPace& pace, const std::function<Sent(double)>& sent, const std::function<std::pair<std::string, Heard>(double)>& says, std::vector<double>& asked,
                       std::map<Told, double>& shown, bool looks = true)
  {
    for (int step = 0; from + step * 0.1 < to; ++step)
    {
      const double now = from + step * 0.1;
      if (looks)
        pace.Look(now, sent(now));
      if (const auto wait = pace.Wait(now); wait && *wait <= 0)
      {
        asked.push_back(now);
        const auto [wrong, heard] = says(now);
        pace.Answered(now, wrong, heard);
      }
      shown.try_emplace(pace.Now(), now);
    }
  };
  const auto good = [](double) { return std::pair{std::string(), Of("truehd-atmos")}; };
  {
    CPace pace;
    std::vector<double> asked;
    std::map<Told, double> shown;
    Check(!pace.Wait(100).has_value(), "nobody looks: nothing is asked");
    run(100, 130, pace, [&](double) { return atmos; }, good, asked, shown);
    Check(shown.contains(Told::SAME) && shown[Told::SAME] < 103.0 && !shown.contains(Told::ANOTHER), "a film: it is seen in three seconds", std::to_string(shown[Told::SAME]));
    Check(asked.size() >= 6 && asked.size() <= 9, "and it is asked now and then", std::to_string(asked.size()));
    const size_t before = asked.size();
    // (nobody looks any more)
    run(130, 200, pace, [&](double) { return atmos; }, good, asked, shown, false);
    Check(asked.size() <= before + 1, "nobody looks: it is left alone", std::to_string(asked.size() - before));
    shown.clear();
    run(200, 201, pace, [&](double) { return atmos; }, good, asked, shown);
    Check(shown.contains(Told::SAME) && asked.back() >= 200 && asked.back() < 200.2, "somebody looks again: it is asked at once", std::to_string(asked.back()));
  }
  {
    // another track: the receiver takes a while, and says what it had, that it does not know, and then what it is
    CPace pace;
    std::vector<double> asked;
    std::map<Told, double> shown;
    run(100, 110, pace, [&](double) { return atmos; }, good, asked, shown);
    shown.clear();
    run(110, 130, pace, [&](double) { return dd; },
        [](double now) { return std::pair{std::string(), Of(now < 111.6 ? "truehd-atmos" : now < 113.5 ? (int(now * 10) % 2 ? "unknown" : "none") : "dd")}; }, asked, shown);
    Check(!shown.contains(Told::ANOTHER) && shown.contains(Told::SAME) && shown[Told::SAME] < 116.0, "another track: what it said before is no error", std::to_string(shown[Told::SAME]));
    Check(shown.contains(Told::ASKING) && shown[Told::ASKING] < 110.2, "... and it is not shown as if it were of this one");
  }
  {
    // the TV sends Dolby Digital to it whatever it gets
    CPace pace;
    std::vector<double> asked;
    std::map<Told, double> shown;
    run(100, 110, pace, [&](double) { return atmos; }, [](double) { return std::pair{std::string(), Of("dd")}; }, asked, shown);
    Check(shown.contains(Told::ANOTHER), "something in between changes the sound");
  }
  {
    // one that never says the same twice
    CPace pace;
    std::vector<double> asked;
    std::map<Told, double> shown;
    int n = 0;
    run(100, 120, pace, [&](double) { return atmos; },
        [&n](double)
        {
          Heard heard = Of("truehd-atmos");
          heard.rate = static_cast<unsigned>(++n);
          return std::pair{std::string(), heard};
        },
        asked, shown);
    Check(shown.contains(Told::SAME), "one whose answers are never the same is shown in the end");
    Check(asked.size() < 12, "... and asked no more than any other", std::to_string(asked.size()));
  }
  {
    // one that is off: it is tried less and less, looked for once, and seen when it comes back
    CPace pace;
    std::vector<double> asked;
    std::map<Told, double> shown;
    const auto off = [](double now) { return now < 700 ? std::pair{std::string("unreachable"), Heard{}} : std::pair{std::string(), Of("truehd-atmos")}; };
    int lost = 0;
    std::vector<double> looked;
    for (int step = 0; step < 6500; ++step)
    {
      const double now = 100 + step * 0.1;
      pace.Look(now, atmos);
      if (const auto wait = pace.Wait(now); wait && *wait <= 0)
      {
        asked.push_back(now);
        const auto [wrong, heard] = off(now);
        pace.Answered(now, wrong, heard);
        if (pace.Lost(now))
        {
          ++lost;
          looked.push_back(now);
        }
      }
      shown.try_emplace(pace.Now(), now);
    }
    Check(shown.contains(Told::UNREACHABLE) && shown[Told::UNREACHABLE] < 102, "one that does not answer is said at once");
    Check(asked.size() < 25, "it is tried less and less", std::to_string(asked.size()));
    Check(lost == 1 && looked[0] < 110, "it is looked for once", std::to_string(lost));
    Check(shown.contains(Told::SAME) && shown[Told::SAME] < 742, "it comes back", std::to_string(shown[Told::SAME]));
  }
  {
    CPace pace;
    std::vector<double> asked;
    std::map<Told, double> shown;
    run(100, 200, pace, [&](double) { return atmos; }, [](double) { return std::pair{std::string("other"), Heard{}}; }, asked, shown);
    Check(shown.contains(Told::NOT_IT) && !shown.contains(Told::UNREACHABLE), "one that is not a receiver");
    Check(pace.Lost(200), "... may have gone to another address");
    pace.Reset();
    Check(pace.Now() == Told::ASKING && !pace.Wait(200).has_value() && !pace.Lost(200), "another receiver starts again");
  }
  {
    // (a track that changes while it does not answer does not make it be asked more)
    CPace pace;
    std::vector<double> asked;
    std::map<Told, double> shown;
    run(100, 200, pace, [&](double now) { return int(now) % 2 ? atmos : dd; }, [](double) { return std::pair{std::string("silent"), Heard{}}; }, asked, shown);
    Check(asked.size() < 9 && !pace.Lost(200), "one that says nothing is not looked for, nor asked more", std::to_string(asked.size()));
  }
}
} // namespace

int main(int argc, char** argv)
{
  if (argc == 5 && !strcmp(argv[1], "ask"))
  {
    Heard heard;
    const std::string wrong = CLink(argv[2]).Ask(argv[3], argv[4], heard);
    printf("%s\n", wrong.empty() ? Written(heard).c_str() : wrong.c_str());
    return 0;
  }
  if (argc == 4 && !strcmp(argv[1], "seek"))
  {
    const std::string wrong = CLink(argv[2]).Seek(atoi(argv[3]), [](const Found& one) { printf("%s %s %s\n", one.brand.c_str(), one.address.c_str(), one.name.c_str()); });
    printf("%s\n", wrong.empty() ? "ok" : wrong.c_str());
    return 0;
  }
  if (argc != 2)
    return 2;
  // (the address of a socket has 107 letters at most, so it is not in the folder of the test)
  char folder[] = "/tmp/hades-near.XXXXXX";
  if (!mkdtemp(folder))
    return 2;
  g_path = std::string(folder) + "/near.sock";
  Words();
  AtRandom(atoi(argv[1]));
  Same();
  When();
  unlink(g_path.c_str());
  rmdir(folder);
  printf("%s: %d failed of %d checks\n", g_bad ? "FAILED" : "PASSED", g_bad, g_good + g_bad);
  return g_bad ? 1 : 0;
}
