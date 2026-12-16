// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Hades, host test: a link that the kernel marks Bad (the connector property "link-status") set up again by a commit
// that sets it Good and nothing else (drm/LinkStatus.h: CRetrain, LookAt(), Changes(), CarriesGood()).
//
// The kernel is a model of what Linux 7.4 does with an atomic commit (OUTPUT_STATE::IKms, as CLibdrmKms gives it to
// Kodi: a blocking commit with a modeset allowed): the state of every object duplicated, the changes of the request
// applied, link-status only ever moved to Good by user space (drm_atomic_uapi.c: a request for Bad is a no-op) and
// only to an enum value, a change of link-status a full modeset (drm_atomic_helper_check_modeset():
// connectors_changed), and, as i915 does after a link training that fails, Bad set again with a hot-plug event after
// the modeset (intel_connector_modeset_retry_work_fn()). The frames are driven as CWinSystemGbm::LookAtLinkStatus()
// drives them: Due() first, a change of mode of Kodi's a new budget and one look AFTER_MODESET_MS later.
//
// What is checked: Good and absent (most outputs) give no commit and no write, and are read only after an event;
// Bad gives exactly one commit of exactly one change, after which every property of the connector, the CRTC and the
// plane (the mode of a frame-packed 3D mode, HDR_OUTPUT_METADATA, the Colorspace, the depth, the Dolby Vision
// transport and its InfoFrame, VRR, the LUT and the CTM, the framebuffer) is as before, blobs by their bytes, but
// link-status; a link that stays Bad gets ATTEMPTS commits at the times of the backoff, then none (GIVE_UP once),
// until a change of mode of Kodi's; refusals are bounded the same way; nothing while the output is off, not Kodi's,
// or a change of mode of Kodi's is pending; a connector gone is left alone.
//
// g++ -std=c++20 -Wall -Wextra -fsanitize=address,undefined -I<kodi>/xbmc/windowing/gbm linkbad_test.cpp
#include "linkbad_model.h"

namespace
{
// Good, and no such property: no commit, no write, a read only for an event
void GoodAndAbsent()
{
  Sim s;
  for (int i = 1; i <= 20; ++i)
  {
    s.RunTo(i * 30000);
    ++s.k.uevents; // (a hot-plug event of the device: the TV sends one after each change of mode)
  }
  s.RunTo(20 * 30000 + 1000);
  Check(s.k.commits == 0, "Good: no commit in 10 min with 20 events (" + std::to_string(s.k.commits) + ")");
  Check(s.k.writes == 0, "Good: no blob made or destroyed");
  Check(s.k.reads == 20, "Good: one read for each event and none for the frames between (" +
                             std::to_string(s.k.reads) + " reads, 20 events)");
  Check(s.said.empty(), "Good: nothing said: " + s.Said());

  Sim a;
  a.values.reset(); // (no link-status on the connector, or not with Good and Bad)
  a.k.MarkBad();
  for (int i = 1; i <= 5; ++i)
  {
    a.RunTo(i * 10000);
    ++a.k.uevents;
  }
  Check(a.k.commits == 0 && a.k.reads == 0, "absent: no read and no commit, even with the value Bad (" +
                                               std::to_string(a.k.reads) + " reads, " +
                                               std::to_string(a.k.commits) + " commits)");
  Sim z;
  z.property = 0;
  z.k.MarkBad();
  z.RunTo(10000);
  Check(z.k.commits == 0 && z.k.reads == 0, "no property id: no read and no commit");
  // nothing due: no read at all
  CRetrain idle;
  Check(!idle.Due(123456, false, false), "Due() without an event, a change of mode or a look asked for: false");
}

// Bad once: exactly one commit of exactly link-status Good, the whole output as it was
void BadOnce()
{
  Sim s;
  s.RunTo(5000);
  const auto before = s.k.Snapshot();
  const int modesetsBefore = s.k.modesets;
  s.k.MarkBad();
  s.RunTo(5100);
  Check(s.k.commits == 1, "Bad: one commit at once (" + std::to_string(s.k.commits) + ")");
  Check(s.commitTimes.size() == 1 && s.commitTimes[0] <= 5016, "Bad: the commit with the next frame");
  if (!s.k.requests.empty())
  {
    const auto& req = s.k.requests[0];
    Check(req.size() == 1, "the commit carries one change (" + std::to_string(req.size()) + ")");
    if (!req.empty())
      Check(req[0].role == Role::CONNECTOR && req[0].object == CONN && req[0].property == P_LINK &&
                req[0].value == GOOD && req[0].name == "link-status",
            "the change is link-status Good on the connector Kodi drives");
  }
  Check(s.k.modesets == modesetsBefore + 1, "the commit is a modeset (connectors_changed)");
  auto after = s.k.Snapshot();
  const std::string link = std::to_string(CONN) + "/link-status";
  Check(after[link] == before.at(link), "link-status is Good after it, as before the failure");
  int differ = 0;
  for (const auto& [key, bytes] : before)
    if (after[key] != bytes)
    {
      ++differ;
      std::printf("FAIL: %s is not as before after the commit\n", key.c_str());
    }
  Check(differ == 0 && after.size() == before.size(),
        "every property of the connector, the CRTC and the plane as before, blobs byte for byte: the frame-packed "
        "mode, HDR_OUTPUT_METADATA, Colorspace, max bpc, the Dolby Vision transport and InfoFrame, VRR, the LUT, "
        "the CTM, the framebuffer");
  s.RunTo(7000);
  Check(s.Count(Verdict::GOOD_AGAIN) == 1, "Good again told once: " + s.Said());
  Check(!s.said.empty() && s.said.back().first >= 5000 + VERIFY_MS && s.said.back().first < 5000 + VERIFY_MS + 40,
        "Good again read VERIFY_MS after the commit: " + s.Said());
  for (int i = 1; i <= 20; ++i)
  {
    s.RunTo(7000 + i * 30000);
    ++s.k.uevents;
  }
  s.RunTo(7000 + 21 * 30000);
  Check(s.k.commits == 1, "Bad once: one commit in all in 10 min after it (" + std::to_string(s.k.commits) + ")");
}

// A link that stays Bad: ATTEMPTS commits at the backoff, then none until a change of mode of Kodi's
void StaysBad()
{
  Sim s;
  s.k.trainingFails = 1000;
  s.RunTo(1000);
  s.k.MarkBad();
  s.RunTo(30000);
  const std::string said = s.Said();
  Check(s.k.commits == static_cast<int>(ATTEMPTS),
        "stays Bad: " + std::to_string(ATTEMPTS) + " commits (" + std::to_string(s.k.commits) + "): " + said);
  if (s.commitTimes.size() == 3)
  {
    Check(s.commitTimes[0] < 1016, "the first at once");
    const int64_t gap1 = s.commitTimes[1] - s.commitTimes[0], gap2 = s.commitTimes[2] - s.commitTimes[1];
    Check(gap1 >= BACKOFF_MS[0] && gap1 < BACKOFF_MS[0] + 40,
          "the second BACKOFF_MS[0] after it (" + std::to_string(gap1) + " ms)");
    Check(gap2 >= BACKOFF_MS[1] && gap2 < BACKOFF_MS[1] + 40,
          "the third BACKOFF_MS[1] after it (" + std::to_string(gap2) + " ms)");
  }
  Check(s.Count(Verdict::STILL_BAD) == 2, "Bad again told after the first two: " + said);
  Check(s.Count(Verdict::GIVE_UP) == 1, "given up once: " + said);
  Check(s.r.Stopped(), "stopped");
  // events keep coming: nothing more
  for (int i = 1; i <= 120; ++i)
  {
    s.RunTo(30000 + i * 5000);
    ++s.k.uevents;
  }
  s.RunTo(30000 + 121 * 5000);
  Check(s.k.commits == static_cast<int>(ATTEMPTS), "after it, 10 min of events: no commit (" +
                                                        std::to_string(s.k.commits) + ")");
  Check(s.Count(Verdict::GIVE_UP) == 1, "given up said once only");
  // a change of mode of Kodi's (its commit sets the link Good, and the training fails again): a new budget
  const int before = s.k.commits;
  s.k.MarkBad();
  s.kodiModesetAt = s.now;
  s.RunTo(s.now + 30000);
  Check(s.k.commits == before + static_cast<int>(ATTEMPTS),
        "after a change of mode of Kodi's, the budget again (" + std::to_string(s.k.commits - before) + ")");
}

// The driver refuses the commit: bounded the same way
void Refused()
{
  Sim s;
  s.k.refuse = EINVAL;
  s.k.MarkBad();
  s.RunTo(60000);
  Check(s.k.commits == static_cast<int>(ATTEMPTS),
        "refused: " + std::to_string(ATTEMPTS) + " commits (" + std::to_string(s.k.commits) + "): " + s.Said());
  if (s.commitTimes.size() == 3)
    Check(s.commitTimes[1] - s.commitTimes[0] >= BACKOFF_MS[0] && s.commitTimes[2] - s.commitTimes[1] >= BACKOFF_MS[1],
          "refused: at the backoff");
  Check(s.Count(Verdict::GIVE_UP) == 1, "refused: given up once: " + s.Said());
  Check(s.k.Link() == BAD, "refused: the link stays as the kernel has it");
}

// Not Kodi's to do now
void NotNow()
{
  for (int c = 0; c < 3; ++c)
  {
    Sim s;
    if (c == 0)
      s.out.on = false;
    else if (c == 1)
      s.out.routed = false;
    else
      s.out.kodiModesetPending = true;
    s.k.MarkBad();
    for (int i = 1; i <= 10; ++i)
    {
      s.RunTo(i * 5000);
      ++s.k.uevents;
    }
    const char* what = c == 0 ? "output off" : c == 1 ? "connector not on Kodi's CRTC" : "change of mode pending";
    Check(s.k.commits == 0, std::string(what) + ": no commit (" + std::to_string(s.k.commits) + ")");
    Check(s.Count(c == 2 ? Verdict::KODI_MODESET : Verdict::OFF) >= 1, std::string(what) + ": " + s.Said());
    // then the output is Kodi's again: one commit with the next event
    s.out = Output{true, true, false};
    ++s.k.uevents;
    s.RunTo(s.now + 100);
    Check(s.k.commits == 1, std::string(what) + ", then on: one commit (" + std::to_string(s.k.commits) + ")");
  }
}

// The connector is gone
void Gone()
{
  Sim s;
  s.k.MarkBad();
  s.k.gone = true;
  for (int i = 1; i <= 5; ++i)
  {
    s.RunTo(i * 5000);
    ++s.k.uevents;
  }
  Check(s.k.commits == 0, "gone: no commit");
  Check(s.Count(Verdict::GONE) >= 1, "gone: said (" + s.Said() + ")");
  Check(s.r.Attempts() == 0, "gone: nothing spent");
}

// A link that fails again soon after it was Good takes from the same budget; long after, the whole one
void Flaps()
{
  Sim s;
  s.k.MarkBad();
  s.RunTo(3000); // committed at 0, Good again at 1 s
  s.k.MarkBad();
  s.RunTo(5000);
  Check(s.k.commits == 2 && s.r.Attempts() == 2, "Bad 3 s after Good again: the second attempt of the same "
                                                   "budget (" + std::to_string(s.r.Attempts()) + ")");
  s.RunTo(6000);
  s.k.MarkBad();
  s.RunTo(20000);
  s.k.MarkBad();
  s.RunTo(30000);
  Check(s.k.commits == static_cast<int>(ATTEMPTS), "a link that keeps failing: " + std::to_string(ATTEMPTS) +
                                                       " commits in all (" + std::to_string(s.k.commits) + ")");
  Check(s.Count(Verdict::GIVE_UP) == 1, "a link that keeps failing: given up: " + s.Said());

  Sim c;
  c.k.MarkBad();
  c.RunTo(3000);
  c.RunTo(3000 + CALM_MS);
  c.k.MarkBad();
  c.RunTo(c.now + 3000);
  Check(c.k.commits == 2 && c.r.Attempts() == 1,
        "Bad CALM_MS after the last commit: the first attempt of a new budget (" + std::to_string(c.r.Attempts()) +
            ")");
}

// The change of mode of Kodi's: Good carried only where the link is Bad; the values as the kernel names them
void Values_()
{
  Check(CarriesGood(Values{GOOD, BAD}, BAD), "a change of mode carries Good where the link is Bad");
  Check(!CarriesGood(Values{GOOD, BAD}, GOOD), "... not where it is Good");
  Check(!CarriesGood(std::nullopt, BAD), "... not where the connector has no such property");
  Check(!CarriesGood(Values{GOOD, BAD}, std::nullopt), "... not where it cannot be read");
  OUTPUT_STATE::PropertyInfo p;
  p.name = "link-status";
  p.kind = OUTPUT_STATE::Kind::ENUM;
  p.enums = {{"Good", 0}, {"Bad", 1}};
  const auto v = ValuesOf(p);
  Check(v && v->good == 0 && v->bad == 1, "the values of the kernel's enum (drm_link_status_enum_list)");
  p.enums = {{"Good", 0}};
  Check(!ValuesOf(p), "an enum without Bad: nothing");
  p.enums = {{"Good", 0}, {"Bad", 1}};
  p.name = "link status";
  Check(!ValuesOf(p), "another property: nothing");
  Check(LinkOf(Values{0, 1}, 7) == Link::GOOD, "a value that is not Bad is not taken as Bad");
  Check(LinkOf(std::nullopt, 1) == Link::ABSENT, "no values: absent");
  Check(LinkOf(Values{0, 1}, std::nullopt) == Link::UNREADABLE, "not read: unreadable");
}
} // namespace

int main()
{
  GoodAndAbsent();
  BadOnce();
  StaysBad();
  Refused();
  NotNow();
  Gone();
  Flaps();
  Values_();
  std::printf("LINKBAD-TEST: %d checks, %d failed\n", g_checks, g_failures);
  if (g_failures == 0)
    std::printf("LINKBAD-TEST PASSED\n");
  return g_failures == 0 ? 0 : 1;
}
