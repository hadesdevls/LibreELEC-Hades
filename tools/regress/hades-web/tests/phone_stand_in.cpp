// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The service that Kodi runs for the page for a phone (xbmc/network/hadesweb), with a Kodi that is only what a test
// says: commands on its standard input, one a line, and what happens on its standard output.
//   window | nowindow | left       opens the window to let a phone in ("secret <hex>"), closes it, how long it has left
//   answer <serial> <level>        what who is at the TV says of a phone that asks (0: no)
//   level <id> <level> | remove <id>
//   tell <section> <least> <json>  a part of what the phones are told
//   front <ids, comma> [system] [keyboard]    what the TV has in front (a window of an add-on: 13000)
//   time <s> | watching <s>        the clock, and when the video that plays began
//   cover <file>                   what the order for the picture of what plays gives
//   hold | free                    orders are kept, and then carried out
//   phones                         what was saved last, and how many times
//   off | on [<file of the phones>]    turned off, and on again
//   quit
// Usage: phone_stand_in <socket> [<file of the phones>]
#include "network/hadesweb/Service.h"
#include "network/hadesweb/Windows.h"

#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <mutex>
#include <sstream>

#include <unistd.h>

using namespace HADESWEB;

static std::mutex g_mutex;
static void Print(const std::string& line)
{
  const std::lock_guard lock(g_mutex);
  std::printf("%s\n", line.c_str());
  std::fflush(stdout);
}

static std::string Hex(View data)
{
  std::string out;
  char two[3];
  for (const uint8_t b : data)
  {
    std::snprintf(two, sizeof two, "%02x", b);
    out += two;
  }
  return out;
}

class CTestApp : public IApplication
{
public:
  CService* service{nullptr};
  std::vector<InFront> front{{WINDOW_HOME, Owner::KODI}};
  bool system{false}, keyboard{false}, hold{false};
  std::atomic<int64_t> time{0}, watching{0};
  std::string saved;
  int saves{0};
  Bytes cover;
  std::vector<std::function<void()>> held;
  std::mutex mutex;

  void Carry(uint64_t ticket, Level level, const Order& order) override
  {
    const std::lock_guard lock(mutex);
    const auto act = [this, ticket, level, order]
    {
      const Result result = HADESWEB::Check(level, order.op, Front{front, system, keyboard});
      Print("order " + std::to_string(static_cast<int>(order.op)) + " " + std::to_string(order.number) + " " +
            Hex(AsView(order.text)) + " " + std::to_string(static_cast<int>(level)) + " " + ResultName(result));
      const Bytes image = order.op == Op::COVER ? cover : Bytes();
      service->Run([ticket, result, image](CChannel& channel, int64_t) { channel.Done(ticket, result, image); });
    };
    if (hold)
      held.push_back(act);
    else
      act();
  }
  void Ask(const Candidate& c) override
  {
    char number[16];
    std::snprintf(number, sizeof number, "%06u", c.number);
    Print("ask " + std::to_string(c.serial) + " " + number + " " + (c.scanned ? "code" : "address") + " " + c.name);
  }
  void CandidateGone() override { Print("gone"); }
  void Save(const std::string& phones) override
  {
    const std::lock_guard lock(mutex);
    saved = phones;
    ++saves;
  }
  int64_t Time() override { return time ? time.load() : ::time(nullptr); }
  int64_t Watching() override { return watching; }
  void Look() override
  {
    service->Looked([](CChannel&, int64_t) {});
  }
  void Log(const std::string& line) override { Print("log " + line); }
};

int main(int argc, char** argv)
{
  if (argc < 2)
    return 2;
  CTestApp app;
  CService service(app);
  app.service = &service;
  const auto start = [&](const std::string& name)
  {
    std::string phones;
    if (!name.empty())
    {
      std::ifstream file(name);
      phones.assign(std::istreambuf_iterator<char>(file), {});
    }
    return service.Start({argv[1], getuid(), getgid()}, phones);
  };
  if (!start(argc > 2 ? argv[2] : ""))
    return 1;
  Print("ready");
  const auto id = [](const std::string& hex)
  {
    PhoneId out{};
    for (size_t i = 0; i < out.size() && i * 2 + 1 < hex.size(); ++i)
      out[i] = static_cast<uint8_t>(std::stoi(hex.substr(i * 2, 2), nullptr, 16));
    return out;
  };
  for (std::string line; std::getline(std::cin, line);)
  {
    std::istringstream in(line);
    std::string what, a, b;
    in >> what;
    if (what == "quit")
      break;
    if (what == "window")
      service.Run(
          [](CChannel& c, int64_t now)
          {
            const auto secret = c.OpenWindow(now);
            Print("secret " + (secret ? Hex(*secret) : std::string("none")));
          });
    else if (what == "nowindow")
      service.Run([](CChannel& c, int64_t) { c.CloseWindow(); });
    else if (what == "left")
      service.Run([](CChannel& c, int64_t now) { Print("left " + std::to_string(c.WindowLeft(now))); });
    else if (what == "answer")
    {
      uint64_t serial = 0;
      int level = 0;
      in >> serial >> level;
      service.Run([serial, level](CChannel& c, int64_t) { Print(c.Answer(serial, AsLevel(level)) ? "in" : "out"); });
    }
    else if (what == "name")
    {
      in >> a >> std::ws;
      std::getline(in, b);
      service.Run([p = id(a), b](CChannel& c, int64_t) { c.SetName(p, b); });
    }
    else if (what == "level")
    {
      int level = 0;
      in >> a >> level;
      service.Run([p = id(a), level](CChannel& c, int64_t) { c.SetLevel(p, *AsLevel(level)); });
    }
    else if (what == "remove")
    {
      in >> a;
      service.Run([p = id(a)](CChannel& c, int64_t) { c.Remove(p); });
    }
    else if (what == "tell")
    {
      int least = 1;
      in >> a >> least >> std::ws;
      std::getline(in, b);
      service.Run(
          [a, least, b](CChannel& c, int64_t now)
          {
            c.Tell(a, *AsLevel(least), b);
            c.Flush(now);
          });
    }
    else if (what == "front")
    {
      const std::lock_guard lock(app.mutex);
      app.front.clear();
      app.system = app.keyboard = false;
      in >> a;
      std::istringstream ids(a);
      for (std::string one; std::getline(ids, one, ',');)
      {
        const int window = std::stoi(one);
        app.front.push_back({window, window >= 13000 && window < 14000 ? Owner::ADDON : Owner::KODI});
      }
      while (in >> b)
        (b == "system" ? app.system : app.keyboard) = true;
    }
    else if (what == "time")
    {
      in >> a;
      app.time = std::stoll(a);
    }
    else if (what == "watching")
    {
      in >> a;
      app.watching = std::stoll(a);
    }
    else if (what == "cover")
    {
      in >> a;
      std::ifstream file(a, std::ios::binary);
      const std::lock_guard lock(app.mutex);
      app.cover.assign(std::istreambuf_iterator<char>(file), {});
    }
    else if (what == "hold" || what == "free")
    {
      std::vector<std::function<void()>> held;
      {
        const std::lock_guard lock(app.mutex);
        app.hold = what == "hold";
        held.swap(app.held);
      }
      for (const auto& act : held)
        act();
    }
    else if (what == "off")
    {
      service.Stop();
      Print(".");
      continue;
    }
    else if (what == "on")
    {
      in >> a;
      if (!start(a))
        return 1;
    }
    else if (what == "phones")
    {
      service.Run(
          [&app](CChannel&, int64_t)
          {
            const std::lock_guard lock(app.mutex);
            std::string text = app.saved;
            for (char& c : text)
              c = c == '\n' ? '|' : c;
            Print("phones " + std::to_string(app.saves) + " " + text);
          });
    }
    // (in order with what is done on the other thread)
    service.Run([](CChannel&, int64_t) { Print("."); });
  }
  service.Stop();
  Print("bye");
  return 0;
}
