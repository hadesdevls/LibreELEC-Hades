#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades

"""Exercise HDR10 tunnel retries, picture identity and idle captures on the host."""
from pathlib import Path
import sys
from textwrap import indent

root = Path(sys.argv[1])
gbm = root / 'xbmc/windowing/gbm'
render = root / 'xbmc/cores/VideoPlayer/VideoRenderers'
win = (gbm / 'WinSystemGbm.cpp').read_text()
ctx = (gbm / 'WinSystemGbmGLESContext.cpp').read_text()
atomic = (gbm / 'drm/DRMAtomic.cpp').read_text()
vaapi = (render / 'HwDecRender/RendererVAAPIGLES.cpp').read_text()
gles = (render / 'LinuxRendererGLES.cpp').read_text()
bridge = (render / 'DVBridgeGLES.cpp').read_text()
gl = (root / 'tools/dvbridge/dvbridge_render.c').read_text()
manager = (render / 'RenderManager.cpp').read_text()


def between(src, first, last):
    pos = src.index(first)
    return src[pos:src.index(last, pos + len(first))]


def method(src, sig):
    return between(src, sig, '\n}') + '\n}'


print(r'''
#include "windowing/gbm/DVRefusedRun.h"
#include "windowing/gbm/HDR10PlusOutput.h"
#include "windowing/HDRFrame.h"
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

using KODI::WINDOWING::GBM::CDVRefusedRun;
using KODI::WINDOWING::GBM::CHDR10PlusOutput;
using KODI::WINDOWING::GBM::CHdr10TunnelRetry;
using Packet = CHDR10PlusOutput::Payload;
using Payload = std::optional<Packet>;
using Clock = std::chrono::steady_clock;
static unsigned checks = 0, errors = 0;
static void Check(bool ok, const char* msg)
{
  ++checks;
  errors += !ok;
  std::printf("%s: %u %s\n", ok ? "ok" : "FAIL", checks, msg);
}

static Packet Make(uint8_t scene)
{
  Packet p{};
  p[4] = scene;
  return p;
}

struct CDRMConnector
{
  uint64_t current = 0;
  bool SupportsProperty(std::string_view s) { return s == CHDR10PlusOutput::PROPERTY; }
  std::optional<uint64_t> GetPropertyValue(std::string_view) { return current; }
};

struct CDRMAtomic
{
  CDRMConnector out;
  std::optional<uint64_t> next, hdr;
  uint64_t wanted = 0, shown = 0, generation = 1;
  bool canHDR = true;
  int hdrWrites = 0;
  uint64_t RequestGeneration() const { return generation; }
  std::optional<uint64_t> RequestValue(CDRMConnector*, std::string_view) const { return hdr; }
  int writes = 0, flips = 0, refused = 0, modesets = 0, drops = 0;
  bool canQueue = true, canClear = true;
  CDRMConnector* GetConnector() { return &out; }
  int GetFileDescriptor() { return 1; }
  using CDRMObject = CDRMConnector;
  struct Request
  {
    CDRMAtomic& parent;
    bool AddProperty(CDRMConnector* c, const char* name, uint64_t value)
    {
      return parent.Queue(c, name, value);
    }
  } request{*this};
  Request* m_req = &request;
  CDRMConnector* m_connector = &out;
  bool m_propertyFailure = false;
  bool AddProperty(CDRMObject*, const char*, uint64_t);
  bool TryHDR10Plus(uint64_t);
  bool Queue(CDRMConnector* c, std::string_view s, uint64_t value)
  {
    if (c == &out && s == "HDR_OUTPUT_METADATA" && canHDR)
    {
      hdr = value;
      ++hdrWrites;
      return true;
    }
    if (c != &out || !c->SupportsProperty(s) || !(value ? canQueue : canClear))
      return false;
    ++writes;
    next = value;
    return true;
  }
  bool FlipPageTransactional(void* bo, bool mode, bool* ahead = nullptr)
  {
    const auto pending = std::exchange(next, std::nullopt);
    const auto staticHdr = std::exchange(hdr, std::nullopt);
    ++generation;
    if (std::exchange(m_propertyFailure, false) || !bo)
      return false;
    ++flips;
    modesets += mode;
    if (refused)
    {
      --refused;
      return false;
    }
    if (wanted && staticHdr.value_or(shown) != wanted)
      return false; // the tunnel requires the stream's HDR signaling
    if (staticHdr)
      shown = *staticHdr;
    if (pending && !drops)
      out.current = *pending;
    else if (drops)
      --drops;
    return true;
  }
};

using CDRMObject = CDRMConnector;
''')
print(method(atomic, 'bool CDRMAtomic::TryHDR10Plus('))
print(method(atomic, 'bool CDRMAtomic::AddProperty('))
print(r'''
enum { LOGINFO, LOGWARNING, TOLD_SENDING = 1, TOLD_MISSING = 2 };
struct CLog { static void Log(auto...) {} };
struct CDRMPropertyBlob
{
  uint64_t n = 0;
  CDRMPropertyBlob() = default;
  CDRMPropertyBlob(int, const uint8_t* data, size_t bytes) : n(bytes == 27 ? data[4] : 0) {}
  bool IsValid() const { return n != 0; }
  uint64_t Get() const { return n; }
};
struct Receiver { int HDR10PlusVersion() const { return 1; } };
struct State
{
  bool tunnel = true, live = true;
  bool HeldHdr10Tunnel() const { return tunnel; }
  bool TransportOn() const { return live; }
  bool HoldsOutput() const { return true; }
};
struct DVFlip
{
  bool fenced = false, ahead = false, refused = false, rejected = false, entryReady = true;
};
struct CHDRSignal
{
  struct Before { uint64_t request; };
  static void Requeued(std::optional<Before>& b, uint64_t request)
  {
    if (b)
      b->request = request;
  }
};
struct CWinSystemGbm
{
  CHDR10PlusOutput m_hdr10Plus;
  CDRMPropertyBlob m_hdrBlob;
  std::optional<uint64_t> m_queuedHdrMetadata;
  std::optional<CHDRSignal::Before> m_hdrBefore;
  void Entry(uint64_t value)
  {
    m_DRM->wanted = value;
    m_DRM->hdr = value;
    m_hdrBlob.n = value;
    m_queuedHdrMetadata = value;
    m_hdrBefore.emplace(m_DRM->generation);
    m_hdr10Plus.HeldModeReleased(true);
  }
  bool m_hdr10PlusInVideo = false;
  std::array<CDRMPropertyBlob,4> m_hdr10PlusBlobs{};
  unsigned m_hdr10PlusNextBlob = 0, m_hdr10PlusTold = 0, waited = 0, settled = 0, staged = 0;
  std::shared_ptr<CDRMAtomic> m_DRM = std::make_shared<CDRMAtomic>();
  void ResetHDR10Plus();
  bool RequeueHdr10TunnelEntry();
  struct { uint64_t next = 0; bool deferred = false; } m_frameLight;
  void RetryHdr10TunnelLight()
  {
    m_DRM->AddProperty(m_DRM->GetConnector(), "HDR_OUTPUT_METADATA", m_frameLight.next);
    CHDRSignal::Requeued(m_hdrBefore, m_DRM->RequestGeneration());
  }
  void SetHDRLight(const KODI::WINDOWING::HDRLight& light, bool tunnel)
  {
    if (!tunnel || !light.given)
      return;
    m_frameLight.next = light.cll;
    m_DRM->AddProperty(m_DRM->GetConnector(), "HDR_OUTPUT_METADATA", m_frameLight.next);
    m_hdrBefore.emplace(m_DRM->generation);
  }
  void FinishDVBridgeRendering() { ++waited; }
  void HDR10PlusCommitted()
  {
    ++settled;
    m_hdr10Plus.Committed(m_DRM->out.current);
  }
  virtual void SetHDR10Plus(const Payload& payload)
  {
    m_hdr10PlusInVideo = payload.has_value();
    const auto& drm = m_DRM;
    auto* connector = drm->GetConnector();
    Receiver receiver;
    auto* info = &receiver;
    CHDR10PlusOutput::Output output;
    output.pq = output.display = output.driver = true;
    output.receiverVersion = 1;
    output.alone = !drm->wanted;
    output.withMode = m_hdr10Plus.WithMode(drm->wanted != 0, drm->hdr);
''')
print(indent(between(method(win, 'void CWinSystemGbm::SetHDR10Plus('),
                     '  switch (m_hdr10Plus.Next(output, payload))', '\n}'), '  '))
print(r'''
  }
  bool FlipDVBridgePage(State& state, bool restore, DVFlip* flip)
  {
    auto drm = m_DRM;
    auto* bo = this;
    bool valid = true, accepted = false, inPlace = true, ahead = false, waits = false;
    const auto stage = [this](bool) { return ++staged > 0; };
''')
flip = method(win, 'bool CWinSystemGbm::FlipDVBridgePage(')
print(indent(between(flip, '  if (!accepted && inPlace)', '  surface.CompleteTransactionalBuffer'), '  '))
print(r'''
    return accepted;
  }
};
''')
print(method(win, 'void CWinSystemGbm::ResetHDR10Plus('))
print(method(win, 'bool CWinSystemGbm::RequeueHdr10TunnelEntry('))
print(r'''
struct CDVBridgeGLES
{
  struct Layer { double pts; };
  const char* RefusalCode() { return nullptr; }
  // (the light of a Dolby Vision picture, for the graph of the player information: a tunnel has none)
  struct Detail { bool valid = false; std::array<float, 3> l1{}; };
  Detail GetPresentedDetail() const { return {}; }
};
constexpr double DVD_NOPTS_VALUE = -4.5e15;
struct CWinSystemGbmGLESContext : CWinSystemGbm
{
  State m_outputHandover;
  CDVBridgeGLES* m_dvBridge = nullptr;
  Clock::time_point now{}, m_dvLastShownAt{}, m_dvFirstFailedFrame{};
  Clock::duration m_dvShownTime{};
  double m_dvFramePts = DVD_NOPTS_VALUE, m_dvLastShownPts = DVD_NOPTS_VALUE;
  double m_dvLastFailedPts = DVD_NOPTS_VALUE;
  CDVRefusedRun m_dvRefusedRun;
  CHdr10TunnelRetry retry; // (as CWinSystemGbm has it)
  bool m_dvFrame = false, m_dvWorked = false, disabled = false, dvOff = false;
  // (native output is never left for the link here: relink_test.cpp)
  struct { bool Holds(int64_t, bool) const { return false; } } m_dvNativeRelink;
  bool m_dispReset = false;
  struct { void Picture(float, float) {} } m_lightSeen;
  static int64_t SteadyNowNs() { return 0; }
  unsigned m_dvFailedFrames = 0, misses = 0, endings = 0, dvSuccesses = 0;
  unsigned m_tunnelSerial = 0, m_tunnelLastFailed = 0;
  Payload m_tunnelPacket;
  std::optional<KODI::WINDOWING::HDRLight> m_tunnelLight;
  int m_dvRepeat = 0, m_dvPrepared = 0;
  bool Hdr10TunnelDisabled() { return disabled; }
  bool NativeDVOutputDisabled() { return dvOff; }
  void Hdr10TunnelGuardFrame(double, bool) { ++misses; }
  void DisableHdr10Tunnel(const char*, const char* = nullptr, bool byDriver = false)
  {
    disabled = true;
    retry.Failed(byDriver);
  }
  void DisableNativeDVOutput(const char*, const char*)
  {
    if (m_outputHandover.tunnel)
      disabled = true;
    else
      dvOff = true;
  }
  void EndDVBridge() { ++endings; }
  void DVOutputWorked() { ++dvSuccesses; }
  Clock::time_point Now() const { return now; }
''')
override = 'void CWinSystemGbmGLESContext::SetHDR10Plus('
print(indent(method(ctx, override).replace('CWinSystemGbmGLESContext::', ''), '  '))
timer = method(ctx, 'void CWinSystemGbmGLESContext::DVBridgeFrameShown(')
print(indent(timer.replace('CWinSystemGbmGLESContext::', '').replace('std::chrono::steady_clock::now()', 'Now()'), '  '))
start = method(ctx, 'int CWinSystemGbmGLESContext::RenderHdr10Tunnel(')
print(r'''
  int RenderHdr10Tunnel(CDVBridgeGLES::Layer layer, int, int, int, unsigned serial = 0)
  {
''')
print(indent(between(start, '  m_dvFrame = false;', '  m_dvStepFrame ='), '  '))
print(r'''
    m_dvFrame = true;
    return 1;
  }
  void Prepare(double pts, unsigned id)
  {
    auto* window = this;
    struct { double doviPts; unsigned doviSerial; } buffer{pts, id};
    int m_sourceRect = 0, m_destRect = 0;
    auto PlainColourOf = [](auto) { return 0; };
    CDVBridgeGLES::Layer layer{};
    auto load = [&]() {
''')
prep = method(vaapi, 'int CRendererVAAPIGLES::RenderHdr10Tunnel(')
print(indent(prep[prep.rindex('    return -1;') + len('    return -1;'):].split('\n}')[0], '    '))
print(r'''
    };
    (void)load();
  }
  void Report(bool presented, bool refused = false)
  {
''')
print(indent(between(ctx, '      DVBridgeFrameShown(presented, m_dvFramePts', ';\n') + ';', '  '))
print(r'''
  }
  bool Show(const Payload& packet, bool swapped = true, bool fenced = false)
  {
    SetHDR10Plus(packet);
    return Present(swapped, fenced);
  }
  bool Present(bool swapped, bool fenced)
  {
    if (!swapped)
      return false;
    DVFlip flip;
    flip.fenced = flip.ahead = fenced;
''')
part = between(ctx, '      if (swapped)\n      {\n        DVFlip flip;', '        const auto atomic =')
print(indent(part[part.index('        flip.ahead = ahead;') + len('        flip.ahead = ahead;'):], '  '))
print(r'''
    return FlipDVBridgePage(m_outputHandover, false, &flip);
  }
};

static void Transactions()
{
  CWinSystemGbmGLESContext w;
  auto& d = *w.m_DRM;
  const auto a = Make(1), b = Make(2), c = Make(3);
  w.Prepare(0, 1);
  Check(w.Show(a) && d.out.current == 1, "first picture carries A");
  Check(w.Show(a) && d.writes == 1, "a repeated picture keeps its packet without a write");
  w.Prepare(1, 2);
  d.refused = 1;
  Check(!w.Show(b) && d.out.current == 1, "rejected B leaves A on screen");
  Check(w.Show(b) && d.out.current == 2, "same B retried with the next picture");
  d.refused = 1;
  Check(w.Show(c, true, true) && d.out.current == 3, "fence retry keeps C");
  Check(w.waited == 1 && d.flips == 6 && !d.modesets, "no added wait, flip or mode");
  d.refused = 1;
  Check(w.Show(std::nullopt, true, true) && d.out.current == 0, "fence retry keeps a clear");
  w.Show(a);
  d.refused = 1;
  Check(!w.Show(std::nullopt) && w.Show(std::nullopt) && d.out.current == 0,
        "retry clearing a refused picture");
  w.Show(a);
  d.drops = 1;
  Check(w.Show(b) && w.Show(b) && d.out.current == 2, "readback retains A so B must be retried");
  w.Show(c);
  const auto writes = d.writes;
  Check(!w.Show(a, false) && !d.next && d.writes == writes && d.out.current == 3,
        "unfinished frame leaves no pending packet");
  Check(w.FlipDVBridgePage(w.m_outputHandover, true, nullptr) && !d.out.current,
        "restore cannot carry an unfinished picture into the next title");
  CWinSystemGbmGLESContext f;
  auto& fd = *f.m_DRM;
  f.Show(a);
  fd.refused = 2;
  Check(!f.Show(b, true, true) && fd.out.current == 1 && !fd.next && f.waited == 1,
        "both refusals keep the displayed packet");
  Check(f.Show(c) && fd.out.current == 3 && fd.flips == 4, "a new picture supersedes a refused one");
  for (unsigned i = 0; i <= CHDR10PlusOutput::REFUSED_AFTER; ++i)
  {
    fd.refused = 1;
    f.Show(b);
  }
  Check(!f.m_hdr10Plus.Refused() && f.Show(b) && fd.out.current == 2,
        "frame refusals do not disable HDR10+");
  fd.canQueue = false;
  Check(f.Show(c) && fd.out.current == 0, "unavailable payload falls back to plain HDR10");
  fd.canQueue = true;
  f.Show(a);
  fd.canClear = false;
  Check(!f.Show(std::nullopt) && fd.out.current == 1 && f.m_hdr10Plus.RetryNeeded(),
        "do not put another frame under stale A");
  fd.canClear = true;
  f.Show(a);
  fd.canClear = false;
  fd.canQueue = false;
  Check(!f.Show(c) && fd.out.current == 1 && f.m_hdr10Plus.RetryNeeded(),
        "refused send and clear cannot expose A over C");
  fd.canQueue = true;
  f.Show(a);
  Check(!f.FlipDVBridgePage(f.m_outputHandover, true, nullptr),
        "restore cannot retain the old packet");
  fd.canClear = true;
  Check(f.FlipDVBridgePage(f.m_outputHandover, true, nullptr) && !fd.out.current,
        "restore retries a missing clear");
  Check(f.Show(std::nullopt) && !fd.out.current, "the next plain title carries no old packet");
  fd.canQueue = true;
  f.Show(a);
  fd.refused = 1;
  Check(!f.FlipDVBridgePage(f.m_outputHandover, true, nullptr) &&
            f.FlipDVBridgePage(f.m_outputHandover, true, nullptr) && fd.out.current == 0,
        "refused restoration clears before the next title");
  CWinSystemGbmGLESContext normal;
  normal.m_outputHandover.tunnel = false;
  normal.SetHDR10Plus(b);
  Check(normal.m_DRM->next == 2 && !normal.m_DRM->out.current, "ordinary HDR still queues before its flip");
}

static void Staging()
{
  CWinSystemGbmGLESContext w;
  w.Show(Make(1));
  w.staged = 0;
  w.m_DRM->refused = 1;
  Check(w.Show(Make(2), true, true) && w.staged == 2,
        "a refused request is staged again before the retry without a fence");
}

static void Entry()
{
  CWinSystemGbmGLESContext w;
  auto& d = *w.m_DRM;
  const auto a = Make(1), b = Make(2);
  w.m_outputHandover.live = false;
  w.Entry(44);
  d.refused = 1;
  Check(!w.Show(a) && !d.out.current && !d.shown && !d.hdr && !d.next,
        "refused entry sent nothing");
  Check(w.Show(b) && d.shown == 44 && d.out.current == 2,
        "entry retries the same HDR signal with the new picture's packet");
  Check(w.m_hdrBefore->request + 1 == d.generation && d.hdrWrites == 1 &&
            d.flips == 2 && d.modesets == 2 && !w.waited,
        "the request follows the retry with no extra commit or wait");
  Check(w.m_hdr10Plus.ModeCommitSeen() && !w.m_hdr10Plus.ModeCommitWithout(),
        "the mode hold ends only with the accepted picture");
  CWinSystemGbmGLESContext h;
  auto& hd = *h.m_DRM;
  h.m_outputHandover.live = false;
  h.Entry(41);
  hd.refused = 1;
  h.Show(a);
  hd.canHDR = false;
  Check(!h.Show(b) && !hd.next && hd.flips == 1, "no substitute for unavailable entry metadata");
  hd.canHDR = true;
  hd.hdr = 0;
  Check(!h.Show(b) && !hd.shown && !hd.hdrWrites && hd.flips == 1, "never override a pending clear");
  hd.hdr = hd.wanted = 42;
  Check(!h.Show(b) && !hd.shown && !hd.hdrWrites && hd.flips == 1, "never replace another request");
  h.Entry(42);
  Check(h.Show(b) && hd.shown == 42 && hd.out.current == 2 && !hd.hdrWrites,
        "replacement title carries its own metadata");

  CWinSystemGbmGLESContext plain;
  plain.m_outputHandover.live = false;
  plain.Entry(91);
  auto& pd = *plain.m_DRM;
  pd.refused = 1;
  plain.Show(a);
  Check(plain.Show(std::nullopt) && pd.shown == 91 && !pd.out.current,
        "HDR10 entry also recovers without a dynamic payload");
  plain.m_outputHandover.live = true;
  const auto n = pd.hdrWrites;
  pd.wanted = 0;
  Check(plain.Show(b) && pd.out.current == 2 && pd.hdrWrites == n && pd.modesets == 2,
        "a live tunnel never restages the signal of its entry");
}

static void Timing()
{
  CWinSystemGbmGLESContext w;
  w.Prepare(231, 4);
  Check(w.m_dvFramePts == 231, "late failure sees the source time");
  for (unsigned i = 0; i < 40; ++i)
  {
    w.Prepare(i * 100000.0, i + 1);
    w.now += std::chrono::milliseconds(100);
    w.Report(false);
  }
  Check(w.disabled && !w.dvOff && w.endings == 1, "persistent tunnel failure leaves native DV available");
  CWinSystemGbmGLESContext t;
  auto miss = [&](double pts, unsigned id) {
    t.Prepare(pts, id);
    t.now += std::chrono::milliseconds(100);
    t.Report(false);
  };
  for (int i = 0; i < 50; ++i)
    miss(DVD_NOPTS_VALUE, 11);
  Check(t.m_dvFailedFrames == 1 && !t.disabled && t.misses == 1,
        "a paused picture without a timestamp counts once");
  t = CWinSystemGbmGLESContext{};
  for (int i = 0; i < 50; ++i)
    miss(0, 0);
  Check(t.m_dvFailedFrames == 1 && !t.disabled, "an unnamed picture falls back to its time");
  t.Report(true);
  Check(!t.m_dvFailedFrames && !t.m_tunnelLastFailed, "a success starts a new sequence");
  t.dvOff = true;
  for (unsigned i = 1; i <= 23; ++i)
    miss(11, i);
  Check(!t.disabled && t.m_dvFailedFrames == 23, "twenty-three different pictures stay below the limit");
  miss(11, 24);
  Check(t.disabled && t.endings == 1, "same time after a seek is distinct even with native DV off");

  CWinSystemGbmGLESContext fast;
  for (unsigned i = 1; i <= 40; ++i)
  {
    fast.Prepare(i, i);
    fast.now += std::chrono::milliseconds(20);
    fast.Report(false);
  }
  Check(!fast.disabled && fast.m_dvFailedFrames == 40, "a short burst cannot disable the tunnel");

  CWinSystemGbmGLESContext other;
  auto minute = [&](bool tunnel) {
    other.m_outputHandover.tunnel = tunnel;
    for (unsigned i = 1; i <= 605; ++i)
    {
      if (tunnel)
        other.Prepare(i, i);
      else
      {
        other.m_dvFramePts = i;
        other.m_tunnelSerial = 0;
      }
      other.now += std::chrono::milliseconds(100);
      other.Report(true);
    }
  };
  minute(true);
  Check(!other.dvSuccesses, "working HDR is no evidence of working Dolby Vision");
  minute(false);
  Check(other.dvSuccesses == 1, "working native Dolby Vision still ends its backoff");
  for (unsigned i = 1; i <= 24; ++i)
  {
    other.m_dvFramePts = i;
    other.now += std::chrono::milliseconds(100);
    other.Report(false);
  }
  Check(other.dvOff && !other.disabled, "a failing native output leaves the HDR tunnel available");
}

// Issue #79: the driver refuses the frames, and the player does not get past the first of them
static void Refusals()
{
  CWinSystemGbmGLESContext w;
  auto pass = [](CWinSystemGbmGLESContext& c, unsigned id, int ms, bool shown, bool refused) {
    c.Prepare(id, id);
    c.now += std::chrono::milliseconds(ms);
    c.Report(shown, refused);
  };
  for (int i = 0; i < 48; ++i)
    pass(w, 7, 41, false, true);
  Check(!w.disabled && w.m_dvFailedFrames == 1, "less than two seconds of refusals end nothing");
  for (int i = 0; i < 2; ++i)
    pass(w, 7, 41, false, true);
  Check(w.disabled && w.endings == 1, "one picture refused for two seconds ends the tunnel");
  Check(!w.m_dvRefusedRun.Any() && w.retry.VideoOpened() && !w.retry.VideoOpened(),
        "the next video tries the tunnel once more");
  w.disabled = false;
  for (int i = 0; i < 50; ++i)
    pass(w, 9, 41, false, true);
  Check(w.disabled && !w.retry.VideoOpened(), "a second refusal is the last word");
  w.retry.Forget();
  Check(!w.retry.Failed(false) && !w.retry.VideoOpened() && w.retry.Failed(true),
        "another display starts again, and only the driver's refusals are tried again");

  CWinSystemGbmGLESContext p;
  for (int i = 0; i < 500; ++i)
    pass(p, 7, 41, false, false);
  Check(!p.disabled, "a paused picture that is not drawn is no refusal");
  for (int i = 0; i < 18; ++i)
    pass(p, 7, 60000, false, true);
  Check(!p.disabled, "refusals a minute apart are not two seconds in a row");
  p = CWinSystemGbmGLESContext{};
  for (int i = 0; i < 200; ++i)
  {
    pass(p, 7, 41, false, true);
    if (i % 40 == 39)
      pass(p, 7, 41, true, false);
  }
  Check(!p.disabled, "a frame that is shown starts the count again");

  CWinSystemGbmGLESContext n;
  n.m_outputHandover.tunnel = false;
  for (int i = 0; i < 50; ++i)
  {
    n.m_dvFramePts = 5;
    n.now += std::chrono::milliseconds(41);
    n.Report(false, true);
  }
  Check(n.dvOff && !n.disabled && n.endings == 1, "the same rule ends native Dolby Vision");

  CWinSystemGbmGLESContext d;
  DVFlip flip;
  d.m_DRM->refused = 1;
  Check(!d.FlipDVBridgePage(d.m_outputHandover, false, &flip) && flip.rejected,
        "a refused commit is told as one");
  flip = {};
  flip.entryReady = false;
  Check(!d.FlipDVBridgePage(d.m_outputHandover, false, &flip) && !flip.rejected,
        "a frame that was not committed is no refusal");
  flip = {};
  Check(d.FlipDVBridgePage(d.m_outputHandover, false, &flip) && !flip.rejected,
        "nor is one that was taken");
}
''')

# Check the tunnel's actual re-use predicate. Keep all GL inputs identical
# to emulate a surface name that is recycled between different pictures.
print(r'''
enum { REUSE_NONE, REUSE_TUNNEL };
struct reuse_key { unsigned texture = 1; };
struct dvbridge_renderer
{
  uint64_t picture = 0, tunnel_picture = 0;
  int reuse_kind = REUSE_NONE;
  struct reuse_key reuse_key;
  bool reuse_ccm = false;
  unsigned metadata = 0;
  unsigned* reuse_meta = &metadata;
  size_t reuse_meta_size = sizeof(metadata);
};
''')
print(method(gl, 'static bool reuse_same('))
print(r'''
static void reuse_leave(dvbridge_renderer* r, int kind, const reuse_key* key,
                        const void* blob, size_t blob_bytes)
{
  r->reuse_kind = key ? kind : REUSE_NONE;
  if (key)
  {
    r->reuse_key = *key;
    std::memcpy(&r->metadata, blob, blob_bytes);
  }
}
static bool Reuse(dvbridge_renderer* r, uint64_t picture, unsigned texture = 1,
                  unsigned color = 3, bool allow = true)
{
  r->picture = picture;
  const auto left = std::exchange(r->reuse_kind, static_cast<int>(REUSE_NONE));
  const unsigned* blob = &color;
  constexpr auto blob_bytes = sizeof(color);
  const bool ccm_composed = true;
  const reuse_key inputs{texture};
  const auto* key = allow ? &inputs : nullptr;
  const bool reused = false;
''')
tunnel = between(gl, '    const void *blob = plain ? (const void *)plain : metadata;', '\nvoid dvbridge_render_set_picture(')
draw = between(tunnel, '    const bool repeat =', '    /* (Hades: or the picture')
print(draw)
print(between(tunnel, '            r->reused = reused;\n', '            reuse_leave(r, REUSE_TUNNEL,').split('\n', 1)[1])
print(r'''
  (void)reused;
  reuse_leave(r, REUSE_TUNNEL, key, blob, blob_bytes);
  return repeat;
}
static void Pictures()
{
  dvbridge_renderer r;
  Check(!Reuse(&r, 5) && Reuse(&r, 5), "same paused picture can be reused");
  Check(!Reuse(&r, 6), "recycled GL names do not stand for the previous picture");
  Check(!Reuse(&r, 0) && !Reuse(&r, 0), "zero is not a picture identity");
  dvbridge_renderer fresh;
  Check(!Reuse(&fresh, 7) && Reuse(&fresh, 7) && !Reuse(&fresh, 7, 2), "a different texture redraws");
  Check(!Reuse(&fresh, 7, 2, 4) && Reuse(&fresh, 7, 2, 4), "different color metadata redraws");
  Check(!Reuse(&fresh, 7, 2, 4, false) && !Reuse(&fresh, 7, 2, 4), "reuse stays optional");
}
''')


def truth(v):
    return 'true' if v else 'false'


def safe(src):
    return not any(w in src for w in ('m_scaledFrame', 'm_dvPlusCopied', 'm_tunnelPacket', 'm_tunnelLight',
                                       'SetHDR10Plus(', 'SetHDRFrame(', 'DrawFrame(', 'RenderUpdate('))


print('static void CaptureAndCallers()\n{')
for code, signature in (
        (gles, 'bool CLinuxRendererGLES::CaptureVideoOwnSize('),
        (gles, 'void CLinuxRendererGLES::RenderSinglePass('),
        (ctx, 'unsigned int CWinSystemGbmGLESContext::GetCaptureFramebuffer('),
        (ctx, 'bool CWinSystemGbmGLESContext::FillCaptureHdrMetadata('),
        (manager, 'void CRenderManager::ServiceVideoFrame('),
        (manager, 'void CRenderManager::ServiceVideoCaptures(')):
    name = signature.split('::')[-1][:-1]
    print(f'  Check({truth(safe(method(code, signature)))}, "{name} leaves output packets alone");')
prepare = method(bridge, 'bool CDVBridgeGLES::PrepareTunnel(')
bound = prepare.find('dvbridge_render_set_picture(m_renderer, tunnelSerial);')
drawn = prepare.find('m_direct || dvbridge_render_plain(')
named = ('PrepareTunnel(layer, plain, view, serial, atOnce)' in start and 0 <= bound < drawn)
print(f'  Check({truth(named)}, "the identity reaches the renderer before drawing");')
early = 'm_hdr10Tunnel ? m_buffers[index].doviSerial : 0' in gles
late = 'DVBridgeFrameShown(false, m_dvFramePts, m_tunnelSerial)' in ctx
print(f'  Check({truth(early and late)}, "early and late failures use the same identity");')
print('}')

print(r'''
static void LightRetry()
{
  CWinSystemGbmGLESContext w;
  auto& d = *w.m_DRM;
  w.m_tunnelPacket = Make(4);
  w.m_tunnelLight = KODI::WINDOWING::HDRLight{1500, 400, true};
  d.refused = 1;
  Check(w.Present(true, true) && d.hdrWrites == 2 && d.shown == 1500 && d.out.current == 4 &&
            d.flips == 2 && !d.modesets && w.waited == 1, "fenced retry carries levels and packet");
  d.refused = 2;
  w.m_tunnelLight->cll = 1700;
  w.m_tunnelPacket = Make(5);
  Check(!w.Present(true, true) && d.shown == 1500 && d.out.current == 4 && w.m_frameLight.deferred,
        "discarded picture does not suppress the new levels");
  d.refused = 1;
  const auto writes = d.hdrWrites;
  Check(w.Show(Make(7), true, true) && d.out.current == 7 && d.hdrWrites == writes &&
            d.shown == 1500, "never retry levels belonging to a previous request");
  CWinSystemGbmGLESContext p;
  auto& pd = *p.m_DRM;
  pd.canQueue = false;
  Check(p.Show(Make(2)) && !pd.out.current && pd.flips == 1,
        "failed optional packet assembly does not reject plain HDR");
  pd.m_propertyFailure = true;
  Check(!p.Show(Make(3)) && pd.flips == 1, "unrelated assembly failure still rejects the frame");
}

int main()
{
  Transactions();
  Entry();
  Timing();
  Pictures();
  CaptureAndCallers();
  LightRetry();
  Staging();
  Refusals();
  std::printf("HDR tunnel: %u checks, %u failed\n", checks, errors);
  return errors ? 1 : 0;
}
''')
