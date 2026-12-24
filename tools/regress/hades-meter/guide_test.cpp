/*
 *  Copyright (C) 2026 Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// The guide (Kodi: measure/Guide.h) with a display, a meter and a player that are not there, and a person that presses
// this and that, nothing, or all of it at once. What it must never do is looked at all the time, by the world itself:
// something over a colour that is being read, something bright while it waits for a person, a setting that changes before
// it is kept, and a picture that is not the one of before when it ends.
//   guide_test <strings.po of the build> [<how many people>]     (with them: those who press at random, and only they)

#include "GuideWords.h"
#include "displays.h"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <thread>

using namespace KODI::WINDOWING::GBM::MEASURE;

namespace
{
int g_checks = 0, g_failed = 0;

void Say(bool good, const std::string& what)
{
  ++g_checks;
  g_failed += !good;
  std::printf("%s: %s\n", good ? "ok" : "FAIL", what.c_str());
}

const char* const STEPS[] = {"welcome", "film",  "codes", "fetching",  "busy",   "cover",     "aim",    "checking",
                             "aimed",   "kind",  "signal", "mode",     "amount", "ready",     "measuring", "paused",
                             "unplugged", "result", "compare", "kept", "undone", "trouble",   "closed"};

SIM::Display Bad()
{
  SIM::Display d;
  d.gain = {1.0, 0.9, 0.78};
  d.gamma = {2.3, 2.2, 2.05};
  d.own = {{0.66, 0.33}, {0.28, 0.63}, {0.15, 0.06}, {0.305, 0.325}};
  d.maps = false;
  return d;
}

class World : public IWorld, public IMeter
{
public:
  explicit World(const SIM::Display& display = Bad(), uint32_t seed = 1, const SIM::Meter& meter = {}) : bench(display, meter, seed) {}

  CGuide* guide = nullptr;
  SIM::Bench bench;
  // what there is
  std::vector<std::string> plugged{"A meter"};
  Screen screen{"A display", "", "", false};
  bool film = false;
  std::map<std::string, std::deque<std::string>> says; // what each thing answers, one after another; then, good
  std::atomic<bool> covered{false};
  bool must = false;
  bool alike = false; // it reads every display in the same way
  bool codes = true;
  int slow = 0; // milliseconds that they take to come
  int forgets = 0;
  int gone = 0; // after how many readings of a step it is unplugged,
  Step goneIn = Step::MEASURING; // and of which one
  int then = 0; // ... of which something else happens
  std::function<void()> happens;
  std::map<std::string, std::string> files;
  std::atomic<double> away{0.0}; // seconds that nobody came
  // what was done
  std::atomic<int> reads{0};
  std::atomic<bool> alone{false};
  std::atomic<int> playing{-1};
  int plays = 0, keeps = 0, ends = 0, backs = 0;
  std::string kind, corrected;
  Result kept;
  Wanted wanted;
  bool adapts = false;
  std::string keptKind, report;
  std::set<std::string> wrong; // what it must never do
  std::set<std::string> asked;
  Patch patch;
  bool half = false;
  std::string last; // what was asked of its video last

  std::string Says(const std::string& what)
  {
    asked.insert(what);
    std::deque<std::string>& all = says[what];
    if (all.empty())
      return {};
    const std::string word = all.front();
    all.pop_front();
    return word;
  }
  bool Lit() const { return patch.signal[0] + patch.signal[1] + patch.signal[2] > 0.0; }

  // IWorld
  std::vector<std::string> Plugged() override { return plugged; }
  Screen Display() override { return screen; }
  bool Film() override { return film; }
  std::string Play(bool hdr) override
  {
    const std::string word = Says("play");
    ++plays;
    last = word.empty() ? "a video" : "a video that failed";
    film = false;
    playing = word.empty() ? hdr : -1;
    patch = {};
    return word;
  }
  void End() override
  {
    ++ends;
    last = std::string("the end, at ") + STEPS[static_cast<int>(guide->Now().step)];
    playing = -1;
    alone = half = false;
    patch = {};
    bench.taken = {};
  }
  void Alone(bool on) override
  {
    if (on && covered)
      covered = false; // (whoever answered it: it goes away)
    alone = on;
  }
  bool Covered() override { return covered; }
  bool Show(const Patch& what) override
  {
    if (playing < 0)
      wrong.insert(std::string("a colour with no video at ") + STEPS[static_cast<int>(guide->Now().step)] + " after " + last);
    if (!Says("show").empty())
      return false;
    patch = what;
    const bool over = !alone;
    const Step step = guide->Now().step;
    if (Lit() && over && step != Step::AIM && step != Step::COMPARE && step != Step::PAUSED)
      wrong.insert(std::string("something bright at ") + STEPS[static_cast<int>(step)]);
    if (Lit() && (step == Step::COMPARE ? what.with != With::ALL || !half : half))
      wrong.insert("half a picture where it is not compared");
    return bench.Show(what);
  }
  void Take(const Correction& correction) override { bench.Take(correction); }
  void Half(bool on) override { half = on; }
  void Sleep(double seconds) override
  {
    bench.Wait(seconds);
    if (guide->Now().step == Step::UNPLUGGED)
      std::this_thread::sleep_for(std::chrono::milliseconds(3));
  }
  double Clock() override { return bench.Clock() + away; }
  Undo CanUndo(bool) override { return {keeps > backs, "a day"}; }
  bool GoBack(bool) override { return Says("back").empty() && ++backs; }
  std::string Keep(const Result& result, const Wanted& with, bool adapt, const std::string& of) override
  {
    if (const std::string word = Says("keep"); !word.empty())
      return word;
    ++keeps;
    kept = result;
    wanted = with;
    adapts = adapt;
    keptKind = of;
    return {};
  }
  std::vector<std::string> Files() override
  {
    std::vector<std::string> names;
    for (const auto& [name, data] : files)
      names.push_back(name);
    return names;
  }
  bool File(const std::string& name, std::string& data) override
  {
    data = files[name];
    return !data.empty();
  }
  std::string Report(const std::string& text) override
  {
    report = text;
    return "a report.txt";
  }
  bool HasCodes() override { return codes; }
  bool ForgetCodes() override
  {
    if (!Says("forget").empty())
      return false;
    codes = false;
    ++forgets;
    return true;
  }
  std::string Fetch(const std::function<bool()>& stop) override
  {
    // (it takes its time)
    for (int i = 0; i < slow; ++i)
    {
      if (stop())
        return "stopped";
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    const std::string word = Says("fetch");
    codes = word.empty();
    return word;
  }
  std::function<void()> changed; //!< (in the thread of the guide)
  int unseen = 0; //!< times that the first screen was there and did not know what is plugged in
  void Changed() override
  {
    if (changed)
      changed();
    if (const State now = guide->Now(); now.step == Step::WELCOME && now.plugged != plugged)
      ++unseen;
  }

  // IMeter
  std::string Open() override { return codes ? Says("open") : "codes"; }
  std::string Choose(const std::string& what) override
  {
    kind = what;
    return Says("choose");
  }
  std::string Correct(const std::string& what) override
  {
    corrected = what;
    return Says("correct");
  }
  std::string Black() override
  {
    if (Lit())
      wrong.insert("its dark is read with something on the screen");
    return Says("black");
  }
  Reading Read() override
  {
    ++reads;
    const Step before = guide->Now().step;
    if (!alone)
      if (const Step step = guide->Now().step; step != Step::AIM && step != Step::PAUSED)
        wrong.insert(std::string("it reads with something over it at ") + STEPS[static_cast<int>(step)]);
    // (they take their time, and somebody looks at them)
    std::this_thread::sleep_for(std::chrono::microseconds(before == Step::AIM ? 300 : 60));
    if (gone && before == goneIn && !--gone)
      m_gone = true;
    if (then && before == Step::MEASURING && !--then)
      happens();
    if (m_gone)
      return {"gone", {}};
    if (const std::string word = Says("read"); !word.empty())
      return {word, {}};
    return bench.Read();
  }
  std::string Again() override
  {
    if (Lit())
      wrong.insert("something bright while there is no meter");
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    const std::string word = Says("again");
    m_gone = !word.empty();
    return word;
  }
  CMeterLink::Meter What() override
  {
    CMeterLink::Meter meter;
    meter.name = "A meter";
    meter.black = must ? CMeterLink::Meter::Black::MUST : CMeterLink::Meter::Black::NO;
    meter.alike = alike;
    return meter;
  }
  void Cancel() override {}
  void Close() override {}

private:
  bool m_gone = false;
};

// Somebody with a remote control
class Person
{
public:
  explicit Person(World& world, std::optional<Pressed> first = std::nullopt)
    : m_w(world), m_g(world, world), m_thread([this, &world, first] { world.guide = &m_g; m_g.Run(first); m_ended = true; })
  {
  }
  ~Person()
  {
    m_g.Quit();
    m_thread.join();
  }
  State Now() const { return m_g.Now(); }
  CGuide& Guide() { return m_g; }
  // until it is there (or at any other that is not a wait of its own); false: in twenty seconds it was not
  bool Until(Step step, double seconds = 60.0)
  {
    const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
    while (Now().step != step)
    {
      if (std::chrono::steady_clock::now() > end || (m_ended && step != Step::CLOSED))
        return false;
      std::this_thread::sleep_for(std::chrono::microseconds(300));
    }
    return true;
  }
  bool Do(Press what, int number = 0, const std::string& text = {}) { return m_g.Do({what, number, text}, Now().screen); }
  // does it, and waits for what comes
  bool Then(Press what, int number, Step step)
  {
    const unsigned int screen = Now().screen;
    if (!m_g.Do({what, number, {}}, screen))
      return false;
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    while (Now().screen == screen && std::chrono::steady_clock::now() < end)
      std::this_thread::sleep_for(std::chrono::microseconds(300));
    return Until(step);
  }
  // all the way to a step, as somebody would who presses the first that is offered
  bool To(Step step, bool hdr = false, Amount amount = Amount::LOOK)
  {
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(120);
    unsigned int last = 0;
    for (;;)
    {
      const State now = Now();
      if (now.step == step)
        return true;
      if (now.step == Step::CLOSED && last)
        return false;
      if (std::chrono::steady_clock::now() > end)
        return false;
      const bool ready = now.step != Step::AIM || now.steady;
      if (now.screen != last && ready)
      {
        switch (now.step)
        {
          case Step::WELCOME:
          case Step::FILM:
          case Step::CODES:
          case Step::COVER:
          case Step::AIM:
          case Step::AIMED:
          case Step::MODE:
          case Step::READY:
          case Step::KEPT:
            if (now.step == Step::WELCOME && now.plugged.empty())
              break;
            last = now.screen;
            Do(Press::NEXT);
            break;
          case Step::KIND:
            last = now.screen;
            Do(Press::PICK, 6);
            break;
          case Step::SIGNAL:
            last = now.screen;
            Do(Press::PICK, hdr);
            break;
          case Step::AMOUNT:
            last = now.screen;
            Do(Press::PICK, static_cast<int>(amount));
            break;
          case Step::RESULT:
            last = now.screen;
            // (whoever looked away for so long that it was over: once more)
            Do(step == Step::MEASURING || step == Step::PAUSED || step == Step::UNPLUGGED ? Press::BACK : Press::KEEP);
            break;
          case Step::TROUBLE:
            return false;
          default:
            break;
        }
      }
      std::this_thread::sleep_for(std::chrono::microseconds(300));
    }
  }
  bool Ended() const { return m_ended; }

private:
  World& m_w;
  CGuide m_g;
  std::atomic<bool> m_ended{false};
  std::thread m_thread;
};

std::string All(const std::set<std::string>& all)
{
  std::string out;
  for (const std::string& one : all)
    out += (out.empty() ? "" : "; ") + one;
  return out;
}

// what has to be true of every one of them once it ended
void Over(World& w, const std::string& what, int keeps = 0)
{
  Say(w.wrong.empty() && w.playing < 0 && w.ends && !w.alone && !w.half && w.keeps == keeps && w.bench.taken.greys.at.empty(),
      what + ": the picture is the one that there was" + (keeps ? ", but for what was kept" : ", and nothing was kept") +
          (w.wrong.empty() ? "" : " (" + All(w.wrong) + ")"));
}

// (by what it shows, and not by what the meter said)
double Far(const World& w, const Correction& with, double white)
{
  return SIM::Judge(w.bench, {}, white, w.bench.Truth({}), with, 9, 300, false).all.mean;
}

void TheWay()
{
  {
    World w;
    w.film = true;
    Person p(w);
    std::vector<Step> seen;
    p.Until(Step::WELCOME);
    Say(p.Now().plugged.size() == 1 && !p.Now().undo[0].there, "it says which meter there is, and that there is nothing to undo");
    Say(w.unseen == 0, "... from the first moment");
    Say(p.Then(Press::NEXT, 0, Step::FILM), "a film that is playing: it asks before it stops it");
    Say(w.film && w.plays == 0, "... and it still plays while it asks");
    Say(p.To(Step::AIM) && w.playing == 0, "then, the square on its own video");
    Say(p.To(Step::AIMED), "the meter reads it well");
    Say(p.Now().facts.noise.floor > 0.0, "... and it says by how much its readings dance");
    Say(p.To(Step::AMOUNT) && w.kind == "oled", "what kind of display it is goes to the meter");
    const State amount = p.Now();
    Say(amount.minutes[0] > 0.5 && amount.minutes[0] < amount.minutes[1] && amount.minutes[1] < amount.minutes[2] && amount.minutes[2] < 30.0,
        "each choice says how long it takes: " + std::to_string(amount.minutes[0]) + ", " + std::to_string(amount.minutes[1]) + ", " +
            std::to_string(amount.minutes[2]) + " minutes");
    const double start = w.bench.Clock();
    std::vector<double> said; // (minutes that all of it takes, as it says while it measures)
    w.changed = [&]
    {
      if (const State now = p.Now(); now.step == Step::MEASURING && now.left >= 0.0)
        said.push_back((w.bench.Clock() - start + now.left) / 60.0);
    };
    Say(p.To(Step::RESULT, false, Amount::ALL), "all of it is measured");
    w.changed = {};
    const State result = p.Now();
    const double took = (w.bench.Clock() - start) / 60.0;
    Say(took < amount.minutes[2] * 1.25 && took > amount.minutes[2] * 0.6, "... in about the time that it said: " + std::to_string(took));
    const double least = said.empty() ? 0.0 : std::ranges::min(said), most = said.empty() ? 99.0 : std::ranges::max(said);
    Say(least > amount.minutes[2] * 0.8 && most < amount.minutes[2] * 1.2,
        "... and what is left, while it measures, is of that same time: " + std::to_string(least) + " to " + std::to_string(most));
    Say(result.result.Better() && result.result.lines.empty() && w.keeps == 0, "it is better, and nothing is kept before it is asked");
    Say(p.Then(Press::COMPARE, 0, Step::COMPARE) && w.half, "it is seen, half with it and half without");
    p.Do(Press::NEXT);
    for (int i = 0; i < 2000 && p.Now().shown != 1; ++i)
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    Say(p.Now().shown == 1, "... of another colour");
    Say(p.Then(Press::BACK, 0, Step::RESULT) && !w.half && !w.Lit(), "... and back, with the screen black");
    p.Do(Press::REPORT);
    for (int i = 0; i < 2000 && p.Now().report.empty(); ++i)
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    Say(p.Now().report == "a report.txt" && w.report.find("Kind of display chosen: oled") != std::string::npos, "the report is written, with the kind of display");
    const auto again = SheetOf(p.Now(), [](unsigned int) { return std::string(); }).choices;
    Say(std::ranges::none_of(again, [](const Choice& one) { return one.does.what == Press::REPORT; }), "... once: it is not offered again");
    Say(p.Then(Press::KEEP, 0, Step::KEPT) && w.keeps == 1 && w.keptKind == "oled", "it is kept");
    const double was = Far(w, {}, w.bench.Truth({1, 1, 1})[1]), is = Far(w, w.kept.correction, w.kept.white);
    Say(is < 0.35 * was, "and by the display itself, how far it is from what it should be went from " + std::to_string(was) + " to " + std::to_string(is));
    Say(p.Now().undoAfter && p.Then(Press::UNDO, 0, Step::UNDONE) && w.backs == 1, "one press takes it back");
    p.Do(Press::CLOSE);
    Say(p.Until(Step::CLOSED), "it is closed");
    Over(w, "all the way", 1);
  }
  {
    SIM::Display good;
    good.gamma = {2.4, 2.4, 2.4};
    good.black = 0.0;
    World w(good);
    Person p(w);
    Say(p.To(Step::RESULT, false, Amount::GREYS) && !p.Now().result.Better(), "a display that is right: it says that it has nothing to put right");
    const unsigned int screen = p.Now().screen;
    p.Do(Press::COMPARE);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    Say(p.Now().screen == screen, "... and there is nothing to compare");
    p.Do(Press::BACK);
    Say(p.Until(Step::AMOUNT), "... and it goes back to what to measure");
    p.Do(Press::CLOSE);
    p.Until(Step::CLOSED);
    Over(w, "a display that is right");
  }
  {
    SIM::Display high = Bad();
    high.pq = true;
    high.signal = BT2020;
    high.maps = true;
    high.peak = 650.0;
    World w(high);
    w.screen.sdr = "as-hdr";
    Person p(w);
    Say(p.To(Step::SIGNAL) && w.playing == 1, "SDR goes out in HDR: the square is on the video of HDR");
    const unsigned int screen = p.Now().screen;
    p.Do(Press::PICK, 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    Say(p.Now().screen == screen, "... and SDR cannot be chosen");
    Say(p.To(Step::RESULT, true, Amount::LOOK) && !p.Now().adapt, "HDR is only measured");
    p.Do(Press::ADAPT);
    for (int i = 0; i < 2000 && !p.Now().adapt; ++i)
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    Say(p.Now().adapt && p.Then(Press::KEEP, 0, Step::KEPT) && w.adapts && w.wanted.transfer == Transfer::PQ, "that Hades adapts it is up to whoever measures");
    Say(p.Then(Press::NEXT, 0, Step::SIGNAL), "and the other kind of picture is next");
    p.Do(Press::CLOSE);
    p.Until(Step::CLOSED);
    Over(w, "HDR", 1);
  }
}

// Whether it comes to be so, in some seconds
template<typename Is>
bool Soon(const Person& p, Is&& is)
{
  for (int i = 0; i < 5000 && !is(p.Now()); ++i)
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  return is(p.Now());
}

// What the page adds: it begins on a phone, and what only a phone can give is taken where the guide waits
void FromAPage()
{
  {
    World w;
    w.film = true;
    Person p(w, Pressed{Press::NEXT, 0, {}});
    Say(p.Until(Step::FILM, 10.0) && w.film && !w.plays, "begun on a phone, it goes on from its first screen, and still asks about the film");
    p.Do(Press::BACK);
    Say(p.Until(Step::WELCOME, 10.0) && !p.Until(Step::FILM, 0.3), "... once: back there, it waits as any other");
    p.Do(Press::CLOSE);
    p.Until(Step::CLOSED);
    Over(w, "begun on a phone");
  }
  {
    World w;
    w.codes = false;
    w.says["fetch"] = {"net"};
    Person p(w);
    p.To(Step::CODES);
    p.Then(Press::NEXT, 0, Step::TROUBLE);
    p.Guide().Poke();
    Say(!p.Until(Step::BUSY, 0.6) && p.Now().step == Step::TROUBLE, "the codes that could not be brought: another meter changes nothing");
    w.codes = true;
    p.Guide().Poke();
    Say(p.Until(Step::AIM, 10.0), "... and given from the page, it goes on by itself");
    Say(p.To(Step::KIND) && p.Now().files.empty(), "there is no correction of this meter yet");
    w.files = {{"mine.ccss", "what is in it"}};
    p.Guide().Poke();
    Say(Soon(p, [](const State& s) { return s.files.size() == 1; }) && p.Now().step == Step::KIND, "... one that comes from the page is there at once");
    const Words none = [](unsigned int) { return std::string("a word"); };
    const Sheet sheet = SheetOf(p.Now(), none);
    const auto file = PressedOn(sheet, "file.0", "mine.ccss");
    Say(file && file->what == Press::FILE && !PressedOn(sheet, "file.0", "../mine.ccss") && !PressedOn(sheet, "file.0", "") &&
            !PressedOn(sheet, "pick.99", "") && !PressedOn(sheet, "keep.0", "") && !PressedOn(sheet, "", "") && PressedOn(sheet, "pick.3", ""),
        "only what is on that screen can be chosen, and by its name");
    State s;
    s.step = Step::SIGNAL;
    s.display.hdr = "none";
    Say(PressedOn(SheetOf(s, none), "pick.0", "") && !PressedOn(SheetOf(s, none), "pick.1", ""), "... and not what is there to say why it cannot be");
    s.step = Step::MEASURING;
    s.stage = Stage::GREYS;
    s.done = 20, s.of = 80;
    Say(SheetOf(s, none).part == 25 && PressedOn(SheetOf(s, none), "back.0", ""), "while it measures, a phone sees how much is done, and has the pause");
    p.Do(Press::CLOSE);
    p.Until(Step::CLOSED);
    Over(w, "with files from a page");
  }
}

void Codes()
{
  World w;
  w.codes = false;
  w.says["fetch"] = {"net", "bad"};
  Person p(w);
  Say(p.To(Step::CODES) && !w.asked.contains("fetch"), "a meter that asks for its codes: nothing is brought before it is asked for");
  Say(p.Then(Press::BACK, 0, Step::WELCOME) && !w.asked.contains("fetch"), "... nor when the answer is no");
  p.To(Step::CODES);
  Say(p.Then(Press::NEXT, 0, Step::TROUBLE) && p.Now().trouble == "codes-net", "no network: it says so");
  Say(p.Then(Press::AGAIN, 0, Step::CODES) && p.Then(Press::NEXT, 0, Step::TROUBLE) && p.Now().trouble == "codes-bad", "... and that it was not what it should be");
  w.slow = 20000;
  p.Then(Press::AGAIN, 0, Step::CODES);
  Say(p.Then(Press::NEXT, 0, Step::FETCHING) && p.Then(Press::BACK, 0, Step::CODES) && !w.codes, "on their way, they can be left: it asks again");
  w.slow = 0;
  Say(p.Then(Press::NEXT, 0, Step::AIM), "and with them it goes on by itself");
  Say(p.Then(Press::BACK, 0, Step::WELCOME) && Soon(p, [](const State& s) { return s.codes; }), "it says that they are kept");
  p.Do(Press::FORGET);
  Say(Soon(p, [](const State& s) { return !s.codes; }) && w.forgets == 1 && p.Now().step == Step::WELCOME, "... and they go when they are told to");
  p.Do(Press::FORGET);
  Say(p.Then(Press::NEXT, 0, Step::CODES) && w.forgets == 1, "... once, and the next time it asks");
  p.Do(Press::CLOSE);
  p.Until(Step::CLOSED);
  Over(w, "the codes");

  World other;
  other.codes = false;
  Person q(other);
  q.To(Step::CODES);
  q.Guide().Poke();
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  Say(q.Now().step == Step::CODES, "something else is plugged in: it still asks");
  other.codes = true;
  q.Guide().Poke();
  Say(q.Until(Step::AIM), "they are given from the page: it goes on");
}

void Stops()
{
  struct One
  {
    const char *what, *word;
    Step before, again, back;
  };
  static const One ALL[] = {{"open", "locked", Step::WELCOME, Step::AIM, Step::WELCOME},
                            {"open", "absent", Step::WELCOME, Step::AIM, Step::WELCOME},
                            {"black", "light", Step::COVER, Step::COVER, Step::WELCOME},
                            {"black", "gone", Step::COVER, Step::COVER, Step::WELCOME},
                            {"play", "clip", Step::WELCOME, Step::AIM, Step::WELCOME},
                            {"choose", "unsupported", Step::KIND, Step::KIND, Step::KIND},
                            {"keep", "write", Step::RESULT, Step::RESULT, Step::RESULT}};
  for (const One& one : ALL)
    for (const bool again : {true, false})
    {
      World w;
      w.must = std::string(one.what) == "black";
      w.says[one.what] = {one.word};
      Person p(w);
      const bool there = p.To(one.before);
      if (one.before == Step::WELCOME || one.before == Step::COVER)
        p.Do(Press::NEXT);
      else if (one.before == Step::KIND)
        p.Do(Press::PICK, 0);
      else
        p.Do(Press::KEEP);
      const bool said = p.Until(Step::TROUBLE) && p.Now().trouble == one.word;
      const Step next = again ? one.again : one.back;
      const bool goes = p.Then(again ? Press::AGAIN : Press::BACK, 0, next);
      p.Do(Press::CLOSE);
      p.Until(Step::CLOSED);
      Say(there && said && goes && w.wrong.empty() && !w.keeps && w.playing < 0,
          std::string(one.what) + " says \"" + one.word + "\": it is told, and " + (again ? "again" : "back") + " goes to " + STEPS[static_cast<int>(next)]);
    }
  for (const bool measure : {false, true})
  {
    World w;
    Person p(w);
    p.To(Step::SIGNAL);
    if (measure)
      p.To(Step::READY);
    w.says["play"] = {"clip"};
    if (measure)
    {
      // (its video ends while nobody is there, and does not start when they come back)
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      w.away = w.away + CGuide::IDLE + 10.0;
      for (int i = 0; i < 3000 && w.playing >= 0; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    p.Do(measure ? Press::NEXT : Press::PICK, 1);
    const bool said = p.Until(Step::TROUBLE);
    p.Do(Press::AGAIN);
    Say(said && p.Until(measure ? Step::RESULT : Step::MODE) && w.playing == (measure ? 0 : 1) && w.wrong.empty(),
        std::string("a video that does not start, on the way to ") + (measure ? "the measurement" : "HDR") + ": the next time it does, and it goes on with it " + All(w.wrong));
  }
  // (what the measurement itself says)
  for (const auto& [what, set] : std::map<std::string, std::function<void(SIM::Bench&)>>{
           {"same", [](SIM::Bench& b) { b.stuck = true; }}, {"screen", [](SIM::Bench& b) { b.failShow = b.shows + 6; }}})
  {
    World w;
    Person p(w);
    p.To(Step::AIM);
    set(w.bench);
    for (int i = 0; i < 20000 && !p.Now().steady; ++i)
      std::this_thread::sleep_for(std::chrono::microseconds(300));
    Say(p.Then(Press::NEXT, 0, Step::TROUBLE) && p.Now().trouble == what && !w.Lit(), "a check that ends in \"" + what + "\" says it, and the screen is black");
    w.bench.stuck = false;
    w.bench.failShow = 0;
    Say(p.Then(Press::AGAIN, 0, Step::AIM) && p.To(Step::AIMED), "... and it can be done again");
    p.Do(Press::CLOSE);
    p.Until(Step::CLOSED);
    Over(w, what);
  }
}

void Unplugged()
{
  for (const auto& [name, at, step] : std::vector<std::tuple<std::string, int, Step>>{{"while it is put in its place", 3, Step::AIM},
                                                                                  {"in the check", 5, Step::CHECKING},
                                                                                  {"while it measures", 45, Step::MEASURING}})
  {
    World w;
    w.gone = at;
    w.goneIn = step;
    // (each for some tens of milliseconds, so that a busy PC sees them all go by)
    for (const char* word : {"absent", "wrong", "another"})
      w.says["again"].insert(w.says["again"].end(), 60, word);
    Person p(w);
    const bool there = p.To(Step::UNPLUGGED);
    std::set<std::string> said;
    while (p.Now().step == Step::UNPLUGGED)
    {
      said.insert(p.Now().trouble);
      std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
    Say(there && p.Until(Step::AIM) && !w.alone, "unplugged " + name + ": it waits for it, and asks for it in its place");
    if (step == Step::AIM)
      Say(p.To(Step::AIMED), "... and goes on");
    else
    {
      p.Do(Press::NEXT);
      Say(p.Until(step == Step::CHECKING ? Step::AIMED : Step::RESULT), "... and goes on where it was");
    }
    p.Do(Press::CLOSE);
    p.Until(Step::CLOSED);
    Over(w, "unplugged " + name);
  }
  {
    World w;
    w.gone = 30;
    w.says["again"] = std::deque<std::string>(5000, "absent");
    Person p(w);
    p.To(Step::UNPLUGGED);
    Say(p.Until(Step::AMOUNT) && !w.keeps, "it never comes back: ten minutes later it stops waiting");
    p.Do(Press::CLOSE);
    p.Until(Step::CLOSED);
    Over(w, "it never comes back");
  }
  {
    World w;
    w.must = true;
    w.gone = 30;
    w.says["again"] = std::deque<std::string>(100, "absent");
    Person p(w);
    Say(p.To(Step::UNPLUGGED) && p.Until(Step::COVER), "one that reads its dark first is covered again");
    p.Do(Press::NEXT);
    Say(p.Until(Step::AIM) && p.Do(Press::NEXT) && p.Until(Step::RESULT), "... and put in its place, and it goes on");
  }
}

void Pauses()
{
  {
    World w;
    Person p(w);
    bool heard = false, old = true;
    std::atomic<bool> done{false};
    // (in the middle of a reading)
    w.then = 60;
    w.happens = [&]
    {
      const unsigned int before = p.Now().screen;
      heard = p.Guide().Do({Press::BACK, 0, {}}, before) && p.Now().step == Step::PAUSED && !w.alone;
      old = p.Guide().Do({Press::BACK, 0, {}}, before);
      done = true;
    };
    Say(p.To(Step::PAUSED, false, Amount::GREYS), "any key while it measures: a pause");
    while (!done)
      std::this_thread::sleep_for(std::chrono::microseconds(100));
    Say(heard, "... at once, whatever is being read");
    Say(!old, "... and the same key again, for what is no longer there, does nothing");
    for (int i = 0; i < 20000 && w.Lit(); ++i)
      std::this_thread::sleep_for(std::chrono::microseconds(100));
    const int reads = w.reads;
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    Say(!w.Lit() && w.reads == reads, "... with the screen black, and nothing is read");
    Say(p.Do(Press::NEXT) && p.Until(Step::RESULT) && p.Now().result.Better(), "it goes on, and it is as good");
    p.Then(Press::BACK, 0, Step::AMOUNT);
    w.then = 25;
    w.happens = [&w] { w.covered = true; };
    p.Then(Press::PICK, 0, Step::READY);
    p.Do(Press::NEXT);
    Say(p.Until(Step::PAUSED), "a window of somebody else's over it: a pause");
    Say(p.Then(Press::BACK, 0, Step::AMOUNT) && !w.keeps, "back in the pause: it stops, and nothing is kept");
    p.Do(Press::CLOSE);
    p.Until(Step::CLOSED);
    Over(w, "pauses");
  }
  {
    World w;
    Person p(w);
    w.then = 60;
    w.happens = [&p] { p.Do(Press::NEXT); };
    p.To(Step::PAUSED, false, Amount::GREYS);
    p.Guide().Poke();
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    Say(p.Now().step == Step::PAUSED, "something is plugged in during a pause: it is still a pause");
    const auto away = [&w] { w.away = w.away + CGuide::IDLE + 10.0; };
    away();
    Say(p.Until(Step::AMOUNT), "nobody comes back to it: it stops");
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    away();
    for (int i = 0; i < 3000 && w.playing >= 0; ++i)
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    Say(w.playing < 0 && p.Now().step == Step::AMOUNT, "... and later its video ends too, with the window where it was");
    Say(p.To(Step::RESULT, false, Amount::GREYS) && w.playing == 0, "whoever comes back goes on from there");
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    away();
    for (int i = 0; i < 3000 && w.playing >= 0; ++i)
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    Say(w.playing < 0 && p.Now().step == Step::RESULT && p.Now().result.Better(), "a result waits for whoever went away, without the video");
    Say(p.Then(Press::COMPARE, 0, Step::COMPARE) && w.playing == 0, "... which comes back to compare it");
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    w.away = w.away + 70.0;
    Say(p.Until(Step::RESULT) && !w.Lit(), "a colour that is compared does not stay there for ever");
    p.Do(Press::CLOSE);
    p.Until(Step::CLOSED);
    Over(w, "nobody comes");
  }
  {
    World w;
    Person p(w);
    p.To(Step::AIM);
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    w.away = w.away + CGuide::IDLE + 10.0;
    Say(p.Until(Step::WELCOME) && w.playing < 0, "nobody puts the meter in its place: it stops reading, and the picture is that of before");
  }
}

void Closed()
{
  // closed at each of its steps, by whoever is there or by the player that ends
  static const Step ALL[] = {Step::WELCOME, Step::AIM,   Step::CHECKING, Step::AIMED,     Step::KIND,   Step::SIGNAL,
                             Step::MODE,    Step::AMOUNT, Step::READY,    Step::MEASURING, Step::RESULT, Step::KEPT};
  for (const Step step : ALL)
    for (const bool quits : {false, true})
    {
      World w;
      bool there, closed;
      {
        Person p(w);
        there = p.To(step);
        if (quits)
          p.Guide().Quit();
        else
          p.Do(Press::CLOSE);
        closed = p.Until(Step::CLOSED, 10.0);
      }
      Say(there && closed, std::string("closed at \"") + STEPS[static_cast<int>(step)] + "\"" + (quits ? ", by the player" : ""));
      Over(w, std::string("closed at \"") + STEPS[static_cast<int>(step)] + "\"", step == Step::KEPT);
    }
}

void Files()
{
  World w;
  w.files = {{"mine.ccss", "what is in it"}, {"empty.ccss", ""}};
  Person p(w);
  p.To(Step::KIND);
  p.Do(Press::FILE, 0, "../another");
  p.Do(Press::PICK, 12);
  p.Do(Press::PICK, -5);
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  Say(p.Now().step == Step::KIND && w.corrected.empty(), "a file that is not in the list, and a kind that there is not, are not taken");
  p.Do(Press::FILE, 0, "empty.ccss");
  Say(p.Until(Step::TROUBLE) && p.Now().trouble == "file" && p.Then(Press::AGAIN, 0, Step::KIND), "one that cannot be read: it says so");
  p.Do(Press::FILE, 0, "mine.ccss");
  Say(p.Until(Step::SIGNAL) && w.corrected == "what is in it" && p.Now().kind == "file" && p.Now().file == "mine.ccss", "one of the list goes to the meter");
  {
    World other;
    other.files = {{"Room of John.ccss", "what is in it"}};
    Person john(other);
    john.To(Step::KIND);
    john.Do(Press::FILE, 0, "Room of John.ccss");
    john.Until(Step::SIGNAL);
    john.To(Step::RESULT);
    john.Do(Press::REPORT);
    Soon(john, [](const State& now) { return !now.report.empty(); });
    Say(other.report.find("Kind of display chosen: a file") != std::string::npos && other.report.find("John") == std::string::npos,
        "a report does not say how somebody named their file");
  }
  Say(p.Then(Press::BACK, 0, Step::KIND), "back to the kinds");
  Say(p.Then(Press::BACK, 0, Step::AIMED) && p.Then(Press::NEXT, 0, Step::KIND), "... and to what the meter read, which is not read again");
  p.Do(Press::PICK, 11);
  Say(p.Until(Step::SIGNAL) && w.kind == "any", "\"I do not know\" is a kind too");
  p.To(Step::AMOUNT);
  p.Do(Press::ADVANCED);
  Soon(p, [](const State& s) { return s.advanced; });
  p.Do(Press::GAMMA, 1);
  Soon(p, [](const State& s) { return s.gamma == 1; });
  p.Do(Press::BACK);
  Say(Soon(p, [](const State& s) { return !s.advanced; }) && p.Now().step == Step::AMOUNT && p.Now().gamma == 1 && p.Then(Press::BACK, 0, Step::MODE),
      "back from what is advanced: the list as it was, with what was chosen, and then the step before");
}

// A meter that is not told of what display it reads (a Spyder3): the greys and their light, to the white of the display
SIM::Meter Blind()
{
  SIM::Meter meter;
  meter.wrong = {{{1.22, -0.06, -0.05}, {0.0, 0.98, 0.0}, {0.0, 0.0, 0.93}}};
  meter.hertz = 30.0;
  return meter;
}

void Alike()
{
  const auto numbers = [](unsigned int id) { return std::to_string(id); };
  const auto offers = [&numbers](const State& s, Press what, int number)
  { return PressedOn(SheetOf(s, numbers), NameOf({what, number, {}}), "").has_value(); };
  World w(Bad(), 3, Blind());
  w.alike = true;
  w.plugged = {"Spyder3"};
  w.files = {{"mine.ccmx", "what is in it"}};
  Person p(w);
  p.Until(Step::WELCOME);
  Say(SheetOf(p.Now(), numbers).text.find("67284") != std::string::npos, "a Spyder3: what it is for is said from the first moment");
  for (const auto& [name, slow] : {std::pair{"Spyder3", true}, {"Spyder4", true}, {"Spyder5", true}, {"SpyderX", false}, {"i1Display Pro", false}})
  {
    State aimed;
    aimed.step = Step::AIM, aimed.meter = name, aimed.light = 30.0;
    const std::string waits = SheetOf(aimed, numbers).note;
    aimed.steady = true;
    const std::string goes = SheetOf(aimed, numbers).note;
    Say(waits.ends_with("\n67059") && goes.ends_with(slow ? "\n67289" : "\n67058"),
        std::string("a ") + name + (slow ? ": that its check takes minutes, and begins with a black screen, is said before" : ": its check is short"));
  }
  p.To(Step::KIND);
  const Sheet kinds = SheetOf(p.Now(), numbers);
  Say(kinds.title == "67281" && kinds.text == "67282" && kinds.note == "67283" && kinds.choices.size() == 3 && offers(p.Now(), Press::PICK, 11) && !offers(p.Now(), Press::PICK, 6),
      "it is not asked which display there is: what is going to be corrected is said, and what would take the rest");
  p.Do(Press::PICK, 6);
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  Say(p.Now().step == Step::KIND && w.kind.empty(), "... and nor is one taken");
  w.says["correct"] = {"file"};
  p.Do(Press::FILE, 0, "mine.ccmx");
  Say(p.Until(Step::TROUBLE) && SheetOf(p.Now(), numbers).text == "67288" && p.Then(Press::AGAIN, 0, Step::KIND), "a file that is not for it: it can go on without one");
  p.Do(Press::PICK, 11);
  Say(p.Until(Step::SIGNAL) && w.kind == "any" && p.To(Step::AMOUNT) && p.Now().amount == Amount::GREYS && p.Now().Own(), "the greys are what is chosen for it");
  Say(offers(p.Now(), Press::PICK, 0) && offers(p.Now(), Press::PICK, 1) && !offers(p.Now(), Press::PICK, 2), "its colours are not offered");
  const unsigned int screen = p.Now().screen;
  p.Do(Press::PICK, 2);
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  Say(p.Now().screen == screen, "... nor taken from who asks for them all the same");
  p.Do(Press::ADVANCED);
  Soon(p, [](const State& s) { return s.advanced; });
  Say(!offers(p.Now(), Press::COLOURS, 240) && offers(p.Now(), Press::WINDOW, 18) && offers(p.Now(), Press::GAMMA, 1), "... and nor is how many of them");
  p.Do(Press::BACK);
  Soon(p, [](const State& s) { return !s.advanced; });
  const std::array<double, 3> minutes = p.Now().minutes;
  double start = w.bench.Clock();
  Say(p.To(Step::RESULT, false, Amount::GREYS), "the greys are measured");
  double took = (w.bench.Clock() - start) / 60.0;
  Say(took < minutes[1] * 1.35 && took > minutes[1] * 0.6, "... in about the time that it said: " + std::to_string(took) + " of " + std::to_string(minutes[1]) + " minutes");
  const State better = p.Now();
  Sheet sheet = SheetOf(better, numbers);
  Say(better.result.Better() && !better.result.cube && sheet.title == "67159" && sheet.text == "67287" && sheet.numbers.front().name == "67164" &&
          std::ranges::none_of(sheet.numbers, [](const Reached& one) { return one.name == "67163"; }),
      "it says how far its greys were and are, against the display's own white, and nothing of the colours");
  p.Do(Press::REPORT);
  Soon(p, [](const State& s) { return !s.report.empty(); });
  Say(w.report.find("to its own white") != std::string::npos && w.report.find("Kind of display chosen: any") != std::string::npos, "... and so does the report");
  Say(p.Then(Press::KEEP, 0, Step::KEPT) && w.keeps == 1 && w.wanted.ownWhite && !w.wanted.colours && w.keptKind == "any", "it is kept as what it is");
  const auto greys = [&w](const Correction& with)
  { return SIM::Judge(w.bench, {}, w.bench.Truth(with({1, 1, 1}))[1], w.bench.Truth({}), with, 9, 300, false).greys; };
  Say(greys(w.kept.correction) < 0.75 * greys({}), "by the display itself, its greys went from " + std::to_string(greys({})) + " to " + std::to_string(greys(w.kept.correction)));
  State none = better;
  none.result.greys = false;
  none.result.before.mean = none.result.greysBefore.mean = 0.5;
  Say(SheetOf(none, numbers).title == "67162" && SheetOf(none, numbers).text == "67161", "that a display was right is not said by a meter that sees nothing but its greys");

  Say(p.Then(Press::NEXT, 0, Step::SIGNAL) && p.To(Step::AMOUNT), "once more, only measured");
  start = w.bench.Clock();
  p.To(Step::RESULT, false, Amount::LOOK);
  took = (w.bench.Clock() - start) / 60.0;
  sheet = SheetOf(p.Now(), numbers);
  Say(!p.Now().result.Better() && sheet.numbers.front().name == "67164" && sheet.numbers.front().after.empty() && sheet.text == "67287" && took < minutes[0] * 1.35 && took > minutes[0] * 0.6,
      "... it says how far its greys are, in " + std::to_string(took) + " of " + std::to_string(minutes[0]) + " minutes");
  // with a matrix for that display, it is a meter like any other
  p.Then(Press::BACK, 0, Step::AMOUNT);
  p.Then(Press::BACK, 0, Step::MODE);
  p.Then(Press::BACK, 0, Step::SIGNAL);
  p.Then(Press::BACK, 0, Step::KIND);
  p.Do(Press::FILE, 0, "mine.ccmx");
  Say(p.Until(Step::SIGNAL) && w.corrected == "what is in it" && !p.Now().Own() && p.To(Step::AMOUNT) && p.Now().amount == Amount::ALL && offers(p.Now(), Press::PICK, 2),
      "with a correction for it, all of the display is measured");
  p.To(Step::RESULT, false, Amount::ALL);
  sheet = SheetOf(p.Now(), numbers);
  Say(p.Now().result.cube && sheet.numbers.front().name == "67163" && sheet.text.empty(), "... and its colours are corrected too");
  Say(p.Then(Press::KEEP, 0, Step::KEPT) && !w.wanted.ownWhite && w.keptKind == "mine.ccmx", "... and kept");
  p.Do(Press::CLOSE);
  p.Until(Step::CLOSED);
  Over(w, "a Spyder3", 2);
}

void AtRandom(int many)
{
  int bad = 0;
  std::set<std::string> wrong;
  std::map<std::string, int> seen;
  for (int seed = 0; seed < many; ++seed)
  {
    std::mt19937 random(static_cast<uint32_t>(seed));
    const auto dice = [&random](int of) { return static_cast<int>(random() % static_cast<unsigned int>(of)); };
    World w(Bad(), static_cast<uint32_t>(seed));
    w.alike = seed % 4 == 1;
    w.must = dice(3) == 0;
    w.codes = dice(3) != 0;
    w.film = dice(2) == 0;
    for (const char* what : {"open", "black", "play", "choose", "keep", "fetch", "back", "again"})
      for (int i = dice(3); i > 0; --i)
        w.says[what].push_back(dice(2) ? "locked" : "");
    for (int i = 0; i < 40; ++i)
      w.says["read"].push_back(dice(25) ? "" : dice(2) ? "misread" : "gone");
    w.gone = dice(3) ? 1 + dice(60) : 0;
    w.goneIn = dice(3) ? Step::MEASURING : dice(2) ? Step::AIM : Step::CHECKING;
    bool ended = false;
    {
      Person p(w);
      for (int i = 0; i < 160; ++i)
      {
        const State now = p.Now();
        ++seen[STEPS[static_cast<int>(now.step)]];
        // (most of the time, what goes on)
        Press what = dice(4) ? (now.step == Step::KIND || now.step == Step::SIGNAL || now.step == Step::AMOUNT ? Press::PICK
                                : now.step == Step::RESULT                                                   ? (dice(2) ? Press::KEEP : Press::COMPARE)
                                                                                                             : Press::NEXT)
                             : static_cast<Press>(dice(15));
        if (what == Press::CLOSE)
          what = Press::BACK;
        p.Guide().Do({what, dice(4) - 1 + (now.step == Step::AMOUNT ? 0 : dice(3)), "x"}, dice(8) ? now.screen : now.screen - 1);
        if (!dice(10))
          p.Guide().Poke();
        if (!dice(25))
          w.covered = true;
        if (!dice(30))
          w.away = w.away + 700.0;
        std::this_thread::sleep_for(std::chrono::microseconds(100 + dice(4000)));
      }
      p.Guide().Quit();
      ended = p.Until(Step::CLOSED, 20.0);
    }
    if (!ended || !w.wrong.empty() || w.playing >= 0 || w.alone || w.half || !w.bench.taken.greys.at.empty())
    {
      ++bad;
      wrong.insert(w.wrong.begin(), w.wrong.end());
      if (!ended)
        wrong.insert("it does not end");
    }
  }
  std::string where;
  for (const auto& [step, times] : seen)
    where += ' ' + step + '=' + std::to_string(times);
  Say(!bad, std::to_string(many) + " people that press anything, with a meter that fails: " + std::to_string(bad) + " went wrong " + All(wrong));
  Say(seen.size() >= 18, "... and they were at" + where);
}

std::map<unsigned int, std::string> g_words; // the English ones
char g_mark = '.'; // ... and what they have before the decimals of a number

// \param says "msgid \"" of the English ones; "msgstr \"" of another language, over them
bool ReadWords(const char* path, std::string_view says = "msgid \"")
{
  std::ifstream file(path);
  std::string line;
  unsigned int id = 0;
  while (std::getline(file, line))
  {
    if (line.starts_with("msgctxt \"#"))
      id = static_cast<unsigned int>(std::stoul(line.substr(10)));
    else if (id && line.starts_with(says) && line.size() > says.size() + 1)
    {
      g_words[id] = line.substr(says.size(), line.size() - says.size() - 1);
      id = 0;
    }
  }
  return g_words.size() > 5000;
}

// Somebody who only presses what is offered, at random: each thing that is offered does something, and what is said of
// it is there
void Offered(int many)
{
  std::set<unsigned int> missing, used;
  std::set<std::string> wrong;
  std::map<std::string, std::set<std::string>> offered;
  std::map<std::string, int> times;
  const auto rows = [&offered]
  {
    size_t all = 0;
    for (const auto& [step, labels] : offered)
      all += labels.size();
    return all;
  };
  constexpr size_t ROWS = 60;
  int pressed = 0;
  const Words words = [&](unsigned int id)
  {
    used.insert(id);
    const auto one = g_words.find(id);
    if (one == g_words.end() || one->second.empty())
      missing.insert(id);
    return one == g_words.end() ? std::string("(none)") : one->second;
  };
  // (some more people when these have not seen all of them: a few are only there when something goes wrong)
  int people = 0;
  for (int seed = 0; seed < many || (rows() < ROWS && seed < 300); ++seed, ++people)
  {
    std::mt19937 random(static_cast<uint32_t>(seed) + 1000);
    const auto dice = [&random](int of) { return static_cast<int>(random() % static_cast<unsigned int>(of)); };
    World w(Bad(), static_cast<uint32_t>(seed));
    w.alike = seed % 4 == 1;
    w.must = dice(4) == 0;
    w.codes = dice(4) != 0;
    w.film = dice(3) == 0;
    w.files = {{"mine.ccss", "what is in it"}};
    w.screen.sdr = dice(6) ? "" : "as-hdr";
    w.screen.hdr = !w.screen.sdr.empty() || dice(4) ? "" : "none";
    if (dice(5) == 0)
      w.says[std::array{"open", "black", "play", "choose", "keep", "fetch"}[static_cast<size_t>(dice(6))]].push_back(
          std::array{"locked", "silent", "light", "write", "net"}[static_cast<size_t>(dice(5))]);
    Person p(w);
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(40);
    for (int i = 0; i < 60 && !p.Ended() && std::chrono::steady_clock::now() < end;)
    {
      const State now = p.Now();
      const Sheet sheet = SheetOf(now, words);
      const std::string step = STEPS[static_cast<int>(now.step)];
      const bool waits = now.step == Step::BUSY || now.step == Step::FETCHING || now.step == Step::MEASURING || now.step == Step::CHECKING || now.step == Step::CLOSED;
      for (const std::string& text : {sheet.title, sheet.text, sheet.note})
        if (text.find("{0") != std::string::npos)
          wrong.insert(step + ": a text with a hole");
      if (!waits && (sheet.choices.empty() || sheet.first >= sheet.choices.size() || !sheet.choices[sheet.first].can))
        wrong.insert(step + ": nothing to choose");
      if ((sheet.look == Sheet::Look::NOTHING) != (now.step == Step::MEASURING || now.step == Step::CHECKING || now.step == Step::CLOSED))
        wrong.insert(step + ": something over the colours");
      if (waits || (now.step == Step::AIM && !now.steady && dice(20)))
      {
        std::this_thread::sleep_for(std::chrono::microseconds(500));
        continue;
      }
      // (of two at random, the one that fewer have pressed: between all of them they see all that there is)
      const auto any = [&]() -> const Choice& { return sheet.choices[static_cast<size_t>(dice(static_cast<int>(sheet.choices.size())))]; };
      const Choice &a = any(), &b = any(), &one = times[step + a.label] <= times[step + b.label] ? a : b;
      // (on: whoever goes back all the time sees little of it)
      if (!one.can || ((one.does.what == Press::BACK || one.does.what == Press::UNDO) && dice(4)))
        continue;
      offered[step].insert(one.label + one.value);
      ++times[step + one.label];
      ++pressed, ++i;
      // (half of them on a phone, which only says the name of what it was told)
      const auto by = PressedOn(sheet, NameOf(one.does), one.does.text);
      if (!by || by->what != one.does.what || by->number != one.does.number || by->text != one.does.text)
        wrong.insert(step + ": \"" + one.label + "\" is not told by its name");
      if (!p.Guide().Do(by && dice(2) ? *by : one.does, now.screen))
        continue; // (it went on by itself)
      const auto before = [&now](const State& s)
      {
        return s.screen == now.screen && s.adapt == now.adapt && s.colours == now.colours && s.window == now.window && s.gamma == now.gamma &&
               s.advanced == now.advanced && s.shown == now.shown && s.report == now.report && s.codes == now.codes;
      };
      const auto late = std::chrono::steady_clock::now() + std::chrono::seconds(20);
      while (before(p.Now()) && std::chrono::steady_clock::now() < late)
        std::this_thread::sleep_for(std::chrono::microseconds(200));
      if (before(p.Now()))
        wrong.insert(step + ": \"" + one.label + "\" does nothing");
    }
    if (!w.wrong.empty())
      wrong.insert(w.wrong.begin(), w.wrong.end());
  }
  std::string where;
  for (const auto& [step, labels] : offered)
    where += ' ' + step + '=' + std::to_string(labels.size());
  Say(wrong.empty(), std::to_string(people) + " people that press only what is offered, " + std::to_string(pressed) + " times: each does something " + All(wrong));
  std::string none;
  for (const unsigned int id : missing)
    none += ' ' + std::to_string(id);
  Say(missing.empty(), "and all that is said of it is there" + none);
  Say(rows() >= ROWS, "... of " + std::to_string(rows()) + " that there are:" + where);
  // (each word that can stop it has something to say, and what is said never is that nothing can be done)
  std::set<std::string> texts;
  for (const char* word : {"same", "dances", "room", "moved", "odd", "screen", "clip", "way", "locked", "light", "position", "bright", "file", "unsupported",
                           "write", "full", "codes-net", "codes-bad", "codes-write", "another", "wrong", "none", "absent", "gone", "silent", "busy", "internal"})
  {
    State s;
    s.step = Step::TROUBLE;
    s.trouble = word;
    const Sheet sheet = SheetOf(s, words);
    texts.insert(sheet.text);
    if (sheet.text.size() < 30 || sheet.choices.size() < 2)
      Say(false, std::string("\"") + word + "\" has nothing to say");
  }
  Say(texts.size() >= 16, "what stops it is told in " + std::to_string(texts.size()) + " ways");
  State s;
  s.step = Step::RESULT;
  s.amount = Amount::GREYS;
  const auto title = [&s](double away)
  {
    s.result.before.mean = away;
    return SheetOf(s, [](unsigned int id) { return std::to_string(id); }).title;
  };
  s.step = Step::UNPLUGGED;
  const auto unplugged = [&s](const char* word)
  {
    s.trouble = word;
    return SheetOf(s, [](unsigned int id) { return std::to_string(id); }).text;
  };
  Say(unplugged("another") == "67158" && unplugged("wrong") == unplugged("absent") && unplugged("wrong") != "67158",
      "that it is another meter is said of another meter, and not of one that does not answer well yet");
  s.step = Step::RESULT;
  Say(title(0.8) == "67160" && title(14.0) == "67162", "that a display was right already is said of one that is, and not of one that nothing made better");
  s.result.greys = true, s.result.after.mean = 0.5, s.result.greysBefore.mean = 10.1, s.result.greysAfter.mean = 0.4;
  s.facts.white = 45.25, s.result.white = 44.5, s.facts.black[1] = 0.012, s.facts.gamma = 2.22, s.facts.noise.share = 0.004, s.light = 30.2;
  int counted = 0;
  bool marks = true;
  for (const char mark : {'.', ','})
    for (const Step step : {Step::RESULT, Step::AIMED, Step::AIM})
    {
      s.step = step;
      const Sheet sheet = SheetOf(s, [](unsigned int) { return std::string("{0:s}"); }, mark);
      std::vector<std::string> all{sheet.text, sheet.note};
      for (const Reached& one : sheet.numbers)
        all.insert(all.end(), {one.before, one.after});
      for (const std::string& text : all)
        for (size_t i = 1; i + 1 < text.size(); ++i)
          if ((text[i] == '.' || text[i] == ',') && std::isdigit(text[i - 1]) && std::isdigit(text[i + 1]))
          {
            ++counted;
            marks = marks && text[i] == mark;
          }
    }
  Say(marks && counted == 20, "its numbers have the mark of the language before their decimals (" + std::to_string(counted) + " of them looked at)");
  bool scares = false;
  for (const unsigned int id : used)
    if ((id >= 67040 && id < 67200) || (id >= 67281 && id < 67289))
      for (const char* bad : {"not compatible", "incompatible", "will not work", "does not work", "error", "failed", "Error", "Warning", "damage"})
        if (g_words[id].find(bad) != std::string::npos)
        {
          scares = true;
          std::printf("%u says \"%s\"\n", id, bad);
        }
  Say(!scares, "and none of it makes anybody think that their computer is no good");
}
// Some of its screens, as a phone is told them (WebMeter.cpp), in JSON: the test of the page has them for Kodi's
// (hades-web/tests/page/sheets.json)
bool g_tight = false;
std::string g_window;
// How many lines have room in the textboxes of its window (system/hades/overlays/DialogHadesMeter.xml) that show <what>,
// this wide and in the case of <when>: in the skin of Hades, whose lines are the taller ones. The rest would be scrolled
int Room(const std::string& what, int width, std::initializer_list<std::string_view> when = {})
{
  int least = 0;
  for (size_t at = 0; (at = g_window.find("<control type=\"textbox\">", at)) != std::string::npos; ++at)
  {
    const std::string one = g_window.substr(at, g_window.find("</control>", at) - at);
    const auto has = [&one](std::string_view part) { return one.find(part) != std::string::npos; };
    const size_t height = one.find("<height>");
    if (!has("<label>$INFO[" + what + "]<") || !has("<width>" + std::to_string(width) + '<') || !std::ranges::all_of(when, has) ||
        height == std::string::npos)
      continue;
    const int lines = std::atoi(one.c_str() + height + 8) / (has("<font>font12<") ? 38 : 45);
    least = least ? std::min(least, lines) : lines;
  }
  return least;
}
void Sheets()
{
  const auto words = [](unsigned int id) { return g_words[id]; };
  const auto quoted = [](const std::string& text)
  {
    std::string out = "\"";
    for (const char c : text)
      out += c == '"' || c == '\\' ? std::string("\\") + c : c == '\n' ? "\\n" : std::string(1, c);
    return out + '"';
  };
  // What the window of the TV has room for. A line of its width takes 36
  // letters or more of the font of its text, by the widths of each text in every language with the fonts of both skins,
  // and 43 of the smaller one; the one that is beside the square, 32
  const auto room = [&](const char* name, const Sheet& sheet)
  {
    const auto letters = [](std::string_view text) { return std::ranges::count_if(text, [](char c) { return (c & 0xc0) != 0x80; }); };
    const auto lines = [&](const std::string& text, int width)
    {
      int count = 1;
      long at = 0;
      for (size_t from = 0; from < text.size();)
      {
        const size_t to = std::min(text.find_first_of(" \n", from), text.size());
        const long word = letters(std::string_view(text).substr(from, to - from));
        if (at && at + 1 + word > width)
          ++count, at = 0;
        at += word + (at ? 1 : 0);
        if (to < text.size() && text[to] == '\n')
          ++count, at = 0;
        from = to + 1;
      }
      return count;
    };
    const auto fits = [&](const std::string& text, int width, int most)
    {
      if (lines(text, width) > most)
        std::fprintf(stderr, "FAIL: of \"%s\", \"%s\" has no room\n", name, text.c_str()), g_tight = true;
    };
    const std::string text = "Window.Property(text)", note = "Window.Property(note)", of = "Container(50).ListItem.Label2";
    if (sheet.look == Sheet::Look::SIDE)
    {
      fits(sheet.text, 32, Room(text, 488));
      fits(sheet.note, 32, Room(note, 488));
      return;
    }
    const bool numbers = !sheet.numbers.empty();
    const std::string_view when = numbers ? "<visible>String.IsEqual(Window.Property(numbers),yes)" : "<visible>!String.IsEqual(Window.Property(numbers),yes)";
    const std::string_view beside = numbers ? "" : sheet.text.empty() ? "+ String.IsEmpty(Window.Property(text))" : "+ !String.IsEmpty(Window.Property(text))";
    fits(sheet.text, 36, Room(text, 540, {when}));
    fits(sheet.note, numbers ? 43 : 36, Room(note, 540, {when}));
    for (const Choice& one : sheet.choices)
    {
      fits(one.label, 36, 1);
      fits(one.note, numbers ? 43 : 36, Room(of, 540, {when, beside}));
    }
  };
  const auto put = [&](const char* name, const State& s, const char* more = "")
  {
    const Sheet sheet = SheetOf(s, words, g_mark);
    room(name, sheet);
    std::string out = "  \"" + std::string(name) + "\": {\"n\": " + std::to_string(sheet.screen) + ", \"title\": " + quoted(sheet.title) + ",\n   \"text\": " +
                      quoted(sheet.text) + ",\n   \"note\": " + quoted(sheet.note) + ", \"first\": " + std::to_string(sheet.first);
    if (sheet.part >= 0)
      out += ", \"part\": " + std::to_string(sheet.part);
    out += ", \"numbers\": [";
    for (const Reached& one : sheet.numbers)
      out += (&one == sheet.numbers.data() ? "" : ", ") + ('[' + quoted(one.name) + ", " + quoted(one.before) + ", " + quoted(one.after) + ']');
    out += "],\n   \"choices\": [";
    for (const Choice& one : sheet.choices)
    {
      out += &one == sheet.choices.data() ? "" : ",\n    ";
      out += "{\"d\": " + quoted(NameOf(one.does)) + (one.does.text.empty() ? "" : ", \"f\": " + quoted(one.does.text)) + ", \"n\": " + quoted(one.label);
      out += (one.note.empty() ? "" : ", \"h\": " + quoted(one.note)) + (one.value.empty() ? "" : ", \"v\": " + quoted(one.value));
      out += std::string(", \"can\": ") + (one.can ? "true" : "false") + ", \"is\": " + (one.is ? "true" : "false") + '}';
    }
    std::printf("%s]%s}%s\n", out.c_str(), more, std::string_view(name) == "kept" ? "" : ",");
  };
  std::printf(" {\n");
  State s;
  s.step = Step::WELCOME;
  put("none", s);
  s.plugged = {"Spyder5"};
  room("spyder", SheetOf(s, words)); // (the ones that say more)
  s.plugged = {"Spyder3"};
  room("spyder3", SheetOf(s, words));
  {
    State own;
    own.alike = true;
    own.files = {"LG C5.ccmx"};
    own.minutes = {5.0, 14.0, 0.0};
    own.trouble = "file";
    own.result.greysBefore.mean = 10.1, own.result.greysAfter.mean = 0.3;
    own.result.white = 129.0, own.facts.white = 142.5, own.facts.gamma = 2.21, own.facts.black[1] = 0.02;
    own.meter = "Spyder3", own.light = 30.6;
    for (const Step step : {Step::AIM, Step::KIND, Step::AMOUNT, Step::RESULT, Step::TROUBLE})
      for (const bool better : {false, true})
      {
        own.step = step;
        own.result.greys = own.steady = better;
        room("spyder3", SheetOf(own, words, g_mark));
      }
  }
  s.plugged = {"i1Display, ColorChecker Display, ColorMunki Display"};
  s.undo[0] = {true, "12/22/2026"};
  put("offer", s);
  s.screen = 7;
  put("welcome", s);
  s.step = Step::FILM, ++s.screen;
  put("film", s);
  s.step = Step::CODES, ++s.screen;
  put("codes", s, ", \"wants\": \"codes\"");
  s.step = Step::BUSY, ++s.screen;
  put("busy", s);
  s.step = Step::AIM, s.light = 24.6, s.steady = true, ++s.screen;
  put("aim", s);
  s.step = Step::KIND, s.files = {"LG C5.ccss"}, ++s.screen;
  put("kind", s, ", \"wants\": \"correction\"");
  s.step = Step::SIGNAL, s.display.hdr = "none", ++s.screen;
  put("signal", s);
  s.step = Step::AMOUNT, s.minutes = {2.1, 6.4, 11.8}, s.advanced = true, ++s.screen;
  put("amount", s);
  s.step = Step::MEASURING, s.stage = Stage::COLOURS, s.done = 44, s.of = 120, s.left = 310.0, ++s.screen;
  put("measuring", s);
  s.step = Step::RESULT, ++s.screen;
  s.result.before.mean = 16.8, s.result.after.mean = 0.6, s.result.greysBefore.mean = 10.1, s.result.greysAfter.mean = 0.3;
  s.result.white = 129.0, s.facts.white = 142.5, s.facts.gamma = 2.21, s.facts.black[1] = 0.02;
  s.result.greys = s.result.cube = true;
  put("result", s);
  s.result.greys = s.result.cube = false, ++s.screen;
  put("same", s);
  s.step = Step::KEPT, s.undoAfter = true, s.report = "Calibration report 2026-12-23.txt", ++s.screen;
  put("kept", s, ", \"report\": \"Calibration report 2026-12-23.txt\"");
  std::printf(" }");
}
} // namespace

int main(int argc, char** argv)
{
  if (argc < 2 || !ReadWords(argv[1]))
  {
    std::printf("FAIL: no texts\n");
    return 2;
  }
  if (argc > 4 && std::string_view(argv[2]) == "sheets")
  {
    std::ifstream window(argv[4]);
    g_window.assign(std::istreambuf_iterator<char>(window), {});
    std::printf("{\n \"en_gb\":\n");
    Sheets();
    const bool there = ReadWords(argv[3], "msgstr \"");
    // (Kodi's own, whose translations are not in its sources)
    for (const auto& [id, text] : {std::pair{107u, "Sí"}, {190u, "Guardar"}, {335u, "Iniciar"}, {353u, "Negro"}, {15067u, "Cerrar"}, {63206u, "Volver"}})
      g_words[id] = text;
    g_mark = ',';
    std::printf(",\n \"es_es\":\n");
    Sheets();
    std::printf("\n}\n");
    return g_tight ? 1 : there ? 0 : 2;
  }
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  if (const int many = argc > 2 ? std::atoi(argv[2]) : 0)
  {
    Offered(many);
    AtRandom(many);
  }
  else
  {
    TheWay();
    FromAPage();
    Codes();
    Stops();
    Unplugged();
    Pauses();
    Closed();
    Files();
    Alike();
  }
  std::printf("%s: %d failed of %d checks\n", g_failed ? "FAILED" : "PASSED", g_failed, g_checks);
  return g_failed ? 1 : 0;
}
