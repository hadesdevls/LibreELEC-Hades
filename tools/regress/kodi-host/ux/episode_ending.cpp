// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The opening and the credits of an episode (video/EpisodeEnding.h): which chapters they are, in the names that files
// really have, and what is offered over them while the user watches one episode after another.
#include "video/EpisodeEnding.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace KODI::VIDEO::ENDING;
using namespace std::chrono_literals;

namespace
{
int failed{}, total{};
void Check(const std::string& what, bool ok)
{
  ++total;
  if (!ok)
    ++failed, std::fprintf(stderr, "Episode ending: %s\n", what.c_str());
}

using Chapters = std::vector<Chapter>;
constexpr double LONG = 2700.0;

bool HasIntro(const std::string& name, double from = 60.0, double to = 150.0)
{
  return FindMoments({{"", 0.0}, {name, from}, {"", to}, {"", 1500.0}}, LONG).intro.to > 0.0;
}
bool HasCredits(const std::string& name, double from = 2600.0)
{
  return FindMoments({{"Story", 0.0}, {"More of it", 1300.0}, {name, from}}, LONG).credits.to > 0.0;
}

void Names()
{
  for (const char* name : {"Intro", "INTRO", "Opening", "opening credits", "Chapter 02: Intro", "02. Opening", "Opening (Tank!)",
                           "OP", "Main Titles", "Title Sequence", "Cabecera", "Sintonía", "SINTONIA", "Créditos iniciales",
                           "Abertura", "Générique", "Générique de début", "Sigla", "Titoli di testa", "Vorspann", "Eröffnung",
                           "Förtexter", "Czołówka", "Úvodní titulky", "Főcím", "Jenerik", "Опенинг", "Заставка",
                           "オープニング", "片头", "오프닝", "Part 1 - Opening", "Intro 1"})
    Check(std::string("an opening is not known by its name: ") + name, HasIntro(name));
  for (const char* name : {"", "Chapter 2", "02", "Opening Scene", "Introduction", "The Opening of the Door", "Prologue", "Prólogo",
                           "Cold open", "Teaser", "Introducing Anna", "Recap", "Previously", "Opus 41", "Story: Intro", "Credits"})
    Check(std::string("a part of the story is skipped as an opening: ") + name, !HasIntro(name));
  for (const char* name : {"Credits", "End Credits", "END CREDITS", "Chapter 12: End Credits", "Closing credits", "Outro", "Ending",
                           "ED", "Créditos", "CRÉDITOS FINALES", "Créditos finais", "Générique", "Générique de fin", "Titoli di coda",
                           "Sigla finale", "Abspann", "Nachspann", "Aftiteling", "Eftertexter", "Lopputekstit", "Napisy końcowe",
                           "Závěrečné titulky", "Végefőcím", "Kapanış jeneriği", "Титры", "Эндинг", "エンディング", "片尾", "엔딩",
                           "Ending (The Real Folk Blues)", "Credits / Preview", "Next Time - Credits"})
    Check(std::string("the credits are not known by their name: ") + name, HasCredits(name));
  for (const char* name : {"The End", "Epilogue", "Epílogo", "The ending of a friendship", "Credit where it is due", "Finale", "Intro",
                           "Chapter 12"})
    Check(std::string("the end of the story is taken for its credits: ") + name, !HasCredits(name));
}

void Places()
{
  auto found = FindMoments({{"Intro", 30.0}, {"Act one", 120.0}, {"Credits", 2600.0}}, LONG);
  Check("the opening begins somewhere else", found.intro.from == 30.0 && found.intro.to == 120.0);
  Check("skipping it does not go to the chapter that comes next", found.intro.next == 2);
  Check("the credits begin somewhere else", found.credits.from == 2600.0 && found.credits.to == LONG);
  Check("the last seconds are not those", found.last.from == LONG - 30.0 && found.last.to == LONG);
  Check("those of a short one are too many", FindMoments({}, 700.0).last.from == 686.0);
  Check("and those of a shorter one too few", FindMoments({}, 300.0).last.from == 290.0);
  Check("a clip is offered something", FindMoments({{"Intro", 0.0}, {"", 20.0}, {"Credits", 90.0}}, 110.0).last.to == 0.0);

  Check("an opening of half an hour is skipped", !HasIntro("Opening", 0.0, 1400.0));
  Check("one of a moment is offered", !HasIntro("Opening", 60.0, 62.0));
  Check("one in the last part is", !HasIntro("Opening", 1300.0, 1390.0));
  Check("one with nothing after it is", FindMoments({{"", 0.0}, {"Intro", 600.0}}, 700.0).intro.to == 0.0);
  Check("credits in the first half are", FindMoments({{"", 0.0}, {"Credits", 600.0}, {"", 700.0}}, LONG).credits.to == 0.0);
  Check("credits as long as an act are", FindMoments({{"", 0.0}, {"", 900.0}, {"Credits", 1900.0}}, LONG).credits.to == 0.0);

  found = FindMoments({{"", 0.0}, {"Story", 900.0}, {"Ending", 2450.0}, {"Credits", 2540.0}, {"Preview", 2660.0}}, LONG);
  Check("the song of the end is not of the credits", found.credits.from == 2450.0);
  Check("what comes after them is taken for them", found.credits.to == 2660.0 && found.credits.next == 5);
  found = FindMoments({{"", 0.0}, {"Story", 900.0}, {"Ending", 2200.0}, {"Credits", 2540.0}}, LONG);
  Check("the end of the story is, by its name", found.credits.from == 2540.0);

  // Without names
  const Chapters cuts{{"Chapter 1", 0.0}, {"Chapter 2", 312.0}, {"Chapter 3", 1204.0}, {"Chapter 4", 1990.0}, {"Chapter 5", 2630.0}};
  Check("a short last chapter is not that of the credits", FindMoments(cuts, LONG).credits.from == 2630.0);
  Check("a long one is", FindMoments(cuts, LONG + 100.0).credits.to == 0.0);
  Check("one of a moment is", FindMoments(cuts, 2633.0).credits.to == 0.0);
  const Chapters even{{"", 0.0}, {"", 600.0}, {"", 1200.0}, {"", 1800.0}, {"", 2400.0}, {"", 3000.0}};
  Check("what was left of a file cut every ten minutes is", FindMoments(even, 3060.0).credits.to == 0.0);
  Check("two chapters say where they are", FindMoments({{"", 0.0}, {"", 2640.0}}, LONG).credits.to == 0.0);
  auto named = cuts;
  named[1].name = "The harbour";
  Check("a last chapter is that of the credits among others with names", FindMoments(named, LONG).credits.to == 0.0);
}

struct Watching
{
  CEnding ending;
  CEnding::Clock::time_point now{CEnding::Clock::now()};
  CEnding::Clock::time_point touched{now};
  Facts facts;

  explicit Watching(Mode mode)
  {
    facts.mode = mode;
    facts.free = facts.follows = true;
    Episode();
  }
  void Episode()
  {
    facts.time = 0.0;
    facts.total = LONG;
    ending.Begin({}, now);
    ending.Begin({}, now += 300ms); // (as the player and what it plays change apart)
    ending.Know(FindMoments({{"", 0.0}, {"Intro", 60.0}, {"Story", 150.0}, {"Credits", 2600.0}, {"Scene", 2660.0}}, LONG));
  }
  Card At(double time)
  {
    if (time > facts.time)
      now += std::chrono::milliseconds(static_cast<int>((time - facts.time) * 1000.0));
    facts.time = time;
    return ending.Look(facts, now - touched, now);
  }
  Card Stays(std::chrono::milliseconds time)
  {
    return At(facts.time + time.count() / 1000.0);
  }
  void Touch() { touched = now; }
};

void Cards()
{
  Watching one(Mode::ASK);
  Check("something is offered over the story", one.At(10.0) == Card::NONE && one.At(400.0) == Card::NONE);
  Check("the opening is not offered to be skipped", one.At(70.0) == Card::INTRO);
  Check("an OK for the video skips it", !one.ending.Takes(one.now));
  one.Stays(1100ms);
  Check("OK does not skip it", one.ending.Takes(one.now));
  one.ending.Drop();
  Check("what was put away comes back", one.Stays(200ms) == Card::NONE && one.At(65.0) == Card::NONE);
  Check("putting away the opening takes the next episode with it", one.At(2610.0) == Card::NEXT);
  Check("it stays over a scene after the credits", one.At(2662.0) == Card::NONE);
  Check("it does not come back in the last seconds", one.At(2675.0) == Card::NEXT);
  Check("an OK for that scene is taken", !one.ending.Takes(one.now));
  Check("it plays by itself without being asked to", !one.ending.GoesOn());
  Check("it is there when there is no time to choose it", one.At(2699.5) == Card::NONE);
  one.At(2675.0);
  one.ending.Drop();
  Check("the next one comes back after Back", one.At(2680.0) == Card::NONE && one.At(2610.0) == Card::NONE);
  one.Episode();
  Check("Back is for ever", one.At(70.0) == Card::INTRO && one.At(2610.0) == Card::NEXT);
  one.facts.free = false;
  Check("it is over something else", one.Stays(100ms) == Card::NONE);
  one.facts.free = true;
  Check("it does not come back after it", one.Stays(100ms) == Card::NEXT);
  Check("an OK for what was over it is taken", !one.ending.Takes(one.now));

  Watching none(Mode::NO);
  Check("it is offered to somebody who does not want it", none.At(70.0) == Card::NONE && none.At(2610.0) == Card::NONE);
  Watching last(Mode::GO_ON);
  last.facts.follows = false;
  Check("nothing is offered after the last one", last.At(2610.0) == Card::NONE && !last.ending.GoesOn());

  Watching other(Mode::GO_ON);
  other.At(2610.0);
  other.facts.other = true;
  other.Stays(100ms);
  other.facts.other = false;
  Check("two of them offer the same", other.Stays(100ms) == Card::NONE && !other.ending.GoesOn());
  other.Episode();
  other.facts.other = true;
  other.At(70.0);
  other.facts.other = false;
  Check("a button of an add-on over the opening takes the next episode with it",
        other.At(75.0) == Card::NONE && other.At(2610.0) == Card::NEXT);
}

void Alone()
{
  Watching one(Mode::GO_ON);
  Check("it goes on before the end", one.At(2000.0) == Card::NONE && !one.ending.GoesOn());
  Check("it does not go on", one.At(2670.0) == Card::NEXT && one.ending.GoesOn());
  Check("it does not go on when the clock reaches the length", one.At(LONG) == Card::NONE && one.ending.GoesOn());
  Check("nor when it goes past it", one.At(LONG + 0.2) == Card::NONE && one.ending.GoesOn());
  one.ending.ByItself();
  one.Episode();
  Check("it asks after one", one.At(2670.0) == Card::NEXT && one.ending.GoesOn());
  one.ending.ByItself();
  one.Episode();
  Check("nobody is asked after three", one.At(2670.0) == Card::STILL);
  Check("it goes on with nobody there", !one.ending.GoesOn());
  one.Touch();
  Check("it asks somebody who is there", one.Stays(1500ms) == Card::NEXT && one.ending.GoesOn());
  one.ending.ByItself();
  one.Episode();
  one.At(100.0);
  one.Touch();
  Check("a touch does not begin the count again", one.At(2670.0) == Card::NEXT);
  one.ending.ByItself();
  one.Episode();
  one.At(2670.0);
  one.ending.ByItself();
  one.Episode();
  one.At(2670.0);
  one.ending.ByItself();
  one.Episode();
  Check("the third one after it does not ask", one.At(2670.0) == Card::STILL);
  one.now += 60s;
  one.Touch();
  one.Episode();
  Check("one that was chosen is asked about", one.At(2670.0) == Card::NEXT && one.ending.GoesOn());

  Watching list(Mode::GO_ON);
  list.facts.listed = true;
  Check("a list that goes on by itself goes on twice", list.At(2670.0) == Card::NEXT && !list.ending.GoesOn());
  for (int i = 0; i < 4; ++i)
    list.ending.ByItself(), list.Episode(), list.At(2670.0);
  Check("it is asked whether anybody is there", list.At(2671.0) == Card::NEXT);
  Watching dropped(Mode::GO_ON);
  dropped.At(2610.0);
  dropped.ending.Drop();
  Check("it goes on after Back", dropped.At(2690.0) == Card::NONE && !dropped.ending.GoesOn());
}

void Near()
{
  Watching one(Mode::ASK);
  Check("it is looked for from the beginning", !one.ending.IsNear(2500.0));
  Check("it is looked for when it is too late", one.ending.IsNear(2515.0));
  one.ending.Know(FindMoments({}, LONG));
  Check("the credits without a chapter are looked for early", !one.ending.IsNear(2570.0) && one.ending.IsNear(2585.0));
  one.ending.Know({});
  Check("it is looked for in a clip", !one.ending.IsNear(100.0));
}
} // namespace

int main()
{
  Names();
  Places();
  Cards();
  Alone();
  Near();
  std::printf("Episode ending failures: %d/%d\n", failed, total);
  return failed ? 1 : 0;
}
