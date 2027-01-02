/*
 *  Copyright (C) 2026 Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// The player's side of the television (Kodi: xbmc/network/TvLink.h, TvPlan.h, TvStore.h): what it makes of programs that
// say what they should not; that what it changes around a film is always given back, or written down to be, whatever
// happens in between; and the file that it is written in.
//   player_test HOW-MANY-AT-RANDOM
// and with hades-tv itself, for televisions_test.py:
//   player_test seek SOCKET MILLISECONDS | look SOCKET ADDRESS
//   player_test pair SOCKET FOLDER BRAND ADDRESS KEY PICTURE-CODE    (what it shows is asked for on its input)
//   player_test film SOCKET FOLDER KIND MODE LIGHT                   (until its input ends; "dies": there, and gives nothing back)
//   player_test menus SOCKET FOLDER KIND                             (nothing plays, and that is shown)

#include "network/TvLink.h"
#include "network/TvPlan.h"
#include "network/TvStore.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <random>
#include <thread>
#include <tuple>

#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

using namespace TV;

namespace
{
int g_good = 0, g_bad = 0;
std::string g_folder, g_path;

void Check(bool good, const std::string& what, const std::string& got = {})
{
  ++(good ? g_good : g_bad);
  if (!good && g_bad < 40)
    printf("FAIL: %s: %s\n", what.c_str(), got.substr(0, 700).c_str());
}

std::string Written(const State& s)
{
  std::string text = std::to_string(static_cast<int>(s.power)) + " in " + std::to_string(s.input) + " kind " + std::to_string(static_cast<int>(s.kind)) + " way " + s.way;
  for (size_t i = 0; i < NUMBERS.size(); ++i)
    if (const auto& n = s.numbers[i])
      text += " " + std::string(NUMBERS[i]) + "=" + std::to_string(n->now) + "/" + std::to_string(n->low) + "/" + std::to_string(n->high) + (n->may ? "+" : "");
  for (size_t i = 0; i < WORDS.size(); ++i)
    if (const auto& w = s.words[i])
      text += " " + std::string(WORDS[i]) + "=" + w->now + "(" + Join(w->choices) + ")" + (w->may ? "+" : "");
  for (size_t i = 0; i < KINDS; ++i)
    if (!s.modes[i].empty())
      text += " " + std::string(KIND_WORDS[i]) + ":" + Join(s.modes[i]);
  for (size_t i = 0; i < ACTS.size(); ++i)
    if (s.can[i])
      text += " " + std::string(ACTS[i]);
  return text;
}

//! In the place of hades-tv: it says that, and after it one of the answers for each line that it is told
class Program
{
public:
  explicit Program(std::string says, std::vector<std::string> answers = {}, bool stays = false) : m_says(std::move(says)), m_answers(std::move(answers)), m_stays(stays)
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
          m_one = one;
          const auto say = [one](const std::string& text) { return send(one, text.data(), text.size(), MSG_NOSIGNAL) >= 0 || text.empty(); };
          say(m_says);
          if (!m_stays && m_answers.empty())
            shutdown(one, SHUT_WR);
          char part[512];
          size_t answered = 0, lines = 0;
          for (ssize_t size; (size = recv(one, part, sizeof part, 0)) > 0;)
          {
            asked.append(part, static_cast<size_t>(size));
            lines += static_cast<size_t>(std::count(part, part + size, '\n'));
            for (; answered < lines && answered < m_answers.size(); ++answered)
              say(m_answers[answered]);
            if (answered == m_answers.size() && !m_stays && !m_answers.empty())
              shutdown(one, SHUT_WR);
          }
          shutdown(one, SHUT_RDWR);
        });
  }
  ~Program() { End(); }
  void End()
  {
    if (!m_thread.joinable())
      return;
    // (what it was told is read to its end, also where the connection is still open)
    shutdown(m_listen, SHUT_RDWR);
    if (const int one = m_one; one >= 0)
      shutdown(one, SHUT_RD);
    m_thread.join();
    if (const int one = m_one; one >= 0)
      close(one);
    close(m_listen);
  }
  std::string asked;

private:
  std::string m_says;
  std::vector<std::string> m_answers;
  bool m_stays;
  int m_listen;
  std::atomic<int> m_one{-1};
  std::thread m_thread;
};

const std::string HELLO = "hades-tv 1\n";
const std::string SAYS = "power on\ninput 2\nkind dv\nway good\nnumber volume 12 0 100 may\nnumber backlight 80 0 100 may\nword mode dolbyHdrCinema - may\nword peak high off,low,medium,high says\n"
                         "modes dv dolbyHdrCinema,dolbyHdrGame\ncan off,input,louder\n";

Kept One()
{
  Kept kept;
  kept.brand = "lg";
  kept.address = "192.168.1.20";
  kept.id = "aaaa-1";
  kept.name = "OLED65C5 Sal\xc3\xb3n";
  kept.pin = std::string(64, 'a');
  kept.key = "abc123";
  kept.code = "AB12CD34";
  kept.mac = "00:11:22:33:44:55";
  kept.input = 2;
  kept.display = "GSM-C5";
  kept.modes[2] = {"dolbyHdrCinema", "dolbyHdrGame"};
  kept.brightness = Number{true, 0, 0, 50};
  kept.mine = true;
  kept.boot = "b-1";
  kept.changes = {{2, Kind::DOLBY_VISION, "mode", "", "dolbyHdrStandard", "dolbyHdrCinema"}, {2, Kind::DOLBY_VISION, "backlight", "dolbyHdrCinema", "80", "100"}};
  kept.trials = {{2, Kind::SDR, "black", "cinema", "-3", "0"}};
  kept.panel = "on-low";
  return kept;
}

// ----------------------------------------------------------------------------------------------------- what it is told

void Words()
{
  State s;
  {
    Program program(HELLO, {SAYS + "ok\n", SAYS + "ok\n", "error touched\n", "power standby\nok\n"});
    CLink link(g_path);
    std::string wrong = link.Open(One(), s);
    Check(wrong.empty() && link.IsOpen() && Written(s) == "1 in 2 kind 2 way good volume=12/0/100+ backlight=80/0/100+ mode=dolbyHdrCinema(dolbyHdrCinema,dolbyHdrGame)+ peak=high(off,low,medium,high) dv:dolbyHdrCinema,dolbyHdrGame off input louder",
          "how it is", wrong + " " + Written(s));
    wrong = link.Put("backlight", "90", s);
    Check(wrong.empty() && link.Give(One().changes[1]) == "touched" && link.IsOpen(), "an error of one thing is not the end of it", wrong);
    // (what is not said is not there any more)
    Check(link.Do("off", s).empty() && s.power == Power::STANDBY && !s.NumberOf("volume") && !s.Can("off"), "off", Written(s));
    program.End();
    Check(program.asked == "open lg 192.168.1.20 " + std::string(64, 'a') + " abc123 AB12CD34\nset backlight 90\ngive backlight 80 100 dolbyHdrCinema\ndo off\n", "what it is told", program.asked);
  }
  // (the modes are said by kind: its choices are those of what it shows, and one that does not say it has the same for all)
  for (const auto& [says, choices] : {std::pair{"kind hdr\nword mode hdrGame - may\nmodes sdr cinema\nmodes hdr hdrCinema,hdrGame\n", "hdrCinema,hdrGame"},
                                      std::pair{"kind -\nword mode Movie - may\nmodes sdr Movie,Natural\nmodes hdr Movie,Natural\n", "Movie,Natural"},
                                      std::pair{"kind dv\nword mode dolbyHdrGame - may\nmodes sdr cinema\n", ""}, std::pair{"kind sdr\nword mode cinema - says\n", ""}})
  {
    Program program(HELLO, {"power on\n" + std::string(says) + "ok\n", "power on\n" + std::string(says) + "ok\n"});
    CLink link(g_path);
    s = {};
    const bool open = link.Open(One(), s).empty();
    const std::string first = s.WordOf(MODE) ? Join(s.WordOf(MODE)->choices) : "?";
    s = {};
    Check(open && first == choices && link.Refresh(s).empty() && s.WordOf(MODE) && Join(s.WordOf(MODE)->choices) == choices, "the modes to choose from", first + " " + Written(s));
  }
  Check(!Owes(Kept{}) && Owes(One()), "whether there is something to give back");
  for (const char* word : {"unreachable", "silent", "other", "changed", "key", "code", "internal"})
  {
    Program program(HELLO, {"error " + std::string(word) + "\n"});
    CLink link(g_path);
    s = {};
    Check(link.Open(One(), s) == word && !link.IsOpen() && s == State{}, std::string("error ") + word);
  }
  // each one is wrong in one thing
  for (const char* line : {"", "power", "power off", "power on x", "input", "input 5", "input -1", "input 2x", "kind", "kind hlg", "way", "way open", "number", "number volume", "number volume 12 0 100", "number light 12 0 100 may",
                           "number volume 12 0 100 can", "number volume 101 0 100 may", "number volume 12 13 100 may", "number volume 12 0 100 may x", "number volume 99999 0 99999 may", "number volume 1.5 0 100 may",
                           "word mode", "word mode a", "word mode a - x", "word mode a b,,c may", "word mode a b,c[ may", "word mode [B] - may", "word none a - may", "modes", "modes sdr", "modes xyz a", "modes sdr a b", "modes sdr ,",
                           "can", "can fly", "can off,fly", "can off off", "paired a b", "found lg 192.168.1.20 a B", "ask press", "hades-tv 1", "error", "error x", "error silent x", "OK", "ok "})
  {
    Program program(HELLO, {"power on\n" + std::string(line) + "\nok\n"});
    CLink link(g_path);
    s = {};
    Check(link.Open(One(), s) == "nonsense" && !link.IsOpen() && s == State{}, std::string("nonsense: ") + line, Written(s));
  }
  for (const char* hello : {"", "hades-tv 2\n", "hades-near 1\n", "hades-tv 1", "\n"})
  {
    Program program(hello, {});
    Check(CLink(g_path).Open(One(), s) == "nonsense", std::string("another program: ") + hello);
  }
  {
    // (half of an answer, and then it goes)
    Program program(HELLO, {SAYS});
    CLink link(g_path);
    s = {};
    Check(link.Open(One(), s) == "nonsense" && s == State{}, "half of an answer is none", Written(s));
  }
  {
    const auto start = std::chrono::steady_clock::now();
    Program program(HELLO + std::string(20000, 'x'), {}, true);
    Check(CLink(g_path).Open(One(), s) == "nonsense" && std::chrono::steady_clock::now() - start < std::chrono::seconds(1), "a line without end, and nobody waits for it");
  }
  Check(CLink("/nowhere/tv.sock").Open(One(), s) == "absent" && CLink(std::string(300, 'x')).Open(One(), s) == "absent", "no program");
  // ---- nothing goes out that is not one of its words: a name, a key or a value could be two lines
  for (const auto& [what, change] : {std::pair<const char*, void (*)(Kept&)>{"a brand", [](Kept& k) { k.brand = "philips"; }},
                                     {"a brand of two lines", [](Kept& k) { k.brand = "lg\nseek 9"; }},
                                     {"an address", [](Kept& k) { k.address = "192.168.1.20 x"; }},
                                     {"a name for an address", [](Kept& k) { k.address = "tv.local"; }},
                                     {"a key of two words", [](Kept& k) { k.key = "a b"; }},
                                     {"no key", [](Kept& k) { k.key = ""; }},
                                     {"a pin of two lines", [](Kept& k) { k.pin = "a\nb"; }},
                                     {"a code of two lines", [](Kept& k) { k.code = "a\nb"; }}})
  {
    Kept kept = One();
    change(kept);
    Program program(HELLO, {"ok\n"});
    Check(CLink(g_path).Open(kept, s) == "address", std::string("it is not opened with ") + what);
    program.End();
    Check(program.asked.empty(), std::string("and nothing is said to the program, with ") + what, program.asked);
  }
  {
    Program program(HELLO, {"ok\n", "ok\n"});
    CLink link(g_path);
    link.Open(One(), s);
    for (const auto& [name, value] : {std::pair{"backlight", "9\ndo off"}, {"backlight", ""}, {"energy", "1"}, {"mode", "a b"}, {"", "1"}, {"service", "1"}})
      Check(link.Put(name, value, s) == "cannot", std::string("not set: ") + name + " " + value);
    for (const char* act : {"reset", "off\noff", "", "input"})
      Check(link.Do(act, s) == "cannot", std::string("not done: ") + act);
    Check(link.Put("input", "3", s).empty(), "its input is");
    program.End();
    Check(program.asked.find('\n') == program.asked.rfind("\nset input 3\n"), "and that is all that it is told", program.asked);
  }

  // ---- who there is
  std::vector<Found> found;
  const auto add = [&found](const Found& one) { found.push_back(one); };
  {
    Program program(HELLO, {"found lg 192.168.1.20 aaaa-1 webOS TV OLED65C5\nfound google 10.0.0.7 - Sal\xc3\xb3n\nok\n"});
    const std::string wrong = CLink(g_path).Seek(4000, add);
    program.End();
    Check(wrong.empty() && found == std::vector<Found>{{"lg", "192.168.1.20", "aaaa-1", "webOS TV OLED65C5"}, {"google", "10.0.0.7", "-", "Sal\xc3\xb3n"}} && program.asked == "seek 4000\n", "who there is", wrong + program.asked);
  }
  std::string lots;
  for (int i = 0; i < 33; ++i)
    lots += "found lg 192.168.1.20 a X\n";
  for (const std::string& says : {std::string("found denon 192.168.1.20 a X\nok\n"), std::string("found lg 192.168.1.300 a X\nok\n"), std::string("found lg 192.168.1.20 a \nok\n"), std::string("found lg 192.168.1.20 X\nok\n"),
                                  "found lg 192.168.1.20 a " + std::string(64, 'x') + "\nok\n", "found lg 192.168.1.20 " + std::string(64, 'x') + " X\nok\n", std::string("found lg 192.168.1.20 a [COLOR red]\nok\n"),
                                  std::string("found lg 192.168.1.20 [a] X\nok\n"), std::string("found lg 192.168.1.20 a a\xe2\x80\xae""b\nok\n"), std::string("power on\nok\n"), lots + "ok\n"})
  {
    Program program(HELLO, {says});
    Check(CLink(g_path).Seek(1000, add) == "nonsense", "nobody that cannot be: " + says.substr(0, 60));
  }
  {
    Found one;
    Program program(HELLO, {"found lg 192.168.1.20 a X\nok\n"});
    Check(CLink(g_path).Look("192.168.1.20", one).empty() && one.brand == "lg", "the one at an address");
    program.End();
    Program other(HELLO, {"found lg 192.168.1.21 a X\nok\n"});
    Check(CLink(g_path).Look("192.168.1.20", one) == "nonsense", "another one is not it");
    Program none(HELLO, {});
    Check(CLink(g_path).Look("192.168.1.20\nseek 1", one) == "address", "an address of two lines");
  }

  // ---- to know each other
  std::string pin, key;
  std::vector<Asks> asked;
  const auto writes = [&asked](const std::string& code) { return [&asked, code](Asks what) { asked.push_back(what); return code; }; };
  {
    Program program(HELLO, {"ask code\n", "ask again\n", "paired " + std::string(64, 'b') + " k.k\nok\n"});
    const std::string wrong = CLink(g_path).Pair("google", "192.168.1.20", "-", writes("A1B2C3"), pin, key);
    program.End();
    Check(wrong.empty() && pin == std::string(64, 'b') && key == "k.k" && asked == std::vector<Asks>{Asks::CODE, Asks::AGAIN} && program.asked == "pair google 192.168.1.20 -\ncode A1B2C3\ncode A1B2C3\n", "with a code", wrong + program.asked);
  }
  {
    asked.clear();
    Program program(HELLO, {"ask press\npaired " + std::string(64, 'b') + " k\nok\n"});
    Check(CLink(g_path).Pair("lg", "192.168.1.20", "-", writes("x"), pin, key).empty() && asked == std::vector<Asks>{Asks::PRESS}, "with its owner's yes");
    program.End();
    Check(program.asked == "pair lg 192.168.1.20 -\n", "and nothing is written for that", program.asked);
  }
  for (const char* code : {"a\nb", "", "a b"})
  {
    Program program(HELLO, {"ask code\n", "error refused\n"});
    Check(CLink(g_path).Pair("google", "192.168.1.20", "-", writes(code), pin, key) == "refused", "a code that is none");
    program.End();
    Check(program.asked == "pair google 192.168.1.20 -\ncode -\n", "is not told as it is", program.asked);
  }
  for (const char* says : {"ok\n", "paired a\nok\n", "paired  \nok\n", "paired a b c\nok\n", "paired a \"b\nok\n", "ask\nok\n", "ask name\nok\n", "power on\nok\n"})
  {
    key.clear();
    Program program(HELLO, {says});
    Check(CLink(g_path).Pair("lg", "192.168.1.20", "-", writes("x"), pin, key) == "nonsense", std::string("not known by: ") + says, key);
  }

  // ---- somebody goes away, and a time that is over
  {
    Program program(HELLO, {}, true);
    CLink link(g_path);
    std::thread other(
        [&link]
        {
          std::this_thread::sleep_for(std::chrono::milliseconds(150));
          link.Cancel();
        });
    const auto start = std::chrono::steady_clock::now();
    Check(link.Open(One(), s) == "stopped" && std::chrono::steady_clock::now() - start < std::chrono::milliseconds(450), "stopped, at once");
    other.join();
    Check(link.Open(One(), s) == "stopped", "and it goes on being stopped");
  }
  {
    Program program(HELLO, {}, true);
    CLink link(g_path);
    link.EndBy(std::chrono::steady_clock::now() + std::chrono::milliseconds(200));
    const auto start = std::chrono::steady_clock::now();
    Check(!link.Open(One(), s).empty() && std::chrono::steady_clock::now() - start < std::chrono::milliseconds(600), "the PC goes, and does not wait for more than it said");
  }
}

//! Whatever it says, what comes out is one of the words, or a television that can be
void AtRandom(int times)
{
  std::mt19937 rnd(31);
  int kept = 0;
  for (int i = 0; i < times; ++i)
  {
    std::string says = SAYS;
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
    Program program(HELLO, {says + "ok\n"});
    State s;
    const std::string wrong = CLink(g_path).Open(One(), s);
    bool fits = s.input == 0 || s.input == 9 || IsHdmi(s.input);
    for (const auto& n : s.numbers)
      fits = fits && (!n || (n->low <= n->now && n->now <= n->high && n->high <= 1000));
    for (const auto& w : s.words)
      fits = fits && (!w || (IsName(w->now) && std::ranges::all_of(w->choices, IsName)));
    for (const auto& all : s.modes)
      fits = fits && all.size() <= 32 && std::ranges::all_of(all, IsName);
    kept += wrong.empty();
    Check((wrong.empty() || wrong == "nonsense") && fits && (wrong.empty() || s == State{}), "at random, " + std::to_string(i), wrong + " " + Written(s));
  }
  Check(times < 100 || (kept > times / 20 && kept < times), "some of them are still a television, and some are not", std::to_string(kept));
}

// ----------------------------------------------------------------------------------------------------- the file

std::string FileOf(const std::string& path)
{
  std::string text;
  if (std::FILE* f = std::fopen(path.c_str(), "r"))
  {
    char part[4096];
    for (size_t n; (n = std::fread(part, 1, sizeof part, f)) > 0;)
      text.append(part, n);
    std::fclose(f);
  }
  return text;
}
void MakeFile(const std::string& path, const std::string& text)
{
  std::FILE* f = std::fopen(path.c_str(), "w");
  std::fwrite(text.data(), 1, text.size(), f);
  std::fclose(f);
}

void File(int times)
{
  const Kept one = One();
  const std::string text = Write(one);
  const auto again = Read(text);
  Check(again && *again == one, "what is written down is read as it was", again ? Write(*again) : "nothing");
  Kept least;
  least.brand = "roku";
  least.address = "10.0.0.2";
  least.pin = least.key = "-";
  Check(Read(Write(least)) == least, "and one with next to nothing", Write(least));
  for (const char* bad : {"", "hades-tv 1\n", "hades-tv 2\nbrand lg\naddress a\npin a\nkey a\n", "brand lg\naddress a\npin a\nkey a\n", "hades-tv 1\nbrand lg\naddress a\npin a\n", "hades-tv 1\nbrand lg\naddress a\npin a\nkey a",
                          "hades-tv 1\nbrand lg\naddress a\npin a\nkey a\nwhat x\n", "hades-tv 1\nbrand lg\naddress a\npin a\nkey a\npanel on!\n", "hades-tv 1\nbrand lg\naddress a\npin a\nkey a b\n", "hades-tv 1\nbrand lg\naddress a\npin a\nkey a\ninput 7\n",
                          "hades-tv 1\nbrand lg\naddress a\npin a\nkey a\nchange 2 dv mode - a\n", "hades-tv 1\nbrand lg\naddress a\npin a\nkey a\nchange 2 dv energy - a b\n",
                          "hades-tv 1\nbrand lg\naddress a\npin a\nkey a\nchange 2 xx mode - a b\n", "hades-tv 1\nbrand lg\naddress a\npin a\nkey a\nchange 2 dv mode - a b c\n"})
    Check(!Read(bad), std::string("no half of a television: ") + bad);
  std::mt19937 rnd(7);
  int bad = 0;
  for (int i = 0; i < times; ++i)
  {
    std::string some = text;
    for (unsigned k = 0; k <= rnd() % 3; ++k)
      some[rnd() % some.size()] = static_cast<char>(rnd() % 3 ? rnd() % 128 : rnd());
    some.resize(rnd() % 4 ? some.size() : rnd() % some.size());
    if (const auto kept = Read(some))
      bad += kept->key.empty() || kept->pin.empty() || !IsKey(kept->key) || kept->changes.size() > MOST_CHANGES || (kept->input && !IsHdmi(kept->input)) ||
             !std::ranges::all_of(kept->changes, [](const Change& c) { return IsName(c.before) && IsName(c.ours) && (std::ranges::find(NUMBERS, c.name) != NUMBERS.end() || std::ranges::find(WORDS, c.name) != WORDS.end()); });
  }
  Check(bad == 0, "a file changed at random is none, or one that can be", std::to_string(bad));

  // ---- on the disk
  const std::string folder = g_folder + "/a/hades-tv", file = folder + "/television";
  const CStore store(folder);
  Check(!store.Load(), "there is none yet");
  umask(0);
  Check(store.Save(one) && store.Load() == one, "saved, and read again");
  struct stat is{};
  Check(stat(file.c_str(), &is) == 0 && (is.st_mode & 0777) == 0600 && stat(folder.c_str(), &is) == 0 && (is.st_mode & 0777) == 0700, "only its owner reads it", std::to_string(is.st_mode & 0777));
  chmod(folder.c_str(), 0755);
  chmod(file.c_str(), 0644);
  Check(store.Save(one) && stat(file.c_str(), &is) == 0 && (is.st_mode & 0777) == 0600 && stat(folder.c_str(), &is) == 0 && (is.st_mode & 0777) == 0700, "also where others could");
  // (somebody left another file in the place of the new one, or of it)
  MakeFile(g_folder + "/other", "mine");
  Check(symlink((g_folder + "/other").c_str(), (file + ".new").c_str()) == 0 && store.Save(one) && FileOf(g_folder + "/other") == "mine", "it does not write over what it is pointed at", FileOf(g_folder + "/other"));
  unlink(file.c_str());
  MakeFile(g_folder + "/other", text);
  Check(symlink((g_folder + "/other").c_str(), file.c_str()) == 0 && !store.Load(), "nor reads it");
  Check(store.Save(one) && FileOf(g_folder + "/other") == text && lstat(file.c_str(), &is) == 0 && S_ISREG(is.st_mode), "and it takes its place back");
  MakeFile(file, std::string(100000, 'x'));
  Check(!store.Load(), "a file of any size");
  store.Clear();
  Check(!store.Load() && stat(folder.c_str(), &is) != 0, "and nothing is left of it");
  MakeFile(g_folder + "/a/file", "x");
  Check(!CStore(g_folder + "/a/file/x").Save(one), "one that cannot be written is said");
}

// ----------------------------------------------------------------------------------------------------- around a film

//! A television, as those of all these brands are: a picture for each input and kind, and values for each mode of it
struct Television
{
  struct Picture
  {
    std::string mode;
    std::map<std::string, int> light;
    bool operator==(const Picture&) const = default;
  };
  Kind shows = Kind::SDR;
  bool says = true; //!< which kind it shows
  bool on = true;
  int input = 2;
  std::array<Picture, KINDS> has;
  Modes modes;

  Picture& Now() { return has[static_cast<size_t>(shows)]; }
  State Says()
  {
    State s;
    s.power = on ? Power::ON : Power::STANDBY;
    if (!on)
      return s;
    s.input = input;
    s.kind = says ? shows : Kind::NONE;
    s.modes = modes;
    s.words[1] = Word{true, Now().mode, {}};
    s.numbers[1] = Number{true, Now().light[Now().mode], 0, 100};
    return s;
  }
  std::string Has(const std::string& name) { return name == MODE ? Now().mode : std::to_string(Now().light[Now().mode]); }
  void Set(const std::string& name, const std::string& value)
  {
    if (name == MODE)
      Now().mode = value;
    else
      Now().light[Now().mode] = std::stoi(value);
  }
  //! as hades-tv.c does it
  std::string Give(const Change& c)
  {
    if (!c.in.empty() && c.in != Now().mode)
      return "elsewhere";
    if (Has(c.name) == c.before)
      return "";
    if (Has(c.name) != c.ours)
      return "touched";
    Set(c.name, c.before);
    return "";
  }
};

Television Some()
{
  Television tv;
  tv.modes = {{{"cinema", "vivid", "filmMaker"}, {"hdrCinema", "hdrVivid"}, {"dolbyHdrCinema", "dolbyHdrVivid", "dolbyHdrGame"}}};
  tv.has = {{{"vivid", {{"cinema", 50}, {"vivid", 80}, {"filmMaker", 40}}}, {"hdrVivid", {{"hdrCinema", 100}, {"hdrVivid", 95}}}, {"dolbyHdrVivid", {{"dolbyHdrCinema", 90}, {"dolbyHdrVivid", 85}, {"dolbyHdrGame", 70}}}}};
  return tv;
}

//! what Hades does once it has seen that it shows that (TvControl.cpp, Follow())
void Follows(Television& tv, const Wish& wish, Changes& changes, int most = 20)
{
  if (!IsOurs(tv.Says(), 2))
    return;
  Settle(changes, tv.Says(), 2, tv.shows);
  int steps = 0;
  for (; steps < most; ++steps)
  {
    const auto step = Next(tv.Says(), 2, tv.shows, wish, changes);
    if (!step)
      return;
    if (step->what == Step::What::PUT)
    {
      WriteDown(changes, step->change);
      tv.Set(step->change.name, step->change.ours);
      continue;
    }
    const std::string wrong = tv.Give(step->change);
    if (wrong == "elsewhere")
      return;
    Forget(changes, step->change);
  }
  Check(most < 20, "it comes to an end");
}

//! What somebody chose by the remote; just what Hades had put there cannot be told from Hades's, and goes back
std::string Known(Changes& changes, Kind kind, std::string_view name, const std::string& in, const std::string& value)
{
  const auto c = Find(changes, 2, kind, name, in);
  return c != changes.end() && c->ours == value ? c->before : value;
}

std::string Told(const Changes& changes)
{
  std::string text;
  for (const Change& c : changes)
    text += "[" + std::to_string(static_cast<int>(c.kind)) + " " + c.name + " in " + c.in + ": " + c.before + "->" + c.ours + "]";
  return text;
}

void Films()
{
  {
    Television tv = Some();
    tv.shows = Kind::DOLBY_VISION;
    const auto was = tv.has;
    Changes changes;
    Follows(tv, {"dolbyHdrCinema", 100}, changes);
    Check(tv.Now().mode == "dolbyHdrCinema" && tv.Now().light["dolbyHdrCinema"] == 100 && tv.Now().light["dolbyHdrVivid"] == 85 && changes.size() == 2, "a film: its mode, and its brightness in that mode", Told(changes));
    Follows(tv, {}, changes);
    Check(tv.has == was && changes.empty(), "and all as it was after it", Told(changes));
    Follows(tv, {"", 60}, changes);
    Check(tv.Now().mode == "dolbyHdrVivid" && tv.Now().light["dolbyHdrVivid"] == 60, "only the brightness");
    // (the user wants something else in the settings while it plays)
    Follows(tv, {"dolbyHdrGame", 40}, changes);
    Check(tv.Now().mode == "dolbyHdrGame" && tv.Now().light["dolbyHdrGame"] == 40 && changes.size() == 3, "another wish in the middle of it", Told(changes));
    Follows(tv, {"dolbyHdrGame", 45}, changes);
    Check(tv.Now().light["dolbyHdrGame"] == 45 && changes.size() == 3, "one value is written down once", Told(changes));
    Follows(tv, {}, changes);
    Check(tv.Now().mode == "dolbyHdrVivid" && tv.has == was && changes.empty(), "and all of that goes back too", Told(changes));
    Follows(tv, {"dolbyHdrVivid", 85}, changes);
    Check(changes.empty(), "what it has already is not touched", Told(changes));
    Follows(tv, {"none", 300}, changes);
    Check(tv.Now().mode == "dolbyHdrVivid" && tv.Now().light["dolbyHdrVivid"] == 100, "a mode that it has not, and as bright as it goes");
    Follows(tv, {}, changes);
    Check(tv.has == was, "back");
  }
  {
    // one whose mode cannot be put back from here is not taken out of it
    Television tv = Some();
    tv.Now().mode = "expert1";
    tv.Now().light["expert1"] = 33;
    const auto was = tv.has;
    Changes changes;
    Check(NoWayBack(tv.Says(), 2, Kind::SDR, {"cinema", -1}, changes) && !NoWayBack(tv.Says(), 2, Kind::SDR, {}, changes), "there is no way back from it, and it is said");
    Follows(tv, {"cinema", 60}, changes);
    Check(tv.Now().mode == "expert1" && tv.Now().light["expert1"] == 60, "it stays in it, with its brightness");
    Follows(tv, {}, changes);
    Check(tv.has == was, "that goes back");
  }
  {
    // the user has the last word, by the remote
    Television tv = Some();
    Changes changes;
    Follows(tv, {"cinema", 60}, changes);
    tv.Set("backlight", "61");
    Follows(tv, {}, changes);
    Check(tv.Now().mode == "vivid" && tv.Now().light["cinema"] == 61 && tv.Now().light["vivid"] == 80 && changes.empty(), "a brightness of the user's stays, and the mode goes back", Told(changes));
    Follows(tv, {"cinema", 60}, changes);
    tv.Set("mode", "filmMaker");
    Follows(tv, {}, changes);
    Check(tv.Now().mode == "filmMaker" && tv.Now().light["cinema"] == 60 && changes.size() == 1 && changes[0].before == "61", "a mode of the user's stays, and what is in the other is not forgotten", Told(changes));
    tv.Set("mode", "cinema");
    Follows(tv, {}, changes);
    Check(tv.Now().mode == "cinema" && tv.Now().light["cinema"] == 61 && changes.empty(), "it goes back when it is there again", Told(changes));
    // (a brightness of the user's in a mode that they left at once, which is seen when a film goes to it)
    Follows(tv, {"", 45}, changes);
    tv.Set("backlight", "18");
    tv.Set("mode", "vivid");
    Follows(tv, {"cinema", 48}, changes);
    Follows(tv, {}, changes);
    Check(tv.Now().mode == "vivid" && tv.Now().light["cinema"] == 18 && changes.empty(), "a brightness of the user's is found where it was left", Told(changes));
  }
  {
    // it shows something else, is off, or does not say it: nothing is touched
    for (const auto& [what, change] : {std::pair<const char*, void (*)(Television&)>{"another input", [](Television& tv) { tv.input = 3; }}, {"off", [](Television& tv) { tv.on = false; }}, {"one that does not say its input", [](Television& tv) { tv.input = 0; }}})
    {
      Television tv = Some();
      const auto was = tv.has;
      Changes changes;
      change(tv);
      Follows(tv, {"cinema", 60}, changes);
      Check(tv.has == was && changes.empty(), std::string("nothing is touched: ") + what);
    }
    State s = Some().Says();
    Check(Shown(s, Kind::DOLBY_VISION) == Kind::NONE && Shown(s, Kind::SDR) == Kind::SDR, "it says that it shows something else yet");
    s.kind = Kind::NONE;
    Check(Shown(s, Kind::HDR) == Kind::HDR, "and one that does not say it is believed to show what goes out");
  }
  {
    // the film ends between the look at it and what is given back: that lands in the menus
    Television tv = Some();
    const Menus menus{"vivid", 80};
    const Changes given{{2, Kind::DOLBY_VISION, "backlight", "dolbyHdrCinema", "90", "100"}, {2, Kind::DOLBY_VISION, "mode", "", "dolbyHdrCinema", "dolbyHdrVivid"}};
    Check(!Stray(tv.Says(), 2, menus, given), "nothing is wrong in the menus");
    tv.Now().light["vivid"] = 90;
    auto back = Stray(tv.Says(), 2, menus, given);
    Check(back && back->name == "backlight" && back->before == "80" && back->in == "vivid" && tv.Give(*back).empty() && tv.has == Some().has, "the menus are given back their brightness");
    tv.Now().mode = "cinema";
    back = Stray(tv.Says(), 2, menus, given);
    Check(back && back->name == "mode" && back->before == "vivid" && tv.Give(*back).empty() && tv.has == Some().has, "and their mode");
    tv.Now().light["vivid"] = 77;
    Check(!Stray(tv.Says(), 2, menus, given), "what is not of the film is the user's");
    Check(!Stray(tv.Says(), 2, {}, given), "what was not known is not guessed");
  }
  {
    // a trial, and then the film of before
    Changes changes{{2, Kind::SDR, "backlight", "cinema", "50", "60"}}, trials{{2, Kind::SDR, "backlight", "cinema", "60", "70"}, {2, Kind::SDR, "black", "cinema", "0", "5"}};
    Leave(changes, trials);
    Check(trials.empty() && changes == Changes{{2, Kind::SDR, "backlight", "cinema", "50", "70"}, {2, Kind::SDR, "black", "cinema", "0", "5"}}, "what is left of a trial goes back to what there was first", Told(changes));
  }
}

/*!
 * \brief Films of any kind one after another, with the user at the remote, wishes that change, Kodi that ends at any place
 *        and a television that goes to another input: nothing that Hades changed is ever forgotten
 */
void Evenings(int times)
{
  std::mt19937 rnd(1230);
  int owed = 0, moved = 0;
  for (int n = 0; n < times; ++n)
  {
    Television tv = Some();
    tv.says = rnd() % 4 != 0;
    auto wants = tv.has; // what is the user's, in each place
    Changes changes;
    std::string told;
    for (unsigned k = 0; k < 3 + rnd() % 12; ++k)
    {
      switch (rnd() % 8)
      {
        case 0:
        case 1:
        case 2:
        case 3:
        {
          // something plays, or the menus; and Kodi may end at any step of it
          tv.shows = static_cast<Kind>(rnd() % KINDS);
          const auto& modes = tv.modes[static_cast<size_t>(tv.shows)];
          Wish wish;
          if (rnd() % 3)
            wish.mode = modes[rnd() % modes.size()];
          if (rnd() % 3)
            wish.brightness = static_cast<int>(rnd() % 101);
          if (rnd() % 4 == 0)
            wish = {};
          const int most = rnd() % 5 ? 20 : static_cast<int>(rnd() % 4);
          told += " | plays " + std::to_string(static_cast<int>(tv.shows)) + " " + wish.mode + " " + std::to_string(wish.brightness) + (most < 20 ? " ends at " + std::to_string(most) : "");
          const auto before = tv.has;
          Follows(tv, wish, changes, most);
          moved += tv.has != before;
          break;
        }
        case 4:
        {
          const auto& modes = tv.modes[static_cast<size_t>(tv.shows)];
          const std::string mode = modes[rnd() % modes.size()];
          if (tv.input != 2 || mode == tv.Now().mode)
            break;
          told += " | user " + mode;
          tv.Set("mode", mode);
          wants[static_cast<size_t>(tv.shows)].mode = Known(changes, tv.shows, MODE, "", mode);
          break;
        }
        case 5:
        {
          const int light = static_cast<int>(rnd() % 101);
          if (tv.input != 2 || light == tv.Now().light[tv.Now().mode])
            break;
          told += " | user " + std::to_string(light);
          tv.Set("backlight", std::to_string(light));
          wants[static_cast<size_t>(tv.shows)].light[tv.Now().mode] = std::stoi(Known(changes, tv.shows, BRIGHTNESS, tv.Now().mode, std::to_string(light)));
          break;
        }
        case 6:
          tv.input = tv.input == 2 ? 3 : 2;
          break;
        default:
          // (written and read again, as when Kodi starts)
          Kept kept = One();
          kept.changes = changes;
          changes = Read(Write(kept)).value_or(Kept{}).changes;
      }
      // whatever is not the user's is written down, with what was there
      for (size_t i = 0; i < KINDS; ++i)
      {
        const Kind kind = static_cast<Kind>(i);
        const auto say = [&](const std::string& what) { return "evening " + std::to_string(n) + ": " + what; };
        if (tv.has[i].mode != wants[i].mode)
        {
          const auto c = Find(changes, 2, kind, MODE);
          Check(c != changes.end() && c->ours == tv.has[i].mode && c->before == wants[i].mode, say("a mode that is nobody's"), told + " has " + tv.has[i].mode + " wants " + wants[i].mode + " " + Told(changes));
          ++owed;
        }
        for (const auto& [mode, light] : tv.has[i].light)
          if (light != wants[i].light[mode])
          {
            const auto c = Find(changes, 2, kind, BRIGHTNESS, mode);
            Check(c != changes.end() && c->ours == std::to_string(light) && c->before == std::to_string(wants[i].light[mode]), say("a brightness that is nobody's"),
                  told + " " + mode + " has " + std::to_string(light) + " wants " + std::to_string(wants[i].light[mode]) + " " + Told(changes));
            ++owed;
          }
      }
      if (g_bad > 5)
        return;
    }
  }
  Check(times < 100 || (owed > times && moved > times), "there was something to give back", std::to_string(owed));
}

//! Its panel, with the picture of Kodi off and on again
void Panels()
{
  State tv = Some().Says();
  const auto next = [&tv](bool dark, std::string_view had, int input = 2) { return NextOfPanel(tv, input, dark, had); };
  Check(next(true, "") == PanelStep::LEAVE, "one without an order for it is left");
  tv.words[4] = Word{true, "on-low", {"on", "on-low", "on-high", "off"}};
  Check(next(true, "") == PanelStep::OFF && next(false, "") == PanelStep::NOTHING, "its panel goes with the picture, and only then");
  Check(next(true, "", 3) == PanelStep::LEAVE, "not while it shows something else");
  tv.words[4]->may = false;
  Check(next(true, "") == PanelStep::LEAVE, "nor one that does not let it");
  Check(next(true, "on-low") == PanelStep::USER && next(false, "on-low") == PanelStep::FORGET, "whoever lights it with its remote wants to see, and it is not lit twice");
  tv.words[4] = Word{true, "off", {"on", "on-low", "on-high", "off"}};
  Check(next(true, "") == PanelStep::LEAVE, "one that is dark already is nobody's to light");
  Check(next(true, "on-low") == PanelStep::NOTHING && next(false, "on-low") == PanelStep::LIGHT && next(false, "on-low", 3) == PanelStep::LIGHT, "it stays dark, and is lit with the picture, whatever it shows");
  tv.power = Power::STANDBY;
  Check(next(true, "on-low") == PanelStep::FORGET && next(false, "on-low") == PanelStep::FORGET, "one that is off comes back with its light");
  Kept kept;
  Check(!Owes(kept), "nothing is owed");
  kept.panel = "on";
  Check(Owes(kept), "a panel that is dark is owed its light");
}

void Rest()
{
  for (const auto& [address, input] : {std::pair{0x1000, 1}, {0x2100, 2}, {0x2200, 2}, {0x4000, 4}, {0x5000, 0}, {0x0000, 0}, {0xFFFF, 0}})
    Check(InputOf(static_cast<uint16_t>(address)) == input, "the input of " + std::to_string(address));
  for (const auto& [mode, name] : {std::pair{"dolbyHdrCinema", "Cinema"}, {"hdrFilmMaker", "FILMMAKER MODE"}, {"FilmmakerMode", "FILMMAKER MODE"}, {"expert1", "Expert (Bright Space)"}, {"hdr", "hdr"}, {"somethingNew", "somethingNew"}})
    Check(ModeName(mode) == name, std::string("the name of ") + mode, ModeName(mode));
  State tv = Some().Says();
  tv.can[0] = true;
  Check(TurnsOff(tv, 2, false, 9999) && !TurnsOff(tv, 3, true, 1), "it goes off with the PC while it shows it, and only then");
  tv.input = 0;
  Check(TurnsOff(tv, 2, true, 9999) && TurnsOff(tv, 2, false, 5) && !TurnsOff(tv, 2, false, 9999), "one that does not say its input: if Hades turned it on, or somebody is there");
  tv.input = 2;
  tv.power = Power::STANDBY;
  Check(!TurnsOff(tv, 2, true, 1), "one that is off is left alone");
  double last = 0;
  bool grows = true;
  for (int i = 1; i < 12; ++i)
  {
    grows = grows && RetrySeconds(i) >= last;
    last = RetrySeconds(i);
  }
  Check(grows && last == 60 && RetrySeconds(1) == 2 && RetrySeconds(0) == 2, "one that does not answer is tried less and less", std::to_string(last));
}

// ------------------------------------------------------------------------------------------------- with hades-tv itself

int With(int argc, char** argv)
{
  const std::string what = argv[1];
  CLink link(argv[2]);
  const auto says = [](const std::string& wrong) { printf("%s\n", wrong.empty() ? "ok" : wrong.c_str()); fflush(stdout); };
  if (what == "seek" && argc == 4)
  {
    says(link.Seek(atoi(argv[3]), [](const Found& one) { printf("%s %s %s %s\n", one.brand.c_str(), one.address.c_str(), one.id.c_str(), one.name.c_str()); }));
    return 0;
  }
  if (what == "look" && argc == 4)
  {
    Found one;
    const std::string wrong = link.Look(argv[3], one);
    says(wrong.empty() ? one.brand + " " + one.name : wrong);
    return 0;
  }
  if (argc < 5)
    return 2;
  const CStore store(argv[3]);
  State tv;
  if (what == "pair" && argc == 8)
  {
    Kept kept;
    kept.brand = argv[4];
    kept.address = argv[5];
    kept.code = argv[7];
    std::string wrong = link.Pair(kept.brand, kept.address, argv[6],
                                  [](Asks asks)
                                  {
                                    printf("%s\n", asks == Asks::PRESS ? "press" : asks == Asks::CODE ? "code" : "again");
                                    fflush(stdout);
                                    std::string code;
                                    if (asks != Asks::PRESS)
                                      std::getline(std::cin, code);
                                    return code;
                                  },
                                  kept.pin, kept.key);
    if (wrong.empty())
      wrong = link.Open(kept, tv);
    kept.input = IsHdmi(tv.input) ? tv.input : 0;
    says(wrong.empty() && !store.Save(kept) ? "not saved" : wrong);
    return 0;
  }
  auto kept = store.Load();
  const Kind kind = ReadKind(argv[4]);
  if (!kept || kind == Kind::NONE)
    return 3;
  std::string wrong = link.Open(*kept, tv);
  const auto follow = [&](const Wish& wish)
  {
    Settle(kept->changes, tv, kept->input, kind);
    for (int i = 0; wrong.empty() && i < MOST_STEPS; ++i)
    {
      const auto step = Next(tv, kept->input, kind, wish, kept->changes);
      if (!step)
        break;
      if (step->what == Step::What::PUT)
      {
        WriteDown(kept->changes, step->change);
        store.Save(*kept);
        wrong = link.Put(step->change.name, step->change.ours, tv);
        continue;
      }
      wrong = link.Give(step->change);
      if (wrong.empty() || wrong == "touched")
      {
        Forget(kept->changes, step->change);
        wrong = link.Refresh(tv);
      }
    }
    store.Save(*kept);
  };
  if (what == "menus" && wrong.empty())
    follow({});
  if (what == "film" && argc == 7 && wrong.empty())
  {
    follow({argv[5][0] == '-' ? "" : argv[5], atoi(argv[6])});
    says(wrong);
    std::string line;
    while (std::getline(std::cin, line))
      if (line == "dies")
        _exit(0);
    if (wrong.empty())
      wrong = link.Refresh(tv);
    if (wrong.empty())
      follow({});
  }
  says(wrong);
  return 0;
}
} // namespace

int main(int argc, char** argv)
{
  if (argc > 2)
    return With(argc, argv);
  if (argc != 2)
    return 2;
  // (the address of a socket has 107 letters at most, so it is not in the folder of the test)
  char folder[] = "/tmp/hades-tv.XXXXXX";
  if (!mkdtemp(folder))
    return 2;
  g_folder = folder;
  g_path = g_folder + "/tv.sock";
  const int times = atoi(argv[1]);
  Words();
  AtRandom(times);
  File(times * 10);
  Films();
  Evenings(times * 4);
  Panels();
  Rest();
  for (const char* name : {"/tv.sock", "/other", "/a/file"})
    unlink((g_folder + name).c_str());
  rmdir((g_folder + "/a").c_str());
  rmdir(folder);
  printf("%s: %d failed of %d checks\n", g_bad ? "FAILED" : "PASSED", g_bad, g_good + g_bad);
  return g_bad ? 1 : 0;
}
