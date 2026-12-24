/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * Hades (2.0): host test of what "Try 48 Hz on this display" decides (windowing/Mode48.h, the real header of the
 * tree), against the modes of CTA-861 as Linux has them (kernel_tables.h, made by mode48/kernel_modes.py from the
 * kernel source of the build folder):
 *  - CTA_48HZ is every 48 Hz timing of the kernel's tables, one of each, and nothing else;
 *  - Doubled() of each mode of the tables: the kernel's 48 Hz mode of the same totals at twice the clock where there
 *    is one, else nothing; at 47.952 Hz, the clock that the kernel gives the 1/1.001 variant of that 48 Hz mode
 *    (cea_mode_alternate_clock()); nothing for a 23.976 Hz variant, an interlaced mode, or a mode of another rate;
 *  - CTA_60HZ is 60 Hz timings of the kernel's tables; FourFifths() of each mode of the tables: that timing at four
 *    fifths of the clock (at 47.952 Hz, divided by 1.001), of VIC 16, 76, 97, 102 and 107 only; Made() is the one of
 *    the two that there is;
 *  - what each EDID of the tests, and some written here, says of its limits (kernel_modes.py reads the same apart), and
 *    which of them keep a display from the mode made of its 60 Hz one;
 *  - what a resolution of the mode says it is made of, written and read back; what is not one;
 *  - the frame rates that the mode is for;
 *  - Decide(): with the setting off, "no" whatever else is asked (every combination); each rule alone, in its order;
 *  - the answers of the displays, kept as text and read back (lines of Windows, lines that are not one);
 *  - on the output, with what Kodi's commits go by (DRMCommittedMode.h, DRMModesetRetry.h), in and out of each of the
 *    two forms: the made mode asked for again (as another resolution, or with each frame) sets nothing; a menu mode
 *    that the driver refuses once to five times, busy with the film, is asked for again until it is there, never more
 *    than twice at once and then every 2 s; refused six times, the output is said to be in the made mode still. With
 *    HDR the end of its signalling goes with the mode of the menus; where the driver refuses both, or both in one commit
 *    only, it goes out alone after the mode (CHDRSignal::EndRetry): the menus are never left in HDR
 *  - the resolutions made: each at a place of its own after every place of a list, the same one for the same mode
 *    and choice of Kodi with the same list, never changed, stale once the list is made again, at most MAX_DOUBLED.
 *   g++ -std=c++20 -Wall -Wextra -Werror -I <kodi>/xbmc -I <kernel_tables.h> mode48_test.cpp
 */
#include "displays.h"
#include "kernel_tables.h"
#include "windowing/Mode48.h"
#include "windowing/gbm/HDRSignal.h"
#include "windowing/gbm/drm/DRMCommittedMode.h"
#include "windowing/gbm/drm/DRMModesetRetry.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace KODI::WINDOWING::MODE48;

static int g_checks = 0, g_failures = 0;
static void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

static Timing TimingOf(const KMode& k)
{
  return {k.clock, k.hd, k.hss, k.hse, k.ht, k.vd, k.vss, k.vse, k.vt, k.flags};
}
static std::string Name(const KMode& k)
{
  return "VIC " + std::to_string(k.vic) + " (" + std::to_string(k.hd) + "x" + std::to_string(k.vd) +
         ((k.flags & K_INTERLACE) ? "i" : "") + "@" + std::to_string(k.vrefresh) + ")";
}
static bool Same(const Timing& a, const KMode& b)
{
  return a.clock == b.clock && a.hdisplay == b.hd && a.hsyncStart == b.hss && a.hsyncEnd == b.hse &&
         a.htotal == b.ht && a.vdisplay == b.vd && a.vsyncStart == b.vss && a.vsyncEnd == b.vse &&
         a.vtotal == b.vt && (a.flags & TIMING_FLAGS) == (b.flags & TIMING_FLAGS);
}
// The kernel's 48 Hz mode that is base at twice its clock, with the same totals, porches and syncs (from the tables)
static const KMode* Kernel48Of(const KMode& base)
{
  if (base.vrefresh != 24 || (base.flags & (K_INTERLACE | K_DBLSCAN)) != 0 ||
      static_cast<long long>(base.clock) * 1000 != 24LL * base.ht * base.vt)
    return nullptr;
  for (const KMode& k : KernelCta())
    if (k.vrefresh == 48 && k.clock == 2 * base.clock && k.hd == base.hd && k.hss == base.hss &&
        k.hse == base.hse && k.ht == base.ht && k.vd == base.vd && k.vss == base.vss && k.vse == base.vse &&
        k.vt == base.vt && k.flags == base.flags && k.aspect == base.aspect)
      return &k;
  return nullptr;
}

// What of drmModeModeInfo the commits compare
struct Out
{
  int clock, hdisplay, hsync_start, hsync_end, htotal, vdisplay, vsync_start, vsync_end, vtotal;
  unsigned int flags;
  int hskew = 0, vscan = 0;
};
static Out OutOf(const Timing& t)
{
  return {t.clock,    t.hdisplay,   t.hsyncStart, t.hsyncEnd, t.htotal,
          t.vdisplay, t.vsyncStart, t.vsyncEnd,   t.vtotal,   t.flags};
}

// Kodi's commits of the ordinary output (CDRMAtomic: FlipPage(), SettleModeset(), SelectedModeOnOutput()), at 60 a
// second, on a driver that refuses the next `busy` of them that carry a mode, and with `apart` one that carries the
// mode and the HDR signalling both (CWinSystemGbm: SetHDR(), AskHDREndAgain())
struct Output
{
  using Retry = KODI::WINDOWING::GBM::CModesetRetry;
  using Committed = KODI::WINDOWING::GBM::CCommittedMode<Out>;
  Committed committed;
  Retry retry;
  Out selected{};
  bool pending = false;
  int busy = 0, modesets = 0, refused = 0, burst = 0;
  Retry::Clock::time_point now{}, last{};
  Retry::Outcome outcome = Retry::Outcome::NONE;
  using HDR = KODI::WINDOWING::GBM::CHDRSignal;
  HDR::EndRetry end;
  uint64_t kernel = 0; // HDR_OUTPUT_METADATA as the kernel has it
  std::optional<uint64_t> queued; // ... in the request
  bool apart = false;
  int signals = 0;

  // (a resolution is set: nothing where its timing is the one on the output already, SetStereoModeInPlace())
  bool Ask(const Out& next)
  {
    const bool other = Committed::Differs(next, committed.Known(), &selected);
    selected = next;
    if (!other)
      return false;
    pending = true;
    retry.Asked();
    return true;
  }
  void SetHDR(uint64_t metadata)
  {
    if (metadata != kernel)
      queued = metadata;
    end.Requested(metadata != 0, metadata == 0 && kernel != 0);
  }
  void Frames(int n)
  {
    for (; n > 0; --n, now += std::chrono::milliseconds(16))
    {
      if (end.AsksAgain(now, false, true, retry.Pending()))
      {
        if (kernel != 0)
          queued = 0;
        end.AskedAgain(queued.has_value());
      }
      const std::optional<uint64_t> asked = std::exchange(queued, std::nullopt);
      const bool modeset = KODI::WINDOWING::GBM::CommitsModeset(pending, true, retry, now);
      if (modeset)
      {
        pending = false;
        ++modesets;
        if (now - last < std::chrono::seconds(1))
          ++burst;
        last = now;
      }
      const bool taken = !(modeset && busy > 0) && !(modeset && asked && apart);
      if (!taken)
      {
        busy = std::max(0, busy - 1);
        ++refused;
      }
      if (modeset)
      {
        committed.Accepted(taken, &selected);
        outcome = retry.Result(taken && committed.Is(&selected, pending), now);
      }
      if (asked)
      {
        ++signals;
        if (taken)
          kernel = *asked;
        end.Found(taken ? HDR::Settled::TAKEN : HDR::Settled::REFUSED, asked, kernel, now);
      }
    }
  }
};

static void OnTheOutput()
{
  using Outcome = Output::Retry::Outcome;
  const Timing menu{594000, 3840, 4016, 4104, 4400, 2160, 2168, 2178, 2250, FLAG_PHSYNC | FLAG_PVSYNC};
  const Timing film{297000, 3840, 5116, 5204, 5500, 2160, 2168, 2178, 2250, FLAG_PHSYNC | FLAG_PVSYNC};
  for (const Timing& base : {menu, film})
    for (const bool ntsc : {false, true})
    {
      const std::optional<Timing> timing = Made(base, ntsc);
      const std::string which = (timing ? std::to_string(timing->clock) : std::string("none")) + " kHz: ";
      Check(timing.has_value(), which + "made");
      if (!timing)
        continue;
      const Out made = OutOf(*timing);
      for (int run = 0; run <= 6 + 7; ++run)
      {
        const int busy = run % 7;
        const bool hdr = run >= 7;
        const std::string times = which + std::to_string(busy) + (hdr ? " refusals, HDR: " : " refusals: ");
        Output o;
        o.now = Output::Retry::Clock::time_point(std::chrono::hours(1));
        o.Ask(OutOf(menu));
        o.Frames(10);
        Check(o.modesets == 1 && o.Ask(made), times + "from the menus into the made mode: a change");
        o.SetHDR(hdr ? 7 : 0);
        o.Frames(60);
        Check(o.modesets == 2 && o.committed.Is(&made, false) && o.outcome == Outcome::TAKEN &&
                  o.kernel == (hdr ? 7u : 0u) && o.signals == (hdr ? 1 : 0),
              times + "one commit sets it, and its HDR");
        bool again = false;
        for (int i = 0; i < 600; ++i)
        {
          again = o.Ask(made) || again;
          o.SetHDR(hdr ? 7 : 0);
          o.Frames(1);
        }
        Check(!again && o.modesets == 2 && o.signals == (hdr ? 1 : 0),
              times + "asked for again with every frame for ten seconds: not set again");
        o.busy = busy;
        o.burst = 0;
        Check(o.Ask(OutOf(menu)), times + "the film ends: the mode of the menus is another one");
        o.SetHDR(0);
        o.Frames(1200);
        const bool there = busy < 6;
        Check(o.refused == busy && o.modesets == 2 + busy + (there ? 1 : 0) && o.burst <= 2 &&
                  o.outcome == (there ? Outcome::TAKEN : Outcome::GIVEN_UP) &&
                  o.committed.Is(&o.selected, false) == there,
              times + (there ? "asked for again until it is there, and no more" : "given up, and said so"));
        Check(o.kernel == 0 && o.signals == (hdr ? (busy ? 3 : 2) : 0),
              times + "the menus are not left in HDR, whose end goes alone after a refusal");
      }
      Output o; // a driver that takes the mode and the end of HDR each alone, never both in one commit
      o.now = Output::Retry::Clock::time_point(std::chrono::hours(1));
      o.Ask(made);
      o.Frames(1);
      o.SetHDR(7);
      o.Frames(60);
      o.apart = true;
      Check(o.kernel == 7 && o.Ask(OutOf(menu)), which + "in HDR in the made mode");
      o.SetHDR(0);
      o.Frames(60);
      Check(o.committed.Is(&o.selected, false) && o.kernel == 0 && o.refused == 1 && o.modesets == 3 && o.signals == 3,
            which + "refused together: the mode with the next frame, then the end of HDR");
    }
}

int main()
{
  OnTheOutput();
  // The flags of DRM as Mode48.h has them (drm_mode.h, which it does not include)
  Check(FLAG_PHSYNC == K_PHSYNC && FLAG_NHSYNC == K_NHSYNC && FLAG_PVSYNC == K_PVSYNC && FLAG_NVSYNC == K_NVSYNC &&
            FLAG_INTERLACE == K_INTERLACE && FLAG_DBLSCAN == K_DBLSCAN,
        "the flags of a timing are those of drm_mode.h");

  // CTA_48HZ: the 48 Hz timings of the kernel, one of each
  std::vector<KMode> modes = KernelCta();
  for (const KMode& h : KernelHdmi())
    modes.push_back(h);
  std::vector<const KMode*> kernel48;
  for (const KMode& k : KernelCta())
    if (k.vrefresh == 48)
    {
      bool seen = false;
      for (const KMode* o : kernel48)
        seen = seen || Same(TimingOf(*o), k);
      if (!seen)
        kernel48.push_back(&k);
    }
  Check(kernel48.size() == std::size(CTA_48HZ),
        "CTA_48HZ has " + std::to_string(std::size(CTA_48HZ)) + " timings, the kernel " +
            std::to_string(kernel48.size()));
  for (const KMode* k : kernel48)
  {
    bool in = false;
    for (const Timing& t : CTA_48HZ)
      in = in || Same(t, *k);
    Check(in, "CTA_48HZ has the kernel's " + Name(*k));
  }
  for (const Timing& t : CTA_48HZ)
  {
    bool in = false;
    for (const KMode* k : kernel48)
      in = in || Same(t, *k);
    Check(in, "a timing of CTA_48HZ of " + std::to_string(t.hdisplay) + "x" + std::to_string(t.vdisplay) +
                  " at " + std::to_string(t.clock) + " kHz is one of the kernel's 48 Hz modes");
  }

  // Doubled() of each mode of the tables
  int doubled = 0;
  std::set<int> made;
  for (const KMode& k : modes)
  {
    const KMode* k48 = Kernel48Of(k);
    for (const bool ntsc : {false, true})
    {
      const std::optional<Timing> d = Doubled(TimingOf(k), ntsc);
      if (!k48)
      {
        Check(!d, "nothing is made of " + Name(k) + (ntsc ? " at 47.952 Hz" : " at 48 Hz"));
        continue;
      }
      if (!d)
      {
        Check(false, "the 48 Hz mode is made of " + Name(k) + (ntsc ? " at 47.952 Hz" : ""));
        continue;
      }
      KMode want = *k48;
      if (ntsc)
        want.clock = k48->alternateClock;
      Check(Same(*d, want),
            Name(k) + " gives " + Name(*k48) + " at " + std::to_string(want.clock) + " kHz: " +
                std::to_string(d->clock) + " kHz");
      if (ntsc)
        Check(k48->alternateClock != k48->clock && std::abs(d->clock * 1001.0 / 1000.0 - k48->clock) < 1.0,
              Name(*k48) + " at 47.952 Hz is its clock divided by 1.001");
      ++doubled;
      made.insert(k48->vic);
    }
    // the 23.976 Hz variant of a 24 Hz mode (its clock as the kernel makes it) makes nothing
    if (k.vrefresh == 24 && k.alternateClock != k.clock)
    {
      Timing variant = TimingOf(k);
      variant.clock = k.alternateClock;
      Check(!Doubled(variant, false) && !Doubled(variant, true),
            "nothing is made of the 23.976 Hz variant of " + Name(k));
    }
  }
  // VICs 32 and 72 (1920x1080), 86 (2560x1080), 93 and 103 (3840x2160), 98 (4096x2160), 194 and 202 (7680x4320),
  // 210 (10240x4320), and HDMI VICs 3 and 4, double; 60, 65 and 79 (1280x720, 1680x720) and 121 (5120x2160) do not
  Check(made == std::set<int>{111, 112, 113, 114, 115, 116, 197, 205, 213},
        "the 48 Hz modes made of the 24 Hz modes of the tables: VICs 111 to 116, 197, 205, 213");
  for (const int vic : {32, 93, 98, 86, 194})
  {
    const KMode& k = KernelCta()[vic <= 127 ? vic - 1 : 127 + (vic - 193)];
    Check(k.vic == vic && Doubled(TimingOf(k), false).has_value(), "VIC " + std::to_string(vic) + " doubles");
  }
  for (const int vic : {60, 65, 79, 121, 5, 20, 31, 16, 34, 95})
  {
    const KMode& k = KernelCta()[vic - 1];
    Check(k.vic == vic && !Doubled(TimingOf(k), false) && !Doubled(TimingOf(k), true),
          "VIC " + std::to_string(vic) + " does not double");
  }
  Check(doubled == 22, "11 modes double, at 48 and at 47.952 Hz: " + std::to_string(doubled));
  // VIC 93 at 47.952 Hz: 593407 kHz, as the kernel gives VIC 114 at 1/1.001
  {
    const std::optional<Timing> d = Doubled(TimingOf(KernelCta()[93 - 1]), true);
    Check(d && d->clock == 593407, "VIC 93 at 47.952 Hz: 593407 kHz");
  }
  // CTA_60HZ and FourFifths()
  for (const Timing& t : CTA_60HZ)
  {
    bool in = false;
    for (const KMode& k : KernelCta())
      in = in || (k.vrefresh == 60 && Same(t, k));
    Check(in, "a timing of CTA_60HZ of " + std::to_string(t.hdisplay) + "x" + std::to_string(t.vdisplay) +
                  " is one of the kernel's 60 Hz modes");
  }
  {
    std::set<int> of60;
    for (const KMode& k : modes)
    {
      const std::optional<Timing> at48 = FourFifths(TimingOf(k), false), at47952 = FourFifths(TimingOf(k), true);
      Check(at48.has_value() == at47952.has_value(), Name(k) + ": both rates or none");
      const std::optional<Timing> twice = Doubled(TimingOf(k), false), made48 = Made(TimingOf(k), false);
      Check(!(at48 && twice) && made48.has_value() == (at48 || twice) &&
                (!made48 || SameTiming(*made48, at48 ? *at48 : *twice)) &&
                Made(TimingOf(k), true).has_value() == made48.has_value(),
            "Made() of " + Name(k) + " is the one of the two that there is");
      if (!at48)
        continue;
      of60.insert(k.vic);
      KMode want = k;
      want.clock = k.clock * 4 / 5;
      Check(k.vrefresh == 60 && 60LL * k.ht * k.vt == 1000LL * k.clock && Same(*at48, want) &&
                1000LL * at48->clock == 48LL * k.ht * k.vt,
            Name(k) + " at exactly 48 Hz: " + std::to_string(at48->clock) + " kHz");
      want.clock = at47952->clock;
      Check(Same(*at47952, want) && std::abs(at47952->clock * 1001.0 / 1000.0 - at48->clock) <= 0.51,
            Name(k) + " at 47.952 Hz: " + std::to_string(at47952->clock) + " kHz");
      Timing variant = TimingOf(k);
      variant.clock = k.alternateClock;
      Check(k.alternateClock != k.clock && !FourFifths(variant, false),
            "nothing is made of the 59.94 Hz variant of " + Name(k));
      variant = TimingOf(k);
      variant.flags = FLAG_NHSYNC | FLAG_PVSYNC;
      Check(!FourFifths(variant, false), "nothing is made of " + Name(k) + " with other syncs");
    }
    Check(of60 == std::set<int>{16, 76, 97, 102, 107}, "made of VICs 16, 76, 97, 102 and 107 (" +
                                                           std::to_string(of60.size()) + ")");
    const auto uhd = [](bool ntsc) { return FourFifths(TimingOf(KernelCta()[97 - 1]), ntsc); };
    Check(uhd(false) && uhd(false)->clock == 475200 && uhd(true) && uhd(true)->clock == 474725,
          "3840x2160: 475.2 MHz, 474.725 at 47.952 Hz");
    Check(FourFifths(TimingOf(KernelCta()[16 - 1]), false)->clock == 118800, "1920x1080: 118.8 MHz");
    Check(BaseRate(Shape::OF_60HZ) == 60.0f && BaseRate(Shape::OF_24HZ) == 24.0f, "the rate of what each is made of");
  }

  // What an EDID says of its limits: as kernel_modes.py reads each one
  for (const Display& d : Displays())
  {
    const Limits l = LimitsOf(d.edid);
    Check(l.hdmi == d.hdmi && l.tmdsKHz == d.tmdsKHz && l.frl == d.frl && l.minHz == d.minHz &&
              l.minLineKHz == d.minLineKHz,
          std::string("the limits of ") + d.name + ": HDMI " + std::to_string(l.hdmi) + ", TMDS " +
              std::to_string(l.tmdsKHz) + " kHz, FRL " + std::to_string(l.frl) + ", from " + std::to_string(l.minHz) +
              " Hz and " + std::to_string(l.minLineKHz) + " kHz");
  }
  {
    // (written here: each block and field, and what is no block of HDMI)
    const auto edidOf = [](const std::vector<uint8_t>& range, const std::vector<uint8_t>& blocks)
    {
      std::vector<uint8_t> e(256, 0);
      for (std::size_t i = 0; i < range.size(); ++i)
        e[108 + i] = range[i];
      e[128] = 2;
      e[129] = 3;
      e[130] = static_cast<uint8_t>(4 + blocks.size());
      for (std::size_t i = 0; i < blocks.size(); ++i)
        e[132 + i] = blocks[i];
      return e;
    };
    using Bytes = std::vector<uint8_t>;
    const Bytes hdmi14{0x67, 0x03, 0x0C, 0x00, 0x10, 0x00, 0x00, 60};
    const auto with = [](Bytes a, const Bytes& b)
    {
      a.insert(a.end(), b.begin(), b.end());
      return a;
    };
    const Bytes hf{0x67, 0xD8, 0x5D, 0xC4, 1, 120, 0x80, 0}, hfFrl{0x67, 0xD8, 0x5D, 0xC4, 1, 120, 0x80, 0x60};
    const Bytes scdb{0xE8, 0x79, 0, 0, 1, 120, 0x80, 0x30, 0};
    struct Case
    {
      const char* name;
      Bytes range, blocks;
      Limits want;
    };
    for (const Case& c : std::vector<Case>{
             {"nothing", {}, {}, {}},
             {"HDMI 1.4b, 300 MHz", {}, hdmi14, {true, 300000, false, 0, 0}},
             {"HDMI 1.4b that says no clock", {}, {0x65, 0x03, 0x0C, 0x00, 0x10, 0x00}, {true, 165000, false, 0, 0}},
             {"HDMI 2.0, 600 MHz", {}, with(hdmi14, hf), {true, 600000, false, 0, 0}},
             {"HDMI 2.1 with FRL", {}, with(hdmi14, hfFrl), {true, 600000, true, 0, 0}},
             {"the sink capability data block", {}, with(hdmi14, scdb), {true, 600000, true, 0, 0}},
             {"another vendor's block", {}, {0x67, 0x46, 0xD0, 0x00, 1, 120, 0x80, 0x60}, {}},
             {"a block that ends after the data blocks", {}, {0x7F, 0x03, 0x0C, 0x00, 0x10, 0x00, 0x00, 60}, {}},
             {"ranges", {0, 0, 0, 0xFD, 0, 48, 120, 30, 160}, {}, {false, 0, false, 48, 30}},
             {"ranges over 255", {0, 0, 0, 0xFD, 0x0F, 1, 120, 2, 160}, {}, {false, 0, false, 256, 257}},
             {"only the highest over 255", {0, 0, 0, 0xFD, 0x0A, 40, 120, 30, 160}, {}, {false, 0, false, 40, 30}},
         })
    {
      const Limits l = LimitsOf(edidOf(c.range, c.blocks));
      Check(l.hdmi == c.want.hdmi && l.tmdsKHz == c.want.tmdsKHz && l.frl == c.want.frl && l.minHz == c.want.minHz &&
                l.minLineKHz == c.want.minLineKHz,
            std::string("limits: ") + c.name);
    }
    Check(!LimitsOf({}).hdmi && !LimitsOf(Bytes(64, 0xFF)).hdmi, "no EDID, no limits");

    const Timing uhd = *FourFifths(TimingOf(KernelCta()[97 - 1]), false),
                 uhdNtsc = *FourFifths(TimingOf(KernelCta()[97 - 1]), true),
                 fhd = *FourFifths(TimingOf(KernelCta()[16 - 1]), false);
    const auto why = [](const Timing& t, const Limits& l)
    {
      const char* no = WithinLimits(t, l);
      return std::string(no ? no : "");
    };
    const std::string tmds = "the display says a lower TMDS clock than that mode needs",
                      hz = "the display says that its refresh rates begin above 48 Hz",
                      line = "the display says that its line rates begin above the one of that mode";
    Check(why(uhd, {}).empty(), "nothing said: inside");
    Check(why(uhd, {true, 600000, false, 0, 0}).empty() && why(uhd, {true, 475200, false, 0, 0}).empty(),
          "2160p in 600 MHz, and at its very clock: inside");
    Check(why(uhd, {true, 475000, false, 0, 0}) == tmds && why(uhd, {true, 300000, false, 0, 0}) == tmds &&
              why(uhd, {true, 0, false, 0, 0}) == tmds,
          "2160p over the TMDS clock that the display says: not");
    Check(why(uhd, {true, 300000, true, 0, 0}).empty(), "... but where it takes FRL");
    Check(why(uhd, {false, 300000, false, 0, 0}).empty(), "... or is not on HDMI");
    Check(why(fhd, {true, 300000, false, 0, 0}).empty() && why(fhd, {true, 100000, false, 0, 0}) == tmds,
          "1080p in 300 MHz: inside; in 100: not");
    Check(why(uhd, {false, 0, false, 48, 0}).empty() && why(uhdNtsc, {false, 0, false, 48, 0}).empty() &&
              why(uhd, {false, 0, false, 40, 0}).empty(),
          "refresh rates from 48 Hz: inside, 47.952 too");
    Check(why(uhd, {false, 0, false, 49, 0}) == hz && why(uhd, {false, 0, false, 58, 0}) == hz, "from 49: not");
    Check(why(uhd, {false, 0, false, 0, 108}).empty() && why(uhdNtsc, {false, 0, false, 0, 108}).empty() &&
              why(uhd, {false, 0, false, 0, 110}) == line && why(fhd, {false, 0, false, 0, 60}) == line,
          "line rates from 108 kHz: inside (2160p at 48 Hz has 108); from 110: not");
    Check(!why({}, {}).empty(), "no mode is inside of nothing");
  }

  // a timing that is not a mode: nothing
  Check(!Doubled({}, false) && !Doubled({74250, 1920, 2558, 2602, 2750, 1080, 1084, 1089, 0, 5}, false),
        "nothing is made of a timing without totals");
  {
    Timing t = TimingOf(KernelCta()[32 - 1]);
    t.flags |= FLAG_DBLSCAN;
    Check(!Doubled(t, false), "nothing is made of a doubled scan");
    t = TimingOf(KernelCta()[32 - 1]);
    t.flags = FLAG_NHSYNC | FLAG_NVSYNC;
    Check(!Doubled(t, false), "nothing is made of a 24 Hz mode of other syncs than CTA-861's");
    t = TimingOf(KernelCta()[32 - 1]);
    t.flags |= 1u << 14;
    Check(Doubled(t, false).has_value(), "the 3D layout or aspect ratio bits are not part of the timing");
  }

  // What a resolution of the mode is made of
  for (const auto& [place, clock, ntsc] : std::vector<std::tuple<int, int, bool>>{
           {0, 74250, false}, {17, 297000, true}, {4096, 1, false}, {999999999, 999999999, true}})
  {
    const std::string text = DoubledFrom(place, clock, ntsc);
    int p = -1, c = -1;
    bool n = !ntsc;
    Check(ParseDoubledFrom(text, p, c, n) && p == place && c == clock && n == ntsc, "read back: " + text);
  }
  Check(DoubledFrom(3, 74250, true) == "3/74250/1001" && DoubledFrom(3, 74250, false) == "3/74250/1000",
        "written: place/clock/1000 or 1001");
  for (const char* bad : {"", "1/2", "a/1/1000", "1/0/1000", "1/1/999", "1/1/1002", "1/1/1000/", "-1/1/1000",
                          "1/1/1000x", "1234567890/1/1000", " 1/1/1000", "1//1000", "/1/1000", "1/1/", "1/+1/1000"})
  {
    int p = 7, c = 7;
    bool n = false;
    Check(!ParseDoubledFrom(bad, p, c, n), std::string("not one: \"") + bad + "\"");
  }

  // The frame rates
  for (const float fps : {48.0f, 47.999f, 48.009f})
    Check(Is48(fps) && !Is47952(fps), "48 fps: " + std::to_string(fps));
  for (const float fps : {48000.0f / 1001.0f, 47.952f, 47.96f, 47.943f})
    Check(Is47952(fps) && !Is48(fps), "47.952 fps: " + std::to_string(fps));
  for (const float fps : {24.0f, 23.976f, 25.0f, 29.97f, 47.94f, 48.011f, 50.0f, 59.94f, 60.0f, 96.0f, 0.0f})
    Check(!Is48(fps) && !Is47952(fps), "not for the mode: " + std::to_string(fps));

  // Decide(): with the setting off, no whatever else is asked
  {
    int combinations = 0;
    bool allNo = true;
    for (int bits = 0; bits < (1 << 11); ++bits)
      for (const float fps : {24.0f, 47.952f, 48.0f, 60.0f})
        for (const float refresh : {0.0f, 48.0f, 60.0f, 120.0f})
          for (const Answer answer : {Answer::NONE, Answer::KEPT, Answer::REFUSED})
          {
            Query q;
            q.setting = false;
            q.fps = fps;
            q.refresh = refresh;
            q.of60.answer = q.of24.answer = answer;
            q.is3D = bits & 1;
            q.byOverride = bits & 2;
            q.wholeMultipleKept = bits & 4;
            q.progressive2D = bits & 8;
            q.announced = bits & 16;
            q.of24.base = bits & 32;
            q.known = bits & 64;
            q.otherAsked = bits & 128;
            q.of60.base = bits & 256;
            q.told3D = bits & 512;
            q.justRefused = bits & 1024;
            const Decision d = Decide(q);
            allNo = allNo && d.verdict == Verdict::NO && std::string(d.why) == "off";
            ++combinations;
          }
    Check(allNo, "with the setting off, no (\"off\") in each of " + std::to_string(combinations) + " combinations");
  }
  // ... each rule alone, from a video that is asked about
  const auto asked = []
  {
    Query q;
    q.setting = true;
    q.fps = 48.0f;
    q.progressive2D = true;
    q.refresh = 60.0f;
    q.of60.base = q.of24.base = true;
    q.known = true;
    return q;
  };
  {
    const Decision d = Decide(asked());
    Check(d.verdict == Verdict::ASK && d.shape == Shape::OF_60HZ,
          "a 48 fps video in 60 Hz, a 60 and a 24 Hz mode of CTA-861, a known display: asked about the one of 60 Hz");
    Query q = asked();
    q.fps = 47.952f;
    Check(Decide(q).verdict == Verdict::ASK, "... and at 47.952 fps");
  }
  struct Rule
  {
    const char* name;
    void (*set)(Query&);
    Verdict verdict;
    const char* why;
  };
  const Rule rules[] = {
      {"a video of 24 fps", [](Query& q) { q.fps = 24.0f; }, Verdict::NO, "the video is not of 47.952 or 48 fps"},
      {"a 3D video that the display is told of", [](Query& q) { q.is3D = q.told3D = true; }, Verdict::NO,
       "a 3D video, and the display switches to 3D by itself in a mode that it announces for it (\"Switch the "
       "display to 3D (HDMI)\": \"Automatic, keep 2160p\" or \"Off\" leaves that to its remote)"},
      {"a 3D video that it is not told of", [](Query& q) { q.is3D = true; }, Verdict::ASK,
       "the first time on this display at this size: it is asked"},
      {"an override", [](Query& q) { q.byOverride = true; }, Verdict::NO,
       "a refresh rate override of advancedsettings.xml chose the mode"},
      {"a whole-number multiple kept", [](Query& q) { q.wholeMultipleKept = true; }, Verdict::NO,
       "the mode the display is in is kept as a whole-number multiple"},
      {"Kodi's choice interlaced or 3D or no mode of the list", [](Query& q) { q.progressive2D = false; },
       Verdict::NO, "Kodi's choice is not a progressive 2D mode of the display"},
      {"Kodi's choice at 48 Hz", [](Query& q) { q.refresh = 48.0f; }, Verdict::NO,
       "Kodi's choice shows each picture the same number of times already"},
      {"Kodi's choice at 96 Hz", [](Query& q) { q.refresh = 96.0f; }, Verdict::NO,
       "Kodi's choice shows each picture the same number of times already"},
      {"Kodi's choice at 144 Hz", [](Query& q) { q.refresh = 144.0f; }, Verdict::NO,
       "Kodi's choice shows each picture the same number of times already"},
      {"announced", [](Query& q) { q.announced = true; }, Verdict::NO,
       "the display announces a mode at the video's rate at that size"},
      {"no mode of 60 Hz nor of 24", [](Query& q) { q.of60.base = q.of24.base = false; }, Verdict::NO,
       "the display has no 60 Hz mode of CTA-861 at that size, nor a 24 Hz one whose 48 Hz mode CTA-861 has (in "
       "the whitelist, where there is one)"},
      {"no 60 Hz mode", [](Query& q) { q.of60.base = false; }, Verdict::ASK,
       "the first time on this display at this size: it is asked"},
      {"no 24 Hz mode", [](Query& q) { q.of24.base = false; }, Verdict::ASK,
       "the first time on this display at this size: it is asked"},
      {"no 24 Hz mode, and the other outside of what the EDID says",
       [](Query& q) { q.of24.base = false; q.of60.limit = "outside"; }, Verdict::NO, "outside"},
      {"a display not known", [](Query& q) { q.known = false; }, Verdict::NO,
       "the display is not known by its EDID"},
      {"both refused", [](Query& q) { q.of60.answer = q.of24.answer = Answer::REFUSED; }, Verdict::NO,
       "the display did not keep it (refused, no answer, or the driver did not take it); turn the setting off and "
       "on to ask again"},
      {"one refused, the other outside of what the EDID says",
       [](Query& q) { q.of24.answer = Answer::REFUSED; q.of60.limit = "outside"; }, Verdict::NO,
       "the display did not keep it (refused, no answer, or the driver did not take it); turn the setting off and "
       "on to ask again"},
      {"one refused in this video", [](Query& q) { q.of60.answer = Answer::REFUSED; q.justRefused = true; },
       Verdict::NO,
       "one shape of 48 Hz was not kept in this video: the other one is asked with the next video of 47.952 or 48 "
       "fps"},
      {"kept", [](Query& q) { q.of60.answer = Answer::KEPT; }, Verdict::USE, "the display kept it"},
      {"the other one kept, after a refusal in this video",
       [](Query& q) { q.of60.answer = Answer::REFUSED; q.of24.answer = Answer::KEPT; q.justRefused = true; },
       Verdict::USE, "the display kept it"},
      {"another question open", [](Query& q) { q.otherAsked = true; }, Verdict::NO,
       "a question about another mode is open"},
      {"kept, with another question open", [](Query& q) { q.of60.answer = Answer::KEPT; q.otherAsked = true; },
       Verdict::USE, "the display kept it"},
      {"Kodi's choice at 120 Hz (2.5 times)", [](Query& q) { q.refresh = 120.0f; }, Verdict::ASK,
       "the first time on this display at this size: it is asked"},
      {"Kodi's choice at 50 Hz", [](Query& q) { q.refresh = 50.0f; }, Verdict::ASK,
       "the first time on this display at this size: it is asked"},
  };
  for (const Rule& r : rules)
  {
    Query q = asked();
    r.set(q);
    const Decision d = Decide(q);
    Check(d.verdict == r.verdict && std::string(d.why) == r.why,
          std::string(r.name) + ": " + std::to_string(static_cast<int>(d.verdict)) + " \"" + d.why + "\"");
  }
  // ... in their order: each rule before the next ones
  {
    Query q = asked();
    q.is3D = q.told3D = true;
    q.of60.answer = q.of24.answer = Answer::KEPT;
    Check(Decide(q).verdict == Verdict::NO, "a 3D video that the display is told of gets no mode that it kept");
    q = asked();
    q.byOverride = true;
    q.of60.answer = q.of24.answer = Answer::KEPT;
    Check(Decide(q).verdict == Verdict::NO, "an override is not replaced by a mode that the display kept");
    q = asked();
    q.wholeMultipleKept = true;
    q.of60.answer = q.of24.answer = Answer::KEPT;
    Check(Decide(q).verdict == Verdict::NO, "a mode kept as a multiple is not replaced by one the display kept");
    q = asked();
    q.announced = true;
    q.of60.answer = q.of24.answer = Answer::KEPT;
    Check(Decide(q).verdict == Verdict::NO, "an announced mode is not replaced by one the display kept");
    q = asked();
    q.fps = 47.952f;
    q.refresh = 47.952f * 2;
    Check(Decide(q).verdict == Verdict::NO, "47.952 fps in 95.904 Hz: each picture twice already");
  }

  // which of the two: every state of each of them
  {
    int cases = 0;
    bool right = true;
    std::string first;
    const Answer answers[] = {Answer::NONE, Answer::KEPT, Answer::REFUSED};
    for (int a60 = 0; a60 < 5; ++a60) // 0 to 2: that answer; 3: not asked, outside of the limits; 4: no mode
      for (int a24 = 0; a24 < 4; ++a24) // (3: no mode)
        for (const bool just : {false, true})
        {
          Query q = asked();
          q.of60 = {a60 < 4, a60 == 3 ? "outside" : nullptr, a60 < 3 ? answers[a60] : Answer::NONE};
          q.of24 = {a24 < 3, nullptr, a24 < 3 ? answers[a24] : Answer::NONE};
          q.justRefused = just;
          // kept first, the one of 60 Hz before; then not asked, the one of 60 Hz before
          Verdict want = Verdict::NO;
          Shape shape = Shape::OF_60HZ;
          if (a60 == 1 || a24 == 1)
          {
            want = Verdict::USE;
            shape = a60 == 1 ? Shape::OF_60HZ : Shape::OF_24HZ;
          }
          else if ((a60 == 0 || a24 == 0) && !just)
          {
            want = Verdict::ASK;
            shape = a60 == 0 ? Shape::OF_60HZ : Shape::OF_24HZ;
          }
          const Decision d = Decide(q);
          ++cases;
          if (d.verdict != want || (want != Verdict::NO && d.shape != shape))
          {
            right = false;
            if (first.empty())
              first = std::to_string(a60) + "/" + std::to_string(a24) + (just ? "/just refused" : "");
          }
        }
    Check(right, "which one is used or asked, in each of " + std::to_string(cases) + " states; not in: " + first);
    Query q = asked();
    q.of60.answer = Answer::KEPT;
    q.of60.limit = "outside";
    Check(Decide(q).verdict == Verdict::USE, "one that the display kept is used, whatever its EDID says");
  }

  // The answers
  {
    Check(KeyOf("abc", 3840, 2160, true, Shape::OF_60HZ) == "abc/3840x2160/HDR/of-60-Hz" &&
              KeyOf("abc", 3840, 2160, true, Shape::OF_24HZ) == "abc/3840x2160/HDR",
          "the key of the mode made of the 60 Hz one is its own; that of the other is the one of before there were two");
    const std::string a = KeyOf("abc", 3840, 2160, false), b = KeyOf("abc", 3840, 2160, true);
    Check(a == "abc/3840x2160/SDR" && b == "abc/3840x2160/HDR", "the key: display/WxH/SDR or HDR");
    CAnswers answers;
    Check(answers.Empty() && answers.Of(a) == Answer::NONE && answers.Text().empty(), "no answers at first");
    Check(!answers.Set("", Answer::KEPT) && !answers.Set(a, Answer::NONE), "no answer without a key or a value");
    Check(answers.Set(a, Answer::KEPT) && !answers.Set(a, Answer::KEPT) && answers.Set(b, Answer::REFUSED),
          "an answer kept (changed once)");
    Check(answers.Of(a) == Answer::KEPT && answers.Of(b) == Answer::REFUSED && answers.Of("x") == Answer::NONE,
          "each key has its answer");
    const std::string text = answers.Text();
    // (in the order of the keys)
    Check(text == b + "\trefused\n" + a + "\tkept\n", "kept as text: " + text);
    CAnswers back;
    back.Parse(text);
    Check(back.Text() == text, "read back");
    CAnswers windows;
    windows.Parse(a + "\tkept\r\n" + b + "\trefused\r\n");
    Check(windows.Of(a) == Answer::KEPT && windows.Of(b) == Answer::REFUSED, "lines of Windows read");
    CAnswers bad;
    bad.Parse("no tab\n\tkept\nk\tmaybe\nk\tkept\textra\n" + a + "\tkept");
    Check(bad.Text() == a + "\tkept\n", "lines that are not one are left out: " + bad.Text());
    CAnswers again;
    again.Parse(text);
    again.Parse("");
    Check(again.Empty(), "a text read again replaces the answers");
    Check(answers.Forget() && answers.Empty() && !answers.Forget(), "forgotten, once");
  }

  // The resolutions made
  {
    Check(FIRST_DOUBLED > 0x10000 && !CDoubledModes<int>::Is(FIRST_DOUBLED - 1) && CDoubledModes<int>::Is(FIRST_DOUBLED),
          "a place of a resolution made is beyond every place of a list");
    CDoubledModes<std::string> m;
    const int a = m.Add("A", "1/74250/1000", 20, 20, -1);
    const int b = m.Add("B", "1/74250/1001", 20, 20, -1);
    const int c = m.Add("C", "1/74250/1000", 21, 21, -1);
    const int d = m.Add("D", "1/74250/1000", 21, 30, -1);
    Check(a == FIRST_DOUBLED && b == FIRST_DOUBLED + 1 && c == FIRST_DOUBLED + 2 && d == FIRST_DOUBLED + 3,
          "each one at a place of its own (another choice it was made for, too)");
    Check(m.Add("A2", "1/74250/1000", 20, 20, -1) == a && *m.Of(a) == "A" && m.Add("D2", "1/74250/1000", 21, 30, -1) == d,
          "the same mode and choices: the same place, unchanged");
    Check(m.FallbackOf(a) == 20 && m.FallbackOf(c) == 21 && m.FallbackOf(d) == 21 && m.FallbackOf(17) == 17 &&
              m.FallbackOf(FIRST_DOUBLED + 99) == FIRST_DOUBLED + 99,
          "Kodi's own choice of each; any other place is itself");
    Check(m.StartOf(a) == 20 && m.StartOf(c) == 21 && m.StartOf(d) == 30 && m.StartOf(17) == 17 &&
              m.StartOf(FIRST_DOUBLED + 99) == FIRST_DOUBLED + 99,
          "the choice that each was made for; any other place is itself");
    Check(m.Live(a) && !m.Live(17) && !m.Live(FIRST_DOUBLED + 99) && m.Of(FIRST_DOUBLED + 99) == nullptr &&
              m.Of(17) == nullptr,
          "live: only those made");
    const std::string* kept = m.Of(a);
    m.NewList();
    Check(!m.Live(a) && m.Of(a) == kept && *m.Of(a) == "A" && m.FallbackOf(a) == 20 && m.StartOf(a) == 20,
          "with a new list: stale, and unchanged where it is");
    const int a2 = m.Add("A'", "1/74250/1000", 20, 20, -1);
    Check(a2 == FIRST_DOUBLED + 4 && m.Live(a2) && *m.Of(a) == "A", "made again with the new list: a new place");
    CDoubledModes<int> full;
    bool ok = true;
    for (std::size_t i = 0; i < MAX_DOUBLED; ++i)
      ok = ok && full.Add(static_cast<int>(i), std::to_string(i), 0, 0, -1) == FIRST_DOUBLED + static_cast<int>(i);
    Check(ok && full.Add(0, "more", 0, 0, -1) == -1 && full.Add(0, "0", 0, 0, -1) == FIRST_DOUBLED,
          "at most MAX_DOUBLED made; one made is found again");
    // chosen again while the display is in one made: the same one keeps its place, which stands in for the new choice
    CDoubledModes<std::string> n;
    const int x = n.Add("X", "x", 20, 20, -1);
    const int y = n.Add("Y", "y", 20, 20, x);
    Check(x == FIRST_DOUBLED && y == x + 1 && n.FallbackOf(x) == 20 && n.StartOf(x) == 20,
          "another one, from inside one made: a place of its own, the one the display is in unchanged");
    Check(n.Add("X2", "x", 34, 36, x) == x && *n.Of(x) == "X" && n.FallbackOf(x) == 34 && n.StartOf(x) == 36 &&
              n.Size() == 2,
          "the same one, from inside it: its place, which stands in for the new choice");
    Check(n.Add("X3", "x", 20, 20, y) == x + 2 && n.FallbackOf(x) == 34 && n.Add("X4", "x", 34, 36, 17) == x,
          "the same one, from inside another or from a mode of the list: as ever");
    n.NewList();
    Check(n.Add("X5", "x", 34, 36, x) == x + 3 && n.Live(x + 3) && n.FallbackOf(x) == 34 && n.StartOf(x) == 36,
          "the same one, from inside one made with the list before: a new place, the one before unchanged");
  }

  if (g_failures)
    std::printf("FAILED (%d of %d)\n", g_failures, g_checks);
  else
    std::printf("ALL PASSED: %d of %d\n", g_checks, g_checks);
  return g_failures ? 1 : 0;
}
