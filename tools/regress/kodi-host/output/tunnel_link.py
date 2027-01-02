#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2027 LibreELEC Hades

"""tunnel_link.py (3.1.1, issue 98): what the ordinary output sends of HDR10 in the mode of a video that opens, asked
before that mode is on the output, and what the log says of HDR over the tunnel.

The first HDR10 video of each mode went out the ordinary way and over the tunnel 0.4 s later: two changes of mode, the
screen black twice and the sound opened twice. Hdr10TunnelOrdinaryLink() asked the driver only once the mode was there,
and remembered one mode. Here the real Hdr10TunnelOrdinaryLink(), CDRMAtomic::TestConnectorProperties(), AskedSignal()
and MeasuredWhere() of the tree run against a model of the kernel that answers a TEST_ONLY commit as i915 and amdgpu
do: RGB at 10 bits where the clock of the link fits it, YCbCr 4:2:0 at 10 at 2160p50 and 60, RGB at 8 otherwise, and RGB
at 8 whatever the mode while the signals of the transport are on."""
from pathlib import Path
import sys

root = Path(sys.argv[1])
gbm = root / 'xbmc/windowing/gbm'
ctx = (gbm / 'WinSystemGbmGLESContext.cpp').read_text()
atomic = (gbm / 'drm/DRMAtomic.cpp').read_text()


def method(src, sig):
    at = src.index(sig)
    return src[at:src.index('\n}\n', at) + 3]


print(r'''
#include "windowing/WholeMultiple.h"
#include "windowing/gbm/HDR10Tunnel.h"
#include "windowing/gbm/HDR10TunnelLink.h"
#include "windowing/gbm/HDROutputRead.h"
#include "windowing/gbm/MeasuredLatency.h"
#include "windowing/gbm/drm/DVBridgeLink.h"
#include "windowing/gbm/drm/DVBridgeRefused.h"

#include <cstdio>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <vector>

namespace
{
int checks = 0, failures = 0;
void Check(bool ok, const std::string& what)
{
  ++checks;
  failures += !ok;
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
}
} // namespace

// ---- libdrm, as far as it is used here ----
struct drmModeModeInfo
{
  uint32_t clock = 0;
  uint16_t hdisplay = 0, htotal = 0, vdisplay = 0, vtotal = 0;
  uint32_t flags = 0;
};
constexpr uint32_t DRM_MODE_FLAG_INTERLACE = 1 << 4;
constexpr int DRM_MODE_ATOMIC_ALLOW_MODESET = 0x400;
struct hdr_output_metadata
{
  uint32_t metadata_type;
  struct
  {
    uint8_t eotf, metadata_type;
    struct { uint16_t x, y; } display_primaries[3], white_point;
    uint16_t max_display_mastering_luminance, min_display_mastering_luminance, max_cll, max_fall;
  } hdmi_metadata_type1;
};
namespace KODI::UTILS
{
constexpr uint8_t HDMI_STATIC_METADATA_TYPE1 = 0;
enum class Eotf { PQ = 2 };
} // namespace KODI::UTILS
enum { LOGINFO };
std::vector<std::string> said; // what the log was told, as its parts
struct CLog
{
  template<class... Args>
  static void Log(int, const char* text, const Args&... args)
  {
    std::string line = text;
    (void)std::initializer_list<int>{(Add(line, args), 0)...};
    said.push_back(line);
  }
  static void Add(std::string& line, const std::string& part) { line += "|" + part; }
  static void Add(std::string& line, const char* part) { line += std::string("|") + part; }
};
struct StringUtils
{
  template<class... Args>
  static std::string Format(const char*, const Args&... args)
  {
    std::string line;
    (void)std::initializer_list<int>{(Add(line, args), 0)...};
    return line;
  }
  static void Add(std::string& line, const std::string& part) { line += part + " "; }
  static void Add(std::string& line, double part) { line += std::to_string(part).substr(0, 6) + " "; }
};

// ---- the kernel: the state that is committed, and its answer to a TEST_ONLY commit ----
std::map<uint64_t, drmModeModeInfo> blobs;
uint64_t nextBlob = 1000;
struct CDRMObject
{
  std::map<std::string, uint64_t> values;
  uint32_t id = 0;
  bool SupportsProperty(std::string_view name) const { return values.count(std::string(name)) != 0; }
  std::optional<uint64_t> GetPropertyValue(const std::string& name) const
  {
    const auto it = values.find(name);
    return it == values.end() ? std::nullopt : std::optional(it->second);
  }
};
struct CDRMConnector : CDRMObject
{
  std::optional<uint64_t> ReadPropertyValue(const std::string& name) const { return GetPropertyValue(name); }
  std::optional<uint64_t> GetPropertyEnumValue(const std::string& name, const std::string& value) const
  {
    if (name == "Colorspace" && value == "BT2020_RGB")
      return 9;
    if (name == DVBRIDGE::LINK::HDR_YCBCR420 && value == "deep")
      return 0;
    return std::nullopt;
  }
  std::vector<std::string> GetPropertyBitmaskNames(const std::string&, uint64_t value) const
  {
    std::vector<std::string> names;
    const char* const all[] = {"rgb", "ycbcr444", "ycbcr422", "ycbcr420", "6bpc", "8bpc", "10bpc", "12bpc"};
    for (int i = 0; i < 8; ++i)
      if (value & (uint64_t{1} << i))
        names.push_back(all[i]);
    return names;
  }
};
struct CDRMCrtc : CDRMObject
{
  uint32_t GetCrtcId() const { return id; }
};
using CDRMPlane = CDRMObject;
struct CDRMPropertyBlob
{
  uint64_t n = 0;
  CDRMPropertyBlob() = default;
  CDRMPropertyBlob(int, const drmModeModeInfo* mode, size_t) : n(++nextBlob) { blobs[n] = *mode; }
  CDRMPropertyBlob(int, const hdr_output_metadata*, size_t) : n(++nextBlob) { blobs[n] = {}; }
  CDRMPropertyBlob(CDRMPropertyBlob&& o) noexcept : n(std::exchange(o.n, 0)) {}
  CDRMPropertyBlob& operator=(CDRMPropertyBlob&& o) noexcept
  {
    std::swap(n, o.n);
    return *this;
  }
  ~CDRMPropertyBlob() { blobs.erase(n); }
  bool IsValid() const { return n != 0; }
  uint64_t Get() const { return n; }
};

struct CDRMAtomic
{
  enum class PropertyTest { ACCEPTED, REFUSED, UNSUPPORTED };
  struct CDRMAtomicRequest
  {
    std::map<std::pair<CDRMObject*, std::string>, uint64_t> asked;
    bool AddProperty(CDRMObject* object, const char* name, uint64_t value)
    {
      if (!object->SupportsProperty(name))
        return false;
      asked[{object, name}] = value;
      return true;
    }
    const CDRMAtomicRequest* Get() const { return this; }
  };

  int m_fd = 3;
  CDRMConnector connector;
  CDRMCrtc crtc;
  CDRMPlane plane;
  CDRMConnector* m_connector = &connector;
  CDRMCrtc* m_crtc = &crtc;
  CDRMPlane* m_gui_plane = nullptr;
  CDRMPlane* m_video_plane = &plane;
  drmModeModeInfo onOutput, selected;
  bool modeIsThere = true, shorterLines = false;
  double tmdsMax = 594.0; // MHz
  int asks = 0;
  bool modeAsked = false, whole = false, blobAlive = true;
  bool refuses = false; // the driver takes no change of mode now, and does not say why
  std::set<std::string> names;
  std::vector<std::string> refused;

  CDRMAtomic()
  {
    connector.id = 1;
    connector.values = {{"CRTC_ID", 2}, {"HDR_OUTPUT_METADATA", 0}, {"Colorspace", 0}, {"max bpc", 8},
                        {"DVBRIDGE_HDR10_DEEP_COLOR", 0}, {DVBRIDGE::LINK::PROPERTY, 0},
                        {DVBRIDGE::LINK::HDR_YCBCR420, 0}, {"DVBRIDGE_DV_STANDARD_LAB", 0},
                        {"DVBRIDGE_DV_LOW_LATENCY_LAB", 0}, {"DVBRIDGE_HDR10_TUNNEL_LAB", 0}};
    crtc.id = 2;
    crtc.values = {{"MODE_ID", 0}, {"ACTIVE", 1}};
    plane.values = {{"FB_ID", 7}, {"CRTC_X", 0}, {"CRTC_Y", 0}, {"CRTC_W", 3840}, {"CRTC_H", 2160}};
  }
  CDRMConnector* GetConnector() { return m_connector; }
  int GetFileDescriptor() const { return m_fd; }
  bool SelectedModeOnOutput() const { return modeIsThere; }
  std::optional<drmModeModeInfo> ShorterMode() const
  {
    if (!shorterLines)
      return std::nullopt;
    auto mode = selected;
    mode.htotal = 4000;
    mode.clock = static_cast<uint32_t>(static_cast<double>(selected.clock) * 4000 / selected.htotal);
    return mode;
  }
  std::vector<std::string> ReadRefused() const { return refused; }

  // The atomic check of a request on top of the state that is there: what the connector would send, which
  // DVBRIDGE_LINK_FORMAT says, and the guard of the depth
  int Ask(const CDRMAtomicRequest* request, int flags)
  {
    ++asks;
    refused.clear();
    names.clear();
    for (const auto& [key, value] : request->asked)
      names.insert(key.second);
    const auto value = [&](CDRMObject* object, const char* name) -> uint64_t
    {
      const auto it = request->asked.find({object, name});
      return it != request->asked.end() ? it->second : object->values.count(name) ? object->values.at(name) : 0;
    };
    drmModeModeInfo mode = onOutput;
    const auto named = request->asked.find({&crtc, "MODE_ID"});
    modeAsked = named != request->asked.end();
    if (modeAsked)
    {
      blobAlive = blobs.count(named->second) != 0;
      if (!blobAlive || !(flags & DRM_MODE_ATOMIC_ALLOW_MODESET) || value(&connector, "CRTC_ID") != crtc.id ||
          !value(&crtc, "ACTIVE"))
        return -1;
      mode = blobs[named->second];
    }
    whole = value(&plane, "CRTC_W") == mode.hdisplay && value(&plane, "CRTC_H") == mode.vdisplay;
    if (refuses && modeAsked)
      return -1;
    const double mhz = mode.clock / 1000.0;
    const bool transport = value(&connector, "DVBRIDGE_DV_STANDARD_LAB") || value(&connector, "DVBRIDGE_HDR10_TUNNEL_LAB") ||
                           value(&connector, "DVBRIDGE_DV_LOW_LATENCY_LAB");
    const bool hdr = value(&connector, "HDR_OUTPUT_METADATA") != 0;
    const unsigned max = static_cast<unsigned>(value(&connector, "max bpc"));
    unsigned bpc = 8;
    unsigned format = 0; // rgb
    if (!transport && max >= 12 && mhz * 1.5 <= tmdsMax)
      bpc = 12;
    else if (!transport && max >= 10 && mhz * 1.25 <= tmdsMax)
      bpc = 10;
    else if (!transport && hdr && max >= 10 && mhz > 500.0 && mhz / 2 * 1.25 <= tmdsMax &&
             value(&connector, DVBRIDGE::LINK::HDR_YCBCR420) == 0)
    {
      format = 3;
      bpc = 10;
    }
    connector.values[DVBRIDGE::LINK::PROPERTY] = (uint64_t{1} << format) | (uint64_t{1} << (4 + (bpc - 6) / 2));
    if (value(&connector, "DVBRIDGE_HDR10_DEEP_COLOR") && hdr && bpc < 10)
    {
      refused = {std::string(DVBRIDGE::REFUSED::HDR10_DEPTH)};
      return -1;
    }
    return 0;
  }
  PropertyTest TestConnectorProperties(const std::vector<std::pair<const char*, uint64_t>>& properties,
                                       const drmModeModeInfo* mode = nullptr);
};
''')
print(method(atomic, 'CDRMAtomic::PropertyTest CDRMAtomic::TestConnectorProperties('))
print(r'''
// ---- the window system ----
using KODI::WINDOWING::GBM::CHDROutputRead;
using KODI::WINDOWING::GBM::CMeasuredLatency;
struct Handover
{
  bool holds = false, tunnel = false;
  bool HoldsOutput() const { return holds; }
  bool HeldHdr10Tunnel() const { return holds && tunnel; }
};
struct Drm : CDRMAtomic
{
  const drmModeModeInfo* GetSelectedMode() const { return &selected; }
};
struct CWinSystemGbmGLESContext
{
  std::shared_ptr<Drm> m_DRM = std::make_shared<Drm>();
  Handover m_outputHandover;
  std::mutex m_hdr10TunnelLock;
  using Hdr10TunnelLinkKey =
      std::tuple<KODI::WINDOWING::WholeMultipleDepthKey, std::optional<uint64_t>, bool>;
  KODI::WINDOWING::GBM::HDR10_TUNNEL::CLinkMemory<Hdr10TunnelLinkKey> m_hdr10TunnelLinks;
  std::optional<uint64_t> maxBpc = 12;
  int hdr420 = 0;
  uint64_t edid = 77;
  CHDROutputRead::Eotf eotf = CHDROutputRead::Eotf::NO_BLOB;
  bool plus = false;

  std::optional<uint64_t> HdrMaxBpc() const { return maxBpc; }
  KODI::WINDOWING::WholeMultipleDepthKey HdrDepthKey(uint32_t clock, uint32_t w, uint32_t h, uint32_t ht,
                                                     uint32_t vt, uint32_t flags) const
  {
    return {edid, clock, w, h, ht, vt, flags, hdr420, 0};
  }
  bool NativeDVOutputInUse() const { return m_outputHandover.HoldsOutput(); }
  CHDROutputRead::Eotf ReadOutputEotf() const { return eotf; }
  bool HDR10PlusSent() const { return plus; }
  int Hdr10TunnelOrdinaryLink(const drmModeModeInfo& mode);
  std::string AskedSignal();
  std::string MeasuredWhere(CMeasuredLatency::Way way) const;
};
#define HAVE_DVBRIDGE
''')
link = method(ctx, 'int CWinSystemGbmGLESContext::Hdr10TunnelOrdinaryLink(')
print(link)
print(method(ctx, 'std::string CWinSystemGbmGLESContext::AskedSignal()'))
print(method(ctx, 'std::string CWinSystemGbmGLESContext::MeasuredWhere('))
print(r'''
using L = KODI::WINDOWING::GBM::HDR10_TUNNEL::Link;
namespace
{
const drmModeModeInfo P24{296703, 3840, 5500, 2160, 2250, 0}, P50{594000, 3840, 5280, 2160, 2250, 0},
    P60{593407, 3840, 4400, 2160, 2250, 0}, HD60{148500, 1920, 2200, 1080, 1125, 0};

struct Player : CWinSystemGbmGLESContext
{
  int changes = 0;
  explicit Player(double tmds = 594.0)
  {
    m_DRM->tmdsMax = tmds;
    m_DRM->onOutput = m_DRM->selected = P60;
    m_DRM->crtc.values["MODE_ID"] = 1;
  }
  Drm& drm() { return *m_DRM; }
  L Link(const drmModeModeInfo& mode)
  {
    drm().selected = mode;
    return static_cast<L>(Hdr10TunnelOrdinaryLink(drm().selected));
  }
  // A video opens in a mode: its output is decided with the mode still to come, both go out in one commit, and the
  // question is asked again with the next pictures. \return the link it was decided with
  L Open(const drmModeModeInfo& mode)
  {
    const bool change = mode.clock != drm().onOutput.clock;
    drm().modeIsThere = !change;
    const L first = Link(mode);
    const auto tunnel = [](L link) { return link == L::RGB8 || link == L::YCBCR420; };
    changes += change || tunnel(first);
    drm().onOutput = mode;
    drm().modeIsThere = true;
    m_outputHandover.holds = m_outputHandover.tunnel = tunnel(first);
    drm().connector.values["DVBRIDGE_HDR10_TUNNEL_LAB"] = tunnel(first);
    const L next = Link(mode);
    if (tunnel(next) != tunnel(first))
      ++changes; // (the output is set up again for the other way)
    return first;
  }
  void Close()
  {
    m_outputHandover.holds = m_outputHandover.tunnel = false;
    drm().connector.values["DVBRIDGE_HDR10_TUNNEL_LAB"] = 0;
    drm().onOutput = drm().selected = P60;
    drm().modeIsThere = true;
  }
};
} // namespace

int main()
{
  {
    Player p(300.0); // HDMI 1.4: an Intel HD or UHD 6xx
    const auto before = p.drm().connector.values;
    const uint64_t modeBefore = p.drm().crtc.values["MODE_ID"];
    Check(p.Open(P24) == L::RGB8, "the first film of a mode is decided with what the driver says of that mode: RGB at 8 bits");
    Check(p.changes == 1, "... and goes out in one change of mode");
    Check(p.drm().asks == 1, "... with one question");
    Check(p.drm().names.count("MODE_ID") && p.drm().names.count("ACTIVE") && p.drm().names.count("CRTC_ID") &&
              p.drm().blobAlive,
          "the question carries the mode that comes, on the output");
    Check(p.drm().crtc.values["MODE_ID"] == modeBefore && p.drm().connector.values.at("max bpc") == before.at("max bpc") &&
              p.drm().connector.values.at("HDR_OUTPUT_METADATA") == 0,
          "nothing of it is set on the output");
    Check(!said.empty() && said.back().find("| before it is on the output") != std::string::npos,
          "kodi.log says that it was asked before the mode was there");
    p.Close();
    p.changes = 0;
    Check(p.Open(P24) == L::RGB8 && p.drm().asks == 1 && p.changes == 1, "the next film of the mode does not ask again");
  }
  {
    Player p; // HDMI 2.0
    int films = 0;
    for (const auto* mode : {&P24, &P50, &P60, &P24, &P50, &P60, &P50, &P24})
    {
      p.changes = 0;
      const L link = p.Open(*mode);
      films += p.changes == 1 && link == (mode == &P24 ? L::RGB_DEEP : L::YCBCR420);
      p.Close();
    }
    Check(films == 8, "films at 24, 50 and 60 Hz one after another: one change of mode each, and the right link");
    Check(p.drm().asks == 3, "... and one question for each mode");
  }
  {
    Player p(300.0);
    p.drm().connector.values["DVBRIDGE_DV_STANDARD_LAB"] = 1; // a Dolby Vision film before, in the mode of the menus
    p.m_outputHandover.holds = true;
    p.drm().modeIsThere = false;
    Check(p.Link(P24) == L::RGB8, "asked while native Dolby Vision has the output: the ordinary output in the mode that comes");
    p.drm().tmdsMax = 594.0;
    Player q;
    q.drm().connector.values["DVBRIDGE_DV_STANDARD_LAB"] = 1;
    q.drm().connector.values["DVBRIDGE_DV_LOW_LATENCY_LAB"] = 1;
    q.m_outputHandover.holds = true;
    q.drm().modeIsThere = false;
    Check(q.Link(P24) == L::RGB_DEEP && q.Link(P50) == L::YCBCR420,
          "... with the signals of the transport at rest: not the 8 bits of its own RGB");
    q.drm().modeIsThere = true;
    const int asks = q.drm().asks;
    Check(q.Link(P24) == L::RGB_DEEP && q.drm().asks == asks, "... and not asked again with the mode there");
    Player r;
    r.maxBpc.reset();
    r.m_outputHandover.holds = true;
    r.drm().modeIsThere = false;
    Check(r.Link(P24) == L::UNKNOWN && r.drm().asks == 0,
          "no depth of Kodi's to ask with while the transport has its own: not known, as before");
    r.m_outputHandover.holds = false;
    Check(r.Link(HD60) != L::UNKNOWN && r.drm().asks == 1 && !r.drm().names.count("max bpc"),
          "... and asked without one where nothing is held");
  }
  {
    Player p(300.0);
    p.drm().refuses = true;
    p.drm().modeIsThere = false;
    Check(p.Link(P24) == L::UNKNOWN, "a driver that does not take the question, and not for the depth: not known");
    (void)p.Link(P24);
    (void)p.Link(P24);
    Check(p.drm().asks == 1, "... asked once, not with every picture");
    p.drm().onOutput = P24;
    p.drm().modeIsThere = true;
    Check(p.Link(P24) == L::RGB8 && p.drm().asks == 2 && !p.drm().modeAsked,
          "... and once more when the mode is there, as it was always asked");
    Check(said.back().find("before it is on the output") == std::string::npos, "... which kodi.log does not call before");
    (void)p.Link(P24);
    Check(p.drm().asks == 2, "... and no more after that");
  }
  {
    Player p;
    p.drm().modeIsThere = false;
    (void)p.Link(HD60);
    Check(p.drm().whole, "the picture that is there covers a smaller mode, no more");
    p.drm().plane.values["CRTC_W"] = 1920;
    p.drm().plane.values["CRTC_H"] = 1080;
    (void)p.Link(P24);
    Check(p.drm().whole, "... and all of a larger one");
    p.drm().plane.values["FB_ID"] = 0;
    (void)p.Link(P50);
    Check(!p.drm().names.count("CRTC_W") && p.drm().asks == 3, "a plane with no picture is left alone");
    p.drm().m_crtc = nullptr;
    Check(p.Link(P60) == L::UNKNOWN && p.drm().asks == 3, "no CRTC: not asked");
  }
  {
    Player p;
    p.drm().modeIsThere = false;
    p.drm().shorterLines = true;
    Check(p.Link(P24) == L::RGB_DEEP && p.drm().asks == 1, "a mode whose lines are made shorter is asked");
    Check(p.Link(P50) == L::RGB_DEEP, "... with those lines");
    Player q(300.0); // 24 Hz with 4000 clocks a line: 216 MHz, and RGB at 10 bits fits
    q.drm().modeIsThere = false;
    const L whole = q.Link(P24);
    q.drm().shorterLines = true;
    Check(whole == L::RGB8 && q.Link(P24) == L::RGB_DEEP && q.drm().asks == 2,
          "the mode with shorter lines is another question, and has its own answer");
    q.drm().shorterLines = false;
    Check(q.Link(P24) == L::RGB8 && q.drm().asks == 2, "... kept beside that of the mode as it is");
    q.maxBpc = 8;
    Check(q.Link(P24) == L::RGB8 && q.drm().asks == 3, "another depth chosen is another question");
    q.hdr420 = 1;
    (void)q.Link(P24);
    q.edid = 78;
    (void)q.Link(P24);
    Check(q.drm().asks == 5, "... and so is a setting of HDR, and another display");
  }
  {
    Player p;
    p.drm().connector.values.erase(DVBRIDGE::LINK::PROPERTY); // (NVIDIA, or a kernel without it)
    p.drm().modeIsThere = false;
    Check(p.Link(P24) == L::UNKNOWN && p.drm().asks == 0, "a driver that does not say its link is never asked");
    Player q;
    for (int i = 0; i < 100; ++i)
    {
      auto mode = P24;
      mode.clock += i;
      (void)q.Link(mode);
    }
    auto last = P24;
    last.clock += 99;
    (void)q.Link(last);
    Check(q.drm().asks == 100, "the modes asked last are kept");
    (void)q.Link(P24);
    Check(q.drm().asks == 101, "... and no more than 32 of them");
  }
  {
    using E = CHDROutputRead::Eotf;
    CWinSystemGbmGLESContext w;
    Check(w.AskedSignal() == "sdr", "the ordinary output without HDR metadata: SDR is asked for");
    w.eotf = E::PQ;
    Check(w.AskedSignal() == "pq", "... with those of PQ: HDR10");
    w.m_outputHandover.holds = true;
    w.eotf = E::NO_BLOB;
    Check(w.AskedSignal() == "dv", "native Dolby Vision is asked for as such");
    w.m_outputHandover.tunnel = true;
    w.eotf = E::PQ;
    Check(w.AskedSignal() == "pq", "HDR over the tunnel is HDR10, not Dolby Vision (issue 98)");
    w.plus = true;
    Check(w.AskedSignal() == "hdr10plus", "... HDR10+ with its packets");
    w.plus = false;
    w.eotf = E::HLG;
    Check(w.AskedSignal() == "hlg", "... and HLG where it carries that");
    using W = CMeasuredLatency::Way;
    w.m_DRM->selected = P24;
    Check(w.MeasuredWhere(W::AHEAD).find("HDR over the tunnel presented a frame ahead") != std::string::npos &&
              w.MeasuredWhere(W::WAITING).find("HDR over the tunnel presented the way that waits") != std::string::npos,
          "the line of the latency calls it HDR over the tunnel");
    w.m_outputHandover.tunnel = false;
    Check(w.MeasuredWhere(W::AHEAD).find("native Dolby Vision presented a frame ahead") != std::string::npos &&
              w.MeasuredWhere(W::ORDINARY).find("the ordinary output") != std::string::npos,
          "... and native Dolby Vision or the ordinary output where it is that");
  }
  std::printf("HDR TUNNEL LINK %s (%d checks, %d failed)\n", failures ? "FAILED" : "PASSED", checks, failures);
  return failures != 0;
}
''')
