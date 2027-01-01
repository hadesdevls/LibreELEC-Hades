// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The PC turns off by itself (powermanagement/SleepPlan.h and SleepTimer.cpp, and what Kodi does when a file ends,
// application/ApplicationMessageHandling.cpp): an evening in front of a TV, half a second at a time, with the film that
// plays, the one that follows it, the remote control, and what is said on the TV.
#include "powermanagement/SleepTimer.h"
#include "doubles.h"

#include <cstdio>
#include <functional>
#include <random>

namespace
{
int failed{}, total{};
void Check(const std::string& what, bool ok)
{
  ++total;
  if (!ok)
    ++failed, std::fprintf(stderr, "Sleep timer: %s\n", what.c_str());
}

constexpr double MINUTE = 60.0;

struct Evening
{
  double keyAt{-1000.0}; //!< the last one, in seconds
  double warnedAt{-1.0}, sleptAt{-1.0};
  int stays{};
  bool early{}; //!< turned off without a minute of warning, or after a key
  size_t said{};
  std::function<void(double)> also;

  Evening() { world = {}; KODI::SLEEP::Ask(KODI::SLEEP::NEVER); world.toasts.clear(); }
  double Now() const { return world.clock / 1000.0; }
  void Key() { keyAt = Now(); }
  void Play(const std::string& file, double length, std::vector<double> chapters = {})
  {
    world.item = CFileItem(file, "episode");
    world.length = length, world.time = 0.0, world.chapters = std::move(chapters), world.plays = true;
    world.opened.push_back(file);
  }
  void Stop() { world.plays = false, world.item = {}; }
  void Step()
  {
    world.clock += 500;
    world.idle = static_cast<int>(Now() - keyAt);
    if (world.plays && !world.paused)
    {
      world.time += 0.5;
      if (world.length > 0.0 && world.time >= world.length)
      {
        world.item = {}; // (Kodi forgets it before it goes on)
        TheFileEnded();
        if (!world.next.empty())
          Play(std::exchange(world.next, ""), 45 * MINUTE);
      }
    }
    if (also)
      also(Now());
    world.idle = static_cast<int>(Now() - keyAt);
    KODI::SLEEP::Look();
    for (; said < world.toasts.size(); ++said)
    {
      const std::string& text = world.toasts[said];
      if (text == "#66346" || text == "#66149")
        warnedAt = Now();
      else if (text == "#66347")
        ++stays, warnedAt = -1.0;
    }
    if (world.off && sleptAt < 0.0)
    {
      sleptAt = Now();
      early = warnedAt < 0.0 || sleptAt - warnedAt < 59.0 || keyAt > warnedAt + 2.5;
    }
  }
  void Go(double seconds)
  {
    for (const double until = Now() + seconds; Now() < until && !world.off;)
      Step();
  }
  int Opened() const { return static_cast<int>(world.opened.size()); }
};

void After()
{
  {
    Evening one;
    one.Play("e1", 45 * MINUTE);
    world.inList = "e2";
    one.Go(60 * MINUTE);
    Check("without it, the next one of the list does not play", one.Opened() == 2 && !world.off && world.toasts.empty());
  }
  for (const bool list : {true, false})
  {
    Evening one;
    one.Play("e1", 45 * MINUTE);
    (list ? world.inList : world.goesOn) = "e2";
    one.Go(5 * MINUTE), one.Key();
    Check("it cannot be asked for", KODI::SLEEP::Ask(KODI::SLEEP::AFTER_FILM));
    Check("what comes next is offered", KODI::SLEEP::IsLast());
    one.Go(120 * MINUTE);
    Check("another file opens after it", one.Opened() == 1);
    Check("it does not turn off at the end", one.sleptAt >= 45 * MINUTE && one.sleptAt <= 45 * MINUTE + 1.5);
    Check("the warning is not a minute before", one.warnedAt >= 44 * MINUTE && one.warnedAt <= 44 * MINUTE + 1.5);
    Check("the list that ended is still the one that plays", !list || (world.reset && world.none));
    Check("it is still set after that", KODI::SLEEP::When() == KODI::SLEEP::At::NEVER && KODI::SLEEP::Said().empty());
  }
  {
    // an add-on plays the next one over the credits, by itself
    Evening one;
    one.Play("e1", 45 * MINUTE);
    KODI::SLEEP::Ask(KODI::SLEEP::AFTER_FILM);
    one.Go(45 * MINUTE - 20.0);
    one.Play("e2", 45 * MINUTE);
    one.Go(10 * MINUTE);
    Check("what an add-on plays next keeps it on", one.sleptAt > 0.0 && one.sleptAt - one.warnedAt < 62.0 && !one.early);
  }
  {
    // ... and long before its end
    Evening one;
    one.Play("e1", 45 * MINUTE);
    KODI::SLEEP::Ask(KODI::SLEEP::AFTER_FILM);
    one.Go(42 * MINUTE);
    one.Play("e2", 45 * MINUTE);
    one.Go(10 * MINUTE);
    Check("it turns off without a warning after what an add-on plays", one.sleptAt > 43 * MINUTE && one.sleptAt < 44 * MINUTE && !one.early);
  }
  {
    // a key after the warning
    Evening one;
    one.Play("e1", 45 * MINUTE);
    world.inList = "e2";
    KODI::SLEEP::Ask(KODI::SLEEP::AFTER_FILM);
    one.Go(44 * MINUTE + 20.0), one.Key();
    one.Go(20 * MINUTE);
    Check("a key does not keep it on", !world.off && one.stays == 1);
    Check("it is not said that it stays", world.toasts.size() == 2 && world.toasts[1] == "#66347");
    Check("nothing follows for whoever goes on", one.Opened() == 2);
    Check("a second one is not told apart", KODI::SLEEP::When() == KODI::SLEEP::At::NEVER && !KODI::SLEEP::IsLast());
  }
  {
    Evening one;
    one.Play("e1", 45 * MINUTE);
    KODI::SLEEP::Ask(KODI::SLEEP::AFTER_FILM);
    one.Go(44 * MINUTE + 50.0), one.Stop(), one.Go(5.0);
    Check("what ended is not what it was", KODI::SLEEP::Said() == "#66148" && !world.off);
    one.Key(), one.Go(3.0);
    Check("it says when it turns off though it does not", KODI::SLEEP::Said().empty());
  }
  {
    // the keys that were pressed before it are no answer
    Evening one;
    one.Play("e1", 45 * MINUTE);
    KODI::SLEEP::Ask(KODI::SLEEP::AFTER_FILM);
    one.Go(44 * MINUTE - 2.0), one.Key();
    one.Go(10 * MINUTE);
    Check("the keys that led there keep it on", one.sleptAt > 0.0 && one.stays == 0 && !one.early);
  }
  {
    // somebody with the remote in the hand until the end
    Evening one;
    one.Play("e1", 45 * MINUTE);
    world.inList = "e2";
    KODI::SLEEP::Ask(KODI::SLEEP::AFTER_FILM);
    one.Go(43 * MINUTE);
    for (int i = 0; i < 70; ++i)
      one.Key(), one.Go(2.0);
    Check("the next one opens when nobody was warned", one.Opened() == 1 && !world.off && world.toasts.empty());
    one.Go(10 * MINUTE);
    Check("it does not turn off later", one.sleptAt > 0.0 && !one.early);
  }
  {
    // the film stops with nobody there: a server that goes
    Evening one;
    one.Play("film", 100 * MINUTE);
    KODI::SLEEP::Ask(KODI::SLEEP::AFTER_FILM);
    one.Go(50 * MINUTE), one.Stop();
    one.Go(3 * MINUTE);
    Check("a film that breaks leaves it on for the night", one.sleptAt > 50 * MINUTE + 55.0 && !one.early);
  }
  {
    // paused, and then to the end
    Evening one;
    one.Play("film", 10 * MINUTE);
    KODI::SLEEP::Ask(KODI::SLEEP::AFTER_FILM);
    one.Go(5 * MINUTE), one.Key(), world.paused = true;
    one.Go(60 * MINUTE);
    Check("it turns off with a film that is paused", !world.off && world.toasts.empty());
    one.Key(), world.paused = false;
    one.Go(10 * MINUTE);
    Check("... and not once it goes on and ends", one.sleptAt > 0.0 && !one.early);
  }
}

void Another()
{
  for (const double opens : {5.0, 40.0})
  {
    Evening one;
    one.Play("film", 100 * MINUTE);
    KODI::SLEEP::Ask(KODI::SLEEP::AFTER_FILM);
    one.Go(20 * MINUTE), one.Key(), one.Stop();
    one.Go(8.0), one.Key();
    one.Go(opens), one.Play("other", 50 * MINUTE);
    one.Go(49 * MINUTE - 5.0);
    Check("another film that was chosen does not play to its end", !world.off);
    one.Go(5 * MINUTE);
    Check("it does not turn off after the other one", one.sleptAt > 0.0 && !one.early && one.Opened() == 2);
  }
  {
    // straight from one to the other, at its end
    Evening one;
    one.Play("e1", 45 * MINUTE);
    KODI::SLEEP::Ask(KODI::SLEEP::AFTER_FILM);
    one.Go(45 * MINUTE - 90.0), one.Key(), one.Play("e2", 45 * MINUTE);
    one.Go(40 * MINUTE);
    Check("the next one that somebody chose does not play", !world.off && world.toasts.empty());
  }
  {
    // stopped, and to bed
    Evening one;
    one.Play("film", 100 * MINUTE);
    KODI::SLEEP::Ask(KODI::SLEEP::AFTER_FILM);
    one.Go(95 * MINUTE), one.Key(), one.Stop();
    one.Go(20.0);
    Check("it is said at once to whoever has the remote in the hand", world.toasts.empty());
    one.Go(5 * MINUTE);
    Check("it stays on after a film that was stopped", one.sleptAt > 0.0 && !one.early);
  }
}

void Chapters()
{
  const std::vector<double> chapters{0.0, 600.0, 1200.0, 1800.0};
  {
    Evening one;
    one.Play("film", 40 * MINUTE, chapters);
    one.Go(11 * MINUTE);
    KODI::SLEEP::Ask(KODI::SLEEP::AFTER_CHAPTER);
    Check("what comes next is not offered though the film goes on", !KODI::SLEEP::IsLast());
    one.Go(20 * MINUTE);
    Check("it does not turn off when the chapter ends", one.sleptAt >= 1200.0 && one.sleptAt < 1202.0 && !one.early);
  }
  {
    Evening one;
    one.Play("film", 40 * MINUTE, chapters);
    world.inList = "e2";
    one.Go(35 * MINUTE);
    KODI::SLEEP::Ask(KODI::SLEEP::AFTER_CHAPTER);
    Check("the next one is offered in the last chapter", KODI::SLEEP::IsLast());
    one.Go(20 * MINUTE);
    Check("the last chapter does not end with the film",
          one.sleptAt >= 40 * MINUTE && one.sleptAt < 40 * MINUTE + 1.5 && one.Opened() == 1 && !one.early);
  }
  {
    Evening one;
    one.Play("film", 40 * MINUTE, chapters);
    one.Go(2 * MINUTE);
    KODI::SLEEP::Ask(KODI::SLEEP::AFTER_CHAPTER);
    one.Go(1 * MINUTE), one.Key(), world.time = 660.0;
    one.Go(5 * MINUTE);
    Check("whoever skips a chapter is warned at once", world.toasts.empty() && !world.off);
    one.Go(20 * MINUTE);
    Check("... and it does not turn off after that one", one.sleptAt > 0.0 && world.time >= 1200.0 && world.time < 1202.0);
  }
  {
    Evening one; // (a cut of the file goes over the end of the chapter)
    one.Play("film", 40 * MINUTE, chapters);
    one.Go(11 * MINUTE);
    KODI::SLEEP::Ask(KODI::SLEEP::AFTER_CHAPTER);
    one.Go(5 * MINUTE), world.time = 1260.0;
    one.Go(5 * MINUTE);
    Check("a chapter that ended by itself is that of nobody", one.sleptAt > 17 * MINUTE && one.sleptAt < 17 * MINUTE + 3.0);
  }
  {
    Evening one;
    one.Play("film", 40 * MINUTE, chapters);
    KODI::SLEEP::Ask(KODI::SLEEP::AFTER_CHAPTER);
    one.Go(2 * MINUTE), one.Key(), one.Play("other", 40 * MINUTE, chapters);
    one.Go(5.0);
    Check("the chapter of a film that was left is kept", one.stays == 1 && KODI::SLEEP::When() == KODI::SLEEP::At::NEVER);
  }
}

void Times()
{
  {
    Evening one;
    one.Play("e1", 25 * MINUTE);
    world.inList = "e2";
    KODI::SLEEP::Ask(30);
    Check("the next one is not offered though there is time", !KODI::SLEEP::IsLast());
    Check("it is not said at what time", KODI::SLEEP::Said() == "#66147:1800");
    one.Go(28 * MINUTE);
    Check("the time that it says moves", KODI::SLEEP::Said() == "#66147:1800" && KODI::SLEEP::Choices()[1].name == "#66147:1800");
    Check("the next one does not play until then", one.Opened() == 2 && !world.off);
    one.Go(30 * MINUTE);
    Check("it does not turn off at its time", one.sleptAt >= 30 * MINUTE && one.sleptAt < 30 * MINUTE + 1.5 && !one.early);
  }
  {
    Evening one; // (with nothing on)
    KODI::SLEEP::Ask(15);
    one.Go(20 * MINUTE);
    Check("it does not turn off from the menus", one.sleptAt >= 15 * MINUTE && one.sleptAt < 15 * MINUTE + 1.5);
    Check("after a film can be asked for with nothing on", !KODI::SLEEP::Ask(KODI::SLEEP::AFTER_FILM));
  }
  {
    Evening one;
    KODI::SLEEP::Ask(15);
    KODI::SLEEP::Ask(KODI::SLEEP::NEVER);
    one.Go(30 * MINUTE);
    Check("it cannot be taken away", !world.off && world.toasts.empty());
    KODI::SLEEP::Ask(100000);
    Check("a phone can ask for next year", KODI::SLEEP::Said() == "#66147:36000");
  }
  for (const int state : {POWERSTATE_SHUTDOWN, POWERSTATE_SUSPEND, POWERSTATE_HIBERNATE})
  {
    Evening one;
    world.state = state;
    KODI::SLEEP::Ask(15);
    one.Go(20 * MINUTE);
    Check("the warning is of another thing than what it does",
          world.toasts.size() == 1 && world.toasts[0] == (state == POWERSTATE_SHUTDOWN ? "#66149" : "#66346"));
  }
}

void WithoutEnd()
{
  {
    Evening one;
    one.Play("pvr://channel", 0.0);
    world.item.live = true, world.length = 60.0, world.time = 59.0, world.paused = true; // (at the edge of its buffer)
    KODI::SLEEP::Ask(KODI::SLEEP::AFTER_FILM); // (a phone may)
    one.Go(300 * MINUTE);
    Check("a channel ends at the edge of its buffer", !world.off && world.toasts.empty());
  }
  {
    Evening one; // a disc that plays something else after its film
    one.Play("bluray://disc", 90 * MINUTE);
    world.menus = MenuType::NATIVE;
    KODI::SLEEP::Ask(KODI::SLEEP::AFTER_FILM);
    one.Go(90 * MINUTE - 2.0);
    world.length = 20 * MINUTE, world.time = 0.0;
    one.Go(5 * MINUTE);
    Check("what the disc plays after the film keeps it on", one.sleptAt > 90 * MINUTE - 2.0 && !one.early);
  }
  {
    Evening one; // a disc: its menu, the film, and its menu again
    one.Play("bluray://disc", 30.0);
    world.menus = MenuType::NATIVE, world.paused = true;
    KODI::SLEEP::Ask(KODI::SLEEP::AFTER_FILM);
    one.Go(2 * MINUTE);
    Check("a short piece of a disc is its film", world.toasts.empty());
    world.length = 90 * MINUTE, world.time = 0.0, world.paused = false;
    one.Go(90 * MINUTE - 2.0);
    world.inMenu = true, world.length = 20.0, world.time = 0.0, world.paused = true;
    one.Go(5 * MINUTE);
    Check("the menu after the film keeps it on", one.sleptAt > 90 * MINUTE && !one.early);
  }
}

bool Has(const std::vector<KODI::SLEEP::Choice>& choices, int value, const std::string& name, const std::string& text, bool on)
{
  return std::ranges::any_of(choices, [&](const auto& c)
                             { return c.value == value && c.name == name && c.text == text && c.on == on; });
}

void Lists()
{
  Evening one;
  auto choices = KODI::SLEEP::Choices();
  Check("with nothing on there are others than the times", choices.size() == 7 && Has(choices, 0, "#351", "", true) &&
                                                               Has(choices, 30, "#14044:30", "#66147:1800", false));
  one.Play("film", 40 * MINUTE, {0.0, 600.0});
  world.item.tag.m_type = "movie";
  choices = KODI::SLEEP::Choices();
  Check("a film has neither its chapter nor its end", choices.size() == 9 && Has(choices, -1, "#66127", "", false) &&
                                                          Has(choices, -2, "#66146", "", false));
  world.item.tag.m_type = "episode", world.chapters = {};
  choices = KODI::SLEEP::Choices();
  Check("an episode is a film, or has chapters that are not there", choices.size() == 8 && Has(choices, -2, "#66148", "", false));
  KODI::SLEEP::Take({-2, "", "", false});
  choices = KODI::SLEEP::Choices();
  Check("what it is set to is not marked", Has(choices, -2, "#66148", "", true) && Has(choices, 0, "#351", "", false));
  KODI::SLEEP::Take({45, "", "", false});
  choices = KODI::SLEEP::Choices();
  Check("the time that it is set to is not there", choices.size() == 9 && choices[1].name == "#66147:2700" && choices[1].on);
  KODI::SLEEP::Take(choices[1]);
  Check("to choose that one changes it", KODI::SLEEP::Said() == "#66147:2700");
  world.item.live = true;
  KODI::SLEEP::Take({0, "", "", false});
  choices = KODI::SLEEP::Choices();
  Check("a channel has an end", choices.size() == 7);

  for (const auto& [written, said] : std::vector<std::pair<std::string, std::string>>{
           {"20", "#66147:1200"}, {"0", ""}, {"", ""}, {"9999", "#66147:36000"}, {"4294967294", "#66147:36000"}})
  {
    KODI::SLEEP::Ask(KODI::SLEEP::NEVER);
    world.number = written;
    KODI::SLEEP::Take(KODI::SLEEP::Choices().back());
    Check("another time is not that one: " + written, KODI::SLEEP::Said() == said);
  }

  KODI::SLEEP::Ask(KODI::SLEEP::NEVER);
  world.toasts.clear();
  world.chosen = 2, world.confirmed = true;
  KODI::SLEEP::Choose();
  Check("the list does not take the one that was chosen", KODI::SLEEP::Said() == "#66147:1800" && world.selected == 0);
  Check("it is not said", world.toasts.size() == 1 && world.toasts[0] == "#66147:1800");
  world.chosen = 0, world.confirmed = false;
  KODI::SLEEP::Choose();
  Check("a list that something else closed changes it", KODI::SLEEP::Said() == "#66147:1800" && world.toasts.size() == 1);
  Check("the list does not open on what it is set to", world.selected == 1);
  world.confirmed = true;
  KODI::SLEEP::Choose();
  Check("the list does not take it away", KODI::SLEEP::Said().empty() && world.toasts.back() == "#66347");
}

//! Whatever is done and whenever, it never turns off without its warning
void Never()
{
  std::mt19937 dice(31);
  const auto roll = [&dice](int sides) { return static_cast<int>(dice() % static_cast<unsigned>(sides)); };
  int off = 0, early = 0, opened = 0;
  for (int night = 0; night < 4000; ++night)
  {
    Evening one;
    int files = 0;
    const int busy = 1 + roll(200);
    one.Play("film0", 60.0 + roll(600), {0.0, 50.0, 130.0});
    const int asked = roll(4);
    one.also = [&](double)
    {
      if (roll(busy * 4) == 0)
        one.Key();
      if (roll(400) == 0)
        one.Key(), one.Play("film" + std::to_string(++files), 60.0 + roll(600), {0.0, 50.0, 130.0});
      if (roll(900) == 0)
        one.Stop();
      if (roll(300) == 0)
        world.paused = !world.paused;
      if (roll(500) == 0)
        world.time += roll(200);
    };
    KODI::SLEEP::Ask(asked == 0 ? -1 : asked == 1 ? 1 + roll(9) : -2);
    one.Go(40 * MINUTE);
    off += world.off, early += one.early, opened += one.Opened();
  }
  Check("it turns off without a minute of warning, or after a key", early == 0);
  Check("the nights are all alike", off > 1000 && off < 4000 && opened > 8000);
}
} // namespace

int main()
{
  After();
  Another();
  Chapters();
  Times();
  WithoutEnd();
  Lists();
  Never();
  std::printf("Sleep timer failures: %d/%d\n", failed, total);
  return failed ? 1 : 0;
}
