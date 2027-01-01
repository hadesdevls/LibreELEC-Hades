// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Hades
// Exercise the native-output policy and its read-through cache with a fake DRM connector.
// A Standard test, even a successful one, cannot grant Low-Latency through a converter, nor can a list: only its own.
#include "DVConverter.h"
#include "DVDualMode.h"
#include "DetectedProperty.h"
#include "NvidiaDualMode.h"
#include "TransportSpecs.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace
{
int checks = 0;
int failures = 0;

void Check(bool ok, const char* what)
{
  ++checks;
  if (!ok)
  {
    ++failures;
    std::printf("FAIL: %s\n", what);
  }
}
} // namespace

namespace KODI::WINDOWING::GBM
{
using namespace OUTPUT_STATE::TRANSPORT;

struct CDRMConnector
{
  CDRMConnector() { CDetectedProperty::DisplayLooked(); }

  std::string type{"DP"};
  uint32_t id{23};
  std::map<std::string_view, uint64_t> properties{{KERNEL_DV, 0}, {KERNEL_LOW_LATENCY, 0},
                                                  {KERNEL_HDMI14B, 0}, {KERNEL_HDR_TUNNEL, 0},
                                                  {KERNEL_UNREAD, 0}};
  std::vector<uint8_t> identity;
  std::string_view unavailable;
  unsigned int errors = 0;
  unsigned int reads = 0;

  uint32_t GetId() const { return id; }
  std::string GetType() const { return type; }
  bool SupportsProperty(std::string_view name) const { return properties.contains(name); }

  std::optional<uint64_t> ReadPropertyValue(std::string_view name)
  {
    ++reads;
    if (name == unavailable && errors)
    {
      --errors;
      return std::nullopt;
    }
    return properties.at(name);
  }

  const std::vector<uint8_t>& ReadPropertyBlob(std::string_view name) const
  {
    Check(name == DV_CONVERTER::ID_PROPERTY, "read the identity property");
    return identity;
  }
};

#include <converter_paths.inc>
} // namespace KODI::WINDOWING::GBM

namespace
{
using namespace KODI::WINDOWING::GBM;
using namespace OUTPUT_STATE::TRANSPORT;
namespace C = DV_CONVERTER;
using Port = CDRMConnector;
using Output = COutputHandover;
using Driver = Output::Driver;

struct Tests
{
  C::Tested standard, lowLatency;
};
std::vector<Tests> EveryTest()
{
  std::vector<Tests> all;
  for (C::Tested standard : {C::Tested::NONE, C::Tested::FAILS, C::Tested::WORKS})
    for (C::Tested lowLatency : {C::Tested::NONE, C::Tested::FAILS, C::Tested::WORKS})
      all.push_back({standard, lowLatency});
  return all;
}

void Forms()
{
  for (C::Use use : {C::Use::AUTO, C::Use::ON, C::Use::OFF})
  {
    for (const auto& [tested, testedLl] : EveryTest())
    {
      for (bool trial : {false, true})
      {
        Output::SetConverterUse(use);
        Output::SetConverterTested(tested, testedLl);
        Output::SetConverterTrial(trial);
        for (uint64_t kind : {0, 1, 2, 3, 4, 255})
        {
          Port p;
          p.properties[C::PROPERTY] = kind;
          const bool listed = kind == 2 || kind == 3;
          const bool eligible = listed || kind == 1;
          const bool approved = listed || tested == C::Tested::WORKS;
          const bool automatic = use == C::Use::AUTO && approved;
          const bool offered = eligible && (trial || use == C::Use::ON || automatic);
          Check((Output::DriverOf(p) == Driver::KMS_PROPERTIES) == offered, "Standard policy");
          const bool offeredLl = eligible && (trial || use == C::Use::ON ||
                                              (use == C::Use::AUTO && (kind == 3 || testedLl == C::Tested::WORKS)));
          Check((Output::DriverOf(p, true) == Driver::KMS_PROPERTIES) == offeredLl, "Low-Latency policy");
          Check(Output::SupportsLowLatency(p) == offeredLl, "Low-Latency where its own test, or On, says so");
          Check(Output::LowLatencyAsRgb(p) == std::optional<bool>(eligible), "as plain RGB through a converter");
          Check(Output::ConverterOffer(p, true).offered == offeredLl && Output::ConverterOffer(p).offered == offered,
                "each form with its own offer");
          Check(kind == 3 || Output::ConverterWay(p, true).empty() == !offeredLl, "and the way of Low-Latency in the log");
          Check(!Output::SupportsHdmi14b(p), "no HDMI 1.4b through an active converter");
          Check(!Output::SupportsHdr10Tunnel(p), "no HDR tunnel without a known LSPCON");
          Check(!Output::SupportsUnread(p), "no display of an unknown block through an active converter");
          Check(p.reads == 1, "one read per stable display and connector");
          p.properties.erase(KERNEL_LOW_LATENCY);
          Check(!Output::HasLowLatency(p) && !Output::SupportsLowLatency(p) &&
                    (Output::DriverOf(p) == Driver::KMS_PROPERTIES) == offered,
                "a driver without Low-Latency there (an LSPCON, or a kernel of before): Standard as it is");
        }
      }
    }
  }
  Output::SetConverterTrial(false);
  Output::SetConverterUse(C::Use::AUTO);
  Output::SetConverterTested(C::Tested::NONE, C::Tested::NONE);
}

void NativePaths()
{
  Port p;
  p.type = "HDMI-A";
  Check(Output::SupportsLowLatency(p) && Output::SupportsHdmi14b(p) &&
            Output::SupportsHdr10Tunnel(p),
        "direct HDMI keeps all three capabilities");
  Check(Output::LowLatencyAsRgb(p) == std::optional(false), "direct HDMI: the bytes of Low-Latency");
  Check(Output::SupportsUnread(p), "a display of an unknown block on direct HDMI");
  p.properties.erase(KERNEL_UNREAD);
  Check(!Output::SupportsUnread(p) && Output::DriverOf(p) == Driver::KMS_PROPERTIES,
        "a kernel that knows nothing of such a display");
  p.properties[KERNEL_UNREAD] = 0;
  p.properties.erase(KERNEL_LOW_LATENCY);
  Check(!Output::SupportsLowLatency(p) && Output::DriverOf(p) == Driver::KMS_PROPERTIES,
        "Standard without Low-Latency on HDMI");
  p.type = "DP";
  p.properties[KERNEL_LOW_LATENCY] = 0;
  Check(Output::SupportsLowLatency(p), "older kernel without either converter property");
  p.properties[C::PROPERTY] = 2;
  p.properties[C::ID_PROPERTY] = 9;
  p.identity.resize(C::ID_SIZE);
  p.identity[0] = C::ID_FORMAT;
  p.identity[1] = 3;
  CDetectedProperty::DisplayLooked();
  Check(Output::SupportsHdr10Tunnel(p) && !Output::SupportsLowLatency(p),
        "LSPCON can carry HDR but does not grant Low-Latency");
  p.identity[1] = 1;
  Check(!Output::SupportsHdr10Tunnel(p), "a different identity does not inherit LSPCON");
  p.properties[C::PROPERTY] = 0;
  p.properties[DV_DUAL_MODE::PROPERTY] = 1;
  CDetectedProperty::DisplayLooked();
  Check(Output::SupportsLowLatency(p), "identified passive HDMI adapter");
  Check(Output::LowLatencyAsRgb(p) == std::optional(false), "a passive adapter: the bytes of Low-Latency");
  p.properties[C::PROPERTY] = 2;
  p.properties[DV_DUAL_MODE::PROPERTY] = 0;
  CDetectedProperty::DisplayLooked();
  Check(!Output::SupportsLowLatency(p), "an active adapter replaces a passive one on this port");
  ++p.id;
  p.properties[C::PROPERTY] = 0;
  p.properties[DV_DUAL_MODE::PROPERTY] = 1;
  Check(Output::SupportsLowLatency(p), "a new connector does not share the old capability cache");
  p.properties[DV_DUAL_MODE::PROPERTY] = 2;
  CDetectedProperty::DisplayLooked();
  Check(Output::DriverOf(p) == Driver::NONE, "a non-HDMI passive adapter");
}

void MissingReads()
{
  Port p;
  p.properties[C::PROPERTY] = 2;
  p.unavailable = C::PROPERTY;
  p.errors = 8;
  Check(Output::DriverOf(p) == Driver::NONE, "unread converter status must not grant Standard");
  Check(!Output::SupportsLowLatency(p), "unread converter status must not grant Low-Latency");
  Check(!Output::LowLatencyAsRgb(p), "unread converter status does not say the form of Low-Latency");
  Check(!Output::SupportsHdmi14b(p), "unread converter status must not grant HDMI 1.4b");
  Check(!Output::SupportsHdr10Tunnel(p), "unread converter status must not grant the HDR tunnel");
  Check(!Output::SupportsUnread(p), "unread converter status must not grant an unknown display");
  Output::SetConverterTrial(true);
  p.errors = 1;
  Check(Output::DriverOf(p) == Driver::NONE, "a trial cannot override an unread status");
  Output::SetConverterTrial(false);
  p.errors = 0;
  Check(Output::DriverOf(p) == Driver::KMS_PROPERTIES && !Output::SupportsLowLatency(p),
        "a later successful read grants Standard only");
  for (bool legacy : {false, true})
  {
    CDetectedProperty::DisplayLooked();
    p.errors = 1;
    const auto reads = p.reads;
    Check(!(legacy ? Output::SupportsHdmi14b(p) : Output::SupportsLowLatency(p)),
          "a read failure followed by a listed converter must not grant another mode");
    Check(p.reads == reads + 1, "the signal decision reads the converter only once");
    Check(Output::DriverOf(p) == Driver::KMS_PROPERTIES && !Output::SupportsLowLatency(p),
          "the retry reads the listed converter");
  }
  p.properties.erase(C::PROPERTY);
  p.properties[DV_DUAL_MODE::PROPERTY] = 2;
  p.unavailable = DV_DUAL_MODE::PROPERTY;
  p.errors = 1;
  CDetectedProperty::DisplayLooked();
  Check(Output::DriverOf(p) == Driver::NONE, "unread passive adapter is not a legacy driver");
  Check(Output::DriverOf(p) == Driver::NONE, "non-HDMI after retry is still refused");
  p.properties[DV_DUAL_MODE::PROPERTY] = 1;
  p.errors = 1;
  CDetectedProperty::DisplayLooked();
  Check(!Output::SupportsLowLatency(p) && Output::SupportsLowLatency(p),
        "a retry can recover the passive HDMI path");
}

void Uncached()
{
  Port p;
  p.id = 1u << 21;
  p.properties[C::PROPERTY] = 0;
  p.properties[DV_DUAL_MODE::PROPERTY] = 1;
  Check(Output::SupportsLowLatency(p) && p.reads == 2, "one read of each property for Low-Latency");
  Check(Output::SupportsHdmi14b(p) && p.reads == 4, "one read of each property for HDMI 1.4b");
  Check(Output::SupportsHdr10Tunnel(p) && p.reads == 6, "one read of each property for HDR");
  p.properties[C::PROPERTY] = 1;
  p.properties[DV_DUAL_MODE::PROPERTY] = 0;
  Output::SetConverterTested(C::Tested::WORKS, C::Tested::NONE);
  Check(Output::DriverOf(p) == Driver::KMS_PROPERTIES && !Output::SupportsLowLatency(p),
        "a confirmed Standard connection does not acquire Low-Latency");
  Output::SetConverterTested(C::Tested::NONE, C::Tested::WORKS);
  Check(Output::DriverOf(p) == Driver::NONE && Output::SupportsLowLatency(p),
        "nor a confirmed Low-Latency one Standard");
  Output::SetConverterTested(C::Tested::NONE, C::Tested::NONE);
}

void Nvidia()
{
  Port p;
  p.properties = {{NVIDIA_VSIF, 0}, {"max bpc", 8}, {"dithering mode", 0}, {NVIDIA_LOW_LATENCY, 0},
                  {NVIDIA_DUAL_MODE::PROPERTY, 1}};
  Check(Output::SupportsLowLatency(p), "native NVIDIA TMDS without the adapter property");
  Check(Output::SupportsUnread(p), "NVIDIA does not look at the block of the display");
  p.properties[NVIDIA_DUAL_MODE::ADAPTOR_PROPERTY] = 3;
  p.unavailable = NVIDIA_DUAL_MODE::ADAPTOR_PROPERTY;
  p.errors = 1;
  CDetectedProperty::DisplayLooked();
  Check(!Output::SupportsLowLatency(p), "unread NVIDIA adapter is not a legacy driver");
  Check(!Output::SupportsLowLatency(p), "NVIDIA non-HDMI adapter refused after retry");
  p.properties[NVIDIA_DUAL_MODE::ADAPTOR_PROPERTY] = 1;
  CDetectedProperty::DisplayLooked();
  p.errors = 1;
  Check(!Output::SupportsLowLatency(p) && Output::SupportsLowLatency(p),
        "NVIDIA HDMI adapter recovers after reconnect and retry");
  p.properties[NVIDIA_DUAL_MODE::PROPERTY] = 0;
  CDetectedProperty::DisplayLooked();
  Check(Output::DriverOf(p) == Driver::NONE, "NVIDIA DisplayPort stays DisplayPort");
  Check(!Output::SupportsUnread(p), "nor to an unknown display over it");
  Check(Output::ConverterWay(p).empty(), "nor is a way through a converter told");
}

// (3.1) nvidia-drm behind a DisplayPort to HDMI converter (nvidia-open-kernel-modules-9098): the policy of the other
// drivers, and nothing of it where the card drives the port as HDMI itself
void NvidiaConverter()
{
  const std::map<std::string_view, uint64_t> hdmi = {{NVIDIA_VSIF, 0}, {"max bpc", 8}, {"dithering mode", 0},
                                                     {NVIDIA_LOW_LATENCY, 0}, {NVIDIA_HDMI14B, 0}};
  for (bool dualModePort : {false, true})
  {
    for (C::Use use : {C::Use::AUTO, C::Use::ON, C::Use::OFF})
    {
      for (const auto& [tested, testedLl] : EveryTest())
      {
        for (bool trial : {false, true})
        {
          Output::SetConverterUse(use);
          Output::SetConverterTested(tested, testedLl);
          Output::SetConverterTrial(trial);
          for (uint64_t kind : {0, 1, 2, 3, 4})
          {
            Port p;
            p.properties = hdmi;
            p.properties[C::PROPERTY] = kind;
            if (dualModePort)
              p.properties[NVIDIA_DUAL_MODE::PROPERTY] = 0;
            const bool listed = kind == 2 || kind == 3;
            const bool offered = (listed || kind == 1) &&
                                 (trial || use == C::Use::ON ||
                                  (use == C::Use::AUTO && (listed || tested == C::Tested::WORKS)));
            Check((Output::DriverOf(p) == Driver::NVIDIA_DRM) == offered, "NVIDIA: the policy of a converter");
            Check(Output::ConverterVerdict(p) == kind, "NVIDIA: the verdict is told");
            Check(!Output::NvidiaDrivenAsHdmi(p), "NVIDIA: not driven as HDMI");
            const bool offeredLl = (listed || kind == 1) &&
                                   (trial || use == C::Use::ON ||
                                    (use == C::Use::AUTO && (kind == 3 || testedLl == C::Tested::WORKS)));
            Check(Output::SupportsLowLatency(p) == offeredLl && (Output::DriverOf(p, true) == Driver::NVIDIA_DRM) == offeredLl,
                  "NVIDIA: Low-Latency through a converter where its own test, or On, says so");
            Check(Output::LowLatencyAsRgb(p) == std::optional<bool>(listed || kind == 1), "NVIDIA: as plain RGB");
            Check(!Output::SupportsHdmi14b(p) && !Output::SupportsUnread(p),
                  "NVIDIA: neither the HDMI 1.4b signalling nor an unknown display through a converter");
            const std::string way = Output::ConverterWay(p);
            Check(!offered || way.find("DisplayPort to HDMI converter") != std::string::npos,
                  "NVIDIA: the log says the way");
            Check(kind != 1 || !offered ||
                      (way.find("its test with this display was confirmed") != std::string::npos) ==
                          (!trial && use == C::Use::AUTO),
                  "NVIDIA: and why, the test running or done");
            for (const char* need : {NVIDIA_VSIF, "max bpc", "dithering mode"})
            {
              Port less = p;
              less.properties.erase(need);
              Check(Output::DriverOf(less) == Driver::NONE && !Output::SupportsLowLatency(less),
                    "NVIDIA: nothing without all that native output needs");
            }
            {
              Port less = p;
              less.properties.erase(NVIDIA_LOW_LATENCY);
              Check(!Output::HasLowLatency(less) && !Output::SupportsLowLatency(less) &&
                        (Output::DriverOf(less) == Driver::NVIDIA_DRM) == offered,
                    "NVIDIA: a driver that refuses Low-Latency through a converter: Standard as it is");
            }

            // the same port with the display driven as HDMI, through a passive adapter or none: the converter's
            // property says none there, and nothing of the policy counts, whatever it says
            if (!dualModePort)
              continue;
            p.properties[NVIDIA_DUAL_MODE::PROPERTY] = 1;
            CDetectedProperty::DisplayLooked();
            Check(Output::DriverOf(p) == Driver::NVIDIA_DRM && Output::NvidiaDrivenAsHdmi(p),
                  "NVIDIA: driven as HDMI: as before");
            Check(Output::SupportsLowLatency(p) && Output::SupportsHdmi14b(p) && Output::SupportsUnread(p) &&
                      Output::LowLatencyAsRgb(p) == std::optional(false),
                  "NVIDIA: driven as HDMI: every signal, and Low-Latency as its bytes");
            Check(!Output::ConverterVerdict(p) && !Output::ConverterOffer(p).applies && Output::ConverterWay(p).empty(),
                  "NVIDIA: driven as HDMI: no word of a converter");
            p.properties[NVIDIA_DUAL_MODE::ADAPTOR_PROPERTY] = 3;
            CDetectedProperty::DisplayLooked();
            Check(Output::DriverOf(p) == Driver::NONE && Output::NvidiaAdaptorRefusal(p) == 3 &&
                      !Output::ConverterOffer(p).applies,
                  "NVIDIA: the adapter is the reason there");
          }
        }
      }
    }
  }
  Output::SetConverterTrial(false);
  Output::SetConverterUse(C::Use::ON);
  Output::SetConverterTested(C::Tested::NONE, C::Tested::NONE);
  Port p;
  p.properties = hdmi;
  p.properties[C::PROPERTY] = 1;
  p.unavailable = C::PROPERTY;
  p.errors = 1;
  Check(Output::DriverOf(p) == Driver::NONE, "NVIDIA: an unread converter is none");
  Check(Output::DriverOf(p) == Driver::NVIDIA_DRM, "NVIDIA: and is read again");
  p.properties[NVIDIA_DUAL_MODE::PROPERTY] = 0;
  p.unavailable = NVIDIA_DUAL_MODE::PROPERTY;
  p.errors = 8;
  CDetectedProperty::DisplayLooked();
  Check(!Output::SupportsHdmi14b(p) && !Output::SupportsUnread(p) && Output::LowLatencyAsRgb(p) == std::optional(true),
        "NVIDIA: an unread way of driving the port grants no signal of an HDMI output");
  Output::SetConverterUse(C::Use::AUTO);
  Check(!Output::SupportsLowLatency(p), "NVIDIA: an unread way of driving the port grants no other signal");
  Output::SetConverterUse(C::Use::ON);
  p.type = "HDMI-A";
  p.errors = 0;
  Check(!Output::NvidiaDrivenAsHdmi(p) && !Output::ConverterVerdict(p) &&
            Output::DriverOf(p) == Driver::NVIDIA_DRM && Output::SupportsLowLatency(p),
        "NVIDIA: an HDMI connector has none of it");
  Output::SetConverterUse(C::Use::AUTO);
}

// What the output is set to: with a display that is tried, the kernel's backends get one property more, which must be
// there; without one, and on NVIDIA, nothing of what was set changes
void Transport()
{
  const auto text = [](const Kind& kind)
  {
    std::vector<std::string> all;
    for (const auto& s : TransportSpecs(kind))
      all.push_back(s.name + "=" + std::to_string(static_cast<int>(s.role)) + "," +
                    std::to_string(static_cast<int>(s.how)) + "," + std::to_string(s.number) + "," +
                    s.enumName + (s.required ? ",required" : ""));
    return all;
  };
  for (unsigned int bits = 0; bits < 64; ++bits)
  {
    Kind kind;
    kind.nvidia = bits & 1;
    kind.lowLatency = bits & 2;
    kind.hdmi14b = bits & 4;
    kind.hdr10Tunnel = bits & 8;
    kind.aviBt2020 = bits & 16;
    kind.contentType = bits & 32 ? "Cinema" : nullptr;
    kind.signal = kind.nvidia ? 7 : 0;
    const auto before = text(kind);
    kind.unread = true;
    auto after = text(kind);
    const auto more = std::erase_if(after, [](const std::string& s)
                                    { return s == std::string(KERNEL_UNREAD) + "=0,0,1,,required"; });
    Check(before == after && more == (kind.nvidia ? 0u : 1u), "one property more, on the kernel's backends");
    Check(std::none_of(before.begin(), before.end(), [](const std::string& s) { return s.starts_with(KERNEL_UNREAD); }),
          "and none without a display that is tried");
  }
}
} // namespace

int main()
{
  Forms();
  NativePaths();
  MissingReads();
  Uncached();
  Nvidia();
  NvidiaConverter();
  Transport();
  std::printf("%d checks, %d failed\n", checks, failures);
  std::puts(failures ? "CONVERTER-PATHS FAILED" : "CONVERTER-PATHS PASSED");
  return failures ? 1 : 0;
}
