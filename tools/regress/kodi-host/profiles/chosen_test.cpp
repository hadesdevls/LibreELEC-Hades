/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  chosen_test.cpp: the picture profile chosen by hand for a film (xbmc/settings/HadesProfiles.h: ForcedOf(),
 *  CChosenMemory, Decide() with NO_PROFILE), run: a profile kept by its name, not its place, and a choice whose
 *  profile is gone left to the conditions, and said; "none" a real choice, nothing while the profiles are off, and
 *  said in kodi.log; the memory of the films read strictly (keys of 64 lowercase hexadecimal digits, a name written
 *  only as the profiles write it, no longer than theirs, a film once), the most recent first, "automatic" forgetting
 *  the film, the same choice again not written again, and 1000 films at most. Built against the Kodi tree under test
 *  (-I <tree>/xbmc). Prints FAIL lines and "ALL PASSED: n of n" last.
 */

#include "settings/HadesProfiles.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace P = KODI::SETTINGS::PROFILES;

static int g_checks = 0;
static int g_failed = 0;

static void Need(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failed;
    std::printf("FAIL: %s\n", what.c_str());
  }
  else
    std::printf("ok: %s\n", what.c_str());
}

static std::map<std::string, int> g_now{{"videoscreen.hadesdvcm40", 0}, {"videoscreen.hadesdvexpand", 0}};
static bool Valid(const std::string&, int value)
{
  return value >= 0 && value <= 4;
}
static std::optional<int> Now(const std::string& id)
{
  const auto it = g_now.find(id);
  return it == g_now.end() ? std::nullopt : std::optional<int>(it->second);
}

// the key of a film: 64 lowercase hexadecimal digits, n in the last of them
static std::string Key(unsigned int n)
{
  char text[65];
  std::snprintf(text, sizeof(text), "%064x", n);
  return text;
}

static size_t Read(const std::string& text)
{
  P::CChosenMemory memory;
  memory.Parse(text);
  return memory.Size();
}

static P::Chosen Name(const std::string& name)
{
  return P::Chosen{false, name};
}

// A repeatable key for each rule under test. Kodi uses its digest of the same single-rule text.
static std::vector<std::string> g_rules;
static unsigned int g_lookups = 0;
static std::string Variant(const P::Profile& profile)
{
  ++g_lookups;
  const auto text = P::Serialize({profile});
  auto it = std::find(g_rules.begin(), g_rules.end(), text);
  if (it == g_rules.end())
  {
    g_rules.push_back(text);
    return Key(g_rules.size());
  }
  return Key(1 + (it - g_rules.begin()));
}

static void CheckNamesakes()
{
  auto profiles = P::Parse("v1;Night,any,*,*,videoscreen.hadesdvcm40=1;"
                           "Night,any,*,*,videoscreen.hadesdvcm40=2;"
                           "Day,any,*,*,videoscreen.hadesdvcm40=3").value();
  int selected = 100;
  const auto choices = P::ManualChoices(profiles, Name("Night"), Variant, selected);
  Need(choices.size() == 3 && selected == 0, "a name alone still picks the first matching profile");
  Need(choices.size() == 3 && choices[2] == Name("Day") && g_lookups == 2,
       "only namesakes need a second key");
  // Build the expected choices independently. A faulty menu must not skip the file checks.
  const P::Chosen first{false, "Night", Variant(profiles[0])};
  const P::Chosen second{false, "Night", Variant(profiles[1])};
  Need(!(first == second) && choices == std::vector<P::Chosen>{first, second, Name("Day")},
       "two different profiles with one name are separate choices");
  Need(P::ManualChoices(profiles, second, Variant, selected) == choices && selected == 1,
       "the menu highlights the chosen profile, even when another has the same name");
  P::CChosenMemory saved;
  const std::string film = Key(20);
  Need(saved.Keep(film, first) && saved.Keep(film, second), "switch between two namesakes");
  Need(saved.Text() == film + " @" + second.variant + "=Night\n", "one unambiguous entry per film");
  P::CChosenMemory reopened;
  reopened.Parse(saved.Text());
  const auto choice = reopened.Find(film);
  Need(choice == second && !reopened.Keep(film, second), "read back without an extra write");
  const int forced = P::ForcedOf(choice, profiles, nullptr, Variant);
  Need(forced == 1, "the second profile can be chosen by hand");
  const auto result = P::Decide(P::Facts{}, profiles, true, Valid, Now, forced);
  Need(result.forced && P::ValueFor(result, "videoscreen.hadesdvcm40") == 2,
       "the picture uses the setting of the row selected");
  std::swap(profiles[0], profiles[1]);
  profiles[2].video.width = 3840;
  Need(P::ForcedOf(choice, profiles, nullptr, Variant) == 0, "move a rule and change a different rule");
  profiles.erase(profiles.begin() + 1);
  Need(P::ForcedOf(choice, profiles, nullptr, Variant) == 0, "the chosen rule remains as the only one");
  Need(P::ForcedOf(first, profiles, nullptr, Variant) == -1,
       "a removed rule cannot redirect a film to its namesake");
  profiles.front().sets.front().value = 4;
  std::string why;
  Need(P::ForcedOf(choice, profiles, &why, Variant) == -1 && !why.empty(),
       "a missing variant goes back to automatic with a reason");
  g_lookups = 0;
  const auto unique = P::ManualChoices(profiles, Name("Day"), Variant, selected);
  Need(unique.size() == 2 && selected == 1 && !g_lookups,
       "existing unique names use no additional keys");
  profiles.insert(profiles.begin(), P::Profile(profiles.front()));
  const auto folded = P::ManualChoices(profiles, Name("Day"), Variant, selected);
  Need(folded.size() == 2 && selected == 1 && folded[1] == Name("Day"),
       "an identical rule appears once and the next row keeps its selection");
  P::ManualChoices(profiles, std::nullopt, Variant, selected);
  Need(selected == -1, "the menu preserves automatic");
  P::ManualChoices(profiles, P::Chosen{true, {}}, Variant, selected);
  Need(selected == P::NO_PROFILE, "the menu preserves none");

  const auto invalid = [&](const std::string& payload) { return Read(film + " " + payload + "\n") == 0; };
  Need(invalid("@" + std::string(64, 'g') + "=Night"), "reject a non-hex profile key");
  Need(invalid("@" + Key(1).substr(1) + "=Night") && invalid("@" + Key(1) + "0=Night"),
       "reject short and long profile keys");
  Need(invalid("@" + Key(1) + "-") && invalid("@" + Key(1) + "=") &&
           invalid("@" + Key(1) + "=Night%00") && invalid("@" + Key(1) + "=%5Btag%5D"),
       "a key requires a valid name");
  Need(!reopened.Keep(film, P::Chosen{false, "Night", "short"}) &&
           !reopened.Keep(film, P::Chosen{true, {}, Key(1)}) && reopened.Find(film) == second,
       "invalid choices cannot replace the saved preference");
  P::CChosenMemory accents;
  auto named = second;
  named.name = "Noche = @ \xC3\xB1";
  const bool kept = accents.Keep(film, named);
  accents.Parse(accents.Text());
  Need(kept && accents.Find(film) == named, "an encoded name is independent of its variant");
  Need(reopened.Keep(film, std::nullopt) && !reopened.Find(film), "automatic forgets the chosen variant");
}

int main()
{
  CheckNamesakes();
  const std::vector<P::Profile> list =
      *P::Parse("v1;Films,dv,*,*,videoscreen.hadesdvcm40=2;Night,any,*,*,videoscreen.hadesdvexpand=1");
  const std::vector<P::Profile> moved =
      *P::Parse("v1;Night,any,*,*,videoscreen.hadesdvexpand=1;Films,dv,*,*,videoscreen.hadesdvcm40=2");

  // ---- the profile chosen: by its name
  Need(P::ForcedOf(std::nullopt, list) == -1, "nothing chosen: the video is decided by the conditions");
  Need(P::ForcedOf(P::Chosen{true, {}}, list) == P::NO_PROFILE, "\"none\" chosen: no profile");
  Need(P::ForcedOf(Name("Night"), list) == 1, "a profile chosen: the one of that name");
  Need(P::ForcedOf(Name("Night"), moved) == 0, "... moved in the list, it is still the one chosen");
  {
    std::string why;
    Need(P::ForcedOf(Name("Gone"), list, &why) == -1 && why.find("\"Gone\", is no longer there") != std::string::npos,
         "a profile chosen that was renamed or removed: decided by the conditions, and said why");
  }

  // ---- the decision with it
  {
    const P::Facts f = [] {
      P::Facts facts;
      facts.kind = P::Kind::DV8;
      facts.peak = 1000;
      facts.peakFrom = "rpu";
      return facts;
    }();
    const P::Decision none = P::Decide(f, list, true, Valid, Now, P::NO_PROFILE);
    Need(none.profile < 0 && none.forced && none.applied.empty() && !P::ValueFor(none, "videoscreen.hadesdvcm40"),
         "\"none\" chosen: no profile and nothing given, though a profile is for the video");
    Need(!P::Decide(f, list, false, Valid, Now, P::NO_PROFILE).forced &&
             P::Decide(f, list, false, Valid, Now, 1).profile < 0,
         "with the profiles off, nothing chosen by hand counts");
    Need(P::LogLine(f, none).find("no profile, as chosen for it by hand (2 profiles); every setting is its own") !=
             std::string::npos,
         "kodi.log says that no profile was chosen for it by hand");
    const P::Decision night = P::Decide(f, list, true, Valid, Now, P::ForcedOf(Name("Night"), list));
    Need(night.profile == 1 && night.forced && P::ValueFor(night, "videoscreen.hadesdvexpand") == 1 &&
             !P::ValueFor(night, "videoscreen.hadesdvcm40"),
         "a profile chosen by its name applies in place of the first that the video meets");
  }

  // ---- the memory of the films: read strictly
  {
    const std::string text = Key(1) + " -\n" + Key(2) + " =" + P::DETAIL::Encode("Proyector \xC3\xB1") + "\n";
    P::CChosenMemory memory;
    memory.Parse(text);
    Need(memory.Size() == 2 && memory.Text() == text, "the memory is read whole and written back the same");
    Need(memory.Find(Key(1)) && memory.Find(Key(1))->none && memory.Find(Key(2)) &&
             memory.Find(Key(2))->name == "Proyector \xC3\xB1" && !memory.Find(Key(3)),
         "... what is kept for each film, and nothing for another");
  }
  {
    std::string upper = Key(0xabc);
    for (char& c : upper)
      c = c == 'a' ? 'A' : c == 'b' ? 'B' : c == 'c' ? 'C' : c;
    Need(Read(upper + " -\n") == 0 && Read(Key(1).substr(1) + " -\n") == 0 && Read(Key(1) + "0 -\n") == 0 &&
             Read("g" + Key(1).substr(1) + " -\n") == 0 && Read(Key(1) + "\t-\n") == 0,
         "a line whose key is not 64 lowercase hexadecimal digits and a space is left out");
    Need(Read(Key(1) + " \n") == 0 && Read(Key(1) + " =\n") == 0 && Read(Key(1) + " x\n") == 0 &&
             Read(Key(1) + " -x\n") == 0 && Read(Key(1) + " =Films%2\n") == 0,
         "a line that says neither \"none\" nor a name is left out");
    Need(Read(Key(1) + " =%41bc\n") == 0, "a name written another way than the profiles write it is left out");
    Need(Read(Key(1) + " =Night%5B2%5D\n") == 0, "a name with [ or ], which no profile has, is left out");
    Need(Read(Key(1) + " =" + std::string(P::MAX_NAME + 1, 'x') + "\n") == 0 &&
             Read(Key(1) + " =" + std::string(P::MAX_NAME, 'x') + "\n") == 1,
         "a name longer than a profile's is left out");
    P::CChosenMemory twice;
    twice.Parse(Key(1) + " -\n" + Key(1) + " =Films\n");
    Need(twice.Size() == 1 && twice.Find(Key(1)) && twice.Find(Key(1))->none,
         "a film said twice: the first line, the most recent, counts");
    std::string many;
    for (unsigned int i = 0; i < 1005; ++i)
      many += Key(i) + " -\n";
    P::CChosenMemory full;
    full.Parse(many);
    Need(full.Size() == P::CChosenMemory::LIMIT && full.Find(Key(0)) && !full.Find(Key(1004)),
         "past 1000 films, the oldest lines are not read");
  }

  // ---- the memory of the films: kept
  {
    P::CChosenMemory memory;
    Need(memory.Keep(Key(1), P::Chosen{true, {}}) && memory.Keep(Key(2), Name("A")) &&
             memory.Text() == Key(2) + " =A\n" + Key(1) + " -\n",
         "the films kept, the most recent first");
    Need(memory.Keep(Key(1), Name("B")) && memory.Size() == 2 && memory.Text().rfind(Key(1) + " =B\n", 0) == 0,
         "a film chosen for again: first, and once");
    Need(!memory.Keep(Key(1), Name("B")), "the same choice again: nothing to write");
    Need(memory.Keep(Key(1), std::nullopt) && !memory.Find(Key(1)) && memory.Size() == 1 &&
             !memory.Keep(Key(1), std::nullopt),
         "\"automatic\": the film forgotten (and nothing to write once it is)");
    P::CChosenMemory fresh;
    P::CChosenMemory brackets;
    Need(!brackets.Keep(Key(3), Name("[B]A")) && brackets.Size() == 0, "a name with [ or ] is not kept");
    Need(!fresh.Keep("not-a-key", Name("A")) && !fresh.Keep(Key(3), Name(std::string(P::MAX_NAME + 1, 'x'))) &&
             !fresh.Keep(Key(3), Name("")) && fresh.Size() == 0,
         "a key or a name that could not be read back is not kept");
    P::CChosenMemory full;
    for (unsigned int i = 100; i <= 1100; ++i)
      full.Keep(Key(i), Name("A"));
    Need(full.Size() == P::CChosenMemory::LIMIT && !full.Find(Key(100)) && full.Find(Key(1100)),
         "past 1000 films, the oldest is forgotten");
  }

  if (g_failed)
    std::printf("NOT ALL PASSED: %d of %d failed\n", g_failed, g_checks);
  else
    std::printf("ALL PASSED: %d of %d\n", g_checks, g_checks);
  return g_failed ? 1 : 0;
}
