// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Hades
// Real panel methods, picture metadata, geometry thresholds, curve IDs and shader names.
#include "cores/VideoPlayer/VideoRenderers/UpscalerChoice.h"
#include <cassert>
#include <cstdio>
#include <string>
#include <utility>
#include "processing_types.inc"
struct Mapping { bool enabled{}; int curve{}; };
struct Saved { bool profiled{}; Mapping mapping; };
struct Bridge {
  struct Detail { bool valid{},hdr10PlusCurve{},hdr10PlusFits{}; int transport{}; } data;
  const Detail& GetPresentedDetail() const { return data; }
  dvbridge_picture_info picture{};
  bool whole{true};
  const dvbridge_picture_info* DrawnPictureInfo() const { return whole ? &picture : nullptr; }
};
struct CWinSystemGbmGLESContext {
  struct Output { bool tunnel{}; bool HeldHdr10Tunnel() const { return tunnel; } } m_outputHandover;
  bool m_dvSignalling{},m_dvMenus{},m_conversionCopied{},m_upscaleRequested{},m_upscaleSmall{},failed{};
  bool m_dvLowLatencyMappingSet{},m_curveFromPlayer{};
  Bridge* m_dvConvertBridge{};
  Bridge* m_dvBridge{};
  struct Shown { bool valid{}; int upscaler{}; bool tooSmall{}; } m_dvShown;
  Mapping m_dvLowLatencyMapping;
  Saved m_dvLowLatencyWithout,m_dvConvertWithout;
  bool UpscalerUsable() const { return !failed; }
  std::pair<std::string,std::string> VideoProcessing() const;
  // Test the translated string IDs. Width and coverage are checked by skin_check.py.
  static std::string EstuaryWord(int id,const char*) { return std::to_string(id); }
};
#include "processing_method.inc"
int main() {
  CWinSystemGbmGLESContext w;
  auto verify = [&](int s,int t,const char* name="") {
    const auto v=w.VideoProcessing();
    if(!v.first.starts_with(std::to_string(s)) || !v.second.starts_with(std::to_string(t)) ||
       !v.second.ends_with(name)) {
      std::fprintf(stderr, "expected %d / %d %s, got %s / %s\n",s,t,name,v.first.c_str(),v.second.c_str());
      std::abort();
    }
  };
  verify(64566,64574);
  Bridge b;
  auto& p=b.picture;
  w.m_dvConvertBridge=&b;
  w.m_upscaleRequested=true;
  w.m_upscaleSmall=true;
  verify(64569,64574);
  w.m_upscaleSmall=false;
  w.m_conversionCopied=true;
  p.upscaler=DVBRIDGE_UPSCALE_FSRCNNX16;
  p.view={0,0,1920,1080,0,0,1920,1080};
  verify(64569,64574);
  p.view.dst_width=2496; p.view.dst_height=1404;
  verify(64569,64574);
  p.view.dst_width=3840;
  verify(64569,64574);
  p.view.dst_height=2160;
  verify(64568,64574);
  assert(w.VideoProcessing().first.ends_with("FSRCNNX x2 (16-0-4-1)"));
  for(int i=1;i<=7;++i) {
    p.upscaler=i;
    assert(w.VideoProcessing().first.ends_with(dvbridge_upscale_name(i)));
    p.view.dst_height=1080;
    verify(64569,64574);
    p.view.dst_height=2160;
  }
  puts("ok: 1080p to 1080p, 1.30x, one axis only, 2160p, all seven names and geometry checks");
  p.hdr=true; verify(64568,64575);
  p.mapped=true;
  for(const char* name : {"libplacebo spline","BT.2390","BT.2390 (libplacebo)","SMPTE ST 2094-10"}) {
    verify(64568,64580,name);
    ++p.curve;
  }
  verify(64568,64572);
  p.curve=2;
  w.m_dvConvertWithout.profiled=true;
  verify(64568,64579,"BT.2390 (libplacebo)");
  w.m_curveFromPlayer=true;
  verify(64568,64578,"BT.2390 (libplacebo)");
  p.hdr10plus=true; verify(64568,64577);
  p.fits=true; verify(64568,64576);
  puts("ok: HDR passthrough, all four curves, unknown, profile, video override, HDR10+ applied and fitting");
  w.failed=true; verify(64567,64576);
  w.failed=false; b.whole=false; verify(64571,64574);
  b.whole=true; w.m_conversionCopied=false;
  verify(64571,64574);
  w.m_conversionCopied=true;
  w.m_dvSignalling=true; w.m_dvBridge=&b; w.m_dvShown.valid=true;
  verify(64571,64572);
  b.data.valid=true; verify(64571,64573);
  w.m_dvShown.tooSmall=true; verify(64569,64573);
  w.m_dvShown.tooSmall=false; w.m_dvShown.upscaler=3;
  verify(64568,64573);
  b.data.transport=3; verify(64568,64574);
  w.m_dvLowLatencyMappingSet=true; w.m_dvLowLatencyMapping={true,3};
  verify(64568,64580,"SMPTE ST 2094-10");
  w.m_dvLowLatencyWithout.profiled=true; verify(64568,64579,"SMPTE ST 2094-10");
  b.data.hdr10PlusCurve=true; verify(64568,64577);
  b.data.hdr10PlusFits=true; verify(64568,64576);
  w.m_outputHandover.tunnel=true; verify(64570,64575);
  puts("ok: guard, discarded conversion, Kodi fallback, TV-led, LLDV, scene override, HDR tunnel");
  w={}; verify(64566,64574);
  puts("ok: no stale information for the next video");
}
