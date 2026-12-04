// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Hades 1.3.2, host test: the HDR metadata that the end of native Dolby Vision gives back are those of Kodi's own
// HDR state (CSnapshot::SetIntents() with HDR_OUTPUT_METADATA, a blob, as CWinSystemGbm::HandBackIntents() gives
// it), not the blob that the capture found, on a model of the kernel (IKms).
//
// The case of a report (amdgpu): a Dolby Vision video opened while an HDR10 one was paused. Kodi's request that took
// the HDR10 metadata away had not gone out when the capture read the kernel, which still had them (32 bytes) and
// BT2020_RGB; the end gave both back, and the menus went on with the HDR10 metadata. Here the end leaves the
// metadata empty, as Kodi asks, and the rest as found. Where Kodi's state and the capture agree (no request of
// Kodi's waiting: every other start) the plan is the one without the intent, change for change.
//
// Against the header before (no intent of a blob), the checks of case 1 fail.
//
// g++ -std=c++20 -Wall -Wextra -fsanitize=address,undefined -I<kodi>/xbmc/windowing/gbm
#include "drm/OutputState.h"

#include <cstdio>
#include <map>
#include <string>
#include <vector>

using namespace KODI::WINDOWING::GBM::OUTPUT_STATE;
using Plan = CSnapshot::Plan;

namespace
{
int g_failures = 0, g_checks = 0;
void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

constexpr uint32_t CONNECTOR = 459;
constexpr uint32_t P_HDR = 10, P_COLORSPACE = 11, P_TUNNEL = 12;
constexpr uint64_t DEFAULT = 0, BT2020_RGB = 9;

// The kernel: the properties of one connector, and its blobs
struct Kms : IKms
{
  std::map<uint32_t, uint64_t> values;
  std::map<uint32_t, std::vector<uint8_t>> blobs;
  uint32_t next = 500;
  std::optional<std::map<uint32_t, uint64_t>> Values(Role role, uint32_t object) override
  {
    if (role == Role::CONNECTOR && object == CONNECTOR)
      return values;
    return std::map<uint32_t, uint64_t>{};
  }
  std::optional<std::vector<uint8_t>> BlobData(uint32_t blob) override
  {
    const auto it = blobs.find(blob);
    return it == blobs.end() ? std::nullopt : std::optional<std::vector<uint8_t>>(it->second);
  }
  uint32_t CreateBlob(const std::vector<uint8_t>& data) override
  {
    blobs[next] = data;
    return next++;
  }
  void DestroyBlob(uint32_t blob) override { blobs.erase(blob); }
  int Commit(const std::vector<Change>& changes, bool testOnly) override
  {
    if (!testOnly)
      for (const auto& change : changes)
        values[change.property] = change.value;
    return 0;
  }
};

std::vector<ObjectInfo> Objects()
{
  ObjectInfo connector{Role::CONNECTOR, CONNECTOR, {}};
  const auto property = [](uint32_t id, const char* name, Kind kind)
  {
    PropertyInfo info;
    info.id = id;
    info.name = name;
    info.kind = kind;
    return info;
  };
  PropertyInfo hdr = property(P_HDR, "HDR_OUTPUT_METADATA", Kind::BLOB);
  PropertyInfo colorspace = property(P_COLORSPACE, "Colorspace", Kind::ENUM);
  colorspace.enums = {{"Default", DEFAULT}, {"BT2020_RGB", BT2020_RGB}};
  PropertyInfo tunnel = property(P_TUNNEL, "DVBRIDGE_DV_STANDARD_LAB", Kind::RANGE);
  tunnel.max = 1;
  connector.properties = {hdr, colorspace, tunnel};
  return {connector};
}

// What the transport of the kernel's backends sets of these (TransportSpecs.h)
std::vector<Spec> Specs()
{
  return {{Role::CONNECTOR, "DVBRIDGE_DV_STANDARD_LAB", Spec::How::NUMBER, 1, {}, true},
          {Role::CONNECTOR, "HDR_OUTPUT_METADATA", Spec::How::NUMBER, 0, {}, false},
          {Role::CONNECTOR, "Colorspace", Spec::How::ENUM_NAME, 0, "Default", true}};
}

bool Names(const Plan& plan, const std::string& name)
{
  for (const auto& change : plan.changes)
    if (change.name == name)
      return true;
  return false;
}

std::string List(const Plan& plan)
{
  std::string text;
  for (const auto& change : plan.changes)
    text += (text.empty() ? "" : ",") + change.name + "=" + std::to_string(change.value);
  return text;
}

// The capture, the transport committed, and Kodi's HDR state given as the intent (or none)
struct Run
{
  Kms kms;
  CSnapshot snapshot;
  bool Start(uint64_t hdr, uint64_t colorspace)
  {
    kms.values = {{P_HDR, hdr}, {P_COLORSPACE, colorspace}, {P_TUNNEL, 0}};
    if (!snapshot.Capture(kms, Objects(), Specs(), Policy{}).ok)
      return false;
    return kms.Commit(snapshot.Transport(), false) == 0;
  }
};
} // namespace

int main()
{
  const std::vector<uint8_t> hdr10(32, 0x5a); // the HDR10 metadata of the paused video

  // 1. the report: the capture found the HDR10 metadata and BT2020_RGB; Kodi had taken the metadata away
  {
    Run run;
    const uint32_t paused = run.kms.CreateBlob(hdr10);
    Check(run.Start(paused, BT2020_RGB), "1: captured and the transport committed");
    run.snapshot.SetIntents({{"HDR_OUTPUT_METADATA", 0}}); // Kodi's state: no HDR
    const Plan plan = run.snapshot.PlanRestore(run.kms);
    Check(!Names(plan, "HDR_OUTPUT_METADATA"),
          "1: the HDR metadata are not given back (Kodi took them away): " + List(plan));
    Check(Names(plan, "Colorspace") && Names(plan, "DVBRIDGE_DV_STANDARD_LAB"),
          "1: the colorimetry found and the end of the tunnel are: " + List(plan));
    run.kms.Commit(plan.changes, false);
    Check(run.kms.values[P_HDR] == 0, "1: the output has no HDR metadata after the end (it has " +
                                          std::to_string(run.kms.values[P_HDR]) + ")");
    Check(run.kms.values[P_COLORSPACE] == BT2020_RGB, "1: the colorimetry is as found");
    Check(run.snapshot.Verify(run.kms).empty(), "1: read back, everything is as it is to be");
    run.snapshot.Release(run.kms);
  }

  // 2. no request of Kodi's waiting (the start of a Dolby Vision video from the menus, every driver): Kodi's state
  // is what was found, and the plan is the one without the intent
  {
    Run with, without;
    Check(with.Start(0, DEFAULT) && without.Start(0, DEFAULT), "2: captured");
    with.snapshot.SetIntents({{"HDR_OUTPUT_METADATA", 0}});
    without.snapshot.SetIntents({});
    const Plan a = with.snapshot.PlanRestore(with.kms);
    const Plan b = without.snapshot.PlanRestore(without.kms);
    Check(List(a) == List(b) && a.inPlace.size() == b.inPlace.size(),
          "2: the same plan with Kodi's state as without it: " + List(a) + " / " + List(b));
    with.kms.Commit(a.changes, false);
    Check(with.snapshot.Verify(with.kms).empty(), "2: read back as found");
    with.snapshot.Release(with.kms);
    without.snapshot.Release(without.kms);
  }

  // 3. the HDR metadata that Kodi itself has on the output (its own blob, kept alive by it): they go back, its own
  {
    Run run;
    const uint32_t own = run.kms.CreateBlob(hdr10);
    Check(run.Start(own, BT2020_RGB), "3: captured");
    run.snapshot.SetIntents({{"HDR_OUTPUT_METADATA", own}});
    const Plan plan = run.snapshot.PlanRestore(run.kms);
    run.kms.Commit(plan.changes, false);
    Check(run.kms.values[P_HDR] == own, "3: Kodi's own blob goes back (the output has " +
                                            std::to_string(run.kms.values[P_HDR]) + ")");
    Check(run.snapshot.Verify(run.kms).empty(), "3: read back as it is to be");
    run.snapshot.Release(run.kms);
  }

  std::printf("%d checks, %d failed\n", g_checks, g_failures);
  if (!g_failures)
    std::printf("HANDBACK-HDR-TEST PASSED\n");
  return g_failures ? 1 : 0;
}
