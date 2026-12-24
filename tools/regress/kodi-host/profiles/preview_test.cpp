/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "settings/HadesProfileOwner.h"

// Compiled with the in-memory film stores. Time and the display are synthetic.
// The profile selection, reads, output clock and callbacks come from Kodi.
namespace KODI::SETTINGS::PROFILES
{
struct CSetting {};
struct CProfilesSettings
{
  static void OnSettingChanged(const std::shared_ptr<const CSetting>& setting);
};
// SETTING_CHANGED
} // namespace KODI::SETTINGS::PROFILES

namespace DVBRIDGE
{
unsigned int current{};
unsigned int VideoNumber() { return current; }
} // namespace DVBRIDGE

namespace KODI::UTILS::PLAYBACK_SUMMARY
{
enum class State { READY, CHANGING };
} // namespace KODI::UTILS::PLAYBACK_SUMMARY

namespace
{
namespace V = KODI::SETTINGS::PROFILES::PREVIEW;
namespace I = KODI::UTILS::PLAYERINFO;
using Trial = V::Comparison;
using State = KODI::UTILS::PLAYBACK_SUMMARY::State;

struct Output
{
  V::CProfileOwner* m_profileOwner{};
  bool m_dvSignalling{true};
  bool m_dvMenus{};
  bool m_displayAsleep{};
  std::atomic<unsigned int> m_displayDeclaresGen{4};
  std::chrono::steady_clock::time_point m_dvPublishTime{};
  struct Handover
  {
    bool holds{true}, tunnel{}, low{};
    bool HoldsOutput() const { return holds; }
    bool HeldHdr10Tunnel() const { return tunnel; }
    bool HeldLowLatency() const { return low; }
  } m_outputHandover;
  struct Summary
  {
    State state{State::READY};
    State GetState() const { return state; }
  } m_playSummary;

  void Clock(uint64_t time)
  {
    const auto now = std::chrono::steady_clock::time_point{std::chrono::milliseconds{time}};
    // OUTPUT_CLOCK
  }
  void Next()
  {
    // NEW_MOVIE
  }
  void Change()
  {
    // OUTPUT_CHOICE
  }
  void Release()
  {
    // END_OUTPUT
  }
};

constexpr auto setting = "videoscreen.hadesdvbrighter";

struct Session
{
  inline static unsigned int source = 100;
  const unsigned int video{source += 10};
  I::CReaders home;
  std::shared_ptr<const I::ScopedRequest> reader{home.Acquire()};
  std::shared_ptr<const Trial::Grant> permission{std::make_shared<const Trial::Grant>()};
  Trial::Reading pictureNow;
  Output screen;
  uint64_t action{};

  Session()
  {
    D::current = video;
    P::enabled = true;
    P::example.assign(3, {});
    P::example[0].name = "Day";
    P::example[0].sets = {{setting, 2}};
    P::example[1].name = "Night";
    P::example[1].sets = {{setting, 1}};
    P::example[2].name = "Next";
    P::example[2].sets = {{"videoscreen.hadesdvllcurve", 1}};
    CSpecialProtocol::SetProfilePath("/test/");
    files.clear();
    Open(film, "/movies/");
    P::Facts facts;
    facts.kind = P::Kind::DV7;
    P::DecideFor(video, facts);
    pictureNow.reader = reader;
    pictureNow.permission = permission;
    pictureNow.signal = "dv";
    pictureNow.processing = {64566, 0, 64573, 0, 1};
    Capture(0);
    D::rereads = 0;
  }

  ~Session() { V::CheckOutput(0, 0, 0); }

  void Capture(uint64_t now)
  {
    uint64_t generation{};
    P::ChosenForFile(generation);
    pictureNow.context = {generation, video, 4, V::Rules()};
    pictureNow.current = P::DecisionOf(video);
    Sample(now);
  }

  void Sample(uint64_t now)
  {
    home.Finish(home.Begin(), true);
    pictureNow.revision = std::stoull(home.Read("hades.info.revision", {}));
    pictureNow.sample = std::stoull(home.Read("hades.info.sample", {}));
    pictureNow.stamp = now;
    pictureNow.shown = P::DecisionOf(video);
    pictureNow.settled = true;
  }

  bool Show(int slot = 2)
  {
    const auto before = V::Begin(pictureNow, slot, 1);
    if (!before)
      return false;
    action = V::Switch(pictureNow, 2, before->action, true);
    Sample(3);
    const auto after = V::Observe(pictureNow, 3);
    return action && after && after->preview && after->action == action &&
           after->alternate == slot;
  }

  bool Back() const
  {
    return !V::Active() && P::DecisionOf(video) == pictureNow.current &&
           !V::Observe(pictureNow, 5) && !V::Switch(pictureNow, 5, action, true);
  }
};

template<typename Change>
void Stop(Change change, const std::string& label)
{
  Session tv;
  const auto snapshot = files;
  const int before = writes;
  const bool preview = tv.Show();
  change(tv);
  Check(preview && tv.Back() && snapshot == files && writes == before && D::rereads == 2,
        label);
}

void Playing()
{
  Session tv;
  auto& r = tv.pictureNow;
  int current = -3;
  uint64_t revision{};
  std::optional<int> row;
  const auto list = P::ChoicesInUse(current, revision, row);
  const int before = writes;
  const auto snapshot = files;
  Check(list.size() == 3 && current == -1 && row == -1 && P::Override(setting, tv.video) == 2,
        "the initial automatic profile is visible");
  Check(!V::Begin(r, 0, 0) && !V::Begin(r, 4, 0) && !V::Begin(r, 1, 0) &&
            !V::Begin(r, 3, 0) && !V::Active() && !D::rereads,
        "no missing, identical or restart-only alternative");
  auto unauthorized = r;
  unauthorized.permission.reset();
  Check(!V::Begin(unauthorized, 2, 0) && !V::Active(), "a reader alone cannot start");
  auto old = r;
  ++old.context.account;
  Check(!V::Begin(old, 2, 0) && !V::Active(), "an older picker cannot start");
  old = r;
  ++old.context.rules;
  Check(!V::Begin(old, 2, 0) && !V::Active(), "a mismatched rule list cannot start");
  Check(tv.Show() && D::rereads == 1 && P::Override(setting, tv.video) == 1 && r.shown->forced &&
            r.shown->name == "Night" && !P::Override(setting, P::SETTINGS_SAVED),
        "the picture and the reader see the alternate and the saved comparison stays separate");
  Check(!V::Begin(r, 2, 4) && !V::Switch(unauthorized, 4, tv.action, false) &&
            !V::Observe(unauthorized, 4) && V::Active() && P::Override(setting, tv.video) == 1,
        "an unrelated reader cannot interrupt");
  uint64_t live{};
  const auto during = P::ChoicesInUse(current, live, row);
  Check(during == list && current == -1 && row == -1 && revision == live && !Choice() &&
            files == snapshot && writes == before,
        "preview does not edit the picker or the film and folder lists");
  tv.screen.Clock(500);
  Check(V::Active() && P::Override(setting, tv.video) == 1 && D::rereads == 1,
        "checking the output does not reapply the profile");
  const auto back = V::Switch(r, 600, tv.action, false);
  Check(back && !V::Observe(r, 600) && P::DecisionOf(tv.video) == r.current && D::rereads == 2,
        "withdraw before the first original picture is shown");
  tv.Sample(601);
  const auto view = V::Observe(r, 601);
  Check(view && !view->preview && view->action == back && files == snapshot && writes == before,
        "the original rule is confirmed by a fresh publication");
  const auto second = V::Switch(r, 602, back, true);
  tv.Sample(603);
  Check(second && V::Observe(r, 603) && !V::Switch(r, 604, tv.action, false) &&
            P::Override(setting, tv.video) == 1, "a stale restore cannot cancel the second preview");
  Check(P::ChooseForFile(none, revision) && !V::Active() && Choice() == none &&
            !P::Override(setting, tv.video) && !V::Switch(r, 605, second, false),
        "a direct movie choice wins and invalidates preview actions");
  tv.screen.Clock(900000);
  Check(P::DecisionOf(tv.video)->forced && P::DecisionOf(tv.video)->profile == -1 &&
            writes == before + 1 && files.at("/test/" + picture) == film + " -\n",
        "the only write is the explicit choice");
}

void Folders()
{
  Session tv;
  auto& r = tv.pictureNow;
  uint64_t generation = r.context.account;
  const P::Chosen night{false, "Night"};
  Check(P::ChooseForFile(night, generation, P::Scope::FOLDER), "start from folder selection");
  tv.Capture(0);
  const int before = writes;
  const auto snapshot = files;
  Check(r.current->byFolder && tv.Show(1) && P::Override(setting, tv.video) == 2,
        "compare against an inherited selection");
  tv.reader.reset();
  tv.screen.Clock(10);
  Check(tv.Back() && P::DecisionOf(tv.video)->byFolder && snapshot == files && before == writes,
        "restore the exact folder selection");
  tv.reader = tv.home.Acquire();
  r.reader = tv.reader;
  tv.Capture(0);
  Check(tv.Show(1) && P::ChooseForFile(none, generation, P::Scope::FOLDER) &&
            !V::Active() && P::DecisionOf(tv.video)->byFolder && !P::Override(setting, tv.video) &&
            !V::Switch(r, 100, tv.action, false), "a direct folder choice wins");
}

void Handoff()
{
  Session tv;
  Check(tv.Show(), "preview before a new film");
  Open(film);
  Check(tv.Back(), "reopening the same file withdraws the preview immediately");
  P::DecideFor(tv.video + 1, {});
  Check(P::DecisionOf(tv.video) == tv.pictureNow.current && P::Override(setting, tv.video) == 2,
        "previous pictures keep the original decision");
  Session newer;
  Check(newer.Show(), "preview before a second video");
  P::DecideFor(newer.video + 1, {});
  Check(newer.Back() && P::DecisionOf(newer.video) == newer.pictureNow.current,
        "the temporary choice cannot move to the second slot");
  Session same;
  const bool shown = same.Show();
  P::DecideFor(newer.video + 1, {});
  Check(shown && V::Active() && P::Override(setting, same.video) == 1,
        "a late decision for the previous video cannot alter the current preview");
  const auto choice = same.pictureNow.current;
  P::Facts playing;
  playing.kind = P::Kind::DV7;
  P::DecideFor(same.video, playing);
  Check(shown && !V::Active() && P::DecisionOf(same.video) != choice && P::Override(setting, same.video) == 2,
        "a new decision of the same video also takes priority");
  Session loading;
  P::switchDuringDecision = "/test/";
  Check(!V::Begin(loading.pictureNow, 2, 0) && P::switchDuringDecision.empty() && !V::Active(),
        "a profile switch during the lookup retires the request");
}

void Idle()
{
  Session tv;
  bool valid = tv.Show();
  for (uint64_t now = 503; now < 600002; now += 500)
  {
    tv.screen.Clock(now);
    tv.Sample(now);
    const auto view = V::Observe(tv.pictureNow, now);
    valid = valid && view && view->preview && view->warn == (now >= 570002);
  }
  tv.screen.Clock(600002);
  Check(valid && tv.Back() && D::rereads == 2, "observations cannot renew an idle preview");
}

} // namespace

int main()
{
  Playing();
  Folders();
  Handoff();
  Idle();
  Stop([](Session& tv) { tv.screen.Next(); }, "the next movie starts");
  Stop([](Session& tv) { tv.screen.Change(); }, "the viewer changes the output");
  Stop([](Session& tv) { tv.screen.Release(); }, "the output ends");
  Stop([](Session& tv) { ++tv.screen.m_displayDeclaresGen; tv.screen.Clock(500); },
       "an output change with the same model");
  Stop([](Session& tv) { ++D::current; tv.screen.Clock(500); }, "the displayed film changed");
  Stop([](Session& tv) { tv.screen.m_displayAsleep = true; tv.screen.Clock(500); }, "sleep");
  Stop([](Session& tv) { tv.screen.m_dvSignalling = false; tv.screen.Clock(500); }, "DV ends");
  Stop([](Session& tv) { tv.screen.m_dvMenus = true; tv.screen.Clock(500); }, "menus");
  Stop([](Session& tv) { tv.screen.m_outputHandover.low = true; tv.screen.Clock(500); },
       "low latency");
  Stop([](Session& tv) { tv.screen.m_outputHandover.tunnel = true; tv.screen.Clock(500); },
       "HDR10 tunnel");
  Stop([](Session& tv) { tv.screen.m_outputHandover.holds = false; tv.screen.Clock(500); },
       "released display");
  Stop([](Session& tv) { tv.screen.m_playSummary.state = State::CHANGING; tv.screen.Clock(500); },
       "the stable picture changes");
  Stop([](Session& tv) { tv.permission.reset(); tv.screen.Clock(500); }, "grant withdrawn");
  Stop([](Session& tv) { tv.home.Clear(); tv.screen.Clock(500); }, "Home reset");
  Stop([](Session& tv) { tv.screen.Clock(1503); }, "the owner stops sending fresh samples");
  Stop([](Session& tv) { P::enabled = false; tv.screen.Clock(500); }, "profiles disabled");
  Stop([](Session& tv) { CSpecialProtocol::SetProfilePath("/test/"); tv.screen.Clock(500); },
       "the same profile directory reopened");
  Stop([](Session&) { P::CProfilesSettings::OnSettingChanged(std::make_shared<P::CSetting>()); },
       "a local setting changed");
  std::printf("PROFILE PREVIEW %s (%d failed)\n", failed ? "FAILED" : "PASSED", failed);
  return failed ? 1 : 0;
}
