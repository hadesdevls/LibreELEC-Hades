#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Exercise the renderer at startup, with a changing viewport and no GPU."""
import sys
from pathlib import Path

xbmc = Path(sys.argv[1]) / 'xbmc'
player = xbmc / 'cores/VideoPlayer'
renderer = player / 'VideoRenderers'
gbm = xbmc / 'windowing/gbm'
policy = (player / 'DVDCodecs/Video/DVPlaybackPolicy.h').read_text()
way = (renderer / 'DVConversionWay.h').read_text()
window = (gbm / 'WinSystemGbmGLESContext.cpp').read_text()
gles = (renderer / 'LinuxRendererGLES.cpp').read_text()
fields = (renderer / 'LinuxRendererGLES.h').read_text()
bridge = (renderer / 'DVBridgeGLES.cpp').read_text()
header = (renderer / 'DVBridgeGLES.h').read_text()


def between(src, start, end):
    i = src.index(start)
    return src[i:src.index(end, i)]


def function(src, signature):
    assert src.count('\n' + signature) == 1, signature
    return between(src, '\n' + signature, '\n}') + '\n}'


print(r'''
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

using GLint = int;
constexpr int FIELD_FULL = 0, GL_DRAW_FRAMEBUFFER_BINDING = 4;
static int output = 2;
static void glGetIntegerv(int, GLint* value) { *value = output; }
namespace KODI::RENDERING { int OutputFramebuffer() { return 2; } }
namespace KODI::UTILS::STEREO3D { enum class Role { NONE }; }
enum { LOGINFO };
struct CLog
{
  static void Log(auto...) {}
};
static unsigned checks = 0, errors = 0;
static void Check(bool ok, const char* name, const char* item)
{
  ++checks;
  errors += !ok;
  std::printf("%s: %u %s %s\n", ok ? "ok" : "FAIL", checks, name, item);
}

namespace DVBRIDGE
{
static unsigned plain = 0;
static void PlainMappingFailed(const char*) { ++plain; }
static const char* RendererFailureReason(bool, const char* why) { return why; }
''')
print(between(policy, 'constexpr int CONVERSION_NOT_ASKED', '\n};') + '\n};')
print(between(policy, 'struct ConversionPlace', '\n};') + '\n};')
print(function(policy, 'inline ConversionPlace PlaceConversion('))
print(between(way, 'inline bool RefusedAhead(', 'class CMenuPictures')[:-len('/*!')].rsplit('/*!', 1)[0])
print(function(policy, 'constexpr bool ConversionShowsBase('))
print(function(policy, 'constexpr bool ConversionRepeats('))
print(r'''
}
struct CRect { float x1=0, y1=0, x2=1920, y2=1080; };
struct dvbridge_view
{
  float src_x0{}, src_y0{}, src_x1{}, src_y1{};
  int dst_x{}, dst_y{}, dst_width{}, dst_height{};
};
struct CWinSystemGbmGLESContext
{
  unsigned disabled = 0;
  void DisableUpscaler(const char*) { ++disabled; }
  struct { int width=1920, height=1080; } layer;
  KODI::UTILS::STEREO3D::Role m_stereoRole=KODI::UTILS::STEREO3D::Role::NONE;
  int m_nWidth=3840, m_nHeight=2160;
  CRect source, dest{0,0,3840,2160};
  int answer=1;
  bool eye=true;
  // (3.0) no SDR video sent in HDR10 here
  bool m_sdrAsHdr10=false, m_dvMenusSdrBound=false;
  bool PlainPictureEye(CRect&, CRect&, int&, int&) { return eye; }
  dvbridge_view actual{};
''')
for route in ('RenderDVConversion', 'RenderPlainMapping', 'RenderUpscaled'):
    code = function(window, 'int CWinSystemGbmGLESContext::' + route + '(')
    print('  int ' + route + '(int)\n  {')
    print(between(code, '  CRect from = source;', '  GLint target = 0;'))
    guard = code[code.index('  GLint target = 0;'):]
    print(guard[:guard.index(';', guard.index('return '))+1])
    print('  actual = view; return answer;\n  }')

print(r'''
};
namespace KODI::WINDOWING::GBM { using ::CWinSystemGbmGLESContext; }
struct CServiceBroker
{
  inline static CWinSystemGbmGLESContext* win = nullptr;
  static CWinSystemGbmGLESContext* GetWinSystem() { return win; }
};
struct Renderer : CWinSystemGbmGLESContext
{
  Renderer() { CServiceBroker::win=this; DVBRIDGE::plain=0; output=2; }
  int index=0, m_currentField=FIELD_FULL;
  struct { unsigned doviSerial=0, hdrFrame=0; } m_buffers[1];
  bool m_passthroughHDR=true, m_plainMap=false, m_upscaled=false;
  // (3.0) no view mode that stretches the edges more than the middle here
  double m_stretch=1.0;
  bool m_stretchTold=false;
  std::optional<unsigned> m_scaledFrame;
  enum class HDRDraw { CURRENT, SCALE_REPEAT };
  HDRDraw m_hdrDraw = HDRDraw::CURRENT;
  unsigned rejected=0;
  // (3.1) the smoothing of bands tried by itself is checked in extras/extras_src.py
  void BandsTry(int) {}
  void AfterRenderHook(int) {}
  DVBRIDGE::ConversionGiveUpCount m_dvConvertGiveUp;
''')
print(between(fields, '  //! pictures in a row that could not be mapped', '\n\n'))
print(between(fields, '  //! pictures in a row that could not be drawn so', '  // Hades: the 3D LUT'))
render = function(gles, 'bool CLinuxRendererGLES::Render(')
config = function(gles, 'bool CLinuxRendererGLES::Configure(')
print('  void configure()\n  {')
for line in config.splitlines():
    if line.strip().startswith(('m_plainGiveUp.', 'm_upscaleGiveUp.', 'm_dvConvertGiveUp.',
                                'm_upscaleFail', 'm_plainFail')):
        print(line)
print('  }')
print('  bool draw(unsigned route, unsigned packet, int result = 1)\n  {')
print(r'''
    answer=result;
    m_buffers[0]={packet, packet};
    m_plainMap = route == 1;
    m_upscaled = route == 2;
    if (!route)
    {
      const int drawn = RenderDVConversion(0);
''')
print(between(render, '    if (m_dvConvertGiveUp.Drawn', '\n      DVBRIDGE::ConversionFailed('))
print('      ++rejected;\n    return drawn >= 0;\n    }')
print(between(render, '  if (m_plainMap)\n', '  if (m_dvRequested)'))
print(r'''
    return false;
  }
  unsigned failed() const { return rejected + disabled + DVBRIDGE::plain; }
};
static void Requests()
{
  const char* names[]={"reconstruction", "mapping", "scaling"};
  for(unsigned route=0;route<3;++route)
  {
    const char* kind=names[route];
    for(int i=0;i<5;++i)
    {
      Renderer r;
      if (i==0) r.dest.x1=3840;
      if (i==1) r.dest={5000,0,8840,2160};
      if (i==2) r.eye=false;
      if (i==3) output=99;
      if (i==4) r.m_nHeight=0;
      bool idle=true;
      for (unsigned n=1;n<=80;++n) idle &= !r.draw(route,n);
      const char* conditions[]={"empty", "outside", "hidden eye", "other target", "no height"};
      Check(idle && !r.failed() && !r.m_scaledFrame,kind,conditions[i]);
      output=2; r.m_nHeight=2160; r.eye=true; r.dest={0,0,3840,2160};
      Check(r.draw(route,81) && !r.failed() && r.actual.dst_width==3840 && r.actual.src_x1==1920 &&
            (!r.m_upscaled || r.m_scaledFrame==81),kind,"first visible draw");
    }
    {
      Renderer r;
      r.dest={-1920,0,1920,2160};
      bool ok=r.draw(route,1) && r.actual.dst_width==1920 && r.actual.src_x0==960;
      r.dest={0,0,3840,2160};
      Check(ok && r.draw(route,1) && r.actual.src_x0==0 && r.actual.dst_width==3840,
            kind,"paused zoom and restore");
    }
    {
      Renderer r;
      for(unsigned n=1;n<=47;++n) r.draw(route,n,-1);
      output=11;
      for(unsigned n=48;n<=150;++n) r.draw(route,n);
      output=2;
      bool ok=!r.failed();
      r.draw(route,151,-1);
      Check(ok && r.failed()==1,kind,"idle gap preserves 47 failures");
    }
    {
      Renderer r;
      for (unsigned n=1;n<=70;++n) r.draw(route,1,-1);
      for (unsigned n=2;n<=47;++n) r.draw(route,n,-1);
      const bool before=!r.failed();
      r.draw(route,48,-1);
      r.draw(route,48,-1);
      Check(before && r.failed()==1,kind,"48 different failures, one notification");
    }
    {
      Renderer r;
      for(unsigned n=1;n<=47;++n) r.draw(route,n,-1);
      r.draw(route,48);
      bool ok=true;
      for(unsigned n=49;n<=95;++n) ok &= r.draw(route,n,0);
      ok &= !r.failed() && r.draw(route,96,0);
      Check(ok && r.failed()==1 && (!r.m_upscaled || (r.m_scaledFrame==48 &&
            r.m_hdrDraw==Renderer::HDRDraw::SCALE_REPEAT)),kind,"reset, then 48 substitutes");
    }
  }
}
''')

# Use the preparation and copy decisions on both sides of the GPU. Deliberate
# seams at frame import and rendering provide deterministic one-shot failures.
print(function(bridge, 'bool SameView('))
print(r'''
struct dvbridge_gl_rect { int x, y, width, height; };
struct dvbridge_gl_copy_form { float levels=0; int range=0; unsigned noise=0; };
constexpr int DVBRIDGE_UPSCALE_OFF=0, LOGDEBUG=1;
using pl_tex = unsigned*;
struct CDVPlaybackInfo
{
  static inline unsigned shown = 0;
  struct Record { void store(unsigned info) { shown = info; } };
  static inline Record presented;
};
constexpr int DVBRIDGE_PLAIN_HDR=0, DVBRIDGE_PLAIN_PRIM_BT2020=3;
struct dvbridge_picture_info {};
struct dvbridge_hdr10_mapping
{
  bool enabled=true;
  int target=0, gamut=0, white=100;
  bool operator==(const dvbridge_hdr10_mapping&) const = default;
};
bool dvbridge_hdr10_mapping_same(const dvbridge_hdr10_mapping* a,const dvbridge_hdr10_mapping* b)
{
  return *a==*b;
}
constexpr int DVBRIDGE_HDR10_TARGET_SDR=1;
struct CDVBridgeGLES
{
  struct Layer { unsigned video=1; int view=0; } base;
  struct Meta { bool present=true; bool Data() const { return present; } } metadata;
  struct { bool hlg=false; int sdr=0, sdr_container=0; } plain;
  dvbridge_hdr10_mapping m_convertMapping;
  bool m_convertMappingSet=true;
  static bool dvbridge_render_hdr10_mapping(bool,const struct dvbridge_hdr10_mapping*) { return true; }
  const dvbridge_picture_info* dvbridge_render_picture_info(bool) const
  {
    static dvbridge_picture_info data;
    return whole && textureName ? &data : nullptr;
  }
  struct { int gpu=1; } gl, *m_gl=&gl;
  bool m_renderer=true, m_copier=true, m_conversion=true, m_convertSdrRefused=false;
  // (3.0) nothing sharpened here
  float m_sharpness=0.0f;
  std::array<float, 3> m_sharpnessLuma{};
  static void dvbridge_gl_copier_sharpen(bool, float, const float*) {}
  unsigned m_convertFailed=0, m_plainFailed=0, m_convertInfo=0;
  unsigned active=1, textureName=0, current=0, visits=0, imports=0, copies=0;
  unsigned widthOut=3840, heightOut=2160;
  bool importOK=true, copyOK=true, renderOK=true, whole=true;
  struct { bool Count() const { return false; } void Reset() {} } m_failures;
  static bool Fail(const char*) { return false; }
  unsigned ContentMappingVideo() const { return active; }
  void SamplePasses() { ++visits; }
  static bool dvbridge_render_reused(bool) { return false; }
  // (3.0) drawn at once into the window: the renderer is told so for one picture, which leaves none in the texture
  unsigned windowName=0, m_convertedAtOnce=0, m_convertedForRepeat=0, onceTried=0, released=0;
  bool onceOK=true, toWindow=false;
  std::atomic<unsigned> m_convertRefused{0};
  enum { NOT_DRAWN };
  void LogWhy(int, const char*) {}
  pl_tex WrapOutput(unsigned, int, int) { return &windowName; }
  void dvbridge_render_set_direct(bool, pl_tex) { toWindow=true; }
  static bool dvbridge_render_refused(bool) { return false; }
  static const char* dvbridge_render_not_drawn(bool) { return ""; }
  static void dvbridge_renderer_recover(bool) {}
  size_t dvbridge_render_hdr10_release(bool) { ++released; return 0; }
  bool Render(unsigned serial)
  {
    const bool direct=std::exchange(toWindow,false);
    onceTried+=direct;
    if (!renderOK || (direct && !onceOK)) { whole=false; return false; }
    whole=!direct;
    (direct ? current : textureName)=serial ? serial : 9000;
    return true;
  }
  bool dvbridge_gl_copier_put(bool, unsigned t, unsigned, int, int, const dvbridge_gl_rect*,
                              const dvbridge_gl_rect*, bool, const dvbridge_gl_copy_form*)
  {
    ++copies;
    if (copyOK) current=t;
    return copyOK;
  }
  pl_tex dvbridge_render_hdr10_last(bool) { return whole && textureName ? &textureName : nullptr; }
  unsigned pl_opengl_unwrap(int, pl_tex tex, void*, void*, void*) { return *tex; }
  bool dvbridge_gl_copy_moved(bool, unsigned t, unsigned, int, int, const dvbridge_gl_rect*,
                             const dvbridge_gl_rect*, int, int, bool, bool)
  {
    ++copies;
    if (copyOK) current=t;
    return copyOK;
  }
''')
if '  void DiscardConvertedPicture()' in header:
    print(between(header,'  void DiscardConvertedPicture()', '\n  }')+'\n  }')
print(between(header, '  dvbridge_gl_copy_form m_convertForm{};', '\n'))
print(between(header, '  DVBRIDGE::CConversionWay m_convertWay;', '\n'))
print('  unsigned int m_convertFramebuffer = 2;\n  bool m_convertAtOnce = false;\n  int m_convertCodes = 0;')
print(function(bridge, 'bool CDVBridgeGLES::DrawConversion(').replace('CDVBridgeGLES::', ''))
members = between(header, '  dvbridge_view m_convertView{};', '  unsigned int m_converted =')
print(members.replace('  void RequestConversion(unsigned int video, ConversionPath path);', ''))
if 'void CDVBridgeGLES::RequestConversion(' in bridge:
    print(function(bridge, 'void CDVBridgeGLES::RequestConversion(').replace('CDVBridgeGLES::', ''))
for name in ('PrepareConversion', 'PreparePlain'):
    code = function(bridge, 'bool CDVBridgeGLES::' + name + '(')
    dv = name == 'PrepareConversion'
    print('bool ' + name + '(dvbridge_view view, int width, int height, unsigned serial' +
          (', uintptr_t epoch' if dv else '') + ')')
    print(between(code, '\n{\n', '  const CKeptGLState kept;'))
    print('  ++imports;\n  if (!importOK) return false;')
    print('  if (!DrawConversion(again, serial, width, height, [&] { return Render(serial); }))\n  {')
    # A failure past the import may leave no whole texture on the GPU.
    print(between(code, '  if (!drawn)\n  {', '    // Hades: why' if dv else '    LogWhy(')[len('  if (!drawn)\n  {'):])
    print('    return false;\n  }')
    if dv:
        print('  if (repeat) ++m_convertedForRepeat;\n  m_convertInfo = 9;')
        print(between(code, '    m_convertEpoch = epoch;', '    m_convertComposed'))
        print(between(code, '    m_convertView = view;', '    m_convertedFel'))
    else:
        print(between(code, '  m_convertView = view;', '  if (!m_plainMapped'))
    print(code[code.rindex('  if (m_failures.Count())'):])
print(between(header,'  const dvbridge_picture_info* DrawnPictureInfo() const','\n  }') + '\n  }')
print(function(bridge,'void CDVBridgeGLES::SetConversionMapping(').replace('CDVBridgeGLES::', ''))
print(function(bridge, 'bool CDVBridgeGLES::CopyConversion(').replace('CDVBridgeGLES::', ''))
print(r'''
  dvbridge_view viewport{0,0,1920,1080,0,0,3840,2160};
  bool copy() { return CopyConversion(2,widthOut,heightOut,false,nullptr,0,0); }
  bool prepare(bool dv, unsigned n, uintptr_t epoch=1)
  {
    return dv ? PrepareConversion(viewport,widthOut,heightOut,n,epoch)
              : PreparePlain(viewport,widthOut,heightOut,n);
  }
  bool draw(bool dv, unsigned n) { return prepare(dv,n) && copy(); }
  // (3.0) made as the pixels of the window, as SetConversionTarget() finds
  void AtOnce() { m_convertCodes=2; m_convertWay.Restart(); }
  // The window's decision before copying the last complete picture.
  int rebuild(unsigned n, uintptr_t epoch, bool baseIsPicture)
  {
    const bool fallback = DVBRIDGE::ConversionShowsBase(baseIsPicture,true,true,true,true);
    const bool rebuilt = prepare(true,n,epoch);
    if ((!rebuilt && !DVBRIDGE::ConversionRepeats(m_convertEpoch==epoch,fallback)) || !copy())
      return -1;
    return rebuilt ? 1 : 0;
  }
};
static void FirstPicture()
{
  for (bool missing : {false,true})
  {
    CDVBridgeGLES r;
    const char* kind = missing ? "missing metadata" : "failed import";
    r.metadata.present=!missing;
    r.importOK=missing;
    const bool failed=r.rebuild(1,1,true)<0;
    r.importOK=true;
    Check(failed && r.draw(false,1) && CDVPlaybackInfo::shown==0,kind,"usable SDR base");
    r.importOK=missing;
    const bool unavailable=r.rebuild(1,1,true)<0;
    r.importOK=true;
    const unsigned prior=r.imports;
    const bool held=r.draw(false,1) && !r.m_convertDrawnNow && r.imports==prior;
    Check(unavailable && held && CDVPlaybackInfo::shown==0,kind,"repeat base without a new import");
    r.metadata.present=true;
    const unsigned retry=r.imports;
    Check(r.rebuild(1,1,true)==1 && CDVPlaybackInfo::shown==9 &&
          r.m_convertDrawnNow && r.imports==retry+1,kind,"retry reconstructs the same serial");
  }
  {
    CDVBridgeGLES r;
    DVBRIDGE::ConversionGiveUpCount count;
    r.metadata.present=false;
    unsigned warnings=0,draws=0;
    for (unsigned n=1;n<=48;++n)
      for (int pass=0;pass<3;++pass)
      {
        const int result=r.rebuild(n,0,true);
        warnings+=count.Drawn(result,n);
        draws+=result<0 && r.draw(false,n) && r.current==n;
      }
    Check(warnings==1 && count.Failures()==48 && r.m_convertFailed==48,
          "SDR base","48 actual failures with repeated refreshes");
    Check(draws==144 && r.imports==48 && r.visits==96,"SDR base","one import and no repeated sampling at epoch zero");
  }
  {
    CDVBridgeGLES r;
    r.copyOK=false;
    const bool failed=r.prepare(true,1) && !r.copy();
    r.copyOK=true;
    Check(failed && r.draw(false,1) && CDVPlaybackInfo::shown==0 && r.imports==2,
          "copy error","plain fallback has its own source");
  }
  for(unsigned route=0;route<3;++route)
  {
    const bool dv=!route;
    const char* kind=route==0 ? "rebuilt" : route==1 ? "mapped" : "upscaled";
    CDVBridgeGLES r;
    r.m_convertMapping.enabled=route!=2;
    bool ok=r.draw(dv,3);
    for(unsigned i=0;i<250;++i) ok &= r.draw(dv,3) && !r.m_convertDrawnNow;
    Check(ok && r.imports==1 && r.visits==1 && r.copies==251,kind,"paused picture reuses the texture");
    r.viewport.dst_y++;
    ok=r.draw(dv,3) && r.m_convertDrawnNow;
    ++r.widthOut;
    Check(ok && r.draw(dv,3) && r.imports==3,kind,"view and output size invalidate reuse");
    Check(r.draw(dv,0) && r.draw(dv,0) && r.imports==5,kind,"no reuse for unnamed pictures");
    r.copyOK=false;
    ok=r.prepare(dv,4) && !r.copy();
    r.copyOK=true;
    Check(ok && r.draw(dv,4) && r.current==4 && r.imports==6,kind,"retry only the copy");
    r.importOK=false;
    Check(!r.prepare(dv,5) && r.copy() && r.current==4,kind,"same movie keeps its last picture");
    r.base.video=2;
    const unsigned before=r.copies;
    Check(!r.prepare(dv,6) && !r.copy() && r.copies==before,kind,"no picture of previous movie");
    r.importOK=true;
    Check(r.draw(dv,6) && r.current==6,kind,"new movie recovers on the same serial");
    r.copyOK=false;
    ok=r.prepare(dv,7) && !r.copy();
    r.importOK=false;
    r.copyOK=true;
    Check(ok && !r.prepare(dv,8) && !r.copy() && r.current==6,
          kind,"unshown picture cannot replace the confirmed one");
    r.importOK=true;
    r.base.video=0;
    r.active=3;
    ok=r.draw(dv,9);
    r.importOK=false;
    r.active=4;
    Check(ok && !r.prepare(dv,10) && !r.copy(),kind,"untagged picture follows the active video");
    r.importOK=true;
    r.base.video=5;
    ok=r.draw(dv,11);
    r.active=6;
    r.importOK=false;
    Check(ok && !r.prepare(dv,12) && r.copy() && r.current==11,kind,"late tagged picture keeps its movie");
  }
  {
    CDVBridgeGLES r;
    bool first=r.draw(false,7);
    r.m_convertMapping.enabled=false;
    r.importOK=false;
    Check(first && !r.prepare(false,8) && !r.copy(),"output","mapped picture cannot replace passthrough");
    r.importOK=true;
    first=r.draw(false,8);
    r.m_convertMapping.enabled=true;
    r.importOK=false;
    Check(first && !r.prepare(false,9) && !r.copy(),"output","passthrough cannot replace mapped picture");
  }
  {
    CDVBridgeGLES r;
    bool ok=r.rebuild(1,1,false)==1;
    r.metadata.present=false;
    Check(ok && r.rebuild(2,2,false)==0 && r.current==1,
          "seek","no independent base layer keeps the last reconstruction");
    Check(r.rebuild(3,2,true)<0,"seek","independent base layer may replace that reconstruction");
    r.base.video=2;
    Check(r.rebuild(4,2,false)<0,"seek","another movie cannot keep that reconstruction");
  }
  {
    CDVBridgeGLES r;
    bool ready=r.draw(false,1) && r.DrawnPictureInfo();
    r.copyOK=false;
    Check(ready && r.prepare(false,2) && !r.copy() && !r.DrawnPictureInfo(),
          "panel","unconfirmed picture has no reported settings");
    r.copyOK=true;
    Check(r.draw(false,2) && r.DrawnPictureInfo(),"panel","a good retry reports its own settings");
  }
  for (bool dv : {false,true})
  {
    const char* kind=dv ? "reconstruction" : "mapping";
    CDVBridgeGLES r;
    bool ok=r.draw(dv,1);
    auto target=r.m_convertMapping;
    target.target=DVBRIDGE_HDR10_TARGET_SDR;
    r.SetConversionMapping(target);
    r.importOK=false;
    Check(ok && !r.prepare(dv,2) && !r.copy(),kind,"no PQ repeat on SDR");
    r.importOK=true;
    ok=r.draw(dv,2);
    target.gamut=2;
    r.SetConversionMapping(target);
    r.importOK=false;
    Check(ok && !r.prepare(dv,3) && !r.copy(),kind,"no repeat in another gamut");
    r.importOK=true;
    ok=r.draw(dv,3);
    ++target.white;
    r.SetConversionMapping(target);
    r.importOK=false;
    Check(ok && !r.prepare(dv,4) && r.copy() && r.current==3,kind,"same output can still repeat");
    r.importOK=true;
    ok=r.draw(dv,4);
    target.target=0;
    r.SetConversionMapping(target);
    r.importOK=false;
    Check(ok && !r.prepare(dv,5) && !r.copy(),kind,"no SDR repeat on PQ");
  }
  {
    CDVBridgeGLES r;
    r.m_convertMapping.enabled=false;
    bool ok=r.draw(false,1);
    r.plain.hlg=true;
    r.importOK=false;
    Check(ok && !r.prepare(false,2) && !r.copy(),"passthrough","no PQ on HLG");
    r.importOK=true;
    ok=r.draw(false,2);
    r.plain.hlg=false;
    r.plain.sdr=1;
    r.importOK=false;
    Check(ok && !r.prepare(false,3) && !r.copy(),"passthrough","no HLG on SDR");
    r.importOK=true;
    ok=r.draw(false,3);
    r.plain.sdr_container=DVBRIDGE_PLAIN_PRIM_BT2020;
    r.importOK=false;
    Check(ok && !r.prepare(false,4) && !r.copy(),"passthrough","no narrow SDR on a wide output");
  }
  {
    CDVBridgeGLES r;
    bool ok=true;
    for(unsigned n=1;n<=10000;++n)
      for (unsigned i=0;i<(n%2 ? 2u : 3u);++i)
        ok &= r.draw(true,n) && r.current==n && r.m_convertDrawnNow==(i==0);
    Check(ok && r.visits==10000 && r.imports==10000 && r.copies==25000,
          "steady playback","one preparation per picture at 24 to 60");
  }
}
''')

# (3.0) A picture drawn at once into the window, with the functions of the bridge themselves
print(r'''
static void AtOnce()
{
  for (bool dv : {false,true})
  {
    const char* kind=dv ? "at once, rebuilt" : "at once, mapped";
    {
      CDVBridgeGLES r;
      r.AtOnce();
      bool ok=r.draw(dv,1) && !r.onceTried && r.copies==1 && r.current==1;
      for(unsigned n=2;n<=300;++n) ok &= r.draw(dv,n) && r.current==n && r.m_convertDrawnNow;
      Check(ok && r.copies==1 && r.onceTried==299 && r.released==1,kind,"the first through the texture, no copy after it");
      Check(r.draw(dv,300) && !r.m_convertDrawnNow && r.imports==301 && r.copies==2 && r.current==300,kind,
            "one shown again is drawn once more, into the texture");
      ok=true;
      for(unsigned i=0;i<50;++i) ok &= r.draw(dv,300) && r.imports==301;
      Check(ok && r.copies==52,kind,"and a pause takes it from there");
      const unsigned once=r.onceTried;
      for(unsigned n=301;n<=330;++n) ok &= r.draw(dv,n) && r.current==n;
      const bool kept=r.onceTried==once;
      Check(ok && kept && r.draw(dv,331) && r.onceTried==once+1,kind,"thirty shown once each before the next at once");
    }
    {
      CDVBridgeGLES r;
      r.AtOnce();
      bool ok=r.draw(dv,1) && r.draw(dv,2) && r.m_convertAtOnce;
      r.importOK=false;
      ok &= !r.prepare(dv,3) && !r.copy();
      Check(ok && r.current==2,kind,"nothing is left of it to stand in for one that cannot be had");
      r.importOK=true;
      Check(r.draw(dv,3) && r.current==3,kind,"which is drawn as soon as it can be");
      CDVBridgeGLES w;
      w.AtOnce();
      w.m_convertRefused=4;
      ok=w.draw(dv,1) && w.draw(dv,2) && w.draw(dv,3);
      w.importOK=false;
      Check(ok && !w.onceTried && !w.prepare(dv,4) && w.copy() && w.current==3,kind,
            "with a refused one ahead, the one before it is there");
    }
    {
      CDVBridgeGLES r;
      r.AtOnce();
      r.onceOK=false;
      bool ok=true;
      for(unsigned n=1;n<=20;++n) ok &= r.draw(dv,n) && r.current==n;
      Check(ok && r.onceTried==3 && r.copies==20,kind,"a GPU that cannot: the texture, and not tried after three");
    }
    {
      CDVBridgeGLES r;
      r.AtOnce();
      bool ok=r.draw(dv,1) && r.prepare(dv,2);
      r.m_convertFramebuffer=5;
      Check(ok && !r.copy(),kind,"it is in no other framebuffer");
    }
  }
}
''')

# The two client renderers attach the decoder's video even when a late
# picture is drawn after the next title has begun.
vaapi = (renderer / 'HwDecRender/RendererVAAPIGLES.cpp').read_text()

# Run both routes through the real CPU conversion, including the immediate
# retry. The fake window records what was actually submitted on each call.
print(r'''
namespace cpu
{
namespace KODI
{
namespace HALVES { struct EyePlanes {}; }
namespace WINDOWING::GBM { struct CWinSystemGbmGLESContext; }
}
struct CDVBridgeGLES
{
  struct Layer
  {
    const KODI::HALVES::EyePlanes* eyes{};
    int planes{}, layout{}, width{}, height{}, chroma{}, baseTransfer{}, video{}, stereo{};
    double pts{};
  };
};
struct Display { virtual ~Display() = default; };
struct KODI::WINDOWING::GBM::CWinSystemGbmGLESContext : Display
{
  int first{1}, calls{}, refused{};
  struct Delivery
  {
    CDVBridgeGLES::Layer layer;
    bool enhancement, missing, timed;
    int serial, epoch;
  };
  std::array<Delivery, 2> sent{};
  void RejectStereoEyes(int serial) { refused = serial; }
  int RenderDVConversion(CDVBridgeGLES::Layer layer, int* extra, int, int, int, int serial,
                         bool missing, int epoch, bool, bool timed)
  {
    sent.at(calls++) = {layer, extra != nullptr, missing, timed, serial, epoch};
    return calls == 1 ? first : 1;
  }
};
static KODI::WINDOWING::GBM::CWinSystemGbmGLESContext window;
struct CServiceBroker { static Display* GetWinSystem() { return &window; } };
constexpr double DVD_NOPTS_VALUE = -1.0;
constexpr int DVBRIDGE_YUV420P10 = 3;
struct Renderer
{
  struct Picture
  {
    struct Enhancement { int value{}; int* get() { return &value; } } doviEnhancement;
    int doviVideo{9}, doviSerial{47}, doviEpoch{6}, doviChroma{}, doviBaseTransfer{}, doviMetadata{};
    double doviPts{1.25};
    bool doviLayerNotDecoded{true};
  };
  Picture m_buffers[2]{};
  int m_sourceWidth{3840}, m_sourceHeight{2160}, m_sourceRect{}, m_destRect{}, uploads{};
  const char* m_dvConvertWhy{};
  bool DVConversionShowsBase(int) { return false; }
  bool DVCpuPlanes(int idx, int& planes) { ++uploads; planes = idx; return true; }
  int StereoPacking() { return 1; }
''')
for name in ('RenderDVConversion', 'RenderCpuConversion'):
    print(function(gles, 'int CLinuxRendererGLES::' + name + '(').replace('CLinuxRendererGLES::', ''))
print(r'''
};
void Probe()
{
  KODI::HALVES::EyePlanes eyes;
  Renderer r;
  r.m_buffers[0].doviVideo = 17;
  int result = r.RenderDVConversion(1);
  const auto& a = window.sent[0];
  Check(result == 1 && !a.layer.eyes && a.layer.planes == 1 && a.layer.video == 9 &&
        a.layer.pts == 1.25 && a.enhancement && a.timed && a.missing && window.calls == 1,
        "CPU", "ordinary upload carries the timed picture");
  window = {};
  r.m_buffers[1].doviPts = DVD_NOPTS_VALUE;
  result = r.RenderCpuConversion(1, &eyes);
  Check(result == 1 && a.layer.eyes == &eyes && r.uploads == 1 && a.layer.pts == 0.0 &&
        !a.timed && !a.enhancement && !a.missing, "CPU", "untimed eyes never take a residual");
  r.m_buffers[1].doviPts = 3.75;
  for (int status : {-1, 0, -2})
  {
    window = {};
    window.first = status;
    r.uploads = 0;
    result = r.RenderCpuConversion(1, &eyes);
    if (status == -2)
    {
      Check(result == -2 && window.calls == 1 && !window.refused && !r.uploads,
            "CPU", "a hidden viewport does not upload again");
      continue;
    }
    const auto& b = window.sent[1];
    Check(result == 1 && window.calls == 2 && window.refused == 47 && r.uploads == 1 &&
          a.layer.eyes == &eyes && !b.layer.eyes && b.layer.planes == 1 &&
          a.layer.video == 9 && b.layer.video == 9 && a.epoch == 6 && b.epoch == 6 &&
          a.serial == 47 && b.serial == 47 && a.layer.pts == 3.75 && b.layer.pts == 3.75 &&
          a.timed && b.timed && a.enhancement && b.enhancement,
          "CPU", status == -1 ? "rejected eyes retry the same picture"
                              : "undrawn eyes retry the same picture");
  }
}
} // namespace cpu
''')
print('static void Clients()\n{')
for src, kind, label in ((gles, 'CLinuxRendererGLES', 'CPU'), (vaapi, 'CRendererVAAPIGLES', 'VAAPI')):
    for call in ('RenderPlainMapping', 'RenderUpscaled', 'RenderDVConversion'):
        code = function(src, 'int ' + kind + '::' + call + '(')
        tag = 'layer.video = buffer.doviVideo;'
        target = 'return window->' + call + '('
        if kind == 'CLinuxRendererGLES' and call == 'RenderDVConversion':
            assert code.count('return RenderCpuConversion(idx, nullptr);') == 1
            code = function(src, 'int CLinuxRendererGLES::RenderCpuConversion(')
            target = 'const int drawn = window->RenderDVConversion('
        passed = code.count(tag) == 1 and code.count(target) == 1 and code.index(tag) < code.index(target)
        print('  Check(' + str(passed).lower() + ', "' + label + '", "' + call + ' keeps the video");')
print('}')
print(r'''
static void ResetAndLoss()
{
  const char* names[]={"reconstruction","mapping","scaling"};
  for(unsigned route=0;route<3;++route)
  {
    Renderer r;
    for(unsigned n=1;n<=47;++n) r.draw(route,n,-1);
    r.configure();
    r.draw(route,48,-1);
    const bool fresh=!r.failed();
    for(unsigned n=49;n<=95;++n) r.draw(route,n,-1);
    Check(fresh && r.failed()==1,names[route],"reconfiguration resets its count");
  }
  for (bool dv : {false,true})
  {
    CDVBridgeGLES r;
    bool ok=r.draw(!dv,1);
    r.renderOK=false;
    ok &= !r.prepare(dv,1) && !r.copy();
    r.renderOK=true;
    Check(ok && r.draw(!dv,1) && r.imports==3 && r.m_convertDrawnNow,
          dv ? "plain" : "reconstructed","restore the picture after the GPU lost its texture");
  }
}
''')


# Let Configure and Flush keep the packet and the bridge's repeat permission in step.
print(r'''
namespace DVBRIDGE
{
static unsigned active=0;
[[maybe_unused]] static unsigned VideoNumber() { return active; }
}
struct dvbridge_renderer { bool hdr10_whole=false, hdr10_codes=false; int gpu=1; };
static bool hdr10_codes_format(int gpu) { return gpu!=0; }
''')
driver=(Path(sys.argv[1])/'tools/dvbridge/dvbridge_render.c').read_text()
print(function(driver, 'bool dvbridge_render_hdr10_store('))
print(r'''
struct Surface
{
  CDVBridgeGLES texture;
  CDVBridgeGLES* m_dvConvertBridge = &texture;
  bool m_conversionCopied = false;
  std::optional<unsigned> m_dvPlusCopied;
''')
if 'void CWinSystemGbmGLESContext::DiscardConvertedPicture(' in window:
    print(function(window,'void CWinSystemGbmGLESContext::DiscardConvertedPicture(')
          .replace('CWinSystemGbmGLESContext::',''))
print(r'''
  dvbridge_renderer graphics;
  dvbridge_renderer* m_renderer = &graphics;
  int m_convertCodes=-1;
  unsigned int& m_convertSerial=texture.m_convertSerial;
  float m_sharpness=0.0f;
  int dvbridge_gl_copy_levels(unsigned target) { return target==6 ? 1023 : 0; }
  bool copyHeadroom=true, drawHeadroom=true;
  void dvbridge_gl_copier_headroom(int, bool on) { copyHeadroom=on; }
  void dvbridge_render_set_headroom(dvbridge_renderer*, bool on) { drawHeadroom=on; }
  int m_copier=0;
  void dvbridge_gl_copier_code_bits(int, int) {}
  float m_linkLevels=0.0f;
  // (kept as values or codes here: no form of the window)
  DVBRIDGE::CConversionWay& m_convertWay=texture.m_convertWay;
  bool& m_convertAtOnce=texture.m_convertAtOnce;
  unsigned& m_convertFramebuffer=texture.m_convertFramebuffer;
  dvbridge_gl_copy_form m_convertForm;
  int m_convertWindowLevels=0;
  struct { int method=0; } m_upscaler;
  static bool dvbridge_gl_copier_form(int, int, bool, dvbridge_gl_copy_form*) { return false; }
  static bool dvbridge_render_hdr10_form(dvbridge_renderer*, const dvbridge_gl_copy_form*, bool) { return false; }
''')
target=function(bridge,'void CDVBridgeGLES::SetConversionTarget(')
print(target.replace('CDVBridgeGLES::',''))
print(r'''
  void target(unsigned surface, bool limited=false)
  {
    graphics.hdr10_whole=texture.whole;
    SetConversionTarget(surface,limited,10,true);
    texture.whole=graphics.hdr10_whole;
  }
};
namespace screen
{
namespace KODI::WINDOWING::GBM { using CWinSystemGbmGLESContext=Surface; }
struct CServiceBroker
{
  inline static Surface* window=nullptr;
  static Surface* GetWinSystem() { return window; }
};
struct Client
{
  Surface surface;
  CDVBridgeGLES& r=surface.texture;
  bool convert, plain, m_upscaled;
  unsigned m_conversionVideo=0;
  std::optional<unsigned> m_scaledFrame;
  static constexpr int NUM_BUFFERS = 2;
  struct { unsigned doviVideo=0; } m_buffers[NUM_BUFFERS];
  bool m_bConfigured=true, accepted=false;
  int m_iYUVRenderBuffer=0;
  explicit Client(unsigned route) : convert(route==0), plain(route==1), m_upscaled(route==2)
  {
    CServiceBroker::window=&surface;
    r.m_convertMapping.enabled=!m_upscaled;
    surface.target(2);
    DVBRIDGE::active=1;
    configure(1);
  }
''')
if 'void CLinuxRendererGLES::DiscardConvertedPicture(' in gles:
    print(function(gles,'void CLinuxRendererGLES::DiscardConvertedPicture(').replace('CLinuxRendererGLES::',''))
print('  void configure(unsigned movie)\n  {')
print('    struct { unsigned doviVideo; } picture{movie}; (void)picture;')
for line in config.splitlines():
    if line.strip().startswith(('m_scaledFrame.reset();','DiscardConvertedPicture();',
                                'm_conversionVideo = ', 'if (convert || plain || m_upscaled)')):
        print(line)
print('  }')
flush = function(gles,'bool CLinuxRendererGLES::Flush(')
print('  void flush(bool saveBuffers)\n  {')
print(between(flush,'  if (!saveBuffers)\n  {','    for (int i'))
for line in flush.splitlines():
    if line.strip().startswith(('m_scaledFrame.reset();', 'DiscardConvertedPicture();')):
        print(line)
print('  }\n  }')
update=function(gles,'void CLinuxRendererGLES::RenderUpdate(')
print('  void update(int index)\n  {\n#define HAVE_DVBRIDGE 1')
print(between(update,'  if (!m_bConfigured', '  m_iYUVRenderBuffer = index;'))
print(r'''
#undef HAVE_DVBRIDGE
    m_iYUVRenderBuffer=index;
    accepted=true;
  }
  int show(unsigned video, unsigned serial)
  {
    m_buffers[1].doviVideo=video;
    accepted=false;
    update(1);
    if (!accepted) return -2;
    r.base.video=video;
    r.active=DVBRIDGE::active;
    bool fresh=r.prepare(convert,serial);
    if (!r.copy()) return -1;
    if (fresh && m_upscaled) m_scaledFrame=serial;
    if (fresh && convert) surface.m_dvPlusCopied=serial;
    surface.m_conversionCopied=true;
    return fresh;
  }
  bool paired(unsigned packet) const
  {
    return surface.m_conversionCopied && r.current==packet && r.DrawnPictureInfo() &&
           (!m_upscaled || m_scaledFrame==packet) && (!convert || surface.m_dvPlusCopied==packet);
  }
};
static void SurfaceTests()
{
  const char* labels[]={"reconstruction","mapping","scaling"};
  for (unsigned route=0;route<3;++route)
  {
    const char* kind=labels[route];
    {
      Client c(route);
      bool ok=c.show(1,11)==1;
      DVBRIDGE::active=2;
      ok &= c.show(1,12)==1 && c.paired(12);
      Check(ok,kind,"the opening movie does not cancel the queued one");
      ok=c.show(2,13)==1 && c.paired(13);
      const unsigned count=c.r.imports, copies=c.r.copies;
      Check(ok && c.show(1,14)==-2 && c.r.imports==count && c.r.copies==copies &&
            c.paired(13),kind,"late picture cannot replace the new movie");
      c.r.importOK=false;
      Check(c.show(2,15)==0 && c.paired(13),kind,"current movie keeps its substitute");
    }
    {
      Client c(route);
      bool ok=c.show(1,21)==1;
      DVBRIDGE::active=2;
      ok &= c.show(0,22)==1;
      Check(ok && c.show(1,23)==-2 && c.paired(22),kind,"tagged picture after untagged handover");
      DVBRIDGE::active=3;
      c.configure(3);
      Check(c.show(2,24)==-2 && c.show(3,25)==1 && c.paired(25),kind,"new configuration precedes old arrival");
      c.configure(~0u);
      Check(c.show(~0u,26)==1 && c.show(1,27)==1 && c.show(~0u,28)==-2 && c.paired(27),
            kind,"video counter wrap");
    }
    {
      Client c(route);
      bool ok=c.show(1,31)==1;
      c.r.copyOK=false;
      ok &= c.show(1,31)==-1 && c.r.current==31 && c.r.imports==1;
      c.r.copyOK=true;
      Check(ok && c.show(1,31)==1 && !c.r.m_convertDrawnNow && c.r.copies==3 &&
            c.r.imports==1 && c.paired(31),kind,"same picture survives a failed recopy");
      c.flush(true);
      c.r.importOK=false;
      Check(c.show(1,32)==0 && c.paired(31),kind,"preserving flush keeps the picture and packet");
      c.flush(false);
      const unsigned count=c.r.copies;
      const bool clear=!c.m_scaledFrame && !c.surface.m_dvPlusCopied && !c.surface.m_conversionCopied &&
                       !c.r.DrawnPictureInfo();
      Check(c.show(1,33)==-1 && clear && c.r.copies==count,
            kind,"destructive flush drops picture and packet");
      c.r.importOK=true;
      Check(c.show(1,33)==1 && c.paired(33),kind,"first complete copy after flush");
    }
    {
      Client c(route);
      bool ok=c.show(1,41)==1;
      c.configure(1);
      c.r.importOK=false;
      ok &= !c.r.DrawnPictureInfo();
      Check(c.show(1,41)==-1 && ok && c.r.copies==1,
            kind,"new surface cannot repeat old contents under the same serial");
      c.r.importOK=true;
      Check(c.show(1,41)==1 && c.r.m_convertDrawnNow && c.paired(41),
            kind,"same video after a surface reset");
    }
    {
      Client c(route);
      bool ok=c.show(1,51)==1;
      c.surface.target(3);
      Check(ok && c.show(1,51)==1 && !c.r.m_convertDrawnNow && c.r.imports==1 && c.paired(51),
            kind,"compatible framebuffer rotation reuses the texture");
      c.surface.target(6);
      c.r.importOK=false;
      Check(c.show(1,51)==-1 && !c.r.DrawnPictureInfo() && c.r.copies==2,
            kind,"storage change refuses the old format");
      c.r.importOK=true;
      Check(c.show(1,51)==1 && c.r.m_convertDrawnNow && c.paired(51) &&
            !c.surface.copyHeadroom && !c.surface.drawHeadroom,
            kind,"recovered in full range at ten bits");
      c.surface.target(6,true);
      Check(c.show(1,51)==1 && c.r.m_convertDrawnNow && !c.surface.graphics.hdr10_codes &&
            c.paired(51) && c.surface.copyHeadroom && c.surface.drawHeadroom,
            kind,"limited range rebuilds in floating point");
    }
  }
  Client c(2);
  c.m_conversionVideo=0;
  c.m_buffers[1].doviVideo=42;
  c.update(1);
  Check(c.accepted && !c.m_conversionVideo,"other paths","no conversion check");
}
}
''')


print(r'''
int main()
{
  Requests();
  FirstPicture();
  Clients();
  ResetAndLoss();
  screen::SurfaceTests();
  AtOnce();
  cpu::Probe();
  std::printf("First draw: %u checks, %u failed\n", checks, errors);
  return errors ? 1 : 0;
}
''')
