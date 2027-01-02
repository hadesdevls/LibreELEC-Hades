#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades

"""Emit a C++ test of the actual settings handler and video configuration tests.

Only the dialog, focus, display capabilities and the GPU decisions are modeled.
The allowed ranges come from the settings of the tree under test.
"""
from pathlib import Path
import re
import sys
import xml.etree.ElementTree as ET

k = Path(sys.argv[1])
wc = (k / 'xbmc/settings/windows/GUIWindowSettingsCategory.cpp').read_text()
defines = (k / 'xbmc/settings/Settings.h').read_text()
player = k / 'xbmc/cores/VideoPlayer'
pic = (player / 'DVDCodecs/Video/DVDVideoCodec.cpp').read_text()
gles = (player / 'VideoRenderers/LinuxRendererGLES.cpp').read_text()
xml = ET.parse(k / 'system/settings/settings.xml')


def method(source, signature):
    start = source.index(signature)
    return source[start:source.index('\n}', start) + 2]


print(r'''
#include <atomic>
#include <cassert>
#include <charconv>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#define HAVE_DVBRIDGE 1
enum {REMOTE_0=58, REMOTE_9=67, KEY_UNICODE=100, ACTION_LEFT, ACTION_RIGHT, MOUSE_CLICK};
struct CAction
{
  int id;
  wchar_t ch;
  int GetID() const { return id; }
  wchar_t GetUnicode() const { return ch; }
};
struct CSettings
{
''')
ids = ('dvllpeak', 'dvcm40peak', 'dvhdr10peak', 'hdr10limit', 'dvsdrwhite', 'guiwhite')
ranges = []
for suffix in ids:
    key = 'videoscreen.hades' + suffix
    line, = [s for s in defines.splitlines() if '"' + key + '"' in s]
    print(line)
    entry = xml.find(f".//setting[@id='{key}']")
    assert entry.get('type') == 'integer' and entry.find('control').get('type') == 'spinner'
    bounds = [int(entry.findtext('constraints/' + x)) for x in ('minimum', 'maximum', 'step')]
    ranges.append((key, *bounds))
print(r'''
};
enum class SettingType { Integer };
struct CSettingInt
{
  std::string id;
  int low=0, high=0, step=0, value=0, writes=0;
  const auto& GetId() const {return id;}
  SettingType GetType() const {return SettingType::Integer;}
  int GetLabel() const {return 1;}
  int GetMinimum() const {return low;}
  int GetMaximum() const {return high;}
  int GetStep() const {return step;}
  int GetValue() const {return value;}
  void SetValue(int v) {++writes; value=v;}
};
struct Focus
{
  bool enabled=true;
  std::shared_ptr<CSettingInt> setting=std::make_shared<CSettingInt>();
  auto GetSetting() {return setting;}
  bool IsEnabled() {return enabled;}
  bool CanFocus() {return enabled;}
  auto GetControl() {return this;}
};
std::shared_ptr<Focus> focused;
bool active=true, cancel=false, changed=false;
int dialogs=0, invalid=0;
std::string rest;
namespace CGUIDialogNumeric
{
bool ShowAndGetNumber(std::string& input, const std::string&)
{
  ++dialogs;
  input+=rest;
  if(changed) focused=std::make_shared<Focus>();
  return !cancel;
}
}
using CVariant=std::string;
namespace KODI::MESSAGING::HELPERS
{
void ShowOKDialogText(CVariant,CVariant){++invalid;}
}
namespace StringUtils { std::string Format(std::string,int,int,int){return {};}}
namespace CGUIUtils { std::string GetHadesString(int,int){return {};}}
''')
print(method(wc, 'bool BrightnessControl('))
print(method(wc, 'bool BrightnessValue('))
print(r'''
struct Window
{
  bool IsActive() const {return active;}
  int GetFocusedControlID() const {return 1;}
  auto GetSettingControl(int) {return focused;}
  std::string GetLocalizedString(int) const {return {};}
''')
handler = method(wc, 'bool CGUIWindowSettingsCategory::OnAction(')
print(handler[:handler.index('  switch (action.GetID())')].replace('CGUIWindowSettingsCategory::', ''))
print(r'''
    return false;
  }
};
struct VideoPicture
{
  bool doviConvertSdr=false, doviNoNative=false, hdrAsSdrChosen=false;
  struct {void* Data()const{return nullptr;}} doviMetadata;
  int iWidth=1, iHeight=1, iDisplayWidth=1, iDisplayHeight=1, crop=0, stereoMode=0;
  int color_primaries=0, color_transfer=0, hdrType=0, metadata=0;
  bool CompareDisplayMetadata(const VideoPicture& other)const{return metadata==other.metadata;}
''')
print(method(pic, 'bool VideoPicture::IsSameParams(').replace('VideoPicture::', '')
      .replace('bool liveHDRMetadata)', 'bool liveHDRMetadata = false)'))
print(r'''
};
struct Base { virtual ~Base()=default; };
namespace KODI::WINDOWING::GBM
{
struct CWinSystemGbmGLESContext: Base
{
  unsigned DVOutputRestores()const{return 0;}
  bool carried=false, ready=false;
  bool SdrInDVMenus(const VideoPicture&)const{return carried;}
  bool SdrDVReady(const VideoPicture&)const{return ready;}
  bool asHdr10=false;
  float fps=0;
  bool SdrAsHdr10Wanted(const VideoPicture&,float f){fps=f; return asHdr10;}
  bool tunnel=false, tunnelOn=true;
  bool Hdr10TunnelWanted(const VideoPicture&,const int* window=nullptr)const{return window&&*window==7&&tunnel;}
  bool TunnelWindowOn()const{return tunnelOn;}
  bool SupportsNativeDVOutput()const{return false;}
  bool DVOtherForm()const{return false;}
};
}
namespace CServiceBroker
{
Base* GetWinSystem(){static KODI::WINDOWING::GBM::CWinSystemGbmGLESContext ctx; return &ctx;}
}
enum Target { UNCHANGED, ADAPTED, SDR };
struct Renderer
{
  bool m_dvRequested=false, m_dvConvert=false, m_dvConvertSdr=false, m_dvConvertDescribed=false;
  bool m_plainMap=false, m_plainAdapt=false, m_dvLibplaceboKnee=false;
  bool m_upscaleAsked=false, m_upscaleMappedAsked=false, m_hdr10Tunnel=false, m_sdrInMenus=false, m_dvOtherForm=false;
  bool m_sdrAsHdr10=false, m_tunnelWindow=false, m_tunnelAsks=false;
  VideoPicture m_tunnelOutput;
  int m_tunnelWork=7;
  std::atomic<float> m_upscaleConfigFps{23.976f};
  unsigned m_dvOutputRestores=0;
  int m_upscaleMethodAsked=0;
  mutable int plain=0, adapt=0;
  Target next=UNCHANGED;
  bool WantsPlainMapping(const VideoPicture&)const{++plain; return next==SDR;}
  bool WantsHdr10Adapt(const VideoPicture&)const{++adapt; return next==ADAPTED;}
  bool WantsDVBridge(const VideoPicture&)const{return false;}
  bool WantsDVConversion(const VideoPicture&)const{return m_dvConvert;}
  bool LibplaceboKneeWanted()const{return false;}
  bool WantsUpscale(const VideoPicture&)const{return false;}
  int UpscaleMethod(const VideoPicture&)const{return 0;}
  bool WantsMappedUpscale(const VideoPicture&)const{return false;}
  bool CanRenderDVBridge(const VideoPicture&)const{return false;}
''')
print(method(gles, 'bool CLinuxRendererGLES::DVBridgeConfigChanged(').replace('CLinuxRendererGLES::', ''))
print(r'''
};
int count=0;
void entry(const char* id,int low,int high,int step)
{
  Window w;
  focused=std::make_shared<Focus>();
  auto original=focused;
  auto& s=*focused->setting;
  s={id,low,high,step,low};
  for(int n=low;n<=high;n+=step)
  {
    auto digits=std::to_string(n);
    rest=digits.substr(1);
    for(bool unicode: {false,true})
    {
      s.value=n==low?high:low;
      s.writes=0;
      assert(w.OnAction({unicode?KEY_UNICODE:REMOTE_0+digits[0]-'0',wchar_t(digits[0])}));
      assert(s.writes==1 && s.value==n && !invalid);
      ++count;
    }
  }
  int before=dialogs;
  for(int action: {ACTION_LEFT,ACTION_RIGHT,MOUSE_CLICK,KEY_UNICODE})
    assert(!w.OnAction({action,'x'}));
  s.writes=0;
  s.value=high;
  focused->enabled=false;
  assert(w.OnAction({REMOTE_0,0}));
  focused->enabled=true;
  s.id="unrelated";
  assert(!w.OnAction({REMOTE_0,0}));
  assert(before==dialogs);
  s.id=id;
  rest=std::to_string(low);
  cancel=true;
  assert(w.OnAction({REMOTE_0,0}));
  cancel=false;
  active=false;
  assert(w.OnAction({REMOTE_0,0}));
  active=true;
  changed=true;
  assert(w.OnAction({REMOTE_0,0}));
  changed=false;
  focused=original;
  for(auto input: {std::string("0"),std::to_string(high+1),std::string("9999999999999"),
                   std::to_string(low)+"x",std::to_string(step>1?low+1:low-1)})
  {
    rest=input;
    assert(w.OnAction({REMOTE_0,0}));
  }
  assert(invalid==5 && s.value==high && s.writes==0);
  invalid=0;
  rest=std::to_string(high);
  assert(w.OnAction({REMOTE_0,0}) && s.writes==0);
  std::cout<<"PASS "<<id<<" "<<low<<".."<<high<<" step "<<step<<'\n';
}
int main()
{
''')
for r in ranges:
    print('  entry("%s",%d,%d,%d);' % r)
print(r'''
  std::cout<<count<<" valid entries\n";
  for(auto from:{UNCHANGED,ADAPTED,SDR})
    for(auto to:{UNCHANGED,ADAPTED,SDR})
    {
      Renderer r;
      r.m_plainMap=from!=UNCHANGED;
      r.m_plainAdapt=from==ADAPTED;
      r.next=to;
      assert(r.DVBridgeConfigChanged({})==(from!=to));
      assert(r.plain==1 && r.adapt<=1 && (to!=SDR || r.adapt==0));
    }
  for(bool from:{false,true})
    for(bool to:{false,true})
    {
      VideoPicture p,q;
      p.hdrAsSdrChosen=from;
      q.hdrAsSdrChosen=to;
      assert(p.IsSameParams(q)==(from==to));
      q.metadata=1;
      assert(!p.IsSameParams(q));
      Renderer r;
      r.m_dvConvert=true;
      r.m_dvConvertDescribed=true;
      r.m_dvConvertSdr=from;
      p.doviConvertSdr=to;
      assert(r.DVBridgeConfigChanged(p)==(from!=to));
      assert(!r.plain && !r.adapt);
    }
  // an SDR video that goes out in HDR10 (videoscreen.hadessdrashdr10): again when the answer changes, with the rate of
  // the video, and never while the menus in Dolby Vision carry it
  auto& ctx=*dynamic_cast<KODI::WINDOWING::GBM::CWinSystemGbmGLESContext*>(CServiceBroker::GetWinSystem());
  for(bool from:{false,true})
    for(bool to:{false,true})
    {
      Renderer r;
      r.m_sdrAsHdr10=from;
      ctx.asHdr10=to;
      ctx.fps=0;
      assert(r.DVBridgeConfigChanged({})==(from!=to) && ctx.fps==23.976f);
    }
  ctx.asHdr10=false;
  // (3.1) an SDR video that can go out in Dolby Vision now: again, and not while it does
  for(bool carried:{false,true})
    for(bool ready:{false,true})
    {
      Renderer r;
      ctx.carried=r.m_sdrInMenus=carried;
      ctx.ready=ready;
      assert(r.DVBridgeConfigChanged({})==(ready && !carried));
    }
  ctx.carried=ctx.ready=false;
  // (3.1.1) what is made into HDR10 and is to go over the tunnel now, or no more, and a window that is gone; never
  // where nothing of it was asked for
  for(bool asks:{false,true})
    for(bool from:{false,true})
      for(bool to:{false,true})
        for(bool on:{false,true})
        {
          Renderer r;
          r.m_tunnelAsks=asks;
          r.m_tunnelWindow=from;
          ctx.tunnel=to;
          ctx.tunnelOn=on;
          assert(r.DVBridgeConfigChanged({})==(asks && (from!=to || (from && !on))));
        }
  ctx.tunnel=false;
  std::cout<<"PLAYBACK CONTROLS PASSED\n";
}
''')
