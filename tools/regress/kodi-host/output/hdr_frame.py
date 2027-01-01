#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades

"""Emit a host test for HDR levels and frame selection.

Compile the production methods with doubles for rendering and the connector.
The test keeps the actual request settlement, blob ownership and HDR10+ state.
"""
from pathlib import Path
import sys
from textwrap import indent

xbmc = Path(sys.argv[1]) / 'xbmc'
gbm = xbmc / 'windowing/gbm'
video = xbmc / 'cores/VideoPlayer/VideoRenderers'
hw = video / 'HwDecRender'
win = (gbm / 'WinSystemGbm.cpp').read_text()
header = (gbm / 'WinSystemGbm.h').read_text()
context = (gbm / 'WinSystemGbmGLESContext.cpp').read_text()
atomic = (gbm / 'drm/DRMAtomic.cpp').read_text()
obj = (gbm / 'drm/DRMObject.h').read_text()
gles = (video / 'LinuxRendererGLES.cpp').read_text()
plane = (hw / 'RendererDRMPRIME.cpp').read_text()
prime = (hw / 'RendererDRMPRIMEGLES.cpp').read_text()
manager = (video / 'RenderManager.cpp').read_text()
codec = (xbmc / 'cores/VideoPlayer/DVDCodecs/Video/DVDVideoCodec.cpp').read_text()
bridge = (hw / 'VideoLayerBridgeDRMPRIME.cpp').read_text()


def between(source, first, last):
    start = source.index(first)
    return source[start:source.index(last, start + len(first))]


def method(source, signature):
    return between(source, signature, '\n}') + '\n}'


print(r'''
#include "utils/LimitedRange.h"
#include "utils/MathUtils.h"
#include "windowing/HDRFrame.h"
#include "windowing/gbm/HDRSignal.h"
#include "windowing/gbm/HDR10PlusOutput.h"
#include "windowing/gbm/HDROutputRead.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>

using namespace KODI::WINDOWING;
using namespace KODI::WINDOWING::GBM;
using KODI::UTILS::Eotf;
using Packet = CHDR10PlusOutput::Payload;
using Step = CHDR10PlusOutput::Step;

static int checks = 0, failures = 0;

static void Check(bool ok, const char* reason)
{
  ++checks;
  if (!ok)
    ++failures;
  std::printf("%s: %d %s\n", ok ? "ok" : "FAIL", checks, reason);
}

// levels of a video mastered on a display of 4000 cd/m2
static HDRLight L(uint16_t cll, uint16_t fall)
{
  return {cll, fall, true, {{35400}, 4000, 50, true, true}};
}

static Packet Make(unsigned int n)
{
  Packet packet{};
  packet[4] = n;
  return packet;
}

enum { LOGDEBUG, LOGWARNING, LOGERROR, DRM_MODE_ATOMIC_TEST_ONLY = 256 };
enum { RENDER_FLAG_BOT = 0x01, RENDER_FLAG_TOP = 0x02 };
struct CLog
{
  static void Log(auto...) {}
  static void LogF(auto...) {}
};
struct StringUtils
{
  static std::string Format(const char*, double least, int most)
  {
    char text[64];
    std::snprintf(text, sizeof(text), "%.4f / %d", least, most);
    return text;
  }
};
''')
print(between(win, 'struct hdr_metadata_infoframe\n', '#endif'))
print(r'''
static_assert(sizeof(hdr_output_metadata) == 32);
static int blobs = 0;
static bool canMake = true;
static std::map<uint32_t, hdr_output_metadata> live;
static int drmModeCreatePropertyBlob(int, const void* data, size_t bytes, uint32_t* id)
{
  if (!canMake || bytes != sizeof(hdr_output_metadata))
    return -1;
  *id = ++blobs;
  std::memcpy(&live[*id], data, bytes);
  return 0;
}
static int drmModeDestroyPropertyBlob(int, uint32_t id)
{
  if (!live.erase(id))
    std::abort();
  return 0;
}
''')
print(between(obj, 'class CDRMPropertyBlob\n', '\n};') + '\n};')
print(r'''
struct CDRMObject
{
  std::optional<uint64_t> id;
  bool readable{true};
  std::optional<uint64_t> ReadPropertyValue(const char*) const { return readable ? id : std::nullopt; }
  std::optional<uint64_t> GetPropertyValue(const char*) const { return id; }
};

struct Request
{
  std::optional<uint64_t> hdr;
  int flags{0}, tests{0}, frame{0};
  bool queue{true};
  std::optional<Packet> plus;
  Request* Get() { return this; }
  auto Value(CDRMObject*, const char*) { return hdr; }
  bool AddProperty(CDRMObject*, const char* name, uint64_t value)
  {
    if (!queue || std::string_view(name) != "HDR_OUTPUT_METADATA")
      return false;
    hdr = value;
    return true;
  }
};
static int drmModeAtomicCommit(int, Request* request, int flags, void*)
{
  request->flags = flags;
  ++request->tests;
  return 0;
}
struct CDRMAtomic
{
  int m_fd = 1;
  uint64_t generation = 1;
  CDRMObject display;
  CDRMObject* m_connector = &display;
  Request request;
  Request* m_req = &request;
  bool active = true, queue = true, modeset = false;
  unsigned int asked = 0;
  void SetActive(bool) { ++asked; }
  bool IsActive() const { return active; }
  bool ModesetPending() const { return modeset; }
  int GetFileDescriptor() const { return m_fd; }
  CDRMObject* GetConnector() const { return m_connector; }
  auto RequestValue(CDRMObject*, const char*) const { return request.hdr; }
  uint64_t RequestGeneration() const { return generation; }
  bool AddProperty(CDRMObject* object, const char* name, uint64_t value)
  {
    return queue && m_req->AddProperty(object, name, value);
  }
  bool TryFrameLight(uint64_t, uint64_t);
''')
print(between((gbm / 'drm/DRMAtomic.h').read_text(), '  struct SoftProperty\n',
              '  std::vector<std::pair<std::string, uint64_t>> m_softRefused;'))
print(r'''
  bool TestLight(bool frame)
  {
''')
print(indent(between(atomic, '  const bool testLight =', '  if (m_dvFrameTest.Tests('), '  '))
print(r'''
    return testLight;
  }
  int FallBack(int ret, int flags, bool strict = false, bool frame = false)
  {
    const bool testLight = TestLight(frame);
''')
# (the shorter lines of a mode, right after it, have their own test: shorterlines_test.cpp)
print(indent(between(atomic, '  // Test the same picture and dynamic packet', '  // Hades: shorter lines that the driver refuses'), '  '))
print('    return ret;\n  }\n};')
print(method(atomic, 'bool CDRMAtomic::TryFrameLight('))
print(r'''
struct AVContentLightMetadata { unsigned MaxCLL{}, MaxFALL{}; };
struct AVRational { int num{}, den{}; };
struct AVMasteringDisplayMetadata
{
  AVRational display_primaries[3][2]{}, white_point[2]{}, min_luminance{}, max_luminance{};
  int has_primaries{}, has_luminance{};
};
struct Picture
{
  bool hasLightMetadata = true;
  AVContentLightMetadata lightMetadata;
  bool hasDisplayMetadata = false;
  AVMasteringDisplayMetadata displayMetadata{};
};
namespace KODI::RENDERING::CAPTURE { using CaptureResult = Picture; }

struct CWinSystemGbm
{
  std::shared_ptr<CDRMAtomic> m_DRM = std::make_shared<CDRMAtomic>();
  bool native = false;
  bool NativeDVOutputInUse() const { return native; }
  CDRMPropertyBlob m_hdrBlob;
  std::optional<uint64_t> m_queuedHdrMetadata;
  std::optional<CHDRSignal::Before<CDRMPropertyBlob>> m_hdrBefore;
  Eotf m_eotf{Eotf::PQ};
  std::mutex m_outputHdrLock, m_sourceColourLock;
  struct { int maxCll = -1, maxFall = -1; std::string mastering; } m_sourceColour;
  std::atomic<bool> m_liveHdrMetadata{true}, m_masteringKept{false};
  bool TakeHDRMetadataKept() { return m_masteringKept.exchange(false); }
  void MasteringKept();
  void ReadOutputEotfOf(std::optional<uint64_t>) {}
  void SetHDRFrame(const HDRFrame& frame);
  void SetHDRLight(const HDRLight& light, bool tunnel);
  void RetryHdr10TunnelLight();
  bool FillCaptureHdrMetadata(Picture& result);
  void SetHDR10Plus(const std::optional<Packet>& plus) { m_DRM->request.plus = plus; }
''')
print(between(header, '  struct FrameLight\n', '  //! The values queued last'))
print(between(header, '  struct OutputHdrMetadata\n', '  void NoteOutputHdrMetadata('))
print(r'''
  std::optional<OutputHdrMetadata> m_outputHdr;
  void Begin(HDRLight start = L(1000, 400), uint16_t limit = UINT16_MAX)
  {
    m_frameLight = {};
    m_masteringKept = false;
    m_outputHdr.emplace();
    m_frameLight.limit = limit;
    m_frameLight.source = start;
    hdr_output_metadata hdr_metadata{};
    auto& t = hdr_metadata.hdmi_metadata_type1;
    t.eotf = static_cast<uint8_t>(m_eotf);
    start.Limited(limit).Fill(t);
    m_hdrBlob = CDRMPropertyBlob(1, &hdr_metadata, sizeof(hdr_metadata));
    m_queuedHdrMetadata = m_hdrBlob.Get();
    m_DRM->display.id = m_queuedHdrMetadata;
''')
setup = between(win, '  NoteOutputHdrMetadata(videoPicture, outcome.Sent());', '  return outcome.Sent();')
print(between(setup, '    static_assert', '\n  }'))
print('  }\n  void SettleHDR()\n  {\n    if (!m_hdrBefore) return;')
print(between(method(win, 'void CWinSystemGbm::SettleHDR()'), '  const auto drm =', '  const auto name ='))
print(r'''
    (void)asked;
    (void)askedValue;
  }

  void Flip(bool accept = true)
  {
    if (accept && m_DRM->request.hdr)
      m_DRM->display.id = m_DRM->request.hdr;
    ++m_DRM->generation;
    m_DRM->request = {};
    m_DRM->m_soft.clear();
    SettleHDR();
  }
};
''')
print(method(win, 'void CWinSystemGbm::SetHDRFrame('))
print(method(win, 'void CWinSystemGbm::SetHDRLight('))
print(method(win, 'void CWinSystemGbm::MasteringKept('))
print(method(win, 'void CWinSystemGbm::RetryHdr10TunnelLight('))
print(method(win, 'bool CWinSystemGbm::FillCaptureHdrMetadata('))

print(r'''
void Levels()
{
  CWinSystemGbm w;
  w.Begin();
  CDRMAtomic& d = *w.m_DRM;
  auto& r = d.request;
  const auto old = w.m_hdrBlob.Get();
  const HDRFrame a{L(1000, 400), Make(1)};
  const HDRFrame b{L(3200, 700), Make(2)};
  const HDRFrame c{L(3200, 240), Make(3)};
  const HDRFrame fall{L(0, 210), std::nullopt};
  for (int i = 0; i < 240; ++i)
    w.SetHDRFrame(a);
  Check(!r.hdr && blobs == 1 && r.plus == a.plus, "unchanged levels, no new blob");
  w.SetHDRFrame(b);
  Check(r.hdr && *r.hdr != old && r.plus == b.plus, "new levels and packet in the same frame");
  if (!r.hdr)
    return;
  const auto next = *r.hdr;
  Check(live.size() == 2 && live.contains(old), "previous blob still alive until settlement");
  auto expected = live.at(old);
  expected.hdmi_metadata_type1.max_cll = 3200;
  expected.hdmi_metadata_type1.max_fall = 700;
  Check(!std::memcmp(&expected, &live.at(next), sizeof(expected)), "only CLL and FALL changed");
  w.SettleHDR();
  Check(w.m_hdrBefore.has_value(), "a request still being assembled has not settled");
  w.Flip();
  Check(w.m_hdrBlob.Get() == next && !live.contains(old) && live.size() == 1,
        "accepted replacement keeps just the new blob");
  w.SetHDRFrame(c);
  Check(r.hdr && live.at(*r.hdr).hdmi_metadata_type1.max_fall == 240, "FALL alone");
  // A second change arrives before FlipPage has settled this one.
  d.display.id = r.hdr;
  ++d.generation;
  r = {};
  d.m_soft.clear();
  w.SetHDRFrame(b);
  Check(r.hdr && live.at(*r.hdr).hdmi_metadata_type1.max_fall == 700 &&
            r.plus == b.plus, "consecutive frames can update without a gap");
  w.Flip();
  w.SetHDRFrame(fall);
  Check(r.hdr && !live.at(*r.hdr).hdmi_metadata_type1.max_cll &&
            live.at(*r.hdr).hdmi_metadata_type1.max_fall == 210, "FALL without CLL");
  w.Flip();
  w.SetHDRFrame({});
  Picture cap{true, {1000, 400}};
  Check(r.hdr && !live.at(*r.hdr).hdmi_metadata_type1.max_fall && !r.plus, "clip with no levels");
  Check(w.FillCaptureHdrMetadata(cap) && !cap.hasLightMetadata &&
            !cap.lightMetadata.MaxCLL && !cap.lightMetadata.MaxFALL, "no first clip in the capture");
  Check(w.m_sourceColour.maxCll == -1 && w.m_sourceColour.maxFall == -1, "no first clip on the panel");
  w.Flip();
  w.SetHDRFrame({{0, 0, true}, Make(1)});
  Check(!r.hdr && w.FillCaptureHdrMetadata(cap) && cap.hasLightMetadata,
        "explicit zeros and absent levels have the same wire values");
  w.SetHDRFrame(a);
  w.Flip();
  w.Begin(L(1000, 400), 600);
  w.SetHDRFrame(b);
  Check(r.hdr && live.at(*r.hdr).hdmi_metadata_type1.max_cll == 600 &&
            live.at(*r.hdr).hdmi_metadata_type1.max_fall == 600, "projector limits both fields");
  Check(w.m_sourceColour.maxCll == 3200 && w.m_sourceColour.maxFall == 700 &&
            w.FillCaptureHdrMetadata(cap) && cap.lightMetadata.MaxFALL == 700, "source and capture stay original");
  w.Flip();
  w.SetHDRFrame({L(1400, 800), Make(2)});
  Check(!r.hdr && w.m_sourceColour.maxCll == 1400, "same limited values only change the source");
  w.Flip();
  w.m_eotf = Eotf::HLG;
  w.Begin();
  w.SetHDRFrame(fall);
  Check(r.hdr && live.at(*r.hdr).hdmi_metadata_type1.eotf == 3, "HLG stays HLG");
  w.Flip();
  w.m_eotf = Eotf::TRADITIONAL_SDR;
  w.SetHDRFrame(a);
  Check(!r.hdr, "no HDR blob on an SDR output");
  w.m_eotf = Eotf::PQ;
  w.Begin();
  d.modeset = true;
  w.SetHDRFrame(b);
  Check(!r.hdr && !d.asked, "unrelated pending modeset untouched");
  d.modeset = false;
  w.SetHDRFrame(b);
  Check(r.hdr.has_value(), "deferred values sent once the mode is ready");
  w.Flip();
  w.SetHDRFrame(a);
  w.SetHDRFrame(c);
  Check(r.hdr && live.at(*r.hdr).hdmi_metadata_type1.max_cll == 1000,
        "an unsettled replacement keeps its blob");
  w.Flip();
  w.SetHDRFrame(c);
  Check(r.hdr && live.at(*r.hdr).hdmi_metadata_type1.max_fall == 240, "latest levels after settlement");
  w.Flip();
  w.native = true;
  w.SetHDRFrame(a);
  Check(!r.hdr, "native transport stays in charge");
  w.native = false;
  w.Begin();
  d.display.id = 90000;
  w.SetHDRFrame(c);
  Check(!r.hdr, "unrelated connector state is not overwritten");
  w.Begin();
  canMake = false;
  w.SetHDRFrame(c);
  canMake = true;
  Check(!r.hdr && r.plus == c.plus && !w.m_hdrBefore, "failed allocation keeps HDR and the packet");
  d.request.queue = false;
  w.SetHDRFrame(b);
  d.request.queue = true;
  Check(!r.hdr && r.plus == b.plus && live.size() == 1, "failed addition frees the candidate");
  Check(!d.asked, "no new modeset");
}


void Refusal()
{
  CWinSystemGbm w;
  w.Begin();
  CDRMAtomic& d = *w.m_DRM;
  auto& r = d.request;
  const auto old = w.m_hdrBlob.Get();
  const HDRFrame b{L(3200, 700), Make(2)};
  r.frame = 37;
  w.SetHDRFrame(b);
  Check(d.FallBack(0, 0) == 0 && r.tests == 0, "accepted request tested once");
  Check(d.FallBack(-1, 0) == 0 && r.hdr == old && r.frame == 37 && r.plus == b.plus &&
            r.tests == 1 && r.flags == DRM_MODE_ATOMIC_TEST_ONLY, "static refusal preserves picture and packet");
  d.display.readable = false;
  w.Flip();
  d.display.readable = true;
  Check(w.m_hdrBlob.Get() == old && w.m_queuedHdrMetadata == old && live.size() == 1,
        "optional refusal uses the accepted property cache if readback failed");
  int was = blobs;
  for (int i = 0; i < 1000; ++i)
    w.SetHDRFrame(b);
  Check(blobs == was && !r.hdr && !d.asked, "no per-frame retries of a refused level");
  w.SetHDRFrame({L(2100, 200), Make(3)});
  Check(r.hdr.has_value(), "next clip can request its own values");
  w.Flip(false);
  Check(w.m_hdrBlob.Get() == old && live.size() == 1, "failed commit restores previous blob");
  w.SetHDRFrame(b);
  r.hdr = 0;
  Check(d.FallBack(-1, 0) < 0 && r.hdr == 0 && !r.tests, "end of HDR supersedes optional levels");
  w.Flip();
  w.SetHDRFrame({L(400, 100), std::nullopt});
  Check(!r.hdr && !w.m_hdrBlob.Get(), "stale levels cannot restart HDR");
}

struct CDRMConnector
{
  bool property = true;
  uint64_t value = 95;
  bool SupportsProperty(const char*) const { return property; }
  std::optional<uint64_t> GetPropertyValue(const char*) const { return value; }
};
struct EndDrm
{
  CDRMConnector connector;
  unsigned int attempts = 0, reads = 0;
  bool accepts = true, modeset = false;
  std::optional<uint64_t> plus, hdr, color;
  CDRMConnector* GetConnector() { return &connector; }
  bool ModesetPending() const { return modeset; }
  bool AddProperty(CDRMConnector*, std::string_view name, uint64_t n)
  {
    if (name != CHDR10PlusOutput::PROPERTY)
      return false;
    ++attempts;
    if (accepts)
      plus = n;
    return accepts;
  }
  std::optional<uint64_t> RequestValue(CDRMConnector*, std::string_view name)
  {
    ++reads;
    if (name == CHDR10PlusOutput::PROPERTY)
      return plus;
    return name == "HDR_OUTPUT_METADATA" ? hdr : color;
  }
};

namespace end_of_video
{
using CDRMAtomic = EndDrm;
constexpr int LOGINFO = 1;
struct CWinSystemGbm
{
  CHDR10PlusOutput m_hdr10Plus;
  bool m_hdr10PlusInVideo = true, native = false, expected = false;
  int m_hdr10PlusVersion = -1;
  unsigned int m_hdr10PlusTold = 1, visits = 0;
  std::shared_ptr<CDRMAtomic> m_DRM = std::make_shared<EndDrm>();
  struct { uint64_t next = 0; } m_frameLight;
  bool NativeDVOutputInUse() const { return native; }
  bool HDR10PlusExpected() const { return expected; }
  // (3.1) DisplayPort of i915 and xe, where the packet takes the place of the one of the colorimetry
  bool onRequest = false, coloursHad = false;
  bool HDR10PlusOnRequest(CDRMConnector&) const { return onRequest; }
  static constexpr unsigned int TOLD_COLOURS_FIRST = 1u << 20;
  void ResetHDR10Plus();
  void Flip()
  {
''')
print(indent(between(win, '  if (m_hdr10Plus.NeedsClear() &&', '  if (m_videoLayerBridge'), '  '))
print(r'''
  }
  void CheckPacket(const std::optional<Packet>& ownPayload)
  {
''')
print(indent(between(win, '  m_hdr10PlusInVideo = ownPayload.', '  // Hades: the graphics overlay flag'), '  '))
print(r'''
    ++visits;
  }
  bool Alone()
  {
    auto drm = m_DRM;
    auto* connector = drm->GetConnector();
    CHDR10PlusOutput::Output output;
    output.pq = output.display = output.driver = true;
    const std::optional<Packet> payload = Make(3);
''')
print(indent(between(method(win, 'void CWinSystemGbm::SetHDR10Plus('), '  const bool modeset = drm->',
              '  // Hades: HDMI VRR left off in that commit'), '  '))
print('    coloursHad = output.coloursHad;\n    return output.alone;\n  }\n};')
print(method(win, 'void CWinSystemGbm::ResetHDR10Plus('))
print(r'''
void Stop()
{
  CWinSystemGbm w;
  auto& d = *w.m_DRM;
  w.m_hdr10Plus.Queued(95, Make(1));
  w.m_hdr10Plus.Committed(95);
  w.ResetHDR10Plus();
  Check(d.attempts == 1 && d.plus == 0 && !w.m_hdr10PlusInVideo, "stop asks for a clear");
  w.m_hdr10Plus.Committed(95);
  d.plus.reset();
  w.native = true;
  w.Flip();
  Check(d.attempts == 1, "a native transport retains control after stop");
  w.native = false;
  d.plus = 96;
  w.Flip();
  Check(d.attempts == 1 && d.plus == 96, "a newer request cannot be overwritten");
  d.plus.reset();
  w.CheckPacket(std::nullopt);
  Check(w.visits == 1, "do not skip an outstanding clear");
  w.Flip();
  Check(d.attempts == 2 && d.plus == 0, "menu flip retries the refused clear");
  w.m_hdr10Plus.Committed(0);
  d.plus.reset();
  w.Flip();
  w.CheckPacket(std::nullopt);
  Check(d.attempts == 2 && w.visits == 1, "no further retries or connector work after success");
  w.expected = true;
  w.CheckPacket(std::nullopt);
  Check(w.visits == 2, "reserve a VRR slot for an expected packet");
  w.expected = false;
  w.CheckPacket(Make(2));
  Check(w.visits == 3, "new packet still reaches the connector");
  d.accepts = false;
  w.ResetHDR10Plus();
  d.accepts = true;
  w.Flip();
  Check(d.attempts == 4 && d.plus == 0, "failed addition during stop can recover on the menu");
  d.reads = 0;
  Check(w.Alone() && d.reads == 2, "only two request lookups for a regular frame");
  d.hdr = 123;
  Check(!w.Alone(), "no packet with an unrelated HDR request");
  w.m_frameLight.next = 123;
  Check(w.Alone(), "light-only change may keep its packet");
  d.color = 13;
  Check(!w.Alone(), "color change still held");
  d.color.reset();
  d.modeset = true;
  Check(!w.Alone(), "pending mode still held");
  // (3.1) ... and over DisplayPort of i915 and xe, once the display has had the colorimetry
  Check(w.coloursHad && !(w.m_hdr10PlusTold & w.TOLD_COLOURS_FIRST), "any other output does not wait for the colours");
  w.onRequest = true;
  w.Alone();
  Check(!w.coloursHad && (w.m_hdr10PlusTold & w.TOLD_COLOURS_FIRST), "nothing in the commit of a mode, and it is said");
  d.modeset = false;
  w.m_hdr10PlusTold = 0;
  Check(w.Alone() && w.coloursHad && !w.m_hdr10PlusTold, "an output whose signal did not change has the colours");
  w.m_hdr10Plus.SignalCommitted(CHDR10PlusOutput::Clock::now());
  Check(w.Alone() && !w.coloursHad, "a signal of just now has not told them yet");
  w.m_hdr10Plus.SignalCommitted(CHDR10PlusOutput::Clock::now() - CHDR10PlusOutput::COLOURS_FIRST);
  Check(w.Alone() && w.coloursHad, "and has, once its time went by");
}
} // namespace end_of_video

void Packets()
{
  CHDR10PlusOutput out;
  CHDR10PlusOutput::Output on;
  on.pq = on.display = on.driver = true;
  on.receiverVersion = 1;
  const auto a = Make(1), b = Make(2);
  out.Queued(10, a);
  out.Committed(10);
  out.Queued(11, b);
  Check(out.Next(on, b) == Step::NOTHING, "no duplicate within a request");
  out.Committed(10);
  Check(out.Next(on, b) == Step::SEND && out.Sent(10) == a, "retry unchanged B after driver kept A");
  out.Queued(12, b);
  out.Committed(12);
  Check(out.Next(on, b) == Step::NOTHING, "no duplicate after acceptance");
  out.Queued(0, std::nullopt);
  out.Committed(12);
  Check(out.Next(on, std::nullopt) == Step::CLEAR, "retry clearing a packet that stayed on the connector");
  out.Queued(0, std::nullopt);
  out.Committed(0);
  Check(out.Next(on, std::nullopt) == Step::NOTHING, "no duplicate clear after acceptance");
  out.Queued(21, a);
  out.Committed(21);
  on.alone = false;
  Check(out.Next(on, b) == Step::CLEAR && out.Next(on, a) == Step::NOTHING,
        "a held replacement cannot show A over B");
  on.withMode = true;
  Check(out.Next(on, b) == Step::SEND, "first packet with a held mode");
  on.display = false;
  Check(out.Next(on, b) == Step::CLEAR, "packet removed on a display without HDR10+");
  out.NewVideo();
  Check(out.Next(on, b) == Step::NOTHING, "no carried refusal or stale packet after restart");
  on.display = true;
  for (unsigned i = 1; i <= CHDR10PlusOutput::REFUSED_AFTER; ++i)
  {
    out.Queued(30 + i, b);
    Check(out.Committed(0) == (i == CHDR10PlusOutput::REFUSED_AFTER),
          "the original driver refusal threshold still applies");
  }
  Check(out.Refused() && out.Next(on, b) == Step::CLEAR, "repeated refusal falls back to HDR10");
}

constexpr int NUM_BUFFERS = 2;
enum { GL_BLEND, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_COLOR_BUFFER_BIT };
void glEnable(int) {}
void glDisable(int) {}
void glBlendFunc(int, int) {}
void glClearColor(float, float, float, float) {}
void glClear(int) {}
struct Shader { void SetAlpha(float) {} };
struct Output
{
  int frames = 0, packets = 0;
  bool live = true;
  CWinSystemGbm* window = nullptr;
  HDRFrame current;
  bool SupportsLiveHDRMetadata() const { return live; }
  bool TakeHDRMetadataKept() { return window && window->TakeHDRMetadataKept(); }
  bool UseLimitedColor() const { return true; }
  int GetOutputCodeBits() const { return 10; }
  void SetHDR10Plus(const std::optional<Packet>& plus) { ++packets; current.plus = plus; }
  void SetHDRFrame(const HDRFrame& frame) { ++frames; current = frame; }
};
static Output output;
struct CServiceBroker { static Output* GetWinSystem() { return &output; } };
struct Base
{
  bool gui = true, init = false, ok = true;
  bool m_bConfigured = true, m_configured = true, m_passthroughHDR = true;
  int m_iYUVRenderBuffer = 0, FIELD_FULL = 0;
  Shader *m_pYUVProgShader = nullptr, *m_pYUVBobShader = nullptr;
  bool ValidateRenderTarget() { return init; }
  void ClearBackBuffer() {}
  bool IsGuiLayer() { return gui; }
  void ManageRenderArea() {}
  void DrawBlackBars() {}
  void VerifyGLState() {}
  struct CPictureBuffer
  {
    struct { int id = 1; } fields[1][1];
    HDRFrame hdrFrame;
    unsigned int doviVideo = 0;
  } m_buffers[NUM_BUFFERS];
  Base()
  {
    m_buffers[0].hdrFrame = {{1000, 400, true}, Make(1)};
    m_buffers[1].hdrFrame = {{3200, 700, true}, Make(2)};
  }
};

namespace DVBRIDGE { unsigned int VideoNumber() { return 0; } }
struct CLinuxRendererGLES : Base
{
  unsigned int m_conversionVideo = 0;
  enum class HDRDraw { CURRENT, REBUILT, SCALE_REPEAT };
  HDRDraw m_hdrDraw{}, draw{};
  std::optional<HDRFrame> m_scaledFrame;
  bool m_dvRequested = false, m_plainAdapt = false, m_dvConvert = false, m_hdr10Tunnel = false;
  bool m_plainMap = false;
  bool SupportsLiveHDRMetadata() const;
  bool m_sdrInMenus = false;
  struct CDVMenusSdrTarget { explicit CDVMenusSdrTarget(bool) {} };
  bool m_sdrAsHdr10 = false;
  struct CSdrAsHdr10Target
  {
    explicit CSdrAsHdr10Target(bool) {}
    bool Bound() const { return false; }
  };
  // (3.0) what a picture is given besides being drawn has tests of its own (extras/)
  bool m_extrasIn = false;
  void ExtrasTake(int, bool) {}
  void LinkDitherTake() {}
  void TellHdr10Plus(int) {}
  bool Render(unsigned, int) { m_hdrDraw = draw; return ok; }
  void RenderUpdate(int, int, bool, unsigned, unsigned);
  void RenderUpdateVideo(bool, unsigned, unsigned);
  void DrawFrame(unsigned, int, bool);
};
#define HAVE_DVBRIDGE 1
''')
for name in ('RenderUpdate', 'RenderUpdateVideo', 'DrawFrame'):
    print(method(gles, 'void CLinuxRendererGLES::' + name + '('))
print(method(gles, 'bool CLinuxRendererGLES::SupportsLiveHDRMetadata('))
print(r'''
#undef HAVE_DVBRIDGE
struct CRendererDRMPRIMEGLES : Base
{
  bool Render(unsigned, int) { return ok; }
  void RenderUpdate(int, int, bool, unsigned, unsigned);
  bool SupportsLiveHDRMetadata() const;
};
''')
print(method(prime, 'void CRendererDRMPRIMEGLES::RenderUpdate('))
print(method(prime, 'bool CRendererDRMPRIMEGLES::SupportsLiveHDRMetadata('))
print(r'''
template<typename Renderer>
static void Draw(Renderer& renderer)
{
  output = {};
  renderer.RenderUpdate(0, 0, true, 0, 255);
  Check(output.frames == 1 && output.current.plus == Make(1), "first picture's packet");
  renderer.ok = false;
  renderer.RenderUpdate(1, 0, false, 0, 255);
  Check(output.frames == 1 && output.current.plus == Make(1), "failed draw leaves the previous frame alone");
  renderer.RenderUpdate(1, 0, true, 0, 255);
  Check(output.frames == 1 && !output.current.plus, "cleared frame has no packet");
  renderer.ok = true;
  renderer.RenderUpdate(1, 0, true, 0, 255);
  Check(output.frames == 2 && output.current.plus == Make(2) && output.current.light.cll == 3200,
        "second picture's levels and packet");
  renderer.RenderUpdate(-1, 0, true, 0, 255);
  renderer.RenderUpdate(NUM_BUFFERS, 0, true, 0, 255);
  Check(output.frames == 2 && output.current.plus == Make(2), "invalid slots leave the output alone");
  renderer.m_passthroughHDR = false;
  renderer.RenderUpdate(0, 0, true, 0, 255);
  Check(output.frames == 2 && !output.current.plus, "SDR or no HDR support");
  renderer.m_passthroughHDR = true;
}

void Rendering()
{
  CRendererDRMPRIMEGLES prime;
  Draw(prime);
  for (bool gui : {false, true})
  {
    CLinuxRendererGLES renderer;
    renderer.gui = gui;
    Draw(renderer);
    renderer.init = true;
    renderer.RenderUpdate(1, 0, true, 0, 255);
    Check(!output.current.plus, "validation has no packet");
    renderer.init = false;
    renderer.m_buffers[1].fields[0][0].id = 0;
    renderer.RenderUpdate(1, 0, true, 0, 255);
    Check(!output.current.plus, "no packet without a texture");
    renderer.m_buffers[1].fields[0][0].id = 1;
    renderer.draw = CLinuxRendererGLES::HDRDraw::SCALE_REPEAT;
    renderer.m_scaledFrame = renderer.m_buffers[0].hdrFrame;
    renderer.RenderUpdate(1, 0, true, 0, 255);
    Check(output.current.plus == Make(1) && output.current.light.cll == 1000,
          "upscaler repeats the previous picture and its metadata");
    renderer.draw = CLinuxRendererGLES::HDRDraw::CURRENT;
    renderer.m_plainAdapt = true;
    renderer.RenderUpdate(1, 0, true, 0, 255);
    Check(!output.current.plus, "no original packet with adapted pixels");
    renderer.m_dvRequested = renderer.m_hdr10Tunnel = true;
    renderer.RenderUpdate(1, 0, true, 0, 255);
    Check(output.current.plus == Make(2) && output.frames == 4 &&
              output.current.light == HDRLight{3200, 700, true}, "tunnel keeps its packet and both levels");
    renderer.m_hdr10Tunnel = false;
    renderer.RenderUpdate(1, 0, true, 0, 255);
    Check(!output.current.plus && output.frames == 4, "native DV has no HDR10+ packet");
    renderer.m_plainAdapt = renderer.m_dvRequested = false;
    renderer.m_dvConvert = true;
    renderer.draw = CLinuxRendererGLES::HDRDraw::REBUILT;
    output.current.plus = Make(3);
    renderer.RenderUpdate(1, 0, true, 0, 255);
    Check(output.current.plus == Make(3), "measured packet not replaced by source packet");
    renderer.draw = CLinuxRendererGLES::HDRDraw::CURRENT;
    renderer.RenderUpdate(1, 0, true, 0, 255);
    Check(!output.current.plus, "base fallback sends no reconstructed packet");
  }
}


struct CRect { float x1 = 0, y1 = 0, x2 = 1280, y2 = 720; int Width() const { return 1280; } int Height() const { return 720; } };
struct CVideoBufferDRMPRIME
{
  virtual ~CVideoBufferDRMPRIME() = default;
  bool valid = true;
  bool IsValid() { return valid; }
  int GetWidth() { return 1280; }
  int GetHeight() { return 720; }
};
struct PlaneDrm
{
  bool plane = true, fb = true;
  PlaneDrm* GetVideoPlane() { return plane ? this : nullptr; }
  PlaneDrm* GetCrtc() { return this; }
  int GetCrtcId() { return 77; }
  bool AddProperty(PlaneDrm*, std::string_view name, int) { return fb || name != "FB_ID"; }
};
struct CVideoLayerBridgeDRMPRIME
{
  PlaneDrm drm;
  PlaneDrm* m_DRM = &drm;
  bool m_buffer = true, prepared = true;
  int m_fb_id = 1;
  bool PrepareBuffer(CVideoBufferDRMPRIME*) { return prepared; }
  void Configure(CVideoBufferDRMPRIME*) {}
  bool SetVideoPlane(CVideoBufferDRMPRIME*, const CRect&);
  bool UpdateVideoPlane();
};
''')
print(method(bridge, 'bool CVideoLayerBridgeDRMPRIME::SetVideoPlane('))
print(method(bridge, 'bool CVideoLayerBridgeDRMPRIME::UpdateVideoPlane('))
print(r'''
struct CRendererDRMPRIME
{
  bool m_bConfigured = true, m_hdr10PlusPassthrough = true;
  int m_iLastRenderBuffer = -1;
  CRect m_planeDestRect;
  CVideoBufferDRMPRIME buffer;
  struct { HDRFrame hdrFrame; CVideoBufferDRMPRIME* videoBuffer{}; } m_buffers[NUM_BUFFERS];
  CVideoLayerBridgeDRMPRIME bridge;
  CVideoLayerBridgeDRMPRIME* m_videoLayerBridge = &bridge;
  void RenderUpdate(int, int, bool, unsigned, unsigned);
  bool SupportsLiveHDRMetadata() const;
};
''')
print(method(plane, 'bool CRendererDRMPRIME::SupportsLiveHDRMetadata('))
# The bridge is already registered in this test.
body = method(plane, 'void CRendererDRMPRIME::RenderUpdate(')
print(body.replace(between(body, '  if (!m_videoLayerBridge)\n', '  if (m_iLastRenderBuffer == -1)'), ''))
print(r'''
void Planes()
{
  CRendererDRMPRIME r;
  r.m_buffers[0] = {{{900, 200, true}, Make(1)}, &r.buffer};
  r.m_buffers[1] = {{{910, 210, true}, Make(2)}, &r.buffer};
  output = {};
  r.RenderUpdate(0, 0, true, 0, 255);
  r.bridge.prepared = false;
  r.RenderUpdate(1, 0, true, 0, 255);
  Check(output.frames == 1 && output.current.plus == Make(1), "PRIME import failure keeps the last packet");
  r.bridge.prepared = true;
  r.bridge.drm.fb = false;
  r.RenderUpdate(1, 0, true, 0, 255);
  Check(output.frames == 1 && output.current.plus == Make(1), "PRIME framebuffer failure");
  r.bridge.drm.fb = true;
  r.RenderUpdate(1, 0, true, 0, 255);
  Check(output.frames == 2 && output.current.plus == Make(2), "PRIME correct picture on retry");
  r.bridge.drm.plane = false;
  r.RenderUpdate(1, 0, true, 0, 255);
  Check(output.frames == 2, "no requeue without a video plane");
  r.bridge.drm.plane = true;
  r.RenderUpdate(1, 0, true, 0, 255);
  Check(output.frames == 3 && output.current.plus == Make(2), "PRIME repeated picture");
}

namespace KODI::UTILS::STEREO3D { enum class Role { NONE, LEFT }; }
constexpr int DVBRIDGE_HDR10_TARGET_SDR = 1;
constexpr double DVD_NOPTS_VALUE = -1.0;
struct Rebuilt
{
  std::optional<Packet> m_dvPlusCopied;
  std::atomic<bool> m_dvPlusRestart{};
  struct { int target = 0; } m_dvConvertMapping;
  KODI::UTILS::STEREO3D::Role m_stereoRole{};
  struct Layer { double pts; } layer{0.0};
  int calls = 0, measured = 0;
  unsigned int serial = 27;
  std::optional<Packet> DVConversionHDR10Plus(double pts, unsigned int picture, int)
  {
    ++calls;
    if (pts == DVD_NOPTS_VALUE || picture != serial)
      return std::nullopt;
    return Make(7);
  }
  void SetHDR10Plus(const std::optional<Packet>& plus) { output.current.plus = plus; }
  void DVPlusMeasure(Layer, int metadata)
  {
    ++measured;
    if (metadata)
    {
      const auto payload = Make(metadata);
''')
print(between(context, '    m_dvPlusCopied = payload;', '\n  }'))
print('    }\n  }\n  void Copied(bool reconstructed, bool timed, int metadata)\n  {')
part = method(context, 'int CWinSystemGbmGLESContext::RenderDVConversion(')
print(between(part, '  // A reconstruction that was not copied', '  // Hades: the depth of the output'))
print(r'''
  }
};
void Conversion()
{
  Rebuilt d;
  d.Copied(true, true, 19);
  Check(output.current.plus == Make(19) && d.calls == 1, "first scene measurement overrides earlier packet");
  d.Copied(false, true, 20);
  Check(output.current.plus == Make(19) && d.measured == 1 && d.calls == 1,
        "copy of the previous DV picture does not advance HDR10+");
  d.m_dvPlusRestart = true;
  d.Copied(false, true, 20);
  Check(!output.current.plus, "restart drops older measured metadata");
  d.m_dvPlusRestart = false;
  d.Copied(true, false, 21);
  Check(!output.current.plus && d.measured == 1, "missing timestamps are not time zero");
  d.Copied(true, true, 0);
  Check(output.current.plus == Make(7) && d.measured == 2, "real time zero is valid");
  d.m_dvConvertMapping.target = DVBRIDGE_HDR10_TARGET_SDR;
  d.Copied(true, true, 22);
  d.m_dvConvertMapping.target = 0;
  d.m_stereoRole = KODI::UTILS::STEREO3D::Role::LEFT;
  d.Copied(true, true, 22);
  Check(d.measured == 2 && d.calls == 3, "SDR and stereo do not feed the scene");
}

struct Tunnel : CWinSystemGbm
{
  struct
  {
    bool tunnel = true, active = true;
    bool HeldHdr10Tunnel() const { return tunnel; }
    bool TransportOn() const { return active; }
  } m_outputHandover;
  std::optional<Packet> m_tunnelPacket;
  std::optional<HDRLight> m_tunnelLight;
  bool RequeueHdr10TunnelEntry() { return true; }
''')
for name in ('SetHDRFrame', 'SetHDR10Plus'):
    body = method(context, 'void CWinSystemGbmGLESContext::' + name + '(')
    print(indent(body.replace('CWinSystemGbmGLESContext::', ''), '  '))
print(r'''
  void Submit()
  {
    struct { bool entryReady = false; } flip;
''')
stage = between(context, '      if (swapped)\n      {\n        DVFlip flip;', '        const auto atomic =')
print(stage[stage.index('        if (m_outputHandover.HeldHdr10Tunnel())'):])
print(r'''
  }
  void RejectRequest()
  {
    ++m_DRM->generation;
    m_DRM->request = {};
    m_DRM->m_soft.clear();
  }
};

void TunnelLevels()
{
  Tunnel w;
  w.Begin();
  w.native = true;
  auto& d = *w.m_DRM;
  auto& r = d.request;
  const HDRFrame a{L(1000, 400), Make(1)};
  const HDRFrame b{L(3200, 700), Make(2)};
  const HDRFrame c{L(3200, 160), Make(3)};
  const auto old = w.m_hdrBlob.Get();
  w.SetHDRFrame(b);
  Check(!r.hdr && !r.plus && w.m_frameLight.source == a.light, "unpacked light and packet stay private");
  w.SetHDR10Plus(std::nullopt);
  w.Submit();
  Check(!r.hdr && !r.plus && !w.m_tunnelLight, "clear cancels the unfinished levels");
  w.m_outputHandover.active = false;
  w.SetHDRFrame(b);
  w.Submit();
  Check(!r.hdr && r.plus == b.plus && w.m_frameLight.source == a.light,
        "entry does not replace its mandatory HDR signal");
  w.m_outputHandover.active = true;
  w.SetHDRFrame(b);
  w.Submit();
  const auto next = r.hdr;
  Check(next && *next != old && r.plus == b.plus && d.TestLight(true) && !d.TestLight(false) &&
            live.at(*next).hdmi_metadata_type1.max_fall == 700, "live tunnel submits both levels and packet");
  Check(d.FallBack(-1, 0, true, false) < 0 && !r.tests, "no strict fallback at a mode change");
  w.RejectRequest();
  w.RetryHdr10TunnelLight();
  Check(next && r.hdr == next && w.m_hdrBefore && w.m_hdrBefore->request == d.generation,
        "fence retry keeps the pending light and generation");
  r.frame = 51;
  r.plus = b.plus;
  Check(d.FallBack(-1, 0, true, true) == 0 && r.tests == 1 && r.hdr == old && r.plus == b.plus &&
            r.frame == 51 && r.flags == DRM_MODE_ATOMIC_TEST_ONLY, "tunnel refusal changes only levels");
  w.Flip();
  const int was = blobs;
  for (int i = 0; i < 300; ++i)
  {
    w.SetHDRFrame(b);
    w.Submit();
  }
  Check(!r.hdr && !d.asked && blobs == was && w.m_frameLight.sent == a.light,
        "accepted fallback has no per-frame retries");
  w.SetHDRFrame(c);
  w.Submit();
  Check(r.hdr && live.at(*r.hdr).hdmi_metadata_type1.max_fall == 160 && r.plus == c.plus,
        "next tunnel clip can update FALL after refusal");
  d.display.id = r.hdr;
  w.RejectRequest(); // finished, but the ordinary FlipPage has not run
  w.SetHDRFrame(c);
  w.Submit();
  Check(!w.m_hdrBefore && !w.m_frameLight.next && !r.hdr && w.m_frameLight.sent == c.light,
        "tunnel settles a change without the ordinary flip");
  w.SetHDRFrame({});
  w.Submit();
  Check(r.hdr && !r.plus && !w.m_frameLight.source.given &&
            !live.at(*r.hdr).hdmi_metadata_type1.max_cll &&
            !live.at(*r.hdr).hdmi_metadata_type1.max_fall, "tunnel clip ends both kinds of metadata");
  w.RejectRequest();
  r.hdr = 0;
  w.RetryHdr10TunnelLight();
  Check(r.hdr == 0 && !d.TestLight(true), "a clear outranks a light retry");
  r.hdr = 183;
  w.RetryHdr10TunnelLight();
  Check(r.hdr == 183 && !d.TestLight(true), "another title outranks a light retry");
  r.hdr.reset();
  const auto held = d.display.id;
  d.display.id = 1234;
  w.RetryHdr10TunnelLight();
  Check(!r.hdr && !d.TestLight(true), "do not retry over another signal");
  d.display.id = held;
  d.modeset = true;
  w.RetryHdr10TunnelLight();
  Check(!r.hdr && !d.TestLight(true), "modeset outranks a light retry");
  d.modeset = false;
  w.Flip(false);
  w.SetHDRFrame(a);
  r.queue = false;
  w.Submit();
  Check(!r.hdr && !w.m_hdrBefore && !d.TestLight(true) && r.plus == a.plus,
        "optional light assembly failure preserves the packet");
  w.Flip();
  w.m_outputHandover.tunnel = false;
  w.native = false;
  w.SetHDRFrame(b);
  Check(r.hdr && r.plus == b.plus, "ordinary output still submits at draw");
  w.Flip();
  d.m_soft.push_back({d.m_connector, "max bpc", 11, 8});
  Check(!d.TestLight(true) && d.FallBack(-1, 0, true, true) < 0 && !r.tests,
        "no strict retry for an unrelated soft property");
}

// (3.0) A video that goes on in one mastered on another display: the pictures as the player hands them
// over, by the render manager's own condition, and the output that is told of each as it is drawn.
struct VideoPicture : Picture
{
  int iWidth = 3840, iHeight = 2160, iDisplayWidth = 3840, iDisplayHeight = 2160, crop = 0;
  std::string stereoMode;
  int color_primaries = 9, color_transfer = 16, hdrType = 1;
  bool hdrAsSdrChosen = false;
  bool CompareDisplayMetadata(const VideoPicture& pic) const
  {
    return HDRMastering::Of(*this) == HDRMastering::Of(pic);
  }
  bool IsSameParams(const VideoPicture& pic, bool liveHDRMetadata) const;
};
''')
print(method(codec, 'bool VideoPicture::IsSameParams('))
print(r'''
static VideoPicture Mastered(int peak, int least, int scale = 1, unsigned int cll = 1000)
{
  VideoPicture p;
  p.lightMetadata = {cll, 400};
  p.hasDisplayMetadata = true;
  auto& d = p.displayMetadata;
  d.has_primaries = d.has_luminance = 1;
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 2; ++j)
      d.display_primaries[i][j] = {(peak + 10 * i + j) * scale, 50000 * scale};
  d.white_point[0] = {15635 * scale, 50000 * scale};
  d.white_point[1] = {16450 * scale, 50000 * scale};
  d.max_luminance = {peak * scale, scale};
  d.min_luminance = {least * scale, 10000 * scale};
  return p;
}
struct Player : CWinSystemGbm
{
  struct Renderer : CLinuxRendererGLES
  {
    bool ConfigChanged(const VideoPicture&) const { return false; }
  } renderer;
  Renderer* m_pRenderer = &renderer;
  VideoPicture m_picture;
  int m_orientation = 0, m_NumberBuffers = 4, m_lookAhead = 0, made = 0;
  uint16_t limit = UINT16_MAX;
  explicit Player(const VideoPicture& first, uint16_t most = UINT16_MAX) : m_picture(first), limit(most)
  {
    Begin(HDRLight::Of(first), limit);
  }
  void Configure(const VideoPicture& picture)
  {
    output.live = m_liveHdrMetadata;
    output.window = this;
    const int orientation = 0, buffers = 4, lookAhead = 0;
''')
print(between(manager, '    if (m_pRenderer != nullptr &&\n        m_picture.IsSameParams(', '\n    {'))
print(r'''
      return;
    ++made;
    m_picture = picture;
    Begin(HDRLight::Of(picture), limit);
  }
  void Show(const VideoPicture& picture, bool taken = true)
  {
    Configure(picture);
    SetHDRFrame({HDRLight::Of(picture), std::nullopt});
    if (m_DRM->request.hdr)
      m_DRM->FallBack(taken ? 0 : -1, 0);
    Flip();
  }
  const hdr_metadata_infoframe& Told() const // all zero for none
  {
    static const hdr_output_metadata none{};
    const auto it = m_DRM->display.id ? live.find(*m_DRM->display.id) : live.end();
    return (it == live.end() ? none : it->second).hdmi_metadata_type1;
  }
};

void Mastering()
{
  output = {};
  const auto a = Mastered(1000, 50), b = Mastered(4000, 1);
  {
    Player v(a);
    const auto first = v.Told();
    const int was = blobs;
    for (int i = 0; i < 48; ++i)
      v.Show(i % 2 ? a : Mastered(1000, 50, 7));
    Check(!v.made && blobs == was, "the same mastering display in another form changes nothing");
    v.Show(b);
    const auto& t = v.Told();
    Check(!v.made && t.max_display_mastering_luminance == 4000 && t.min_display_mastering_luminance == 1,
          "another mastering display is told with its picture, and the renderer stays");
    // The InfoFrame has them low byte first after its EOTF and type: green, blue, red and the white point
    std::array<uint8_t, 18> bytes;
    std::memcpy(bytes.data(), &t, bytes.size());
    std::array<uint8_t, 18> say{2, 0};
    size_t at = 2;
    for (const int code : {4010, 4011, 4020, 4021, 4000, 4001, 15635, 16450})
    {
      say[at++] = code & 0xff;
      say[at++] = code >> 8;
    }
    Check(bytes == say, "its primaries and white point");
    Check(t.eotf == first.eotf && t.max_cll == first.max_cll && t.max_fall == first.max_fall,
          "nothing else of the InfoFrame changes");
    Picture cap;
    Check(v.FillCaptureHdrMetadata(cap) && cap.hasDisplayMetadata && cap.displayMetadata.has_primaries &&
              cap.displayMetadata.max_luminance.num == 4000 && cap.displayMetadata.max_luminance.den == 1 &&
              cap.displayMetadata.white_point[1].num == 16450, "the capture has the new one");
    Check(v.m_sourceColour.mastering == "0.0001 / 4000", "the player information too");
    VideoPicture none = a;
    none.hasDisplayMetadata = false;
    v.Show(none);
    Check(!v.made && !v.Told().max_display_mastering_luminance && !v.Told().display_primaries[0].x &&
              v.Told().max_cll == 1000 && v.FillCaptureHdrMetadata(cap) && !cap.hasDisplayMetadata &&
              v.m_sourceColour.mastering.empty(), "a part of it that gives none");
    v.Show(a);
    Check(!v.made && !v.m_DRM->asked && !std::memcmp(&v.Told(), &first, sizeof(first)),
          "back to the first, byte for byte, with no modeset");
    VideoPicture other = a;
    other.color_transfer = 18;
    v.Show(other);
    Check(v.made == 1, "another transfer function makes the renderer again");
  }
  {
    Player v(a, 600);
    const int was = blobs;
    v.Show(Mastered(4000, 50));
    Check(v.Told().max_display_mastering_luminance == 600 && blobs == was + 1, "the limit of a projector holds");
  }
  {
    Player v(a);
    const auto old = *v.m_DRM->display.id;
    v.Show(Mastered(1000, 50, 1, 3000), false);
    Check(v.m_liveHdrMetadata && v.m_DRM->display.id == old, "refused light levels change nothing else");
    v.Show(b, false);
    Check(!v.made && v.m_DRM->display.id == old && !v.m_liveHdrMetadata,
          "a refused mastering display does not hold its picture");
    v.Show(b);
    Check(v.made == 1 && v.Told().max_display_mastering_luminance == 4000,
          "the next picture sets the output up for it, as before");
    v.Show(b);
    v.Show(a);
    Check(v.made == 2 && v.Told().max_display_mastering_luminance == 1000, "and so does another change");
  }
  {
    Player v(a);
    canMake = false;
    v.Show(b);
    canMake = true;
    v.Show(b);
    Check(v.made == 1, "no blob for it: the output is set up for it");
  }
  const std::pair<bool CLinuxRendererGLES::*, const char*> own[] = {
      {&CLinuxRendererGLES::m_dvRequested, "native Dolby Vision is set up again for another mastering display"},
      {&CLinuxRendererGLES::m_dvConvert, "so is Dolby Vision rebuilt as HDR10"},
      {&CLinuxRendererGLES::m_plainMap, "so is a picture mapped to the display"}};
  for (const auto& [way, what] : own)
  {
    Player v(a);
    v.renderer.*way = true;
    v.Configure(b);
    Check(v.made == 1, what);
  }
  output.live = true;
  output.window = nullptr;
  CLinuxRendererGLES sdr;
  sdr.m_passthroughHDR = false;
  CRendererDRMPRIMEGLES prime;
  CRendererDRMPRIME plane;
  Check(!sdr.SupportsLiveHDRMetadata() && prime.SupportsLiveHDRMetadata() && plane.SupportsLiveHDRMetadata(),
        "only a video whose HDR goes out as it is");
  prime.m_passthroughHDR = plane.m_hdr10PlusPassthrough = false;
  Check(!prime.SupportsLiveHDRMetadata() && !plane.SupportsLiveHDRMetadata(), "nor the PRIME renderers");
  auto odd = Mastered(70000, 50);
  odd.displayMetadata.min_luminance.den = 0;
  const auto m = HDRMastering::Of(odd);
  Check(!m.max && !m.min && !m.xy[0] && m.xy[6] == 15635, "values out of range are not given");
  // Taken by the output while the video plays, and that of before refused then: the renderer was made for it
  {
    Player v(a);
    v.Show(b);
    Check(!v.made && v.Told().max_display_mastering_luminance == 4000, "one that was taken");
    v.Show(a, false);
    Check(!v.made && v.Told().max_display_mastering_luminance == 4000, "and that of before refused");
    v.Show(a);
    Check(v.made == 1 && v.Told().max_display_mastering_luminance == 1000,
          "the output is set up for it, though the renderer was made for the same");
    for (int i = 0; i < 48; ++i)
      v.Show(a);
    Check(v.made == 1, "and only once");
  }
  {
    Player v(a);
    v.Show(b);
    canMake = false;
    v.Show(a);
    canMake = true;
    Check(v.Told().max_display_mastering_luminance == 4000, "no blob for that of before");
    v.Show(a);
    v.Show(a);
    Check(v.made == 1 && v.Told().max_display_mastering_luminance == 1000, "the same then");
  }
  {
    Player v(a);
    v.Show(b, false);
    v.Show(a);
    Check(!v.made && v.Told().max_display_mastering_luminance == 1000, "nothing for one that the output never left");
  }
  {
    Player v(a);
    v.Show(b);
    v.Show(a, false);
    v.Show(b);
    v.Show(b);
    Check(v.made == 1 && v.Told().max_display_mastering_luminance == 4000, "and the other one again, once too");
  }
  output.window = nullptr;
}

int main()
{
  Levels();
  Refusal();
  Check(live.empty(), "all blobs released on stop");
  Check(HDRLight::Of(Picture{false, {1000, 400}}) == HDRLight{}, "missing light data resets a reused slot");
  Check(HDRLight::Of(Picture{true, {70000, 280}}) == HDRLight{0, 280, true}, "invalid CLL does not wrap");
  Packets();
  end_of_video::Stop();
  Rendering();
  Planes();
  Conversion();
''')
for src, route in [(gles, 'GLES'), (prime, 'PRIME GLES'), (plane, 'PRIME plane')]:
    copied = 'buf.hdrFrame = {KODI::WINDOWING::HDRLight::Of(picture), picture.hdr10PlusVsif};' in src
    print(f'  Check({str(copied).lower()}, "{route} stores both metadata with the picture");')
render = method(gles, 'bool CLinuxRendererGLES::Render(')
for code, reason in [
        ('m_scaledFrame = m_buffers[index].hdrFrame;', 'last upscaled picture'),
        ('if (drawn == 0)\n        m_hdrDraw = HDRDraw::SCALE_REPEAT;', 'repeated scale'),
        ('m_hdrDraw = HDRDraw::REBUILT;', 'rebuilt picture')]:
    print(f'  Check({str(code in render).lower()}, "renderer tracks {reason}");')
for kind in ('measured', 'provisional'):
    code = f'm_dvPlusCopied = {kind};\n      SetHDR10Plus({kind});'
    print(f'  Check({str(code in context).lower()}, "{kind} packet retained for repeated DV");')
for src, route, signature in [
        (gles, 'CPU', 'int CLinuxRendererGLES::RenderCpuConversion('),
        ((hw / 'RendererVAAPIGLES.cpp').read_text(), 'VAAPI', 'int CRendererVAAPIGLES::RenderDVConversion(')]:
    body = ' '.join(method(src, signature).split())
    call = ('window->RenderDVConversion(layer, timed ? buffer.doviEnhancement.get() : nullptr, '
            'buffer.doviMetadata, m_sourceRect, m_destRect, buffer.doviSerial, '
            'timed && buffer.doviLayerNotDecoded, buffer.doviEpoch, DVConversionShowsBase(idx), timed);')
    body = body.replace('RenderDVConversion( ', 'RenderDVConversion(')
    passed = ('const bool timed = buffer.doviPts != DVD_NOPTS_VALUE;' in body and
              'layer.pts = timed ? buffer.doviPts : 0.0;' in body and body.count(call) == 1)
    print(f'  Check({str(passed).lower()}, "{route} passes timestamp validity");')
for src, code, reason in [
        (win, 'm_frameLight.limit = limit;', 'retain the projector limit'),
        (win, 'm_frameLight = {};\n  NoteOutputHdrMetadata(nullptr, false);', 'reset on stop'),
        (gles, 'm_scaledFrame.reset();', 'clear the upscaled packet on reconfiguration'),
        (context, 'm_dvPlusCopied.reset();\n  if (m_dvPlusGl)', 'clear the measured packet on stop'),
        (prime, 'if (!texture)\n    return false;', 'no packet after failed OES import')]:
    print(f'  Check({str(code in src).lower()}, "{reason}");')
print(r'''
  TunnelLevels();
  Check(live.empty(), "all tunnel blobs released on stop");
  Mastering();
  Check(live.empty(), "all blobs released after the mastering displays");
  std::printf("HDR frame: %d checks, %d failed\n", checks, failures);
  return failures ? 1 : 0;
}
''')
