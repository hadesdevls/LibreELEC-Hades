/*
 *  Copyright (C) 2026 Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// Exercise the reader, the signal decision and what both pages tell the viewer.
// No physical display, vendor library or EDID from a user's machine is needed.
#include "DVDisplaySignal.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <format>
#include <map>
#include <numeric>
#include <utility>

using namespace KODI::UTILS;
namespace DV = KODI::WINDOWING::GBM::DV_DISPLAY;
using Bytes = std::vector<uint8_t>;
using Keys = std::map<std::string, std::string>;

struct StringUtils
{
  template<class... A>
  static std::string Format(std::string_view text, A&&... a)
  {
    return std::vformat(text, std::make_format_args(a...));
  }
};

#include "dolby_reader.inc"

// Only the raw EDID fields of CDisplayInfo take part in these decisions.
std::unique_ptr<CDisplayInfo> CDisplayInfo::Create(const Bytes& edid, bool)
{
  return std::unique_ptr<CDisplayInfo>(new CDisplayInfo(edid));
}
void CDisplayInfo::DiInfoDeleter::operator()(di_info*) {}
static float hdrPeak = 0.0f;
float CDisplayInfo::DesiredContentMaxLuminance() const
{
  return hdrPeak;
}
CDisplayInfo::~CDisplayInfo() = default;

static Keys Declared(const CDisplayInfo* display)
{
  Keys keys;
  if (!display)
    return keys;
#include "dolby_declared.inc"
  return keys;
}

static Keys Player(const CDisplayInfo* display, std::string reason)
{
  auto DisplayDolbyVisionSupport = [display] { return std::string(DV::DisplayState(display)); };
#include "dolby_player.inc"
}

static Bytes Edid(const Bytes& data, unsigned int extensions = 1)
{
  assert(data.size() <= 123);
  Bytes bytes(256);
  std::fill_n(bytes.begin() + 1, 6, 255);
  bytes[18] = 1;
  bytes[19] = 4;
  bytes[126] = extensions;
  bytes[128] = 2;
  bytes[129] = 3;
  bytes[130] = 4 + data.size();
  std::copy(data.begin(), data.end(), bytes.begin() + 132);
  for (int offset : {0, 128})
    bytes[offset + 127] = -std::accumulate(bytes.begin() + offset, bytes.begin() + offset + 127, 0);
  return bytes;
}

static Bytes Dolby(unsigned int version, unsigned int length, unsigned int interface = 0)
{
  assert(length >= 5 && length <= 31);
  Bytes block{static_cast<uint8_t>(0xe0 | length), 1, 0x46, 0xd0, 0,
              static_cast<uint8_t>(version << 5)};
  block.resize(1 + length);
  if (interface)
    block.at(version == 1 ? 8 : 7) = interface;
  return block;
}

static Bytes Both(Bytes a, const Bytes& b)
{
  a.insert(a.end(), b.begin(), b.end());
  return a;
}

int main()
{
  using S = DV::Signal;
  const Bytes v4{0xe9, 1, 0x46, 0xd0, 0, 0x81, 0, 0, 0, 0};
  const Bytes ll = Dolby(2, 11);
  const Bytes mixed = Dolby(2, 11, 3);
  const Bytes qs{0xe2, 0, 0x40};
  auto check = [](const Bytes& edid, std::string tv, std::string version,
                  std::string state, std::string why, S enabled, bool unknown = false)
  {
    auto info = edid.empty() ? nullptr : CDisplayInfo::Create(edid);
    auto* display = info.get();
    const Keys declared = Declared(display);
    if (!display)
      assert(declared.empty());
    else
    {
      assert(declared.at("hades.tv.dv") == tv);
      assert(declared.contains("hades.tv.dvversion") == !version.empty());
      if (!version.empty())
        assert(declared.at("hades.tv.dvversion") == version);
    }
    for (const bool allowLL : {false, true})
      for (const bool allowOld : {false, true})
      {
        const auto signal = DV::SignalOf(display, [=] { return allowLL; }, [=] { return allowOld; });
        const bool optIn = (enabled == S::LOW_LATENCY && allowLL) || (enabled == S::HDMI14B && allowOld);
        assert(signal == (optIn ? enabled : S::STANDARD));
        const std::string reason = DV::Reason(display, signal);
        assert(reason == (optIn ? "" : why));
        const auto player = Player(display, reason);
        assert(player.at("hades.dv.display") == state);
        assert(player.at("hades.dv.reason") == (unknown ? "unread" : reason));
        assert(Player(display, "settings").at("hades.dv.reason") == "settings");
      }
  };
  auto v1 = Dolby(1, 11, 1);
  v1[6] = 14 << 1;
  v1[7] = 9 << 1;
  const auto first = Declared(CDisplayInfo::Create(Edid(v1)).get());
  assert(first.at("hades.tv.dvpeak") == "800");
  assert(first.at("hades.tv.dvblack") == "0.005");
  auto v2 = mixed;
  v2[6] = 4 << 3;
  v2[7] |= 15 << 3;
  // 12-bit PQ levels 3030 and 80, about 896.54 and 0.008278 cd/m2.
  const auto second = Declared(CDisplayInfo::Create(Edid(v2)).get());
  assert(second.contains("hades.tv.dvpeak") && second.at("hades.tv.dvpeak") == "897");
  assert(second.contains("hades.tv.dvblack") && second.at("hades.tv.dvblack") == "0.0083");
  const auto black = Declared(CDisplayInfo::Create(Edid(ll)).get());
  assert(black.at("hades.tv.dvblack") == "0" && black.at("hades.tv.dvpeak") == "94");
  for (const auto& block : {v4, Dolby(2, 10), Dolby(1, 14), Dolby(0, 25), Both(ll, v4)})
  {
    const auto keys = Declared(CDisplayInfo::Create(Edid(block)).get());
    assert(!keys.contains("hades.tv.dvpeak") && !keys.contains("hades.tv.dvblack"));
  }
  std::puts("ok: declared Dolby targets in nits, in PQ, or absent");
  check(Edid(v4), "unread", "4", "", "display", S::STANDARD, true);
  check(Edid(Both(v4, v4)), "unread", "4", "", "display", S::STANDARD, true);
  for (unsigned int version = 3; version <= 7; ++version)
    check(Edid(Dolby(version, 11, 3)), "unread", std::to_string(version), "", "display", S::STANDARD, true);
  check(Edid(Dolby(2, 10)), "unread", "2", "", "display", S::STANDARD, true);
  std::puts("ok: unknown interfaces never claim Low-Latency");
  check(Edid(ll), "ll", "2", "lowlatency", "lloff", S::LOW_LATENCY);
  check(Edid(Dolby(2, 11, 1)), "ll", "2", "lowlatency", "lloff", S::LOW_LATENCY);
  check(Edid(Dolby(2, 11, 2)), "stdll", "2", "standard", "", S::STANDARD);
  check(Edid(mixed), "stdll", "2", "standard", "", S::STANDARD);
  check(Edid(Dolby(1, 11, 1)), "stdll", "1", "standard", "", S::STANDARD);
  std::puts("ok: four v2 interfaces and v1 Standard");
  check(Edid(Both(qs, Dolby(0, 25))), "old", "0", "legacy", "legacy", S::HDMI14B);
  check(Edid(Both(qs, Dolby(1, 14))), "old", "1", "legacy", "legacy", S::HDMI14B);
  check(Edid(Both(qs, Dolby(1, 11))), "old", "1", "legacy", "legacy", S::HDMI14B);
  check(Edid(Dolby(1, 11)), "old", "1", "legacy", "legacy", S::STANDARD);
  for (auto reserved : {2, 3})
    check(Edid(Dolby(1, 11, reserved)), "unread", "1", "", "legacy", S::STANDARD, true);
  std::puts("ok: older signaling and reserved fields");
  auto bad = Edid(v4);
  bad.back() ^= 1;
  check(bad, "unread", "", "invalid", "invalid", S::STANDARD);
  check(Edid(Both(v4, ll)), "unread", "", "invalid", "invalid", S::STANDARD);
  check(Edid(Both(ll, v4)), "unread", "", "invalid", "invalid", S::STANDARD);
  check(Edid({0xe4, 1, 0x46, 0xd0, 0}), "unread", "", "invalid", "invalid", S::STANDARD);
  check(Edid({}, 2), "none", "", "part", "edidpart", S::STANDARD);
  check(Edid({}), "none", "", "none", "nodv", S::STANDARD);
  check({}, "", "", "", "display", S::STANDARD);
  std::puts("ok: malformed, conflicting, incomplete and absent declarations");
  // The display whose user tries it, or saw it: the Standard mode up to 2160p30, and both pages go on
  // saying that its block is not known. A block that is known stays as it is.
  for (unsigned int version = 0; version <= 7; ++version)
    for (const auto& block : {Dolby(version, 9), Dolby(version, 11, 1), Dolby(version, 11, 2), Dolby(version, 14)})
    {
      const auto edid = Edid(Both(qs, block));
      const auto before = CDisplayInfo::Create(edid);
      const auto after = CDisplayInfo::Create(edid);
      after->TakeDolbyVisionAsTried();
      const bool unknown = version > 2;
      assert(before->DolbyVisionUnknownVersion() == unknown && after->DolbyVisionTried() == unknown);
      assert((DV::Capabilities(before.get(), true) == DV::Capabilities(after.get(), true)) == !unknown);
      assert(Declared(before.get()) == Declared(after.get()));
      assert(std::string(DV::DisplayState(before.get())) == DV::DisplayState(after.get()));
      if (!unknown)
        continue;
      const auto never = [] { return true; };
      const S signal = DV::SignalOf(after.get(), never, never);
      assert(signal == S::STANDARD && *DV::Reason(before.get(), signal) && !*DV::Reason(after.get(), signal));
      assert(!DV::Takes2160p60(*after, signal) && DV::DmVersion(*after, signal) == 0);
      assert(Player(after.get(), "").at("hades.dv.display").empty() && Player(after.get(), "").at("hades.dv.reason").empty());
    }
  std::puts("ok: a display of an unknown block that its user tries takes the Standard mode, and no other one changes");
  // ... or Low-Latency, whatever the setting of Low-Latency says, with or without the RGB range
  for (unsigned int version = 0; version <= 7; ++version)
    for (const auto& block : {Dolby(version, 9), Dolby(version, 11, 1), Dolby(version, 11, 2)})
      for (const bool range : {false, true})
      {
        const auto edid = Edid(range ? Both(qs, block) : block);
        const auto before = CDisplayInfo::Create(edid);
        const auto after = CDisplayInfo::Create(edid);
        after->TakeDolbyVisionAsTried(true);
        const bool unknown = version > 2;
        assert(after->DolbyVisionTried() == unknown && after->LowLatencyDolbyVisionTried() == unknown);
        assert((DV::Capabilities(before.get(), true) == DV::Capabilities(after.get(), true)) == !unknown);
        assert(Declared(before.get()) == Declared(after.get()));
        assert(std::string(DV::DisplayState(before.get())) == DV::DisplayState(after.get()));
        // (it does not count as a TV in its game mode, which people are told of)
        assert(before->SupportsLowLatencyDolbyVisionOnly() == after->SupportsLowLatencyDolbyVisionOnly());
        if (!unknown)
          continue;
        for (const bool on : {false, true})
        {
          const auto say = [on] { return on; };
          const S signal = DV::SignalOf(after.get(), say, say);
          assert(signal == S::LOW_LATENCY);
          assert(!*DV::Reason(after.get(), signal) && !DV::NeedsRangeSelection(signal));
          assert(!DV::Takes2160p60(*after, signal) && !after->SupportsStandardDolbyVision());
        }
      }
  std::puts("ok: ... or Low-Latency, which its own setting does not decide");
  // The Standard mode on a display that says Low-Latency only: up to 2160p30 or at 2160p60, whatever Low-Latency's setting
  // says, and both pages go on saying what it declares. No other block changes, nor one without the RGB range.
  for (unsigned int version = 0; version <= 7; ++version)
    for (const auto& block : {Dolby(version, 9), Dolby(version, 11), Dolby(version, 11, 1), Dolby(version, 11, 2),
                              Dolby(version, 11, 3), Dolby(version, 14)})
      for (const bool range : {false, true})
        for (const bool at60 : {false, true})
        {
          const auto edid = Edid(range ? Both(qs, block) : block);
          const auto before = CDisplayInfo::Create(edid);
          const auto after = CDisplayInfo::Create(edid);
          after->TakeStandardDolbyVisionAsTried(at60);
          const bool changes = range && version == 2 && before->SupportsLowLatencyDolbyVisionOnly();
          assert(before->StandardDolbyVisionTriable() == changes && after->StandardDolbyVisionTried() == changes);
          assert(!after->DolbyVisionTried() && !after->LowLatencyDolbyVisionTried());
          assert((DV::Capabilities(before.get(), true) == DV::Capabilities(after.get(), true)) == !changes);
          assert(Declared(before.get()) == Declared(after.get()));
          assert(std::string(DV::DisplayState(before.get())) == DV::DisplayState(after.get()));
          if (!changes)
            continue;
          assert(!after->StandardDolbyVisionTriable() && !after->SupportsLowLatencyDolbyVisionOnly());
          assert(after->SupportsLowLatencyDolbyVision2160p60() && after->GetDolbyVideoBlock().targetMaxPq == before->GetDolbyVideoBlock().targetMaxPq);
          for (const bool on : {false, true})
          {
            const auto say = [on] { return on; };
            const S signal = DV::SignalOf(after.get(), say, say);
            assert(signal == S::STANDARD);
            assert(!*DV::Reason(after.get(), signal) && DV::NeedsRangeSelection(signal));
            assert(DV::Takes2160p60(*after, signal) == at60 && DV::Takes2160p60(*after, S::LOW_LATENCY));
          }
        }
  std::puts("ok: the Standard mode on a display of Low-Latency only, up to 2160p30 or at 2160p60, and what it declares stays");
  // the display that Low-Latency is mapped to: the peak of the HDR block and the primaries of the base block, where they
  // are those of a panel
  struct Case
  {
    double xy[6];
    float peak;
    double nits;
    bool own;
  };
  const Case cases[] = {
      {{0.640, 0.330, 0.300, 0.600, 0.150, 0.060}, 0.0f, 500, false}, // BT.709: says nothing of the panel
      {{0.655, 0.330, 0.285, 0.625, 0.150, 0.060}, 603.7f, 603.7, false}, // 1.12 times it
      {{0.680, 0.320, 0.265, 0.690, 0.150, 0.060}, 1015.3f, 1015.3, true}, // P3
      {{0.690, 0.308, 0.240, 0.712, 0.140, 0.052}, 1000.0f, 1000, true}, // a QD-OLED monitor
      {{0.708, 0.292, 0.170, 0.797, 0.131, 0.046}, 20.0f, 100, false}, // BT.2020: the signal, not the panel
      {{0.265, 0.690, 0.680, 0.320, 0.150, 0.060}, 12000.0f, 4000, false}, // red and green the other way
      {{0.680, 0.320, 0.500, 0.450, 0.450, 0.100}, -3.0f, 500, false}, // the white is outside
      {{0, 0, 0, 0, 0, 0}, std::nanf(""), 500, false},
      {{0.999, 0.300, 0.001, 0.999, 0.150, 0.001}, 400.0f, 400, false}, // no colour is there
  };
  for (const auto& c : cases)
  {
    Bytes edid = Edid(Both(qs, v4));
    std::array<unsigned int, 8> code{0, 0, 0, 0, 0, 0, 320, 337};
    for (int i = 0; i < 6; ++i)
      code[i] = static_cast<unsigned int>(std::lround(c.xy[i] * 1024.0));
    for (int i = 0; i < 8; ++i)
    {
      edid[27 + i] = code[i] >> 2;
      edid[25 + i / 4] |= (code[i] & 3) << (6 - 2 * (i % 4));
    }
    edid[127] = 0;
    edid[127] = -std::accumulate(edid.begin(), edid.begin() + 127, 0);
    hdrPeak = c.peak;
    const auto info = CDisplayInfo::Create(edid);
    info->TakeDolbyVisionAsTried(true);
    const auto& dv = info->GetDolbyVideoBlock();
    assert(std::fabs(dv.targetMaxNits - c.nits) < 0.01 && dv.targetMinNits == 0 && !dv.targetMaxPq && !dv.targetMinPq);
    const double p3[] = {0.680, 0.320, 0.265, 0.690, 0.150, 0.060};
    const double got[] = {dv.redX, dv.redY, dv.greenX, dv.greenY, dv.blueX, dv.blueY};
    for (int i = 0; i < 6; ++i)
      assert(got[i] == (c.own ? code[i] / 1024.0 : p3[i]));
    const auto target = DolbyTriedTargetOf(info->Edid(), hdrPeak);
    assert(target.primariesDeclared == c.own && target.peakDeclared == (std::isfinite(c.peak) && c.peak > 0.0f));
    // (in Standard the display maps, and nothing is taken for it)
    const auto standard = CDisplayInfo::Create(edid);
    standard->TakeDolbyVisionAsTried();
    assert(!standard->GetDolbyVideoBlock().targetMaxNits && !standard->GetDolbyVideoBlock().redX);
  }
  assert(DolbyTriedTargetOf({}, 0.0).peak == 500.0 && !DolbyTriedTargetOf(Bytes(127), 700.0).primariesDeclared);
  std::puts("ok: ... mapped to the peak of its HDR block and to its own primaries where they are a panel's");
}
