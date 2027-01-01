#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Emit a host test of the renderer methods, with a display stand-in."""
from pathlib import Path
import sys

k = Path(sys.argv[1]) / 'xbmc'
g = k / 'windowing/gbm'
src = (g / 'WinSystemGbmGLESContext.cpp').read_text()
ui = (k / 'video/dialogs/GUIDialogVideoSettings.cpp').read_text()
render = (k / 'cores/VideoPlayer/VideoRenderers/LinuxRendererGLES.cpp').read_text()


def method(signature):
    start = src.index(signature)
    return src[start:src.index('\n}', start) + 2].replace('CWinSystemGbmGLESContext::', '')


assert 'SetOutputChoice(' not in src[src.index('DVBRIDGE::SdrAction DVBRIDGE::SdrPanelAction'):
                                        src.index('void CWinSystemGbmGLESContext::DVMenusCarrySdr(')]
assert 'SdrPanelAction(video)' in ui and 'RequestSdrAction(video, action)' in ui
assert 'm_sdrSelection.Carries(DVBRIDGE::VideoNumber())' in src
assert '++m_dvOutputRestores;' in method('bool CWinSystemGbmGLESContext::RequestSdrAction(')
assert render.index('dvWindow->PrepareSdrAction(picture)') < render.index('m_sdrInMenus = !native &&') < \
    render.index('dvWindow->AskDVMenusSdr(') < render.index('SetVideoOutput(&output)') < \
    render.index('dvWindow->OfferSdrAction(picture, m_sdrInMenus)')
assert 'window->DVOutputRestores() != m_dvOutputRestores' in render
assert 'if (m_videoOutputUp && CanSelectSdrDV(video) && SupportsNativeDVOutput(true))' in src
print(r'''
#include "windowing/gbm/DVSdrAlone.h"
#include "windowing/gbm/DVSdrSelection.h"
#include "windowing/gbm/DVMenus.h"
#include "windowing/gbm/DVMenusKeep.h"
#include <cassert>
#include <cstdio>
#include <optional>
#include <thread>
using namespace KODI::WINDOWING::GBM;
using DVBRIDGE::SdrAction;
bool g_dvStreamSdr = true, g_dvStreamFull = true, g_dvStreamStereo = false, g_modeChangeOutput = false;
unsigned current = 1;
unsigned int DVBRIDGE::VideoNumber() { return current; }
enum class StreamHdrType { HDR_TYPE_NONE, HDR };
enum { LOGINFO, LOGWARNING };
struct CLog { template<class... T> static void Log(int, const char*, T&&...) {} };
enum { AVCOL_TRC_SMPTE2084=1, AVCOL_TRC_ARIB_STD_B67=2, AVCOL_PRI_BT2020=3, DVP_FLAG_INTERLACED=4 };
class VideoPicture
{
public:
  unsigned doviVideo=1;
  StreamHdrType hdrType=StreamHdrType::HDR_TYPE_NONE;
  int color_transfer=0, color_primaries=0, iFlags=0, stereoMode=0;
  bool native=false;
};
namespace KODI::UTILS::STEREO3D { bool IsStereo(int mode) {return mode!=0;} }
namespace DV_DISPLAY { enum class Signal { NORMAL, LOW_LATENCY, HDMI14B }; }
struct CGUIUtils { static int GetHadesString(int a,int b) { assert(a==64585 && a==b);return a; } };
struct CGUIDialogKaiToast
{
  enum {Warning=1};
  static void QueueNotification(int,const char*,int id){assert(id==64585);}
};
struct CModeChangeHold { enum class Kind {NONE,START}; Kind live=Kind::NONE; Kind Holding(){return live;} };
struct Window
{
  using Signal = DV_DISPLAY::Signal;
  CDVSdrSelection m_sdrSelection;
  CModeChangeHold m_modeHold;
  CDVMenus::State state;
  bool m_dvMenus=false,m_hdr10Menus=false,m_sdrMenus=false,m_dvMenusSdrOpen=false;
  bool m_dvMovePending=false,m_videoOutputUp=true,m_displayAsleep=false,m_dvMenusShown=true;
  bool m_dvMenusSdr=false; // an SDR video is what goes out in the transport now
  unsigned m_dvOutputRestores=0,m_dvMenusHotplugs=4,connection=4,starts=0,ends=0;
  bool native=true,accepted=true,held=true,disconnect=false;
  int mask=CDVMenusKeep::STANDARD;
  Signal signalNow=Signal::NORMAL;
  struct Keep {
    bool armed=false, asking=false;
    bool Armed(){return armed;}
    bool Asking(){return asking;}
  } m_dvMenusKeep;
  struct Policy {int n=0; int Failures(){return n;} void Failed(int64_t){++n;}} m_dvMenusPolicy;
  // (3.1) an SDR video by itself (CDVSdrAlone); no video before it left the transport here (video/dvmenus)
  CDVSdrAlone m_sdrAlone;
  bool m_guiCompositing=true, m_compositeSdrWide=false;
  std::optional<int> m_compositeShader=1;
  CDVMenus::Why sdrWhy=CDVMenus::Why::NONE;
  CDVMenus::Why DVSdrWhy(bool ends){assert(!ends);return sdrWhy;}
  bool DVSdrTakesOutput(){return false;}
  bool DVMenusTakeFromVideo(){return false;}
  void SetGuiCompositing(int){}
  void SdrMenusEnd(){m_sdrMenus=false;}
  int64_t NowMs(){return 0;}
  Window(){state.setting=state.signal=state.window=state.possible=true;}
  unsigned DVMenusHotplugs(){return connection;}
  bool DVMenusDisplayLooked(){return state.looked;}
  bool DVMenusSdrSetting(){return state.sdrSetting;}
  int DVMenusKeptMask(){return mask;}
  int DVMenusHeldSignalBit(){return mask;}
  Signal NativeDVSignal(){return signalNow;}
  bool HeldSignalIsNow()const{return held;}
  bool DVBridgeRequested(const VideoPicture* p)const{return p->native;}
  bool SupportsNativeDVOutput(bool=false){return native;}
  CDVMenus::State DVMenusState(bool full,bool sdr){assert(full && sdr);return state;}
  bool DVMenusBegin(bool=false){++starts;if(disconnect)++connection;return m_dvMenus=accepted;}
  void DVMenusEnd(const char*,bool){++ends;m_dvMenus=false;}
  void tick(int signal=0,bool setting=true){
''')
# (3.1) ... with what the step has decided before it: the setting of SDR videos works without the menus'
step = method('void CWinSystemGbmGLESContext::DVMenusKeepStep()')
for part in ('  const bool sdrSetting =', '  const bool sdrVideo =', '  const bool wanted ='):
    line = [one for one in step.split('\n') if one.startswith(part)]
    assert len(line) == 1, part
    print(line[0])
a = src.index('  // A per-video request never initiates a display test.')
print(src[a:src.index('\n  if (!m_dvMenusKeep.Armed())', a)])
print('}')
for name in ('RequestSdrAction', 'CanSelectSdrDV', 'SdrInDVMenus', 'DVMenusSdrPicture',
             'DVSdrBegins', 'SdrDVReady', 'PrepareSdrAction', 'OfferSdrAction'):
    kind = 'void' if name in ('DVSdrBegins', 'PrepareSdrAction', 'OfferSdrAction') else 'bool'
    print(method(kind + ' CWinSystemGbmGLESContext::' + name + '('))
print(r'''
  SdrAction offered() {return m_sdrSelection.Offered(current);}
  void prime(const VideoPicture& p = {}) {
    tick(mask);
    OfferSdrAction(p,false);
    tick();
  }
  void request(){
    assert(offered()==SdrAction::TO_DV);
    assert(!RequestSdrAction(2,SdrAction::TO_DV));
    assert(!RequestSdrAction(1,SdrAction::TO_SDR));
    assert(RequestSdrAction(1,SdrAction::TO_DV));
    assert(!RequestSdrAction(1,SdrAction::TO_DV));
    assert(m_dvOutputRestores==1 && starts==0);
  }
  SdrAction SdrPanelAction(unsigned video) const {return m_sdrSelection.Offered(video);}
};
using CWinSystemGbmGLESContext = Window;
struct CApplicationPlayer
{
  bool playing=false;
  bool IsPlayingVideo() const {return playing;}
};
struct CServiceBroker
{
  static inline CApplicationPlayer player;
  static inline Window* window=nullptr;
  static Window* GetWinSystem(){return window;}
  static CServiceBroker GetAppComponents(){return {};}
  template<class T> T* GetComponent() const {return &player;}
};
''')
print(method('DVBRIDGE::SdrAction DVBRIDGE::SdrPanelAction('))
print(method('bool DVBRIDGE::RequestSdrAction('))
# Compile the actual off-to-on branch and settings help with a simulated display.
settings = (k / 'settings/dialogs/GUIDialogSettingsBase.cpp').read_text()
start = step.index('  const bool setting = DVMenusSetting();')
end = step.index('  // Hades: ... or the menus went out in a signal', start)
label = settings.index('  if (labelId == 60990')
sdr = settings.index('  // Hades: SDR videos in Dolby Vision with the menus', label)
print(r'''
#include <optional>
#include <string>
namespace MenuResolution
{
namespace DVBRIDGE
{
constexpr int TRANSPORT_WIDTH=3840, TRANSPORT_HEIGHT=2160;
}
enum { LOGINFO };
struct CLog { static void Log(int, const char*) {} };
struct CServiceBroker
{
  static CServiceBroker& GetResourcesComponent() { static CServiceBroker source; return source; }
  CServiceBroker& GetLocalizeStrings() { return *this; }
  std::string Get(int id) const {return std::to_string(id);}
};
struct CGUIUtils
{
  static std::string GetHadesString(int id,int skin)
  {
    assert((id==60990 && skin==52190) || (id==60991 && skin==52191) || (id==60430 && skin==60430));
    return std::to_string(id);
  }
};
struct CGUIDialogKaiToast
{
  enum { Info=2 };
  static inline unsigned notices=0;
  static inline std::string expected="14220 > 169: 65803";
  static void QueueNotification(int type, std::string title, std::string text, int ms, bool sound)
  {
    assert(type==Info && title + ": " + text==expected && ms==8000 && !sound);
    ++notices;
  }
};
std::string Label(int labelId)
{
''')
print(settings[label:sdr])
print(r'''
  return {};
}
struct Menu
{
  int m_nWidth=1920, m_nHeight=1080;
  bool m_dvMenus=false;
  int reset=0, calls=0, marked=0;
  CDVMenusKeep m_dvMenusKeep;
  std::optional<bool> m_dvSdrSeen;
  bool m_dvMenusSdr=false, native=true, fixed=false;
  std::string why;
  bool DVMenusSdrSetting(){return state.sdrSetting;}
  void DVSdrMarkAlone(){++marked;}
  bool SupportsNativeDVOutput(){return native;}
  std::string NativeDVOutputReason(){return why;}
  bool DVRefreshRateFixed(){return fixed;}
  CDVMenus::State state;
  bool DVMenusSetting(){return state.setting;}
  void DVMenusSetKept(int value){assert(value==0); ++reset;}
  int DVMenusHeldSignalBit(){return CDVMenusKeep::STANDARD;}
  CDVMenus::State DVMenusState(bool startMenu, bool sdr){assert(startMenu); ++calls; auto now=state; now.setting|=sdr; return now;}
''')
print(method('void CWinSystemGbmGLESContext::DVModeNotice(bool sdrVideos)'))
print(r'''
  void observe(int64_t nowMs)
  {
''')
print(step[start:end])
print(r'''
    (void)signal;
    (void)wanted;
  }
};
void Check()
{
  using Toast = CGUIDialogKaiToast;
  using Keep = CDVMenusKeep;
  Menu saved;
  saved.state.setting=true;
  saved.observe(0);
  assert(!saved.m_dvMenusKeep.Armed() && saved.reset==0 && Toast::notices==0);
  for(int i=0;i<15;++i)
  {
    Menu w;
    switch(i)
    {
      case 0: break;
      case 1: w.m_nWidth=4096; w.m_nHeight=2160; break;
      case 2: w.m_nWidth=3840; break;
      case 3: w.m_nWidth=3840; w.m_nHeight=2160; break; // wrong surface only
      case 4: w.m_nWidth=3840; w.m_nHeight=2160; w.state.window=true; break;
      case 5: w.m_nWidth=0; break;
      case 6: w.m_nHeight=0; break;
      case 7: w.state.nativeOff=true; break;
      case 8: w.state.disabled=true; break;
      case 9: w.state.video=true; break;
      case 10: w.state.asleep=true; break;
      case 11: w.state.looked=false; break;
      case 12: w.state.busy=true; break;
      case 13: w.state.regions=true; break;
      case 14: w.state.stereo=true; break;
    }
    const auto prev=Toast::notices;
    const auto width=w.m_nWidth, height=w.m_nHeight;
    w.observe(0);
    w.state.setting=true;
    w.observe(250);
    assert(Toast::notices==prev+(i<3));
    assert(w.m_dvMenusKeep.Armed() && !w.m_dvMenusKeep.ForSignal());
    for(int j=2;j<=8;++j) w.observe(250*j);
    assert(Toast::notices==prev+(i<3) && w.reset==1 && w.state.setting);
    assert(w.calls==(i!=5 && i!=6) && width==w.m_nWidth && height==w.m_nHeight);
    if(i==0)
    {
      w.m_nWidth=3840; w.m_nHeight=2160;
      w.state.window=w.state.possible=w.state.signal=true;
      w.m_dvMenus=true;
      w.observe(2250);
      assert(CDVMenus::Start(w.state,false)==CDVMenus::Why::NONE);
      assert(w.m_dvMenusKeep.Next({true,true,2499,true,4749})==Keep::Step::NOTHING);
      assert(w.m_dvMenusKeep.Next({true,true,2500,true,4750})==Keep::Step::ASK);
      assert(Keep::ASK_SECONDS==15 && Toast::notices==prev+1);
    }
  }
  // (3.1) "SDR videos in Dolby Vision too", turned on by itself: from no answer, and what is missing is said once; not
  // the mode of the menus, for the video has a mode of its own, but where the refresh rate stays as it is
  for(int i=0;i<8;++i)
  {
    Menu w;
    w.m_nWidth=3840; w.m_nHeight=2160;
    w.state.window=w.state.possible=w.state.signal=true;
    w.native=false; w.why="noratemode"; w.fixed=i==1 || i==2;
    if(i==2) w.why="refresh";
    if(i==3) w.why="display";
    if(i==4) { w.m_nWidth=1920; w.m_nHeight=1080; w.state.window=false; }
    if(i==5) w.native=true;
    if(i==6) w.state.setting=true; // the menus go out too: their answers are kept
    if(i==7) w.state.sdrSetting=true; // it was on before
    const auto prev=Toast::notices;
    Toast::expected=i==4 ? "14220 > 169: 65803" : "60430: 66281";
    w.observe(0);
    assert(Toast::notices==prev && w.reset==0 && w.marked==(i==7));
    w.state.sdrSetting=true;
    for(int j=1;j<=4;++j) w.observe(250*j);
    const bool says=i==1 || i==2 || i==4;
    assert(Toast::notices==prev+says);
    assert(w.reset==(i<6) && w.marked==(i==7 ? 5 : 4));
    assert(!w.m_dvMenusKeep.Armed());
  }
  // ... and the menus at 120 Hz, where the size is right: the refresh rate is what they need
  for(const char* why : {"noratemode", "refresh", "mode", "display"})
  {
    Menu w;
    w.m_nWidth=3840; w.m_nHeight=2160;
    w.state.window=w.state.possible=w.state.signal=true;
    w.native=false; w.why=why;
    const auto prev=Toast::notices;
    Toast::expected="14220 > 243: 65803";
    w.observe(0);
    w.state.setting=true;
    for(int j=1;j<=4;++j) w.observe(250*j);
    assert(Toast::notices==prev+(w.why!="display") && w.reset==1);
  }
  assert(Label(60990)=="60990");
  assert(Label(60991)=="[B]65803[/B][CR]13000 > 14220 > 169[CR]60991");
}
}
''')
print(r'''
int main(){
  MenuResolution::Check();
  VideoPicture p;
  { Window w; w.prime();
    CServiceBroker::window=&w;
    assert(DVBRIDGE::SdrPanelAction(1)==SdrAction::NONE);
    assert(!DVBRIDGE::RequestSdrAction(1,SdrAction::TO_DV));
    assert(w.m_dvOutputRestores==0);
    CServiceBroker::player.playing=true;
    assert(DVBRIDGE::SdrPanelAction(1)==SdrAction::TO_DV);
    CServiceBroker::player.playing=false;
    assert(!DVBRIDGE::RequestSdrAction(1,SdrAction::TO_DV));
    CServiceBroker::player.playing=true;
    assert(DVBRIDGE::RequestSdrAction(1,SdrAction::TO_DV));
    assert(w.m_dvOutputRestores==1);
    CServiceBroker::window=nullptr;
  }
  for (int bit : {CDVMenusKeep::STANDARD,CDVMenusKeep::LOW_LATENCY,CDVMenusKeep::HDMI14B}) {
    Window w; w.mask=bit;
    if(bit==CDVMenusKeep::LOW_LATENCY) w.signalNow=Window::Signal::LOW_LATENCY;
    if(bit==CDVMenusKeep::HDMI14B) w.signalNow=Window::Signal::HDMI14B;
    w.OfferSdrAction(p,false); w.tick(); assert(w.offered()==SdrAction::NONE);
    w.m_modeHold.live=CModeChangeHold::Kind::START;
    w.prime(); assert(w.offered()==SdrAction::NONE);
    w.m_modeHold.live=CModeChangeHold::Kind::NONE;
    w.tick(); w.request(); w.PrepareSdrAction(p);
    assert(w.starts==1 && w.ends==0 && w.SdrInDVMenus(p) && w.m_sdrSelection.Carries(1));
    w.OfferSdrAction(p,true);
    assert(w.offered()==SdrAction::TO_SDR && !w.state.sdrSetting);
    assert(w.RequestSdrAction(1,SdrAction::TO_SDR));
    w.PrepareSdrAction(p);
    assert(!w.SdrInDVMenus(p) && !w.m_sdrSelection.Carries(1));
    assert(!w.state.sdrSetting && w.starts==1 && w.m_dvOutputRestores==2);
  }
  for (int i=0;i<29;++i) {
    Window w; w.prime(); w.request();
    VideoPicture q;
    switch (i) {
      case 0: w.connection++;break;
      case 1: w.mask=0;break;
      case 2: w.signalNow=Window::Signal::HDMI14B;break;
      case 3: w.m_dvMenusKeep.armed=true;break;
      case 4: w.m_dvMenusKeep.asking=true;break;
      case 5: w.m_dvMenusPolicy.n=1;break;
      case 6: w.state.setting=false;break;
      case 7: w.state.nativeOff=true;break;
      case 8: w.state.disabled=true;break;
      case 9: w.state.signal=false;break;
      case 10: w.state.window=false;break;
      case 11: w.state.video=true;break;
      case 12: w.state.busy=true;break;
      case 13: w.state.asleep=true;break;
      case 14: w.state.regions=true;break;
      case 15: w.state.stereo=true;break;
      case 16: w.state.looked=false;break;
      case 17: w.state.refused=true;break;
      case 18: w.native=false;break;
      case 19: q.doviVideo=2;break;
      case 20: current=2;break;
      case 21: g_dvStreamSdr=false;break;
      case 22: q.color_primaries=AVCOL_PRI_BT2020;break;
      case 23: q.stereoMode=1;break;
      case 24: q.color_transfer=AVCOL_TRC_ARIB_STD_B67;break;
      case 25: q.color_transfer=AVCOL_TRC_SMPTE2084;break;
      case 26: q.iFlags=DVP_FLAG_INTERLACED;break;
      case 27: q.hdrType=StreamHdrType::HDR;break;
      case 28: q.native=true;break;
    }
    w.PrepareSdrAction(q);
    assert(!w.starts && !w.m_dvMenusSdrOpen && !w.m_sdrSelection.Carries(1));
    current=1;g_dvStreamSdr=true;
  }
  for (int i=0;i<3;++i) {
    Window w; w.prime(); w.request();
    if(i==0) w.accepted=false;
    if(i==1) w.disconnect=true;
    if(i==2) w.held=false;
    w.PrepareSdrAction(p);
    assert(w.starts==1 && w.ends==unsigned(i!=0) && !w.m_dvMenusSdrOpen && !w.m_dvMenus);
  }
  // (3.1) "SDR videos in Dolby Vision too" with the menus' setting off: the video starts in it by itself, the button
  // takes it back to SDR for this video, and to Dolby Vision again once its signal was kept
  { Window w; w.state.setting=false; w.state.sdrSetting=true;
    w.PrepareSdrAction(p);
    assert(w.starts==1 && w.ends==0 && w.SdrInDVMenus(p));
    w.m_dvMenusSdr=true;
    w.tick(w.mask,false);
    w.OfferSdrAction(p,true);
    assert(w.offered()==SdrAction::TO_SDR && w.RequestSdrAction(1,SdrAction::TO_SDR));
    w.PrepareSdrAction(p);
    assert(!w.SdrInDVMenus(p));
    w.m_dvMenus=w.m_dvMenusSdr=false; // (the renderer ended it)
    w.PrepareSdrAction(p);
    w.m_sdrAlone.SetReady(1);
    assert(w.starts==1 && !w.SdrInDVMenus(p) && !w.SdrDVReady(p)); // not again by itself
    w.state.setting=true; // (DVMenusState(true, true))
    w.OfferSdrAction(p,false);
    w.tick(0,false);
    assert(w.offered()==SdrAction::TO_DV && w.RequestSdrAction(1,SdrAction::TO_DV));
    w.PrepareSdrAction(p);
    assert(w.starts==2 && w.SdrInDVMenus(p));
    VideoPicture next; next.doviVideo=current=2; // ... and the next one by itself
    w.m_dvMenus=w.m_dvMenusSdrOpen=false;
    w.PrepareSdrAction(next);
    assert(w.starts==3 && w.SdrInDVMenus(next));
    current=1; }
  for (int i=0;i<12;++i) {
    Window w; w.state.setting=false; w.state.sdrSetting=true;
    VideoPicture q;
    switch (i) {
      case 0: w.state.sdrSetting=false;break;
      case 1: w.sdrWhy=CDVMenus::Why::SIGNAL;break;
      case 2: w.accepted=false;break; // it does not start: SDR to the end of the video
      case 3: q.color_primaries=AVCOL_PRI_BT2020;break;
      case 4: q.hdrType=StreamHdrType::HDR;break;
      case 5: q.stereoMode=1;break;
      case 6: q.native=true;break;
      case 7: g_dvStreamSdr=false;break;
      case 8: g_dvStreamFull=false;break; // in a control of the menus
      case 9: q.doviVideo=2;break;
      case 10: q.doviVideo=0;break;
      case 11: w.m_sdrAlone.Declined(1);break; // the display dropped it before
    }
    for (int again=0;again<3;++again) {
      w.PrepareSdrAction(q);
      assert(w.starts==(i==2) && !w.m_dvMenusSdrOpen && !w.m_dvMenus && w.m_dvMenusPolicy.n==(i==2));
    }
    g_dvStreamSdr=g_dvStreamFull=true;
  }
  { Window w; w.state.sdrSetting=true; w.m_sdrMenus=true; w.PrepareSdrAction(p);
    assert(w.starts==1 && !w.m_sdrMenus); }
  { Window w; w.prime(); w.request(); w.PrepareSdrAction(p); w.OfferSdrAction(p,true);
    current=2; assert(w.offered()==SdrAction::NONE);
    VideoPicture next; next.doviVideo=2;
    w.PrepareSdrAction(next); assert(!w.SdrInDVMenus(next) && !w.m_sdrSelection.Carries(2));current=1; }
  { Window w; w.prime(); ++w.connection; w.tick(); assert(w.offered()==SdrAction::NONE); }
  { Window w; w.prime(); bool first=false,second=false;
    std::thread one([&]{first=w.m_sdrSelection.Request(1,SdrAction::TO_DV);});
    std::thread two([&]{second=w.m_sdrSelection.Request(1,SdrAction::TO_DV);});
    one.join();two.join();assert(first!=second);
    assert(w.m_sdrSelection.Take(1)==SdrAction::TO_DV);
    assert(w.m_sdrSelection.Take(1)==SdrAction::NONE); }
  puts("SDR selection: three signals, 29 exclusions, three failed starts, next video, hotplug and double press passed");
}
''')
