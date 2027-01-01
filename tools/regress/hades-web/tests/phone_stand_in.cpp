// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The service that Kodi runs for the page for a phone (xbmc/network/hadesweb), with a Kodi that is only what a test
// says: commands on its standard input, one a line, and what happens on its standard output.
//   window | nowindow | left       opens the window to let a phone in ("secret <hex>"), closes it, how long it has left
//   answer <serial> <level>        what who is at the TV says of a phone that asks (0: no)
//   bykey <hex>                    the window of a key that was made on another computer, and with "answer <serial> key" the
//                                  permission of who comes with it
//   level <id> <level> | remove <id>
//   tell <section> <least> <json>  a part of what the phones are told
//   front <ids, comma> [system] [keyboard]    what the TV has in front (a window of an add-on: 13000)
//   time <s> | watching <s>        the clock, and when the video that plays began
//   cover <file>                   what the order for the picture of what plays gives
//   data <file>                    what the other orders that only look give (as Kodi gives what is long)
//   give <order>[.<text or argument>] <data|picture> <file>...    the same of one order, by its number, or for what it is
//                                  asked for; of several files, one by the argument. For a browser: page/kodi.mjs
//   give 216 data <file>           what the analyser says, in JSON ("@G": its number), and give 216.<part> data <file>...
//                                  the bytes that go with it: look, look.3 (in that size), was, cells, hist, wave...; of
//                                  several files, one after another as it goes on. <part>=<file> in the same line: at once
//   seen <n>                       the number of what the analyser has now, for who has it already
//   engine <n>                     ... and it goes on by itself, so many times a second (0: no longer)
//   comes <order> <result>         what comes of an order that may be carried out (done, nothing, question, busy, not)
//   key <id> <secret> <actions, comma> <name> | nokey <id>      the keys for home automation
//   slow <order> <ms>              what comes of that order comes so long after (0: at once again)
//   looked                         how many times it was asked what there is to tell
//   hold | free                    orders are kept, and then carried out
//   page <list> <folder>           the files of the page, as Kodi gives them to an app (App.h)
//   phones                         what was saved last, and how many times
//   off | on [<file of the phones>]    turned off, and on again
//   later <ms> <file of the phones>    ... at its door after so long ("door": it is there now)
//   come                           somebody at the TV wants a phone in: it is there at once
//   wait <ms>                      its thread for the phones is busy: what comes meanwhile is done in one go
//   freeze | thaw                  Kodi does not move, and then it does
//   quit
// An order: its number, its argument, its text in hex, the level of the phone and what came of it; and, of one that has
// a name or takes a file, the name and the size of the file, which is left in <socket>.file.
// Usage: phone_stand_in <socket> [<file of the phones>]
#include "network/hadesweb/App.h"
#include "network/hadesweb/Live.h"
#include "network/hadesweb/Service.h"
#include "network/hadesweb/Windows.h"

#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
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

class CTestApp : public IApplication, public ILiveSource
{
public:
  CLive live{*this};
  CService* service{nullptr};
  std::vector<InFront> front{{WINDOW_HOME, Owner::KODI}};
  bool system{false}, keyboard{false}, hold{false};
  std::atomic<bool> frozen{false}, looks{false};
  std::atomic<int64_t> time{0}, watching{0};
  std::string saved;
  int saves{0};
  Bytes cover, data;
  struct Gift
  {
    CChannel::What what{CChannel::What::DATA};
    std::vector<Bytes> files;
  };
  std::map<std::string, Gift> gifts;
  std::vector<PageFile> page;
  std::string pageList, pageFolder;
  std::map<int, Result> comes;
  std::map<int, int> slow;
  std::vector<std::jthread> late;
  std::atomic<int> looked{0};
  int64_t seen{0}, engine{0}, since{0};
  std::string file; //!< where what a phone uploaded is left
  std::vector<std::function<void()>> held;
  std::mutex mutex;

  void Carry(uint64_t ticket, Level level, const Order& order) override
  {
    const std::lock_guard lock(mutex);
    const auto act = [this, ticket, level, order]
    {
      // (one that came with a key never gets to the player: who answers it has no windows to look at)
      Result result = level != Level::RESCUE ? HADESWEB::Check(level, order.op, Front{front, system, keyboard})
                      : HADESWEB::May(level, order.op) ? Result::DONE
                                                       : Result::LEVEL;
      const bool takes = FindRule(static_cast<uint8_t>(order.op))->takes;
      if (takes)
        std::ofstream(file, std::ios::binary)
            .write(reinterpret_cast<const char*>(order.File().data()), static_cast<std::streamsize>(order.File().size()));
      Print("order " + std::to_string(static_cast<int>(order.op)) + " " + std::to_string(order.number) + " " +
            Hex(AsView(order.text)) + " " + std::to_string(static_cast<int>(level)) + " " + ResultName(result) +
            (order.name.empty() && !takes ? "" : " " + order.name + " " + std::to_string(order.File().size())));
      const auto wanted = comes.find(static_cast<int>(order.op));
      if (result == Result::DONE && wanted != comes.end())
        result = wanted->second;
      if (order.op == Op::LIVE && result == Result::DONE)
        return live.Ask(LiveAsk(order.number),
                        [this, ticket](Result came, Bytes&& all)
                        {
                          service->Run([ticket, came, all = std::move(all)](CChannel& channel, int64_t) mutable
                                       { channel.Done(ticket, came, std::move(all), CChannel::What::DATA); });
                        });
      if (Gift gift; result == Result::DONE && Given(order, gift, result))
        return service->Run([ticket, result, gift](CChannel& channel, int64_t) mutable
                            { channel.Done(ticket, result, result == Result::DONE ? std::move(gift.files.front()) : Bytes(), gift.what); });
      const bool isLong = order.op != Op::COVER && OnlyLooks(order.op) && !data.empty();
      service->Run(
          [ticket, result, isLong, given = order.op == Op::COVER ? cover : isLong ? data : Bytes()](CChannel& channel, int64_t) mutable
          {
            channel.Done(ticket, result, std::move(given), isLong ? CChannel::What::DATA : CChannel::What::PICTURE);
          });
    };
    if (const auto slower = slow.find(static_cast<int>(order.op)); slower != slow.end())
      late.emplace_back(
          [this, act, until = NowMs() + slower->second](const std::stop_token& stop)
          {
            while (!stop.stop_requested() && NowMs() < until)
              std::this_thread::sleep_for(std::chrono::milliseconds(5));
            if (stop.stop_requested())
              return;
            const std::lock_guard again(mutex);
            act();
          });
    else if (hold)
      held.push_back(act);
    else
      act();
  }
  // The analyser (Live.h), as WebPicture.cpp has it
  void Begin() override {}
  void Keep() override {}
  void Want(int) override {}
  Plays Is() override
  {
    const std::lock_guard lock(mutex);
    const auto said = gifts.find("216");
    if (said == gifts.end())
      return Plays::NOT_KNOWN;
    const Bytes& text = said->second.files.front();
    return std::string(text.begin(), text.end()).find(R"("state":"none")") != std::string::npos ? Plays::NOTHING : Plays::VIDEO;
  }
  Now Take(bool) override
  {
    const std::lock_guard lock(mutex);
    const auto now = static_cast<uint64_t>(Seen());
    return {now, now};
  }
  Told Tell(const LiveAsk& ask, bool newer, bool picture) override
  {
    Told told;
    if (!newer)
      return told;
    const std::lock_guard lock(mutex);
    const Bytes& text = gifts["216"].files.front();
    told.said.assign(text.begin(), text.end());
    const std::string now = std::to_string(Seen());
    for (size_t at; (at = told.said.find("\"@G\"")) != std::string::npos;)
      told.said.replace(at, 4, now);
    if (const size_t at = told.said.find(",\"last\":{"); !(ask.graphs & LiveAsk::LAST) && at != std::string::npos)
      told.said.erase(at, told.said.find('}', at) + 1 - at);
    for (const auto& [name, wants] : {std::pair("last", ask.graphs & LiveAsk::LAST), {"hist", ask.graphs & LiveAsk::HISTOGRAM},
                                      {"histin", ask.graphs & LiveAsk::HISTOGRAM}, {"rgb", ask.graphs & LiveAsk::COLOURS},
                                      {"wave", ask.graphs & LiveAsk::WAVE}, {"chart", ask.graphs & LiveAsk::CHART}, {"look", picture},
                                      {"was", picture && ask.before}, {"cells", picture && ask.limits}})
      if (wants)
        for (const std::string& key : {"216." + std::string(name) + "." + std::to_string(ask.size), "216." + std::string(name)})
          if (const auto gift = gifts.find(key); gift != gifts.end())
          {
            const auto& files = gift->second.files;
            told.parts.push_back({name, files[static_cast<size_t>(Seen()) % files.size()]});
            break;
          }
    // (what the page is told is what it is given: another thread may change it before it goes)
    kept.clear();
    kept.reserve(told.parts.size());
    for (auto& part : told.parts)
    {
      kept.emplace_back(part.bytes.begin(), part.bytes.end());
      part.bytes = kept.back();
    }
    return told;
  }
  std::vector<Bytes> kept;
  int64_t Seen() const { return seen + (engine ? (NowMs() - since) * engine / 1000 : 0); }
  static int64_t NowMs()
  {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
  }

  //! What an app is told of this Hades and of the files of the page, in the words of WebApp.cpp
  bool Page(const Order& order, Gift& gift, Result& result) const
  {
    std::string text;
    if (order.op == Op::APP)
    {
      if (!IsVersion(order.name))
        return result = Result::NOT_THAT, true;
      text = "{\"orders\":[";
      for (const Rule& rule : RULES)
        text += (text.back() == '[' ? "[" : ",[") + std::to_string(static_cast<int>(rule.op)) + "," +
                std::to_string(static_cast<int>(rule.level)) + "]";
      text += "],\"page\":\"" + pageList + "\",\"protocol\":" + std::to_string(PROTOCOL) + "}";
    }
    else if (order.op == Op::PAGE_FILES)
    {
      text = "{\"files\":[";
      for (const PageFile& one : page)
        text += (text.back() == '[' ? "[\"" : ",[\"") + one.name + "\"," + std::to_string(one.size) + "," + std::to_string(one.packed) +
                ",\"" + one.sum + "\"]";
      text += "],\"page\":\"" + pageList + "\"}";
    }
    else if (order.op != Op::PAGE_FILE)
      return false;
    else if (static_cast<size_t>(order.number) >= page.size())
      return result = Result::NOT_THAT, true;
    gift = {CChannel::What::DATA, {order.op == Op::PAGE_FILE ? ReadPacked(pageFolder, page[static_cast<size_t>(order.number)])
                                                             : Bytes(text.begin(), text.end())}};
    if (gift.files.front().empty())
      result = Result::NOTHING;
    return true;
  }
  /*! What "give" said for an order; and nothing, if what it has now is what who asks has already */
  bool Given(const Order& order, Gift& gift, Result& result) const
  {
    if (!page.empty() && Page(order, gift, result))
      return true;
    const std::string op = std::to_string(static_cast<int>(order.op));
    const bool look = order.op == Op::LOOK;
    // (the small picture: the one of now or the one before, in the size that is asked for if there is one for it)
    const std::string which = std::to_string(look ? order.number & 1 : order.number), size = which + "." + std::to_string(order.number >> 1 & 3);
    for (const std::string& key : {op + "." + (order.name.empty() ? order.text : order.name), op + "." + (look ? size : which), op + "." + which, op})
    {
      const auto one = gifts.find(key);
      if (one == gifts.end())
        continue;
      gift = {one->second.what, {one->second.files[static_cast<size_t>(std::abs(order.number)) % one->second.files.size()]}};
      if (look && order.number >> 4 == seen)
        result = Result::NOTHING;
      const std::string none = "{\"g\":" + std::to_string(seen) + "}";
      if (order.op == Op::METERS && order.number >> 8 == seen)
        gift.files.front().assign(none.begin(), none.end());
      // (where it is at its limit, or that it is not known: a file of its own, "give marks")
      if (const auto marks = gifts.find("marks"); look && order.number & 8)
      {
        const Bytes unknown(1, 0), &told = marks == gifts.end() ? unknown : marks->second.files.front();
        gift.files.front().insert(gift.files.front().begin(), told.begin(), told.end());
      }
      if (look)
        for (int i = 0; i < 4; ++i)
          gift.files.front().insert(gift.files.front().begin() + i, static_cast<uint8_t>(seen >> (8 * i)));
      return true;
    }
    return false;
  }
  void Ask(const Candidate& c) override
  {
    char number[16];
    std::snprintf(number, sizeof number, "%06u", c.number);
    Print("ask " + std::to_string(c.serial) + " " + number + " " + (c.scanned ? "code" : "address") + " " + c.name);
  }
  void CandidateGone() override { Print("gone"); }
  void NoRoom() override { Print("full"); }
  void CameIn(const Phone& phone) override { Print("came " + std::to_string(static_cast<int>(phone.level)) + " " + phone.name); }
  void Save(const std::string& phones) override
  {
    const std::lock_guard lock(mutex);
    saved = phones;
    ++saves;
  }
  int64_t Time() override { return time ? time.load() : ::time(nullptr); }
  int64_t Watching() override { return watching; }
  //! ... and how many phones there were in what was saved last
  void AtTheDoor() override
  {
    const std::lock_guard lock(mutex);
    size_t there = 0;
    for (size_t at = 0; (at = saved.find("\nphone ", at)) != std::string::npos; ++at)
      ++there;
    Print("door " + std::to_string(there));
  }
  void Look() override
  {
    looks = true;
    ++looked;
    if (frozen)
      return;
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
  app.file = std::string(argv[1]) + ".file";
  const auto start = [&](const std::string& name, int64_t after = 0)
  {
    std::string phones;
    if (!name.empty())
    {
      std::ifstream file(name);
      phones.assign(std::istreambuf_iterator<char>(file), {});
    }
    return service.Start({argv[1], getuid(), getgid(), -1, after}, phones);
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
    else if (what == "bykey")
    {
      in >> a;
      std::array<uint8_t, 16> secret{};
      for (size_t i = 0; i < secret.size() && a.size() == 32; ++i)
        secret[i] = static_cast<uint8_t>(std::stoi(a.substr(2 * i, 2), nullptr, 16));
      service.Run([secret](CChannel& c, int64_t) { c.OpenWindow(secret); });
    }
    else if (what == "nowindow")
      service.Run([](CChannel& c, int64_t) { c.CloseWindow(); });
    else if (what == "left")
      service.Run([](CChannel& c, int64_t now) { Print("left " + std::to_string(c.WindowLeft(now))); });
    else if (what == "answer")
    {
      uint64_t serial = 0;
      in >> serial >> a;
      const auto level = a == "key" ? std::optional(Level::RESCUE) : AsLevel(std::atoi(a.c_str()));
      service.Run([serial, level](CChannel& c, int64_t) { Print(c.Answer(serial, level) ? "in" : "out"); });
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
            c.Tell(a, AsLevel(least).value_or(Level::RESCUE), b);
            c.Flush(now);
          });
    }
    else if (what == "tellmore") // <section> <least> <JSON without spaces> <from which level> <JSON>
    {
      int least = 1, from = 1;
      std::string more;
      in >> a >> least >> b >> from >> std::ws;
      std::getline(in, more);
      service.Run(
          [a, least, b, from, more](CChannel& c, int64_t now)
          {
            c.Tell(a, *AsLevel(least), b, std::pair(*AsLevel(from), more));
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
    else if (what == "cover" || what == "data")
    {
      in >> a;
      std::ifstream file(a, std::ios::binary);
      const std::lock_guard lock(app.mutex);
      (what == "cover" ? app.cover : app.data).assign(std::istreambuf_iterator<char>(file), {});
    }
    else if (what == "give")
    {
      CTestApp::Gift gift;
      in >> a >> b;
      gift.what = b == "picture" ? CChannel::What::PICTURE : CChannel::What::DATA;
      std::map<std::string, CTestApp::Gift> parts;
      while (in >> b)
      {
        const size_t name = a == "216" ? b.find('=') : std::string::npos;
        std::ifstream file(name == std::string::npos ? b : b.substr(name + 1), std::ios::binary);
        (name == std::string::npos ? gift : parts["216." + b.substr(0, name)])
            .files.emplace_back(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
      }
      const std::lock_guard lock(app.mutex);
      // (nothing of what the analyser says is of the one before)
      if (a == "216")
        std::erase_if(app.gifts, [](const auto& one) { return one.first.starts_with("216.") && !one.first.starts_with("216.look") &&
                                                              !one.first.starts_with("216.was") && !one.first.starts_with("216.cells"); });
      if (gift.files.empty())
        app.gifts.erase(a);
      else
        app.gifts[a] = std::move(gift);
      for (auto& [name, part] : parts)
        app.gifts[name] = std::move(part);
    }
    else if (what == "page")
    {
      in >> a >> b;
      std::ifstream file(a, std::ios::binary);
      const std::string list((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
      const auto files = ReadPageList(list);
      Key sum{};
      const std::lock_guard lock(app.mutex);
      if (files && CRYPTO::Sha256({AsView(list)}, sum))
      {
        app.page = *files;
        app.pageList = Hex(sum);
        app.pageFolder = b;
      }
      Print("page " + std::to_string(files ? files->size() : 0));
    }
    else if (what == "seen")
    {
      const std::lock_guard lock(app.mutex);
      in >> app.seen;
      app.since = CTestApp::NowMs();
    }
    else if (what == "engine")
    {
      const std::lock_guard lock(app.mutex);
      app.seen = app.Seen();
      app.since = CTestApp::NowMs();
      in >> app.engine;
    }
    else if (what == "comes")
    {
      int op = 0;
      in >> op >> b;
      const std::lock_guard lock(app.mutex);
      app.comes.erase(op);
      for (const Result r : {Result::NOTHING, Result::QUESTION, Result::BUSY, Result::NOT_THAT})
        if (b == ResultName(r))
          app.comes[op] = r;
    }
    else if (what == "key")
    {
      ActionKey key;
      in >> key.id >> a >> b >> std::ws;
      Unhex(a, key.secret);
      std::istringstream actions(b);
      for (std::string one; std::getline(actions, one, ',');)
        key.may.push_back(one);
      std::getline(in, key.name);
      service.Run([key](CChannel& c, int64_t) { Print(c.AddKey(key) ? "made" : "not made"); });
    }
    else if (what == "nokey")
    {
      in >> a;
      service.Run([a](CChannel& c, int64_t) { c.RemoveKey(a); });
    }
    else if (what == "slow")
    {
      int op = 0, ms = 0;
      in >> op >> ms;
      const std::lock_guard lock(app.mutex);
      app.slow.erase(op);
      if (ms)
        app.slow[op] = ms;
    }
    else if (what == "looked")
      Print("looked " + std::to_string(app.looked));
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
      app.live.Stop();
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
    else if (what == "later")
    {
      int64_t after = 0;
      in >> after >> a;
      if (!start(a, after))
        return 1;
    }
    else if (what == "come")
      service.Come();
    else if (what == "wait")
    {
      int ms = 0;
      in >> ms;
      service.Run([ms](CChannel&, int64_t) { usleep(static_cast<useconds_t>(ms) * 1000); });
    }
    else if (what == "freeze")
      app.frozen = true;
    else if (what == "thaw")
    {
      app.frozen = false;
      service.Looked([](CChannel&, int64_t) {});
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
  app.late.clear();
  app.live.Stop();
  service.Stop();
  Print("bye");
  return 0;
}
