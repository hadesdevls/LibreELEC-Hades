/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Exercise the TV's temporary profile decision with the actual detail
 *  publisher and an in-memory player. Nothing is written to the movie.
 */

#include "utils/PlayerInfoComparison.h"

#include <cstdio>
#include <string>
#include <vector>

namespace P = KODI::SETTINGS::PROFILES;
namespace I = KODI::UTILS::PLAYERINFO;
using Trial = I::CProfileComparison;
using enum Trial::Action;
using enum Trial::Availability;

static int checks;
static int failures;
static void Check(bool ok, const char* label)
{
  ++checks;
  if (!ok)
  {
    std::printf("FAIL: %s\n", label);
    ++failures;
  }
  else
    std::printf("ok: %s\n", label);
}

struct TV
{
  I::CReaders home;
  std::shared_ptr<const I::ScopedRequest> reader{home.Acquire()};
  std::shared_ptr<const Trial::Grant> grant{std::make_shared<const Trial::Grant>()};
  P::Facts facts;
  std::vector<P::Profile> profiles{3};
  Trial::Reading r;
  Trial::Choice alternate;

  TV()
  {
    facts.kind = P::Kind::DV7;
    facts.video = {3840, 2160, 23976, P::Scan::PROGRESSIVE};
    facts.display = {false, 123, 456, "Private display"};
    for (auto& p : profiles)
      p.name = "Private duplicate";
    profiles[0].format = P::Format::HDR10;
    profiles[0].sets = {{"videoscreen.hadesdvbrighter", 1}};
    profiles[1].format = P::Format::DV7;
    profiles[1].video = facts.video;
    profiles[1].sets = {{"videoscreen.hadesdvbrighter", 2}};
    profiles[2].sets = {{"videoscreen.hadesdvhdr10curve", 1}};
    r.context = {21, 45, 8, 52};
    r.current = Choose(-1);
    r.permission = grant;
    r.reader = reader;
    r.processing = {64566, 0, 64573, 0, 1};
    r.signal = "dv";
    alternate = Choose(0);
    Publish(0, r.current);
  }

  Trial::Choice Choose(int index, bool folder = false) const
  {
    auto decision = P::Decide(
        facts, profiles, true,
        [](const std::string& key, int value) {
          return P::IsProfileSetting(key) && value >= 0 && value <= 2;
        },
        [](const std::string&) { return std::optional<int>{0}; }, index);
    decision.byFolder = folder;
    return std::make_shared<const P::Decision>(std::move(decision));
  }

  void Publish(uint64_t now, const Trial::Choice& shown)
  {
    home.Finish(home.Begin(), true);
    r.revision = std::stoull(home.Read("hades.info.revision", {}));
    r.sample = std::stoull(home.Read("hades.info.sample", {}));
    r.stamp = now;
    r.settled = true;
    r.shown = shown;
  }

  std::string Picture() const
  {
    return I::PictureDetails("dolbyvision", false, 7, 0, "FEL", 3840, 2160, 24000.0 / 1001.0,
                             r.processing, r.signal, 24000.0 / 1001.0, r.shown.get());
  }

  uint64_t Preview(Trial& trial, uint64_t now)
  {
    const auto before = trial.Read(r, now);
    const auto ticket = trial.Request(r, now, before ? before->action : 0, PREVIEW);
    Publish(now, trial.Resolve(r, now));
    return ticket;
  }
};

static void Playback()
{
  TV tv;
  auto& r = tv.r;
  const auto original = r.current;
  const auto details = tv.Picture();
  Check(details == "1|dv:7:0:FEL:3840:2160:23976|64566:0:64573:0|dv:1:23976|"
                   "auto:2:3:dv7:3840:2160:1:23976:0:0:0",
        "the viewer gets the automatic rule without private data");
  Trial trial(r, tv.alternate, 0);
  const auto a = trial.Read(r, 0);
  Check(a && a->original == 2 && a->alternate == 1 && !a->pending && !a->preview, "TV selection");
  const uint64_t initial = a ? a->action : 0;
  Check(!trial.Request(r, 1, initial, PROPOSE) && !trial.AcceptOnTV(r, 1, initial),
        "no proposal before preview");
  const auto b = trial.Request(r, 2, initial, PREVIEW);
  Check(b && b != initial && trial.Resolve(r, 2) == tv.alternate, "select B");
  Check(!trial.Read(r, 2) && !trial.Request(r, 3, b, PROPOSE), "no confirmation before display");
  tv.Publish(4, original);
  Check(!trial.Read(r, 4), "the old decision still on screen");
  tv.Publish(5, trial.Resolve(r, 5));
  const auto view = trial.Read(r, 5);
  Check(view && view->action == b && view->preview && !view->pending, "B confirmed by sample");
  Check(tv.Picture() == "1|dv:7:0:FEL:3840:2160:23976|64566:0:64573:0|dv:1:23976|manual:1:3",
        "the viewer gets the same video with the manual rule");
  Check(r.current == original && P::ValueFor(*r.shown, "videoscreen.hadesdvbrighter") == 1 &&
            P::ValueFor(*r.current, "videoscreen.hadesdvbrighter") == 2,
        "two identically named rules have separate values");
  Check(!trial.Request(r, 6, initial, RESTORE) && !trial.AcceptOnTV(r, 6, b),
        "late command and unrequested confirmation refused");
  const auto offer = trial.Request(r, 6, b, PROPOSE);
  const auto proposed = trial.Read(r, 6);
  Check(offer && proposed && proposed->pending && r.current == original &&
            !trial.AcceptOnTV(r, 6, b) && !trial.Request(r, 6, offer, PROPOSE),
        "proposal is not a save");
  const auto undo = trial.Request(r, 7, offer, RESTORE);
  Check(undo && !trial.AcceptOnTV(r, 7, offer) && !trial.Read(r, 7), "cancel pending save");
  tv.Publish(8, trial.Resolve(r, 8));
  const auto reverted = trial.Read(r, 8);
  Check(reverted && reverted->action == undo && !reverted->preview && !reverted->pending &&
            r.shown == original && tv.Picture() == details,
        "restore the exact original rule and detail record");
  const auto again = tv.Preview(trial, 9);
  const auto confirm = trial.Request(r, 9, again, PROPOSE);
  Check(confirm && trial.AcceptOnTV(r, 10, confirm) == tv.alternate &&
            !trial.AcceptOnTV(r, 10, confirm) && !trial.Read(r, 10),
        "one local confirmation returns exactly one decision");
  tv.Publish(11, original);
  Trial later(r, tv.alternate, 11);
  Check(!later.Request(r, 11, initial, PREVIEW),
        "an earlier ticket cannot start another comparison");
  const auto fresh = later.Read(r, 11);
  const auto next = later.Request(r, 11, fresh ? fresh->action : 0, PREVIEW);
  Check(next && later.Request(r, 11, next, RESTORE) && later.Resolve(r, 11) == original,
        "cancel before the preview reaches the screen");
  for (const int profile : {1, P::NO_PROFILE})
  {
    for (const bool folder : {true, false})
    {
      r.current = tv.Choose(profile, folder);
      tv.Publish(12, r.current);
      const auto first = tv.Picture();
      Trial restore(r, tv.alternate, 12);
      const auto ticket = tv.Preview(restore, 13);
      Check(ticket && restore.Request(r, 13, ticket, RESTORE), "restore a manual choice");
      tv.Publish(14, restore.Resolve(r, 14));
      const auto after = restore.Read(r, 14);
      Check(after && after->inherited == folder && r.shown == r.current &&
                r.shown->byFolder == folder &&
                r.shown->profile == (profile == P::NO_PROFILE ? -1 : profile) &&
                tv.Picture() == first,
            "manual choice, inheritance and explicit None survive");
    }
  }
}

template<typename Change>
static void Retire(Change change, const char* label)
{
  TV tv;
  auto& r = tv.r;
  Trial trial(r, tv.alternate, 0);
  const auto preview = tv.Preview(trial, 10);
  const auto pending = trial.Request(r, 10, preview, PROPOSE);
  auto old = r;
  const auto now = change(tv);
  Check(pending && !trial.AcceptOnTV(r, now, pending) && trial.Resolve(r, now) == r.current &&
            !trial.Read(r, now) && !trial.Request(r, now, pending, RESTORE) &&
            !trial.Read(old, 20),
        label);
}

static void Changes()
{
  Retire([](TV& tv) { ++tv.r.context.movie; return 11; }, "reopening the same movie");
  Retire([](TV& tv) { ++tv.r.context.account; return 11; }, "another account");
  Retire([](TV& tv) { ++tv.r.context.display; return 11; }, "another display");
  Retire([](TV& tv) { ++tv.r.context.rules; return 11; }, "rule list changed");
  Retire([](TV& tv) { tv.r.current = tv.Choose(1); return 11; }, "later TV choice wins");
  Retire([](TV& tv) { tv.r.current.reset(); return 11; }, "no current decision");
  Retire([](TV& tv) { tv.r.processing.transport = 2; return 11; }, "change to low latency");
  Retire([](TV& tv) { tv.r.signal = "sdr"; return 11; }, "change to SDR");
  Retire([](TV& tv) { tv.r.settled = false; return 11; }, "changing signal");
  Retire([](TV& tv) { tv.r.sample = 0; return 11; }, "paused detail publication");
  Retire([](TV& tv) { ++tv.r.sample; return 11; }, "mismatched sample");
  Retire([](TV& tv) { --tv.r.sample; --tv.r.revision; return 11; }, "older revision");
  Retire([](TV& tv) { ++tv.r.stamp; return 11; }, "retimestamped sample");
  Retire([](TV& tv) { tv.r.shown = tv.r.current; return 11; }, "changed without a revision");
  Retire([](TV& tv) { tv.Publish(600010, tv.alternate); return 600010; }, "idle proposal");
  Retire([](TV& tv) { tv.r.processing.curve = 1; return 11; }, "unexpected curve in TV-led mode");
  Retire([](TV& tv) { tv.Publish(11, tv.r.current); return 11; }, "TV no longer shows B");
  Retire([](TV& tv) { tv.Publish(11, tv.Choose(0)); return 11; }, "different decision, same row");
  Retire([](TV& tv) { tv.home.Clear(); return 11; }, "Home replaced");
  Retire([](TV& tv) { tv.reader.reset(); return 11; }, "reader retired");
  Retire([](TV& tv) { tv.grant.reset(); return 11; }, "revoked comparison");
  Retire([](TV& tv) { tv.r.permission.reset(); return 11; }, "reader without compare permission");
  Retire([](TV& tv) { tv.Publish(12, tv.alternate); return 11; }, "future sample");
  Retire([](TV&) { return 9; }, "clock reversal");
  Retire([](TV&) { return 1510; }, "expired detail");
  Retire([](TV& tv) { tv.Publish(9, tv.alternate); return 11; }, "older timestamp");
  const auto other = std::make_shared<const Trial::Grant>();
  Retire([&](TV& tv) { tv.r.permission = other; return 11; }, "another authorization");
  const auto reader = std::make_shared<const I::ScopedRequest>();
  Retire([&](TV& tv) { tv.r.reader = reader; return 11; }, "another Home reader");
}

static void Expiry()
{
  TV tv;
  auto& r = tv.r;
  Trial trial(r, tv.alternate, 0);
  auto before = trial.Read(r, 0);
  auto ticket = trial.Request(r, 0, before ? before->action : 0, PREVIEW);
  Check(ticket && trial.Resolve(r, 1499) == tv.alternate, "waiting for the first frame");
  tv.Publish(1500, r.current);
  Check(trial.Resolve(r, 1500) == r.current && !trial.Read(r, 1500), "no progress while waiting");

  tv.Publish(2000, r.current);
  Trial second(r, tv.alternate, 2000);
  ticket = tv.Preview(second, 2000);
  Check(ticket && second.Read(r, 2000), "the first B sample was shown");
  for (uint64_t t : {569999, 570000, 599999})
  {
    tv.Publish(2000 + t, tv.alternate);
    auto v = second.Read(r, 2000 + t);
    Check(ticket && v && v->warn == (t >= 570000) && v->action == ticket,
          "automatic reads do not reset the warning");
  }
  tv.Publish(602000, tv.alternate);
  Check(!second.Request(r, 602000, ticket, PROPOSE) && second.Resolve(r, 602000) == r.current,
        "idle boundary restores on the TV");

  tv.Publish(602001, r.current);
  Trial unattended(r, tv.alternate, 602001);
  Check(!unattended.Read(r, 602001), "starting a trial does not renew an expired grant");
  tv.grant = std::make_shared<const Trial::Grant>(Trial::Grant{0, 14399000, r.revision});
  r.permission = tv.grant;
  tv.Publish(14399000, r.current);
  Trial late(r, tv.alternate, 14399000);
  ticket = tv.Preview(late, 14399000);
  const auto pending = late.Request(r, 14399999, ticket, PROPOSE);
  const auto view = late.Read(r, 14399999);
  Check(pending && view && view->warn && !late.AcceptOnTV(r, 14400000, pending) &&
            late.Resolve(r, 14400000) == r.current,
        "four hours from grant, not from preview");

  tv.Publish(15000000, r.current);
  tv.grant = std::make_shared<const Trial::Grant>(Trial::Grant{15000000, 15000000, r.revision});
  r.permission = tv.grant;
  Trial previous(r, tv.alternate, 15000000);
  Check(!previous.Read(r, 15000000), "the last sample before the grant cannot be reused");
}

static void HandOff()
{
  TV tv;
  auto& r = tv.r;
  Trial trial(r, tv.alternate, 0);
  const auto original = trial.Read(r, 0);
  const auto change = trial.Request(r, 25, original ? original->action : 0, PREVIEW);
  tv.Publish(24, tv.alternate);
  Check(change && !trial.Read(r, 26), "no frame predating the request can confirm it");
  tv.Publish(27, tv.alternate);
  Check(trial.Read(r, 27).has_value(), "the requested frame arrived");
  const auto proposed = trial.Request(r, 28, change, PROPOSE);
  tv.Publish(29, tv.alternate);
  auto replacement = tv.Choose(1);
  r.current = replacement;
  Check(proposed && trial.Resolve(r, 29) == replacement && !trial.AcceptOnTV(r, 30, proposed),
        "a later local edit also wins on the next render");
  r.current = tv.Choose(-1);
  tv.Publish(31, r.current);
  Trial ended(r, tv.alternate, 31);
  Check(tv.Preview(ended, 32) != 0, "preview before TV cancellation");
  ended.End();
  Check(ended.Resolve(r, 33) == r.current && !ended.Read(r, 33),
        "the TV ends a preview without another request");
}

static void Eligibility()
{
  TV tv;
  auto& r = tv.r;
  for (const auto& id : P::Settings())
  {
    tv.profiles[0].sets = {{id, 1}};
    const bool live = id == "videoscreen.hadesdvcm40" || id == "videoscreen.hadesdvnotrims" ||
                      id == "videoscreen.hadesdvblacklift" || id == "videoscreen.hadesdvbrighter" ||
                      id == "videoscreen.hadesdvbrighterstart" ||
                      id == "videoscreen.hadesdvbrighteramount";
    const auto expected = live ? LIVE : RESTART;
    const auto choice = tv.Choose(0);
    Check(Trial::CanCompare(r, choice) == expected, ("switch to " + id).c_str());
    auto reverse = r;
    reverse.shown = reverse.current = choice;
    Check(Trial::CanCompare(reverse, tv.Choose(1)) == expected, ("restore " + id).c_str());
  }
  tv.profiles[0].sets = {{"videoscreen.hadesdvbrighter", 2}, {"videoscreen.hadesdvllcurve", 1}};
  Check(Trial::CanCompare(r, tv.Choose(0)) == RESTART, "a whole profile, never part of it");
  tv.profiles[0].sets[1].value = 3;
  Check(Trial::CanCompare(r, tv.Choose(0)) == UNAVAILABLE, "rejected setting");
  Check(Trial::CanCompare(r, tv.Choose(1)) == UNAVAILABLE, "same slot");
  Check(Trial::CanCompare(r, tv.Choose(P::NO_PROFILE)) == UNAVAILABLE, "empty alternative");
  Check(Trial::CanCompare(r, {}) == UNAVAILABLE, "missing rule");
  tv.profiles[0].sets = {{"videoscreen.hadesdvbrighter", 1}};
  tv.profiles.pop_back();
  Check(Trial::CanCompare(r, tv.Choose(0)) == UNAVAILABLE, "different list length");
  r.processing.transport = 2;
  r.processing.mapping = 64580;
  r.processing.curve = 1;
  Trial restart(r, tv.alternate, 0);
  Check(Trial::CanCompare(r, tv.alternate) == RESTART && !restart.Read(r, 0) &&
            restart.Resolve(r, 0) == r.current,
        "no live switch for a mapping set up at the start");
  r.processing.transport = 0;
  Check(Trial::CanCompare(r, tv.alternate) == UNAVAILABLE, "unknown transport");
  r.processing.transport = 3;
  Check(Trial::CanCompare(r, tv.alternate) == UNAVAILABLE, "future transport");
  r.processing = {64566, 0, 64573, 0, 1};
  r.permission.reset();
  Trial readOnly(r, tv.alternate, 0);
  Check(!readOnly.Read(r, 0) && readOnly.Resolve(r, 0) == r.current,
        "a Home reader has no permission to change a picture");
  r.permission = tv.grant;
  Trial noKeep(r, tv.alternate, 0);
  tv.reader.reset();
  Check(!tv.home.Requested({}) && !noKeep.Read(r, 0), "a comparison cannot keep a reader alive");
}

int main()
{
  Playback();
  Changes();
  Expiry();
  HandOff();
  Eligibility();
  if (failures)
    std::printf("NOT ALL PASSED: %d of %d failed\n", failures, checks);
  else
    std::printf("ALL PASSED: %d of %d\n", checks, checks);
  return failures ? 1 : 0;
}
