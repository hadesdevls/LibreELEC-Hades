/*
 *  Copyright (C) 2026 Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// The player's side of hades-meter (xbmc/windowing/gbm/measure/MeterLink.h) with a program at the other end that does
// not do what it should: whatever it says, the answer is a reading that can be or a word that there is.
//   link_test FOLDER HOW-MANY-AT-RANDOM

#include "MeterLink.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <random>
#include <set>
#include <thread>

#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

using namespace KODI::WINDOWING::GBM::MEASURE;

namespace
{
int g_good = 0, g_bad = 0;
std::string g_folder;

void Check(bool good, const std::string& what)
{
  printf("%s: %s\n", good ? "ok" : "FAIL", what.c_str());
  ++(good ? g_good : g_bad);
}

const std::vector<std::string> GOOD{"hades-meter 1\n", "ok model=i1d3 black=no ambient=1 lights=1 version=1.02 name=X-Rite i1Display Pro\n",
                                    "type 0 any Any\ntype 1 lcd A display\ntype 2 lcd-wide Another\ntype 3 oled One more\nok 0\n", "ok\n", "xyz 95.05 100 108.9 512\n",
                                    "ok spectra Mine\n", "lux 12.5 700\n", "ok\n"};

// says its lines, one after each that it hears (the first at once), and what is left when there are no more, nothing
class Server
{
public:
  Server(std::vector<std::string> lines, bool closes = false, int milliseconds = 0) : m_lines(std::move(lines))
  {
    m_path = g_folder + "/link.sock";
    unlink(m_path.c_str());
    sockaddr_un at{};
    at.sun_family = AF_UNIX;
    std::strncpy(at.sun_path, m_path.c_str(), sizeof at.sun_path - 1);
    m_listen = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (bind(m_listen, reinterpret_cast<sockaddr*>(&at), sizeof at) != 0 || listen(m_listen, 4) != 0)
      std::abort();
    m_thread = std::thread(
        [this, closes, milliseconds]
        {
          while (true)
          {
            const int one = accept(m_listen, nullptr, nullptr);
            if (one < 0)
              return;
            for (size_t i = 0; i < m_lines.size(); ++i)
            {
              if (i > 0 && !Heard(one))
                break;
              if (milliseconds)
                for (const char c : m_lines[i])
                {
                  if (send(one, &c, 1, MSG_NOSIGNAL) < 0)
                    break;
                  std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
                }
              else if (send(one, m_lines[i].data(), m_lines[i].size(), MSG_NOSIGNAL) < 0)
                break;
            }
            while (!closes && Heard(one))
            {
            }
            close(one);
          }
        });
  }
  ~Server()
  {
    shutdown(m_listen, SHUT_RDWR);
    m_thread.join();
    close(m_listen);
    unlink(m_path.c_str());
  }
  const std::string& Path() const { return m_path; }
  std::string said;

private:
  // a line, with what comes at once after it
  bool Heard(int one)
  {
    char part[4096];
    const ssize_t size = recv(one, part, sizeof part, 0);
    if (size > 0)
      said.append(part, static_cast<size_t>(size));
    return size > 0;
  }
  std::vector<std::string> m_lines;
  std::string m_path;
  int m_listen;
  std::thread m_thread;
};

std::vector<std::string> Changed(size_t at, const std::string& line)
{
  std::vector<std::string> lines = GOOD;
  lines[at] = line;
  return lines;
}

const std::set<std::string> WORDS{"", "none", "busy", "wrong", "locked", "gone", "silent", "black", "light", "position", "bright", "misread", "impossible", "unsupported", "file", "internal",
                                  "absent", "stopped", "nonsense"};

bool Can(const Reading& reading)
{
  if (!WORDS.contains(reading.error))
    return false;
  for (const double one : reading.xyz)
    if (!std::isfinite(one) || one < -5.0 || one > 100000.0)
      return false;
  return true;
}
} // namespace

int main(int argc, char** argv)
{
  if (argc < 3)
    return 2;
  g_folder = argv[1];
  {
    Server server(GOOD);
    CMeterLink link(server.Path(), 3.0);
    Check(link.Open().empty() && link.IsOpen(), "it opens a meter");
    const CMeterLink::Meter& m = link.What();
    Check(m.model == "i1d3" && m.name == "X-Rite i1Display Pro" && m.version == "1.02" && m.ambient && m.lights && m.black == CMeterLink::Meter::Black::NO, "... and knows what it is");
    Check(link.Types().size() == 4 && link.Types()[2].word == "lcd-wide" && link.Types()[3].name == "One more" && link.Chosen() == "any", "... and its kinds of display");
    // (it has no QD-OLED: the nearest that it has)
    Check(link.Choose("qd-oled").empty() && link.Chosen() == "oled", "a QD-OLED, with a meter that only knows of an OLED, is an OLED");
    double seconds = 0.0, lux = 0.0;
    const Reading reading = link.Read(&seconds);
    Check(reading.error.empty() && reading.xyz == Vec{95.05, 100.0, 108.9} && seconds == 0.512, "a reading");
    std::string what;
    Check(link.Correct("a file\nof two lines", what).empty() && what == "spectra Mine", "a correction");
    Check(link.Ambient(lux).empty() && lux == 12.5, "the light of the room");
    Check(link.Black().empty(), "its black");
    link.Close();
    Check(server.said == "open\ntypes\ntype 3\nread\ncorrection 19\na file\nof two linesambient\nblack\n", "and it said what it had to, to the letter");
  }
  {
    // (without one like it, nothing is supposed)
    Server server(Changed(2, "type 0 any Any\ntype 1 lamp A lamp\nok 1\n"));
    CMeterLink link(server.Path(), 3.0);
    Check(link.Open().empty() && link.Chosen() == "lamp" && link.Choose("oled").empty() && link.Chosen() == "any", "an OLED, with a meter that knows of nothing like it, is any display");
  }
  {
    CMeterLink link(g_folder + "/none.sock", 1.0);
    Check(link.Open() == "absent" && link.Read().error == "gone", "without the program: \"absent\"");
    CMeterLink far(std::string(300, 'x'), 1.0);
    Check(far.Open() == "absent", "a name of a socket that is too long: \"absent\"");
  }
  {
    Server server(GOOD, false, 3);
    CMeterLink link(server.Path(), 10.0);
    Check(link.Open().empty() && link.Choose("lcd").empty() && link.Read().error.empty(), "letter by letter it is the same");
  }
  {
    Server server({}, true);
    CMeterLink link(server.Path(), 2.0);
    Check(link.Open() == "busy", "a connection that is closed at once: another has the meter");
  }
  {
    // unplugged and plugged in again: what had been chosen, and its file, are said again
    Server server({GOOD[0], GOOD[1], GOOD[2], "ok\n", "ok matrix Mine\n"}, true);
    CMeterLink link(server.Path(), 3.0);
    std::string what;
    const bool before = link.Open().empty() && link.Choose("lcd").empty() && link.Correct("abc", what).empty();
    const std::string gone = link.Read().error;
    server.said.clear();
    Check(before && gone == "gone" && !link.IsOpen() && link.Again().empty() && link.Chosen() == "lcd", "it went away, and is there again");
    link.Close();
    Check(server.said == "open\ntypes\ntype 1\ncorrection 3\nabc", "... with its kind of display and its file");
  }
  {
    // it takes some seconds to be there: it is asked again and again, and nothing is lost in the meanwhile
    const std::vector<std::string> all{GOOD[0], GOOD[1], GOOD[2], "ok\n", "ok matrix Mine\n"};
    std::string what;
    bool before = false, waits = true;
    CMeterLink link(g_folder + "/link.sock", 3.0);
    {
      Server server(all, true);
      before = link.Open().empty() && link.Choose("lcd").empty() && link.Correct("abc", what).empty() && link.Read().error == "gone";
    }
    for (const auto& [lines, word] : std::vector<std::pair<std::vector<std::string>, std::string>>{
             {{GOOD[0], "error none\n"}, "none"}, {{}, "busy"}, {{GOOD[0], "ok model=spyderx black=must ambient=0 lights=0 version=1 name=SpyderX\n", GOOD[2]}, "wrong"}, {{GOOD[0], GOOD[1], GOOD[2], "error gone\n"}, "gone"}})
    {
      Server server(lines, true);
      waits = waits && link.Again() == word && !link.IsOpen() && link.What().model == "i1d3" && link.Chosen() == "lcd";
    }
    Check(before && waits, "it is not there yet: what had been chosen is kept");
    {
      Server server(all, true);
      const bool back = link.Again().empty() && link.What().model == "i1d3" && link.Chosen() == "lcd";
      link.Close();
      Check(back && server.said == "open\ntypes\ntype 1\ncorrection 3\nabc", "and once it is, it is as it was");
    }
    {
      Server server(GOOD);
      const bool open = link.Open().empty() && link.Chosen() == "any";
      link.Close();
      Check(open && server.said == "open\ntypes\n", "opened anew, it has nothing of what was chosen before");
    }
  }
  {
    Server server({GOOD[0], "error none\n"});
    CMeterLink link(server.Path(), 2.0);
    Check(link.Open() == "none" && !link.IsOpen(), "no meter: \"none\"");
  }

  // what it should not say. Each is an error by its name, and the connection ends there
  const struct
  {
    const char* what;
    size_t at;
    std::string line;
  } wrong[] = {
      {"another greeting", 0, "hades-meter 2\n"},
      {"a greeting that never ends", 0, std::string(5000, 'h')},
      {"no model", 1, "ok black=no ambient=1 lights=1 version=1 name=X\n"},
      {"a model that is not a word", 1, "ok model=../x black=no ambient=1 lights=1 version=1 name=X\n"},
      {"a black that there is not", 1, "ok model=i1d3 black=yes ambient=1 lights=1 version=1 name=X\n"},
      {"an ambient that is no number", 1, "ok model=i1d3 black=no ambient=2 lights=1 version=1 name=X\n"},
      {"no name", 1, "ok model=i1d3 black=no ambient=1 lights=1 version=1\n"},
      {"an empty name", 1, "ok model=i1d3 black=no ambient=1 lights=1 version=1 name=\n"},
      {"a name of 200 letters", 1, "ok model=i1d3 black=no ambient=1 lights=1 version=1 name=" + std::string(200, 'x') + "\n"},
      {"a name with a letter that cannot be written", 1, "ok model=i1d3 black=no ambient=1 lights=1 version=1 name=a\x1b[2J\n"},
      {"an error that there is not", 1, "error whatever\n"},
      {"something that is not an answer", 1, "xyz 1 2 3 4\n"},
      {"kinds out of order", 2, "type 0 any Any\ntype 2 lcd A\nok 0\n"},
      {"a kind that is not a word", 2, "type 0 ANY Any\nok 0\n"},
      {"a kind without a name", 2, "type 0 any\nok 0\n"},
      {"one chosen that there is not", 2, "type 0 any Any\nok 1\n"},
      {"no kinds at all", 2, "ok 0\n"},
      {"a reading that is not a number", 4, "xyz nan 1 1 5\n"},
      {"one that is infinite", 4, "xyz 1 inf 1 5\n"},
      {"one that is too much", 4, "xyz 1 1 1e9 5\n"},
      {"one that is far under black", 4, "xyz 1 -50 1 5\n"},
      {"one of two numbers", 4, "xyz 1 1\n"},
      {"one of six", 4, "xyz 1 1 1 5 5 5\n"},
      {"one with a letter", 4, "xyz 1 1x 1 5\n"},
      {"one with a comma", 4, "xyz 1,5 1 1 5\n"},
      {"one that is empty", 4, "\n"},
  };
  for (const auto& one : wrong)
  {
    Server server(Changed(one.at, one.line));
    CMeterLink link(server.Path(), 3.0);
    std::string error = link.Open();
    if (error.empty())
      error = link.Choose("lcd");
    if (error.empty())
      error = link.Read().error;
    Check(error == "nonsense" && !link.IsOpen(), std::string(one.what) + ": \"" + error + "\"");
  }
  {
    std::string many;
    for (int i = 0; i < 60; ++i)
      many += "type " + std::to_string(i) + " any Any\n";
    Server server(Changed(2, many + "ok 0\n"));
    CMeterLink link(server.Path(), 3.0);
    Check(link.Open() == "nonsense", "sixty kinds of display");
  }
  for (size_t at = 0; at < 5; ++at)
  {
    Server server(std::vector<std::string>(GOOD.begin(), GOOD.begin() + static_cast<long>(at)));
    CMeterLink link(server.Path(), 0.4);
    std::string error = link.Open();
    if (error.empty())
      error = link.Choose("lcd");
    if (error.empty())
      error = link.Read().error;
    Check(error == "silent" && !link.IsOpen(), "it says nothing more after " + std::to_string(at) + " answers: \"" + error + "\"");
  }
  {
    Server server(std::vector<std::string>(GOOD.begin(), GOOD.begin() + 4));
    CMeterLink link(server.Path(), 30.0);
    const bool open = link.Open().empty() && link.Choose("lcd").empty();
    const auto start = std::chrono::steady_clock::now();
    std::thread other(
        [&link]
        {
          std::this_thread::sleep_for(std::chrono::milliseconds(200));
          link.Cancel();
        });
    const std::string error = link.Read().error;
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    other.join();
    Check(open && error == "stopped" && took < 1.0 && !link.IsOpen(), "somebody ends it while it waits for a reading: it is over in " + std::to_string(took) + " s");
  }

  // anything else, at random: letters changed, taken out, said twice, lines in another order
  std::mt19937 r(11);
  const int many = std::atoi(argv[2]);
  int impossible = 0, opened = 0, read = 0;
  for (int i = 0; i < many; ++i)
  {
    std::vector<std::string> lines = GOOD;
    for (unsigned n = 1 + r() % 4; n > 0; --n)
    {
      std::string& line = lines[r() % lines.size()];
      const size_t at = line.empty() ? 0 : r() % line.size();
      switch (r() % 6)
      {
        case 0: if (!line.empty()) line[at] = static_cast<char>(r()); break;
        case 1: line.erase(at, r() % 5); break;
        case 2: line.insert(at, std::string(r() % 600, static_cast<char>(r()))); break;
        case 3: line += line; break;
        case 4: std::swap(line, lines[r() % lines.size()]); break;
        default: if (!line.empty()) line[at] = "0123456789.-+eE \n="[r() % 19]; break;
      }
    }
    Server server(lines, true);
    CMeterLink link(server.Path(), 1.0);
    std::string error = link.Open();
    bool can = WORDS.contains(error);
    if (error.empty())
    {
      ++opened;
      can = can && WORDS.contains(link.Choose("lcd-wide"));
      const Reading reading = link.Read();
      can = can && Can(reading);
      read += reading.error.empty();
      std::string what;
      can = can && WORDS.contains(link.Correct("x", what)) && WORDS.contains(link.Again());
    }
    impossible += !can;
  }
  Check(impossible == 0 && opened > many / 20 && read > many / 50,
        std::to_string(many) + " programs that say anything: " + std::to_string(opened) + " were opened, " + std::to_string(read) + " read, " + std::to_string(impossible) + " gave what cannot be");
  printf("%s: %d failed of %d checks\n", g_bad ? "FAILED" : "PASSED", g_bad, g_good + g_bad);
  return g_bad ? 1 : 0;
}
