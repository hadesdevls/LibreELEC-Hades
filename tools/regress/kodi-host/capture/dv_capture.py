#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades

"""Exercise the capture metadata tap between composition and the page flip."""
from pathlib import Path
import sys

root = Path(sys.argv[1]) / 'xbmc'
ctx = (root / 'windowing/gbm/WinSystemGbmGLESContext.cpp').read_text()
header = (root / 'cores/VideoPlayer/VideoRenderers/DVBridgeGLES.h').read_text()


def method(prefix):
    assert ctx.count(prefix) == 1
    begin = ctx.index(prefix)
    return ctx[begin:ctx.index('\n}', begin) + 2]


def member(prefix):
    assert header.count(prefix) == 1
    begin = header.index(prefix)
    return header[begin:header.index('}', begin) + 1]


print(r'''
#include <algorithm>
#include <cmath>
#include <cstdio>
#define HAVE_DVBRIDGE 1
struct AVRational { int num, den; };
struct AVMasteringDisplayMetadata
{
  AVRational max_luminance{}, min_luminance{};
  bool has_luminance{};
};
struct AVContentLightMetadata { unsigned MaxCLL{}, MaxFALL{}; };
namespace KODI::RENDERING::CAPTURE
{
struct CaptureResult
{
  bool hasDisplayMetadata{}, hasLightMetadata{};
  AVMasteringDisplayMetadata displayMetadata{};
  AVContentLightMetadata lightMetadata{};
};
}
using KODI::RENDERING::CAPTURE::CaptureResult;
struct Bridge
{
  struct PresentedDetail
  {
    bool valid{};
    int transport{};
    int source[2]{}, l6[2]{};
  } m_pendingDetail, m_presentedDetail;
  bool m_prepared{true}, m_direct{};
''')
print(member('bool Composable() const'))
print(member('const PresentedDetail& GetPresentedDetail() const'))
print(member('const PresentedDetail* CaptureDetail() const'))
print(r'''
};
struct CWinSystemGbm
{
  bool ordinary{};
  bool FillCaptureHdrMetadata(CaptureResult&) { ordinary = true; return false; }
};
struct CWinSystemGbmGLESContext : CWinSystemGbm
{
  bool hold{true}, m_dvFrame{true}, m_dvLowLatencyMappingSet{true};
  bool HasCaptureFramebuffer() const { return hold; }
  struct { bool tunnel{}; bool HeldHdr10Tunnel() const { return tunnel; } } m_outputHandover;
  struct { float peak{700.0f}, black{0.002f}; } m_dvLowLatencyMapping;
  Bridge* m_dvBridge{};
  bool FillCaptureHdrMetadata(CaptureResult&);
};
''')
print(method('double PQToNits(int code)'))
print(method('bool CWinSystemGbmGLESContext::FillCaptureHdrMetadata('))
print(r'''
int main()
{
  unsigned checks = 0, failed = 0;
  auto check = [&](bool ok, const char* name) {
    ++checks;
    if (!ok)
    {
      ++failed;
      std::printf("FAIL: %s\n", name);
    }
  };
  Bridge b{};
  CWinSystemGbmGLESContext w{};
  CaptureResult r{};
  auto tap = [&] {
    r = {};
    w.ordinary = false;
    return w.FillCaptureHdrMetadata(r);
  };
  auto empty = [&] { return !tap() && !r.hasDisplayMetadata && !r.hasLightMetadata && !w.ordinary; };
  check(empty(), "no bridge");
  w.m_dvBridge = &b;
  b.m_pendingDetail = {true, 0, {0, 3079}, {906, 233}};
  check(tap() && r.hasDisplayMetadata && r.displayMetadata.has_luminance && r.hasLightMetadata &&
        r.lightMetadata.MaxCLL == 906 && r.lightMetadata.MaxFALL == 233, "first picture before the first flip");
  b.m_presentedDetail = b.m_pendingDetail;
  b.m_pendingDetail = {true, 1, {0, 4095}, {3680, 457}};
  check(tap() && r.hasDisplayMetadata && r.displayMetadata.max_luminance.num == 100000000 &&
        r.displayMetadata.max_luminance.den == 10000 && r.hasLightMetadata &&
        r.lightMetadata.MaxCLL == 3680 && r.lightMetadata.MaxFALL == 457, "new mastering peak and L6");
  check(b.GetPresentedDetail().l6[0] == 906 && b.m_pendingDetail.l6[0] == 3680,
        "capture never advances player information");
  b.m_pendingDetail.l6[0] = 0;
  check(tap() && !r.hasLightMetadata && !r.lightMetadata.MaxCLL, "no inherited light levels");
  b.m_pendingDetail.source[1] = 0;
  check(empty(), "missing mastering peak");
  b.m_pendingDetail.transport = 3;
  check(tap() && r.displayMetadata.max_luminance.num == 7000000 &&
        r.displayMetadata.min_luminance.num == 20 && r.lightMetadata.MaxCLL == 700,
        "low latency uses the mapping of the captured picture");
  w.m_dvLowLatencyMappingSet = false;
  check(empty(), "no display mapping");
  w.m_dvLowLatencyMappingSet = true;
  b.m_pendingDetail = b.m_presentedDetail;
  b.m_pendingDetail.valid = false;
  check(empty(), "discarded picture");
  b.m_pendingDetail.valid = true;
  b.m_prepared = false;
  check(empty(), "no prepared picture");
  b.m_prepared = true;
  b.m_direct = true;
  check(empty(), "direct transport without a composite");
  b.m_direct = false;
  w.m_dvFrame = false;
  check(empty(), "no frame in this pass");
  w.m_dvFrame = true;
  w.m_outputHandover.tunnel = true;
  check(!tap() && w.ordinary, "HDR10 tunnel uses regular HDR metadata");
  w.m_outputHandover.tunnel = false;
  w.hold = false;
  check(!tap() && w.ordinary, "ordinary output");
  std::printf("DV capture: %u checks, %u failed\n", checks, failed);
  return failed || checks != 14 ? 1 : 0;
}
''')
