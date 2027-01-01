// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// What is only tried in a video, from the page of Hades: the rules (settings/HadesProfileTrial.h), and their place in
// Kodi, where nothing may be saved, another film or account may never get it, and a comparison at the TV goes first.
// (after filmfiles_test.cpp: trial_gen.py)

namespace
{
namespace T = P::TRIAL;
const std::string CM40 = "videoscreen.hadesdvcm40", CURVE = "videoscreen.hadesdvsdrcurve";


//! What the film that plays has for a setting: its profile, what is tried, or the setting (0 in this test)
int Has(const std::string& id)
{
  const auto& decision = P::g_kept[0].decision;
  return (decision ? P::ValueFor(*decision, id) : std::nullopt).value_or(0);
}

void Rules()
{
  const auto saved = [](const std::string& id) -> std::optional<int> { return id == CURVE ? 3 : 0; };
  auto own = std::make_shared<P::Decision>();
  own->on = true;
  own->profile = 0;
  own->name = "Warm";
  own->applied = {{CM40, 4, 0}};
  const T::CTrial::Choice base = own;
  T::CTrial trial;
  const auto same = trial.Put(base, {{CM40, 4}, {CURVE, 3}}, saved);
  Check(same == base && !trial.Shows() && !trial.Active(), "rules: what the video has already is not a trial");
  const auto shown = trial.Put(base, {{CM40, 2}, {CURVE, 5}}, saved);
  Check(shown->applied.size() == 2 && *P::ValueFor(*shown, CM40) == 2 && *P::ValueFor(*shown, CURVE) == 5 &&
            shown->applied[0].was == 0 && shown->applied[1].was == 3 && shown->trial && shown->name == "Warm" &&
            own->applied.size() == 1 && own->applied[0].value == 4 && !own->trial,
        "rules: over the profile and the settings, which stay as they are");
  Check(*P::ValueFor(*trial.Put(base, {{CURVE, 1}}, saved), CURVE) == 1 && trial.Values().size() == 2,
        "rules: another value in the place of the last");
  Check(trial.Hold(true, base, saved) == base && trial.Held() && !trial.Hold(true, base, saved),
        "rules: held, the video of before");
  Check(*P::ValueFor(*trial.Hold(false, base, saved), CURVE) == 1 && !trial.Held(), "rules: let go, what is tried again");
  auto decided = std::make_shared<P::Decision>(*own);
  decided->name = "Cool";
  decided->applied = {{CM40, 2, 0}};
  const auto over = trial.Rebase(decided, saved);
  Check(over->name == "Cool" && *P::ValueFor(*over, CURVE) == 1 && trial.Values() == std::vector<P::Set>{{CURVE, 1}} &&
            trial.Base() == decided,
        "rules: decided again, what the new profile gives by itself is not tried any longer");
  Check(trial.Put(base, {{CURVE, 3}}, saved) == decided && !trial.Shows(), "rules: back by hand, and the trial is over");
  const auto without = trial.Hold(true, base, saved);
  Check(without && without->applied.empty() && !without->trial && trial.Hold(false, base, saved) == base && !trial.Shows(),
        "rules: held with nothing tried, the video without its profile");
  Check(!trial.Hold(true, std::make_shared<P::Decision>(), saved) && !trial.Shows(),
        "rules: held with no profile either, nothing");
  trial.Put(base, {{CURVE, 1}}, saved);
  Check(trial.End() == base && !trial.Shows() && !trial.Active() && !trial.End(), "rules: the end gives the video its own");
}

void InKodi()
{
  P::Facts facts;
  facts.kind = P::Kind::HDR10;
  const auto play = [&](const std::string& key, unsigned int video)
  {
    Open(key);
    P::DecideFor(video, facts);
  };
  const auto two = P::saved;
  CSpecialProtocol::SetProfilePath("/trial/");
  Open(film);
  Check(!T::State().can && !T::Put({{CURVE, 5}}) && !T::Own(CURVE).value_or(0), "nothing decided yet: nothing to try it in");
  P::DecideFor(80, facts);
  const auto before = P::g_kept[0].decision;
  const auto clean = files;
  D::told = 0;
  D::toldUnderLock = false;
  Check(T::State().can && Has(CM40) == 4 && T::Put({{CM40, 1}, {CURVE, 5}}) && Has(CM40) == 1 && Has(CURVE) == 5 && D::told == 1 &&
            !D::toldUnderLock,
        "the film that plays has them, and the output is told, with nothing locked");
  Check(T::Own(CM40) == 4 && T::Own(CURVE) == 0 && T::State().values.size() == 2 && !T::Own("videoscreen.screenmode"),
        "what it has without them can be asked");
  Check(*P::Override(CM40.c_str(), P::SETTINGS_SAVED) == 4 && !P::Override(CURVE.c_str(), P::SETTINGS_SAVED) &&
            *P::Override(CURVE.c_str(), 80) == 5 && !P::Override(CURVE.c_str(), 81),
        "the picture of before beside it is the one without them");
  P::Profile another;
  another.sets.push_back({CURVE, 7});
  {
    const P::CAsIf as(another);
    Check(*P::Override(CURVE.c_str(), 80) == 7 && !P::Override(CM40.c_str(), 80) && *P::Override(CM40.c_str(), P::SETTINGS_SAVED) == 4 &&
              Has(CURVE) == 5 && D::told == 1,
          "another profile can be asked about, and nothing of the picture changes");
  }
  Check(*P::Override(CURVE.c_str(), 80) == 5 && *P::Override(CM40.c_str(), 80) == 1, "and no longer than that");
  Check(!T::Put({{CURVE, 2}, {"videoscreen.screenmode", 1}}) && Has(CURVE) == 5 && D::told == 1,
        "one that is not of the picture: none of them");
  Check(files == clean && P::saved == two && !Choice(), "nothing is saved, nor chosen for the film");
  Check(T::Hold(true) && P::g_kept[0].decision == before && T::State().held && T::Hold(true) && D::told == 2 && T::Hold(false) &&
            Has(CURVE) == 5,
        "held, the one of before; let go, what is tried");

  Choose(cool);
  Check(P::g_kept[0].decision->name == "Cool" && Has(CM40) == 1 && Has(CURVE) == 5 && T::Own(CM40) == 2,
        "another profile chosen for the film: what is tried stays over it");
  Choose({});
  T::End("test");
  Check(P::g_kept[0].decision->name == "Warm" && Has(CM40) == 4 && !P::g_kept[0].decision->trial && T::State().values.empty() &&
            !P::Override(CM40.c_str(), P::SETTINGS_SAVED),
        "the end: its own again");
  const int told = D::told;
  T::End("test");
  Check(D::told == told && !T::Hold(false), "ended once");

  T::Put({{CURVE, 5}});
  play(other, 81);
  Check(Has(CURVE) == 0 && T::State().values.empty() && T::State().can, "another film never gets it");
  play(film, 82);
  Check(Has(CURVE) == 0, "nor the same one another time");
  T::Put({{CURVE, 5}});
  CSpecialProtocol::SetProfilePath("/somebody/");
  Check(!T::CanKeepInProfile() && T::KeepInProfile() == T::Kept::NO && P::saved == two,
        "nor from the page once another account is in: no change to its profiles");
  Check(!T::State().can && !T::Put({{CURVE, 1}}) && !T::Hold(true), "nor from the page once another account is in");
  CSpecialProtocol::SetProfilePath("/trial/");
  play(film, 83);

  T::Put({{CURVE, 5}});
  size_t now = 0;
  uint64_t revision = 0;
  P::COMPARE::Choices(now, revision);
  P::COMPARE::Begin(cool, none, revision, P::COMPARE::Route::UNKNOWN);
  Check(P::COMPARE::Active() && T::State().values.empty() && !T::State().can && !T::Put({{CURVE, 5}}) && !T::Hold(true) &&
            Has(CURVE) == 0,
        "two profiles compared at the TV: what is tried is over, and nothing is tried meanwhile");
  P::COMPARE::End("test");

  // ---- kept
  Check(T::KeepInProfile() == T::Kept::NO && T::KeepAsNew("Mine") == T::Kept::NO && P::saved == two, "nothing tried: nothing to keep");
  T::Put({{CM40, 1}, {CURVE, 5}});
  P::refuse = true;
  Check(T::KeepInProfile() == T::Kept::FULL && T::KeepAsNew("Mine") == T::Kept::FULL && T::State().values.size() == 2,
        "what is not saved is said, and is still tried");
  P::refuse = false;
  std::swap(P::saved[0], P::saved[1]);
  const auto turned = P::saved;
  Check(T::KeepInProfile() == T::Kept::NO && P::saved == turned, "the profiles changed at the TV meanwhile: not in another");
  P::saved = two;
  Check(T::KeepInProfile() == T::Kept::YES && P::saved.size() == 2 && P::saved[1] == two[1] &&
            P::saved[0].sets == std::vector<P::Set>{{CM40, 1}, {CURVE, 5}} && P::saved[0].name == "Warm" && Has(CM40) == 1 &&
            Has(CURVE) == 5 && !P::g_kept[0].decision->trial && T::State().values.empty(),
        "in its profile: the values of it, no other profile, and the film has them by itself");

  P::saved = two;
  play(film, 84);
  T::Put({{CURVE, 5}});
  Check(T::KeepAsNew("Cool") == T::Kept::NAME && T::KeepAsNew("a[b]") == T::Kept::NAME && T::KeepAsNew("") == T::Kept::NAME && T::KeepAsNew("a\nb") == T::Kept::NAME &&
            P::saved == two,
        "a name that is another's, or that none may have");
  P::saved.resize(P::MAX_PROFILES, two[1]);
  Check(T::KeepAsNew("Mine") == T::Kept::FULL && P::saved.size() == P::MAX_PROFILES, "no room for one more");
  P::saved = two;
  const auto writtenBefore = files;
  Check(T::KeepAsNew("Mine") == T::Kept::YES && P::saved.size() == 3 && P::saved[0] == two[0] && P::saved[1] == two[1] &&
            P::saved[2].name == "Mine" && P::saved[2].format == P::Format::HDR10 &&
            P::saved[2].sets == std::vector<P::Set>{{CM40, 4}, {CURVE, 5}},
        "a profile of its own: what is seen, for videos of this format, after the others");
  Check(P::g_kept[0].decision->name == "Mine" && P::g_kept[0].decision->forced && !P::g_kept[0].decision->trial &&
            Choice() == std::optional<P::Chosen>{{false, "Mine", {}}} && files != writtenBefore && T::State().values.empty(),
        "and this film has it, by its name");

  Choose({});
  P::saved = two;
  P::enabled = false;
  play(other, 85);
  const bool off = P::g_kept[0].decision->profile < 0;
  T::Put({{CURVE, 5}});
  const bool tried = Has(CURVE) == 5;
  Check(off && tried && T::KeepAsNew("First") == T::Kept::YES && P::enabled && P::g_kept[0].decision->name == "First",
        "with the profiles off: they can be tried anyway, and one kept puts them on");
  P::saved = two;

  // ---- each kind of video, its own format
  unsigned int video = 90;
  for (const auto& [kind, format] : {std::pair{P::Kind::DV7, P::Format::DV}, std::pair{P::Kind::HDR10PLUS, P::Format::HDR10PLUS},
                                     std::pair{P::Kind::HLG, P::Format::HLG}, std::pair{P::Kind::SDR, P::Format::SDR}})
  {
    Choose({});
    P::saved = two;
    facts.kind = kind;
    play(other, video++);
    Check(T::Put({{CURVE, 5}}) && T::KeepAsNew("Its own") == T::Kept::YES && P::saved.size() == 3 && P::saved[2].format == format,
          "a profile of its own, for the kind of video that it is made from");
  }
  Choose({});
  P::saved = two;
}

// Different rules can share a name. The row must still contain the rule that
// supplied the picture, both before keeping a drawing and at the actual save.
void KeepNamesakes()
{
  CSpecialProtocol::SetProfilePath("/namesakes/");
  P::Facts facts;
  facts.kind = P::Kind::HDR10;
  auto names = P::TwoProfiles();
  names[1].name = names[0].name;
  const std::vector<P::Set> values{{CM40, 1}, {CURVE, 5}};
  const auto clean = files;
  unsigned int video = 100;
  const auto start = [&]()
  {
    T::End("test");
    P::saved = names;
    Open(film);
    P::DecideFor(video++, facts);
    return !T::CanKeepInProfile() && Has(CM40) == 4 && T::Put(values) && T::CanKeepInProfile();
  };
  const auto reject = [&](const std::vector<P::Profile>& changed, const std::string& reason)
  {
    const bool ready = start();
    const auto pictureBefore = P::g_kept[0].decision;
    const int told = D::told;
    P::saved = changed;
    const bool allowed = T::CanKeepInProfile();
    const auto result = T::KeepInProfile();
    Check(ready && !allowed && result == T::Kept::NO && P::saved == changed && files == clean &&
              T::State().values == values && Has(CM40) == 1 && Has(CURVE) == 5 &&
              P::g_kept[0].decision == pictureBefore && D::told == told,
          "namesakes: " + reason);
  };
  reject({names[1], names[0]}, "moved");
  reject({names[1]}, "deleted");
  reject({}, "missing row");
  auto edited = names;
  edited[0].video.width = 3840;
  reject(edited, "changed condition");
  edited = names;
  edited[0].sets[0].value = 3;
  reject(edited, "changed setting");

  P::saved = names;
  auto expected = names;
  expected[0].sets = values;
  Check(T::CanKeepInProfile() && T::KeepInProfile() == T::Kept::YES && P::saved == expected &&
            files == clean && T::State().values.empty() && !T::CanKeepInProfile() &&
            Has(CM40) == 1 && Has(CURVE) == 5,
        "in its profile: restoring the rule lets the same trial update only that row");
}
} // namespace

int main()
{
  Rules();
  InKodi();
  KeepNamesakes();
  std::printf("%s: %d failed of %d\n", failed ? "FAILED" : "PASSED", failed, checks);
  return failed ? 1 : 0;
}
