/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * Whatever answers at the address of the projector: one that says what a projector would, changed, cut, repeated, late or
 * without an end. What Hades asks of it, as the panel of its controls does, ends when it was told to, and what is kept of
 * the answers has a size. And first, for each brand, one whose answer has no end: it is let go at once, and not read for as
 * long as it is waited for. Usage: impostor_test <rounds> [<seed>] [<file: the answers of the last round>].
 * "FAIL: ..." for what does not hold. */

#include "changed.h"

#include "network/ProjectorPanel.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <thread>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

using namespace PROJECTOR;
using namespace std::string_literals;

namespace
{
long g_checks = 0;
int g_failed = 0;
void Check(bool good, const std::string& what)
{
  ++g_checks;
  if (!good && ++g_failed <= 20)
    std::printf("FAIL: %s\n", what.c_str());
}
double Now()
{
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

//! What answers. How it does it is chosen once a round
class CImpostor
{
public:
  explicit CImpostor(uint64_t seed) : m_random(seed), m_change(seed + 1, {""}, WORDS, 1 << 20)
  {
    m_listening = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    sockaddr_in at{};
    at.sin_family = AF_INET;
    at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t size = sizeof(at);
    if (bind(m_listening, reinterpret_cast<sockaddr*>(&at), size) || listen(m_listening, 8) ||
        getsockname(m_listening, reinterpret_cast<sockaddr*>(&at), &size))
      std::abort();
    port = ntohs(at.sin_port);
    m_thread = std::thread([this] { Run(); });
  }
  ~CImpostor()
  {
    m_stop = true;
    m_thread.join();
    close(m_listening);
  }
  void Next(Brand brand)
  {
    const std::lock_guard lock(m_lock);
    m_brand = brand;
    m_honest = m_random() % 4; // 0: what it says is changed nearly always; 3: seldom
    m_said.clear();
  }
  std::string Said()
  {
    const std::lock_guard lock(m_lock);
    return m_said;
  }
  uint16_t port{0};

private:
  static inline const std::vector<std::string> WORDS{"PJ_OK", "PJ_NG", "PJACK", "PJNAK", "\x06\x89\x01"s, "@\x89\x01"s, "\n", "\r", "\r\n", ":", "ESC/VP.net",
                                                     "\x10\x03\0\0\x20\0"s, "NOKEY", "ok\r\n", "err_auth\r\n", "err_inactive\r\n", "\"", "ERR\r:", "PWR=01", "PWR=",
                                                     "\x02\x0A"s, "SONY", "\0"s, "\xFF", "[B]", "$INFO[System.Time]", "{0}", "\x1B[2J", "%s%n", "\xC3\xA9", "ILAFPJ -- B8A2"};
  size_t Below(size_t n) { return m_random() % n; }
  std::string Greeting()
  {
    switch (m_brand)
    {
      case Brand::JVC: return "PJ_OK";
      case Brand::SONY_ADCP: return Below(2) ? "NOKEY\r\n" : "7fc4e2a1b0\r\n";
      default: return "";
    }
  }
  //! (one that it may have, most times: what is not in its documents is not read further)
  std::string Value(const std::string& command)
  {
    if (Below(6))
      for (const Row& row : ROWS)
        if (row.models & (m_brand == Brand::EPSON ? MODEL::EPSON : MODEL::JVC) && row.command == command)
          return !row.values.empty()       ? row.values[Below(row.values.size())].code
                 : m_brand == Brand::EPSON ? std::to_string(Below(9000))
                                           : "00" + std::string(1, static_cast<char>('0' + Below(10))) + "A";
    static const std::vector<std::string> values{"0", "1", "2", "3", "01", "0A", "0F", "15", "ILAFPJ -- B8A2", "ILAFPJ -- B8B1", "ILAFPJ -- XXXX", "1234", "FFFF",
                                                 "00012C", "Cinema Scope", "ROOM 1    ", "100", "-1", "2147483648", ""};
    return values[Below(values.size())];
  }
  std::string AnswerTo(const std::string& asked)
  {
    std::string out;
    switch (m_brand)
    {
      case Brand::JVC:
        if (asked.starts_with("PJREQ"))
          return Below(8) ? "PJACK" : "PJNAK";
        for (size_t at = 0; at + 5 <= asked.size();)
        {
          const size_t end = std::min(asked.find('\n', at), asked.size());
          const std::string whole = asked.substr(at + 3, end - at - 3), code = whole.substr(0, 2);
          out += "\x06\x89\x01"s + code + "\n";
          if (asked[at] == '?')
            out += "@\x89\x01"s + code + (code == "MD" ? "ILAFPJ -- B" + std::to_string(5 + Below(5)) + "A" + std::to_string(Below(4)) : code == "PW" ? "1"s : Value(whole)) + "\n";
          at = end + 1;
        }
        return out;
      case Brand::SONY_ADCP:
        return asked.find("power_status") != asked.npos  ? "\"on\"\r\n"
               : asked.find("modelname") != asked.npos   ? "\"VPL-XW7000\"\r\n"
               : asked.size() == 66                      ? "ok\r\n"
               : Below(6)                                ? "ok\r\n"
                                                         : "err_val\r\n";
      case Brand::SONY_SDCP:
        if (asked.size() < 10)
          return "";
        return asked.substr(0, 6) + "\x01"s + asked.substr(7, 2) + "\x02\0"s + static_cast<char>(Below(4));
      default:
        if (asked.starts_with("ESC/VP.net"))
          return "ESC/VP.net\x10\x03\0\0"s + (Below(8) ? "\x20"s : "\x41"s) + "\0"s;
        if (asked.find("PWR?") != asked.npos)
          return Below(6) ? "PWR=01\r:" : "PWR=0" + std::to_string(Below(9)) + "\r:";
        if (const size_t what = asked.find('?'); what != asked.npos)
          return asked.substr(0, what) + "=" + Value(asked.substr(0, what)) + "\r:";
        return Below(6) ? ":" : "ERR\r:";
    }
  }
  std::string Changed(std::string good)
  {
    const std::lock_guard lock(m_lock);
    if (good.empty() || Below(1 + 3 * m_honest))
      return good;
    if (!Below(6))
      return std::string(Below(3) ? 5000 : 300000, static_cast<char>(m_random())) + (Below(2) ? good : ""); // it does not end, or late
    m_change.Change(good);
    return good;
  }
  void Say(int fd, const std::string& what)
  {
    {
      const std::lock_guard lock(m_lock);
      m_said += what.substr(0, 4096) + "|";
    }
    if (!Below(10))
      std::this_thread::sleep_for(std::chrono::milliseconds(Below(30)));
    const size_t cut = Below(4) ? what.size() : Below(what.size() + 1);
    send(fd, what.data(), cut, MSG_NOSIGNAL | MSG_DONTWAIT);
    if (cut < what.size())
    {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      send(fd, what.data() + cut, what.size() - cut, MSG_NOSIGNAL | MSG_DONTWAIT);
    }
  }
  void Run()
  {
    while (!m_stop)
    {
      pollfd one{m_listening, POLLIN, 0};
      if (poll(&one, 1, 20) <= 0)
        continue;
      const int fd = accept4(m_listening, nullptr, nullptr, SOCK_CLOEXEC);
      if (fd < 0)
        continue;
      const int yes = 1;
      setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes));
      if (const std::string greeting = Changed(Greeting()); !greeting.empty())
        Say(fd, greeting);
      const double until = Now() + 1;
      while (!m_stop && Now() < until)
      {
        pollfd in{fd, POLLIN, 0};
        if (poll(&in, 1, 20) <= 0)
          continue;
        char data[4096];
        const ssize_t n = recv(fd, data, sizeof(data), 0);
        if (n <= 0 || !Below(60))
          break;
        if (const std::string answer = Changed(AnswerTo(std::string(data, static_cast<size_t>(n)))); !answer.empty())
          Say(fd, answer);
      }
      close(fd);
    }
  }

  std::mt19937_64 m_random;
  CChanged m_change;
  std::atomic<Brand> m_brand{Brand::JVC};
  std::atomic<unsigned int> m_honest{0};
  std::atomic<bool> m_stop{false};
  std::mutex m_lock;
  std::string m_said;
  int m_listening{-1};
  std::thread m_thread;
};

//! One that lets in, and whose next answer has no end
class CEndless
{
public:
  explicit CEndless(Brand brand)
  {
    m_listening = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    sockaddr_in at{};
    at.sin_family = AF_INET;
    at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t size = sizeof(at);
    if (bind(m_listening, reinterpret_cast<sockaddr*>(&at), size) || listen(m_listening, 1) ||
        getsockname(m_listening, reinterpret_cast<sockaddr*>(&at), &size))
      std::abort();
    port = ntohs(at.sin_port);
    m_thread = std::thread([this, brand] { Run(brand); });
  }
  ~CEndless()
  {
    m_stop = true;
    m_thread.join();
    close(m_listening);
  }
  uint16_t port{0};

private:
  bool Ready(int fd, short what)
  {
    for (pollfd one{fd, what, 0}; !m_stop; one.revents = 0)
      if (poll(&one, 1, 20) > 0)
        return one.revents & what;
    return false;
  }
  //! Waits for what it is asked, and says this
  bool Answer(int fd, const std::string& what)
  {
    char data[4096];
    return Ready(fd, POLLIN) && recv(fd, data, sizeof(data), 0) > 0 && send(fd, what.data(), what.size(), MSG_NOSIGNAL) > 0;
  }
  void Run(Brand brand)
  {
    if (!Ready(m_listening, POLLIN))
      return;
    const int fd = accept4(m_listening, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);
    if (fd < 0)
      return;
    bool in = true;
    if (brand == Brand::JVC)
      in = send(fd, "PJ_OK", 5, MSG_NOSIGNAL) > 0 && Answer(fd, "PJACK");
    else if (brand == Brand::EPSON)
      in = Answer(fd, "ESC/VP.net\x10\x03\0\0\x20\0"s);
    if (const std::string more(4096, 'A'); in && (brand == Brand::SONY_ADCP || Answer(fd, more)))
      while (Ready(fd, POLLOUT) && send(fd, more.data(), more.size(), MSG_NOSIGNAL) > 0)
        ;
    close(fd);
  }

  std::atomic<bool> m_stop{false};
  int m_listening{-1};
  std::thread m_thread;
};

void Endless()
{
  const std::atomic<bool> stop{false};
  // (SDCP says first how much it is going to say, in one byte)
  for (const Brand brand : {Brand::JVC, Brand::EPSON, Brand::SONY_ADCP})
  {
    CEndless other(brand);
    Timeouts timeouts;
    timeouts.gapMs = 0;
    CSession session(brand, "127.0.0.1", other.port, "", {}, [](const auto&...) {}, &stop, timeouts);
    const double began = Now();
    Result result = session.Open();
    if (Power power{Power::UNKNOWN}; result.Ok())
      result = session.GetPower(power);
    const double took = Now() - began;
    // (what it waits for an answer is 5 s: read until then, it would be as much as the network can bring)
    Check(result.failure == Failure::PROTOCOL && result.detail.starts_with("an answer too long: ") && took < 4,
          "endless: " + std::string(BrandName(brand)) + ": let go after " + std::to_string(took) + " s: " + result.detail.substr(0, 60));
  }
}

//! The diary of the panel, where there is one
template<typename Panel>
size_t Longest(Panel& panel, double now)
{
  size_t most = 0;
  if constexpr (requires { panel.Diary(now, true); })
    for (const std::string& line : panel.Diary(now, true))
      most = std::max(most, line.size());
  return most;
}
} // namespace

int main(int argc, char** argv)
{
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  const long rounds = argc > 1 ? std::atol(argv[1]) : 500;
  const uint64_t seed = argc > 2 ? std::strtoull(argv[2], nullptr, 10) : 1;
  Endless();
  std::mt19937_64 random(seed);
  const auto below = [&random](size_t n) { return static_cast<size_t>(random() % n); };
  CImpostor impostor(seed + 7);
  const std::atomic<bool> stop{false};
  const Sha256Hex sum = [](const std::string& of) { return std::string(64, of.empty() ? '0' : 'a'); };
  long let = 0, read = 0, changed = 0;
  double slowest = 0;
  size_t longest = 0;
  for (long round = 0; round < rounds; ++round)
  {
    const Brand brand = static_cast<Brand>(1 + below(4));
    impostor.Next(brand);
    const std::string what = std::string(BrandName(brand)) + ", round " + std::to_string(round) + " of " + std::to_string(seed);
    size_t line = 0;
    const auto log = [&line](const auto&... said)
    {
      const auto length = [](const auto& one) -> size_t
      {
        if constexpr (requires { one.size(); })
          return one.size();
        return 0;
      };
      line = std::max({line, length(said)...});
    };
    const double began = Now();
    {
      Timeouts timeouts;
      timeouts.connectMs = 200;
      timeouts.answerMs = timeouts.modeMs = timeouts.lensMs = 25;
      timeouts.gapMs = 0;
      CSession session(brand, "127.0.0.1", impostor.port, below(2) ? "SONY" : "", sum, log, &stop, timeouts);
      session.EndBy(static_cast<int64_t>((began + 0.7) * 1000));
      CPanel panel;
      panel.Reset(brand);
      panel.Watch(began);
      panel.Unlock(true, began);
      if (session.Open().Ok())
      {
        ++let;
        Power power{Power::UNKNOWN};
        std::string model;
        session.GetPower(power);
        session.GetModel(model);
        longest = std::max(longest, model.size());
        Check(model.size() <= 1024, what + ": a name of " + std::to_string(model.size()) + " bytes is kept");
        panel.Learn(below(4) ? Power::ON : power, model);
        for (int i = 0; i < 4 && session.IsOpen(); ++i)
        {
          for (size_t n = below(3); n; --n)
          {
            Ask ask;
            ask.what = static_cast<Ask::What>(below(4));
            ask.item = static_cast<Item>(below(ITEMS));
            ask.number = static_cast<int>(below(12));
            const Row* row = nullptr;
            for (const Row& one : ROWS)
              if (one.item == ask.item && (one.models & (brand == Brand::EPSON ? MODEL::EPSON : MODEL::JVC)))
                row = &one;
            ask.value = row && !row->values.empty() && below(5) ? row->values[below(row->values.size())].code : std::to_string(below(300));
            changed += panel.Put(ask, Now()) == Outcome::WAITS;
          }
          const double end = Now() + 0.2;
          panel.Turn(session, !i, Now, [end] { return Now() > end; });
          if (!below(4))
            panel.Changed();
        }
        if (!below(3))
          session.SetLensMemory(static_cast<int>(1 + below(10)));
      }
      const CPanel::Told told = panel.Now(Now());
      size_t kept = told.model.size();
      for (const auto& one : told.items)
      {
        read += one.known;
        kept += one.value.size();
        Check(one.value.size() <= 1024, what + ": a value of " + std::to_string(one.value.size()) + " bytes is kept");
      }
      Check(kept < 64 * 1024, what + ": it keeps " + std::to_string(kept) + " bytes of what was said");
      line = std::max(line, Longest(panel, Now()));
    }
    const double took = Now() - began;
    slowest = std::max(slowest, took);
    // (0.7 s, what one that is asked last may take, and a machine with much to do)
    Check(took < 5, what + ": it was waited for during " + std::to_string(took) + " s");
    Check(line < 4096, what + ": a line of " + std::to_string(line) + " letters in the log");
    if (argc > 3)
      std::ofstream(argv[3], std::ios::binary | std::ios::trunc) << BrandName(brand) << "\n" << impostor.Said();
  }
  Check(rounds < 100 || (let > rounds / 8 && read > rounds / 8 && changed > rounds / 20), "it did not get far enough to say anything");
  std::printf("%ld rounds: let in %ld times, %ld values read, %ld asked for; the slowest %.1f s; the longest name %zu\n", rounds, let, read, changed, slowest, longest);
  std::printf("%s: %d failed of %ld checks\n", g_failed ? "FAILED" : "PASSED", g_failed, g_checks);
  return g_failed ? 1 : 0;
}
