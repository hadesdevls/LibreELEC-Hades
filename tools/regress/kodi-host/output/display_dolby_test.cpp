/*
 *  Copyright (C) 2026 Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// Exercise the reader, the signal decision and what both pages tell the viewer.
// No physical display, vendor library or EDID from a user's machine is needed.
#include "DVDisplaySignal.h"

#include <algorithm>
#include <cassert>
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
}
