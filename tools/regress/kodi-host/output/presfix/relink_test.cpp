// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Hades, host test: what the display's SCDC says after a hot-plug event, and the verdict of the output turned off
// and on again on a scrambled HDMI link of nvidia-drm (HotplugRelink.h: SinkOf(), Decide()).
//
// Issue #24: the "No Signal" after the TV was turned off and on came back with 1.0. A display whose TMDS_Config
// has the setup (Scrambling_Enable and TMDS_Bit_Clock_Ratio on) while its Status_Flags_0 says no clock, or a
// channel not locked, does not read the link: it is NOT_LOCKED, and the output is set up again as for a display
// that lost the setup. A display that shows the picture (clock and three channels locked), one whose flags could
// not be read, a link that the driver says is not scrambled, and an FRL link are as before.
//
// While native Dolby Vision is on: a display that says twice that it does not read the link has native output left
// and entered again (ReadConfirmed(), Verdict::RELINK_NATIVE, CNativeRelink); a video paused at 2160p60 while the TV
// was turned off and on had no picture until its end. Any other answer changes nothing.
//
// g++ -std=c++20 -Wall -Wextra -fsanitize=address,undefined -I<kodi>/xbmc/windowing/gbm relink_test.cpp
#include "HotplugRelink.h"

#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

using namespace HOTPLUG_RELINK;

namespace
{
int g_checks = 0;
int g_failures = 0;

void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

const char* SinkName(Sink s)
{
  switch (s)
  {
    case Sink::KEPT:
      return "KEPT";
    case Sink::LOST:
      return "LOST";
    case Sink::NOT_LOCKED:
      return "NOT_LOCKED";
    default:
      return "UNKNOWN";
  }
}

void Sinks(Link link,
           std::optional<uint8_t> config,
           std::optional<uint8_t> frl,
           std::optional<uint8_t> flags,
           Sink want,
           const std::string& what)
{
  const Sink got = SinkOf(link, config, frl, flags);
  Check(got == want, what + ": " + SinkName(got) + ", not " + SinkName(want));
}

// A hot-plug event after which the display in use is back on a scrambled link, with the output on
Facts Back(Sink sink)
{
  Facts f;
  f.due = true;
  f.sinceHotplugMs = 2500;
  f.nvidia = true;
  f.drivenAsHdmi = true;
  f.connected = true;
  f.on = true;
  f.link = Link::TMDS_SCRAMBLED;
  f.tmdsKHz = 594000;
  f.sink = sink;
  return f;
}
} // namespace

int main()
{
  // ---- SinkOf(): what the display's SCDC says of a scrambled TMDS link
  Sinks(Link::TMDS_SCRAMBLED, 0x03, 0x00, 0x0f, Sink::KEPT, "setup and the clock and three channels locked");
  Sinks(Link::TMDS_SCRAMBLED, 0x03, 0x00, 0x00, Sink::NOT_LOCKED, "#24: setup, no clock and nothing locked");
  Sinks(Link::TMDS_SCRAMBLED, 0x03, 0x00, 0x01, Sink::NOT_LOCKED, "setup, the clock, no channel locked");
  Sinks(Link::TMDS_SCRAMBLED, 0x03, 0x00, 0x0b, Sink::NOT_LOCKED, "setup, the clock, channel 1 not locked");
  Sinks(Link::TMDS_SCRAMBLED, 0x03, 0x00, 0x0e, Sink::NOT_LOCKED, "setup, three channels, no clock");
  Sinks(Link::TMDS_SCRAMBLED, 0x03, 0x00, 0xff, Sink::KEPT, "setup, the flags with bits above 3 set as well");
  Sinks(Link::TMDS_SCRAMBLED, 0x03, 0x00, std::nullopt, Sink::KEPT, "setup, the flags not read: as before");
  Sinks(Link::TMDS_SCRAMBLED, 0x00, 0x00, 0x0f, Sink::LOST, "no setup (a display switched off and on)");
  Sinks(Link::TMDS_SCRAMBLED, 0x01, 0x00, 0x00, Sink::LOST, "scrambling without the 1/40 ratio");
  Sinks(Link::TMDS_SCRAMBLED, std::nullopt, 0x00, 0x0f, Sink::UNKNOWN, "TMDS_Config not read");
  // ... where the driver does not say the link, a mode above 340 MHz is read as a scrambled one
  Sinks(Link::UNKNOWN, 0x03, 0x00, 0x00, Sink::NOT_LOCKED, "link not said, setup, nothing locked");
  Sinks(Link::UNKNOWN, 0x03, 0x00, 0x0f, Sink::KEPT, "link not said, setup, locked");
  Sinks(Link::UNKNOWN, 0x00, 0x05, 0x00, Sink::KEPT, "link not said, an FRL rate: FRL kept, as before");
  // ... a link that the driver says is not scrambled: the flags are not asked
  Sinks(Link::TMDS, 0x03, 0x00, 0x00, Sink::KEPT, "TMDS not scrambled: the flags not asked");
  // ... FRL: as before, FRL_Rate alone
  Sinks(Link::FRL, 0x00, 0x05, 0x00, Sink::KEPT, "FRL at rate 5, whatever the flags");
  Sinks(Link::FRL, 0x03, 0x00, 0x0f, Sink::LOST, "FRL with FRL_Rate 0");
  Sinks(Link::FRL, 0x03, std::nullopt, 0x0f, Sink::UNKNOWN, "FRL, Config_1 not read");

  // ---- Decide(): the verdict with what the SCDC said
  Check(Decide(Back(Sink::KEPT)) == Verdict::SINK_KEPT, "a display that kept the setup and locks: nothing done");
  Check(Decide(Back(Sink::NOT_LOCKED)) == Verdict::RELINK, "#24: a display that does not lock: set up again");
  Check(Decide(Back(Sink::LOST)) == Verdict::RELINK, "a display that lost the setup: set up again");
  Check(Decide(Back(Sink::UNKNOWN)) == Verdict::RELINK, "the SCDC not read: set up again, as before");
  {
    Facts f = Back(Sink::NOT_LOCKED);
    f.otherOutputChanged = true;
    Check(Decide(f) == Verdict::RELINK, "another output changed, the one in use does not lock: set up again");
    f.sink = Sink::UNKNOWN;
    Check(Decide(f) == Verdict::OTHER_OUTPUT, "another output changed, nothing known of this one: as before");
  }
  {
    Facts f = Back(Sink::NOT_LOCKED);
    f.sinceRelinkMs = 4000;
    Check(Decide(f) == Verdict::ECHO, "within 10 s of the last time: the display's answer, as before");
    f.sinceRelinkMs = 20000;
    Check(Decide(f) == Verdict::TOO_SOON, "within 30 s of the last time: not again, as before");
    f.sinceRelinkMs = 31000;
    Check(Decide(f) == Verdict::RELINK, "30 s after: set up again");
  }
  {
    Facts f = Back(Sink::NOT_LOCKED);
    f.nativeDV = true;
    Check(Decide(f) == Verdict::NATIVE_DV, "native Dolby Vision on, one read without lock: nothing done");
    Check(ScdcWanted(Decide(f)), "native Dolby Vision on: the SCDC is read");
    f.lossConfirmed = true;
    Check(Decide(f) == Verdict::RELINK_NATIVE, "native Dolby Vision on, two reads without lock: left and entered again");
    f.sink = Sink::LOST;
    Check(Decide(f) == Verdict::RELINK_NATIVE, "native Dolby Vision on, two reads without setup: the same");
    f.sinceRelinkMs = 4000;
    Check(Decide(f) == Verdict::ECHO, "native Dolby Vision on, within 10 s of the last time: the display's answer");
    f.sinceRelinkMs = 20000;
    Check(Decide(f) == Verdict::TOO_SOON, "native Dolby Vision on, within 30 s of the last time: not again");
    f.sinceRelinkMs = -1;
    f.link = Link::TMDS;
    f.tmdsKHz = 297000;
    Check(Decide(f) == Verdict::NOT_SCRAMBLED, "native Dolby Vision on at 2160p24 (297 MHz): nothing to set up");
    f.link = Link::UNKNOWN;
    Check(Decide(f) == Verdict::NOT_SCRAMBLED, "... nor where the driver does not say the link");
    f = Back(Sink::KEPT);
    f.nativeDV = true;
    Check(Decide(f) == Verdict::SINK_KEPT, "native Dolby Vision on, the display kept the link: nothing done");
    f.sink = Sink::UNKNOWN;
    Check(Decide(f) == Verdict::NATIVE_DV, "native Dolby Vision on, the SCDC not read: nothing done");
    f.setting = false;
    f.sink = Sink::LOST;
    f.lossConfirmed = true;
    Check(Decide(f) == Verdict::SETTING_OFF, "native Dolby Vision on, video/hotplugrelink off: nothing done");
  }
  {
    // read while native Dolby Vision was on, which ended before the answer
    Facts f = Back(Sink::LOST);
    f.readInNative = true;
    f.lossConfirmed = true;
    Check(Decide(f) == Verdict::NATIVE_ENDED, "native Dolby Vision ended during the read: its end set the link up");
  }

  // ---- ReadConfirmed(): one read of a display that keeps the link or does not say, two of one that lost it
  {
    const auto reads = [](std::vector<Sink> says, std::vector<int64_t>& waits, size_t& made)
    {
      made = 0;
      return ReadConfirmed(
          [&]
          {
            ScdcRead r;
            r.sink = says.at(made++);
            r.said = SinkName(r.sink);
            return r;
          },
          [&](int64_t ms) { waits.push_back(ms); });
    };
    size_t made = 0;
    for (const Sink one : {Sink::KEPT, Sink::UNKNOWN})
    {
      std::vector<int64_t> waits;
      const ScdcRead r = reads({one}, waits, made);
      Check(made == 1 && waits.empty() && r.sink == one && !r.confirmed, std::string(SinkName(one)) + ": one read");
    }
    for (const Sink first : {Sink::LOST, Sink::NOT_LOCKED})
      for (const Sink second : {Sink::LOST, Sink::NOT_LOCKED, Sink::KEPT, Sink::UNKNOWN})
      {
        std::vector<int64_t> waits;
        const ScdcRead r = reads({first, second}, waits, made);
        Check(made == 2 && waits == std::vector<int64_t>{CONFIRM_MS} && r.sink == second &&
                  r.confirmed == SinkLost(second) && r.said.find(SinkName(first)) == 0,
              std::string(SinkName(first)) + " then " + SinkName(second) + ": the second read decides");
      }
  }

  {
    CRefusals card;
    const CRefusals<>::Time now{};
    card.Off(false, now, 0);
    Check(!card.Pending() && !card.SameConnector(0), "no extra check without a connector");
    card.Off(true, now, 55);
    card.Off(false, now, 55);
    card.Checked();
    Check(card.SameConnector(55), "a later pulse on the same output can still check FRL");
    card.Off(false, now + std::chrono::seconds(16), 72);
    Check(!card.Pending() && card.State(now + std::chrono::seconds(17)) == Retry::BLOCKED,
          "moving to another connector cannot reset the card's retry limit");
  }
  // An OFF refused during a disconnect, then another HPD 16 s later.
  {
    CRefusals refusals;
    const CRefusals<>::Time now{};
    const auto at = [&](int ms) { return now + std::chrono::milliseconds(ms); };
    refusals.Off(false, now, 55);
    Check(refusals.SameConnector(55) && !refusals.SameConnector(72) &&
              !refusals.SameConnector(0), "only the refused output gets the extra check");
    Check(!refusals.Due(at(SETTLE_MS - 1)) && refusals.Due(at(SETTLE_MS)), "wait for settling");
    refusals.Checked();
    Check(!refusals.Due(at(16000)), "no background polling");
    Facts f = Back(Sink::UNKNOWN);
    f.link = Link::FRL;
    f.retry = refusals.State(at(16000));
    Check(FirstLook(f, true) == First::READ && Decide(f) == Verdict::VERIFY_LOSS,
          "refused OFF: read the display without cycling on missing evidence");
    f.sink = Sink::LOST;
    Check(Decide(f) == Verdict::VERIFY_LOSS, "one bad reading is insufficient");
    f.lossConfirmed = true;
    Check(Decide(f) == Verdict::RELINK, "two confirmed losses after refusal");
    f.setting = false;
    Check(Decide(f) == Verdict::SETTING_OFF, "user setting wins");
    f.setting = true;
    f.nativeDV = true;
    Check(Decide(f) == Verdict::RELINK_NATIVE, "never cycle under native output");
    refusals.Off(false, at(16000), 55);
    f.retry = refusals.State(at(17000));
    Check(Decide(f) == Verdict::RETRY_LIMIT && FirstLook(f, true) == First::NOTHING &&
              !refusals.Pending(), "second refusal ends the burst");
    Check(refusals.State(at(16000 + SPACING_MS)) == Retry::NONE, "bounded backoff");
    refusals.Off(true, at(19000), 55);
    Check(!refusals.SameConnector(55), "an accepted OFF clears the owner");
    Check(refusals.State(at(19001)) == Retry::NONE, "accepted OFF clears refusal");
    Facts changed = f;
    Check(SameOutput(f, changed), "same output");
    ++changed.connector;
    Check(!SameOutput(f, changed), "connector changed");
    changed = f;
    changed.modeset = at(20000);
    Check(!SameOutput(f, changed), "mode reset at same rate");
    changed = f;
    changed.checkRate = 4;
    Check(!SameOutput(f, changed), "GUI to video");
    changed = f;
    changed.outputLink = 1027;
    Check(!SameOutput(f, changed), "link changed");
  }
  {
    ScdcRead r;
    r.sink = Sink::KEPT;
    r.frl = 0x34;
    r.flags = 0x40;
    Check(ForRetry(r, 4).sink == Sink::NOT_LOCKED, "4 lanes, rate 4, ready without lock");
    Check(ForRetry(r, 0).sink == Sink::KEPT && ForRetry(r, 3).sink == Sink::KEPT,
          "outside recovery or mismatched rate");
    for (unsigned int rate = 1; rate <= 6; ++rate)
    {
      r.frl = rate;
      for (unsigned int flags = 0; flags < 256; ++flags)
      {
        r.flags = flags;
        const bool lost = (flags & (rate < 3 ? 0x4e : 0x5e)) == 0x40;
        Check(FrlWithoutLock(r, rate) == lost, "only ready without any locked lanes");
      }
    }
    r.flags = 0x40;
    r.sink = Sink::NOT_LOCKED;
    unsigned calls = 0;
    const auto changed = ReadConfirmed([&] {
      r.frl = ++calls == 1 ? 4 : 0;
      return r;
    }, [](int64_t) {});
    Check(calls == 2 && !changed.confirmed, "do not mix FRL rates across samples");
    r.flags.reset();
    Check(!FrlWithoutLock(r, 6), "flags not read");
    r.flags = 0x40;
    r.frl = 7;
    Check(!FrlWithoutLock(r, 7), "reserved rate");
  }
  // ---- CNativeRelink: native output left and entered again
  {
    CNativeRelink r;
    Check(!r.Leaves() && !r.Holds(0, true), "nothing left: frames of native output go out");
    r.Tried(true, 1000);
    Check(!r.Leaves() && r.Holds(1000, false) && r.Holds(1000 + REENTER_MS - 1, false),
          "left: no frame of native output for REENTER_MS");
    Check(!r.Holds(1000 + REENTER_MS, false), "... and then native output enters again");
    Check(r.Holds(1000 + REENTER_MS + 5000, true), "... not before Kodi told that the display is back");
    r.Ended();
    Check(!r.Holds(1001, true), "native output began, or ended for another reason: the wait is over");
    r.Tried(false, 1000);
    Check(r.Leaves() && r.Holds(3600000, false), "the driver refused to give it back: asked again, no frame out");
    r.Tried(true, 60000);
    Check(!r.Leaves() && r.Holds(60000, false) && !r.Holds(60000 + REENTER_MS, false),
          "... given back later: enters again REENTER_MS after that");
  }
  // ---- FirstLook(): the display in use asked first, and the outputs probed only where that does not end it (3.0:
  // the probe held the frames of a film up for about 260 ms after each change of mode)
  {
    Facts f = Back(Sink::UNKNOWN);
    f.connected = false; // (not known without a probe)
    Check(FirstLook(f, true) == First::READ, "a scrambled link: the display is read first, nothing is probed");
    Check(FirstLook(f, false) == First::PROBE, "a display that cannot be read (no DDC port, no EDID): probed, as before");
    f.nativeDV = true;
    Check(FirstLook(f, true) == First::READ, "native Dolby Vision on a scrambled link: read first");
    f.nativeDV = false;
    f.link = Link::TMDS;
    f.tmdsKHz = 297000;
    Check(FirstLook(f, true) == First::NOTHING, "2160p24 on a link that is not scrambled: nothing written to keep, no look");
    f.link = Link::UNKNOWN;
    f.tmdsKHz = 0;
    Check(FirstLook(f, true) == First::NOTHING || FirstLook(f, true) == First::READ, "a mode not known: never probed first");
    f = Back(Sink::UNKNOWN);
    f.sinceRelinkMs = 4000;
    Check(FirstLook(f, true) == First::NOTHING, "the display's answer to the last time: nothing is done, no look");
    f = Back(Sink::UNKNOWN);
    f.on = false;
    Check(FirstLook(f, true) == First::NOTHING, "the output off: nothing is done, no look");
    f = Back(Sink::UNKNOWN);
    f.setting = false;
    Check(FirstLook(f, true) == First::NOTHING, "video/hotplugrelink off: no look");
    // what a look that ends without a probe says is what the verdict was with one, whatever that would have found
    for (const Link link : {Link::TMDS, Link::TMDS_SCRAMBLED, Link::FRL, Link::UNKNOWN})
      for (const bool native : {false, true})
        for (const int64_t since : {int64_t{-1}, int64_t{4000}, int64_t{20000}, int64_t{31000}})
          for (const int khz : {0, 148500, 297000, 594000})
          {
            Facts g = Back(Sink::UNKNOWN);
            g.link = link;
            g.nativeDV = native;
            g.sinceRelinkMs = since;
            g.tmdsKHz = khz;
            const First first = FirstLook(g, true);
            for (const bool other : {false, true})
              for (const bool connected : {false, true})
                for (const Sink sink : {Sink::KEPT, Sink::LOST, Sink::NOT_LOCKED, Sink::UNKNOWN})
                {
                  Facts h = g;
                  h.otherOutputChanged = other;
                  h.connected = connected;
                  h.sink = sink;
                  h.lossConfirmed = SinkLost(sink);
                  const Verdict v = Decide(h);
                  const bool does = v == Verdict::RELINK || v == Verdict::RELINK_NATIVE;
                  if (first == First::NOTHING)
                    Check(!does, "NOTHING where a probe would have led to the output set up again");
                  if (first == First::READ && ReadIsEnough(sink))
                    Check(!does, "KEPT where a probe would have led to the output set up again");
                }
          }
    Check(ReadIsEnough(Sink::KEPT) && !ReadIsEnough(Sink::LOST) && !ReadIsEnough(Sink::NOT_LOCKED) &&
              !ReadIsEnough(Sink::UNKNOWN),
          "only a display that kept the link ends the look: any other answer has the outputs probed");
    Check(OutputsRefreshed(true, false, IDLE_MS) && !OutputsRefreshed(true, true, 60000) &&
              !OutputsRefreshed(true, false, IDLE_MS - 1) && !OutputsRefreshed(false, false, 60000),
          "the outputs known again once nothing plays and nobody uses the remote, once");
  }
  Check(SinkLost(Sink::LOST) && SinkLost(Sink::NOT_LOCKED) && !SinkLost(Sink::KEPT) && !SinkLost(Sink::UNKNOWN),
        "SinkLost(): LOST and NOT_LOCKED only");
  Check(ScdcWanted(Decide(Back(Sink::UNKNOWN))), "the SCDC is read where it can change the verdict");

  if (g_failures)
    std::printf("RELINK-TEST: %d checks, %d failed\n", g_checks, g_failures);
  else
    std::printf("RELINK-TEST PASSED: %d checks\n", g_checks);
  return g_failures ? 1 : 0;
}
