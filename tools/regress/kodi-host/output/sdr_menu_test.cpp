// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Hades
// Host fixture. The test compiles the real menu methods against a fake player and connector.
#include "utils/SdrWide.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <optional>
#include <string_view>
#include <utility>
using namespace std::chrono_literals;
namespace Wide = KODI::UTILS::SDRWIDE;
struct CApplicationPlayer {
  bool video{}, game{};
  bool IsPlayingVideo() const { return video; }
  bool IsPlayingGame() const { return game; }
} playerState;
#include "windowing/gbm/DVMenusKeep.h"
#include <memory>
#include <functional>
#include <string>
using KODI::WINDOWING::GBM::CDVMenusKeep;
constexpr int WINDOW_DIALOG_YES_NO=1,TMSG_CALLBACK=42;
namespace KODI::MESSAGING {
struct ThreadMessageCallback {
  void* userptr;
  void (*callback)(void*);
  void (*discard)(void*);
};
}
using Callback=KODI::MESSAGING::ThreadMessageCallback;
struct MockWindow { virtual ~MockWindow() = default; };
MockWindow* window{};
struct CGUIUtils {
  static std::string GetHadesString(int a,int b){ assert(a==b);return a==64564?"BT.2020":"Revert in {0}"; }
};
struct CVariant {
  std::string text;
  CVariant(int i):text(std::to_string(i)){}
  CVariant(std::string s):text(std::move(s)){}
};
struct StringUtils {
  static void Replace(std::string& s,const char* a,std::string b){s.replace(s.find(a),3,b);}
};
struct Application {bool IsStopping()const{return false;}} g_application;
struct CGUIDialogYesNo {
  bool yes{},closed{},timeout{},busy{},nested{};
  int calls{};
  std::string last;
  std::function<void()> action;
  bool IsDialogRunning() const {return busy;}
  bool IsAutoClosed() const {return timeout;}
  bool IsDeclined() const {return !closed && !timeout && !yes;}
  void Reset(){}
  int GetClosed(std::string& head,std::string& text)const{head="BT.2020";text=last;return calls;}
  static bool ShowAndGetInput(CVariant h,CVariant t,bool& closed,CVariant n,CVariant y,int ms);
} dialog;
bool CGUIDialogYesNo::ShowAndGetInput(CVariant h,CVariant t,bool& out,CVariant n,CVariant y,int ms) {
  assert(ms==15000 && h.text=="BT.2020" && t.text=="Revert in 15" && n.text=="106" && y.text=="107");
  dialog.calls+=dialog.nested?2:1;
  dialog.last=t.text;
  out=dialog.closed;
  if(dialog.action)dialog.action();
  return dialog.yes;
}
Callback* pending{};
void dispatch(){
  assert(pending);
  auto* m=std::exchange(pending,nullptr);
  m->callback(m->userptr);
}
struct CServiceBroker {
  static MockWindow* GetWinSystem() {return window;}
  static CServiceBroker* GetAppMessenger(){return GetGUI();}
  bool GetSkinInfo()const{return true;}
  bool HasModalDialog(bool)const{return dialog.busy;}
  template<class T>T* GetWindow(int){return &dialog;}
  void PostMsg(int what,int,int,Callback* c){assert(what==TMSG_CALLBACK && !pending);pending=c;}
  static CServiceBroker GetAppComponents() { return {}; }
  template<class T> T* GetComponent() const { return &playerState; }
  static CServiceBroker* GetGUI() { static CServiceBroker gui; return &gui; }
  CServiceBroker& GetWindowManager() { return *this; }
  void MarkDirty() { ++dirty; }
  static inline int dirty{};
};
struct Port {
  int reads{};
  std::optional<int> expected{7}, current{7};
  std::optional<int> GetPropertyEnumValue(std::string_view property, std::string_view value) {
    assert(property == "Colorspace" && value == "BT2020_RGB");
    return expected;
  }
  std::optional<int> ReadPropertyValue(std::string_view name) {
    assert(name == "Colorspace");
    ++reads;
    return current;
  }
  Port* GetConnector() { return this; }
};
struct VideoPicture { int color_space{}, iWidth{}, iHeight{}; };
struct CWinSystemGbm {
  int signal{};
  void SetColorimetry(VideoPicture* p) {
    assert(!p || (p->iWidth == 3840 && p->iHeight == 2160 && p->color_space == AVCOL_SPC_BT2020_NCL));
    signal = p ? 1 : 0;
  }
};
constexpr int LOGINFO=0, LOGWARNING=1;
struct CLog { template<class... A> static void Log(A...) {} };
struct CHdr10Menus { static constexpr int SETTLE_MS=3000; };
enum class RenderStereoMode { OFF, OTHER };
struct CGuiCompositeShaderGLES { enum { SDR_BT2020=2 }; };
struct CWinSystemGbmGLESContext : CWinSystemGbm, MockWindow {
  CDVMenusKeep m_sdrMenusKeep;
  std::chrono::steady_clock::time_point m_sdrMenusShownAt{};
  void SdrMenusKeepStep();
  void SdrMenusAskKeep();
  void SdrMenusRevert();
  int saves{};
  bool SetBool(std::string_view name,bool value) {
    assert(name=="videoscreen.hadessdrmenus" && !value);
    enabled=value; return true;
  }
  bool Save(){++saves;return true;}
  bool m_displayAsleep{},m_videoOutputUp{},m_dvRendererNative{},m_dvMenus{},m_hdr10Menus{},m_hdr10MenusVideoHdr{};
  bool m_sdrMenus{},m_sdrMenusFirst{},m_sdrMenusCheck{},m_guiCompositing{},m_compositeSdrWide{};
  std::optional<unsigned> m_sdrMenusFailed;
  unsigned m_sdrMenusHotplugs{}, events{1};
  Port port;
  Port* m_DRM{&port};
  bool enabled{},dvSetting{},stereo{},blocked{},due{},switching{},partial{},disconnected{},shaderFails{},sdr{};
  int m_nWidth{3840},m_nHeight{2160},attempts{};
  Wide::Facts facts{};
  static constexpr auto DV_MENUS_AFTER_WAKE = 1s;
  std::chrono::steady_clock::time_point m_hdr10MenusHotplugAt{},m_wokeAt{};
  CWinSystemGbmGLESContext() {
    facts.test = true;
    facts.display = facts.driver = facts.setting = true;
  }
  unsigned DVMenusHotplugs() const { return events; }
  bool BoolSetting(const CWinSystemGbmGLESContext* value,std::string_view key,bool fallback) const {
    assert(!fallback && key=="videoscreen.hadessdrmenus");
    return value->enabled;
  }
  CWinSystemGbmGLESContext* SettingsNow() { return this; }
  bool DVMenusSetting() const { return dvSetting; }
  bool OutputMoveBlocked() const { return blocked; }
  bool ModesLookDue() const { return due; }
  bool DisplaySwitching() const { return switching; }
  bool DVMenusPartialRedraws() const { return partial; }
  bool DisplayDisconnected() const { return disconnected; }
  CWinSystemGbmGLESContext& GetGfxContext() { return *this; }
  RenderStereoMode GetStereoMode() const { return stereo ? RenderStereoMode::OTHER : RenderStereoMode::OFF; }
  Wide::Facts SdrWideFacts(bool mapped, int container) const {
    assert(mapped && container==static_cast<int>(Wide::Container::BT2020));
    return facts;
  }
  bool SetGuiCompositing(int value) {
    if (value) ++attempts;
    m_guiCompositing = m_compositeSdrWide = value && !shaderFails;
    return m_guiCompositing;
  }
  void SetSdrSignal(bool value) { sdr = value; }
  void SdrMenusTry(unsigned);
  void SdrMenusCheck();
  void SdrMenusEnd(bool failed=false);
  void Present(bool rendered) {
#include "menu_present.inc"
  }
  void check(bool active) {
    assert(m_sdrMenus==active && sdr==active && m_guiCompositing==active &&
           m_compositeSdrWide==active && signal==static_cast<int>(active));
  }
};
#include "menu_methods.inc"
int main()
{
  using W=CWinSystemGbmGLESContext;
  W w;
  w.SdrMenusTry(1);
  w.check(false);
  assert(w.attempts==0 && w.port.reads==0 && CServiceBroker::dirty==0);
  w.enabled=true;
  for (bool* f : {&w.m_displayAsleep,&w.m_videoOutputUp,&w.m_dvRendererNative,&w.m_dvMenus,
                  &w.m_hdr10Menus,&w.m_hdr10MenusVideoHdr,&w.dvSetting,&w.stereo,&w.blocked,&w.due,&w.switching,
                  &w.partial,&w.disconnected,&playerState.video,&playerState.game}) {
    *f=true; w.SdrMenusTry(1); w.check(false); *f=false;
  }
  w.m_hdr10MenusHotplugAt=std::chrono::steady_clock::now(); w.SdrMenusTry(1); w.check(false);
  w.m_hdr10MenusHotplugAt={};
  w.m_wokeAt=std::chrono::steady_clock::now(); w.SdrMenusTry(1); w.check(false); w.m_wokeAt={};
  assert(w.attempts==0);
  puts("ok: default and 17 start exclusions, no GPU attempt");
  for (bool* f : {&w.facts.display,&w.facts.driver}) {
    *f=false; w.SdrMenusTry(w.events); w.check(false); *f=true;
    w.SdrMenusTry(w.events); w.check(false);
    ++w.events;
  }
  assert(w.attempts==0);
  puts("ok: EDID and driver required even with the video test override, no retry on the same link");
  w.SdrMenusTry(w.events); w.check(true);
  w.Present(false); w.SdrMenusCheck(); assert(w.port.reads==0);
  for(int i=0;i<3600;i++){w.Present(true); w.SdrMenusCheck(); w.check(true);}
  assert(w.port.reads==1 && w.attempts==1);
  puts("ok: 3600 frames, one DRM read only after the first rendered frame");
  for(bool* f : {&w.m_displayAsleep,&w.m_videoOutputUp,&w.disconnected,&w.stereo,&playerState.video,&playerState.game}) {
    *f=true; w.SdrMenusCheck(); w.check(false); *f=false;
    w.SdrMenusTry(w.events); w.check(true);
  }
  ++w.events; w.SdrMenusCheck(); w.check(false);
  puts("ok: sleep, mode switch, disconnect, 3D, video, game, hotplug release both conversion and signaling");
  for(int i=0;i<6;i++) {
    W v; v.enabled=true;
    if(i==0)v.shaderFails=true;
    v.SdrMenusTry(v.events);
    if(i!=0){
      v.check(true); v.Present(true);
      if(i==1)v.port.current=1;
      if(i==2)v.port.current.reset();
      if(i==3)v.port.expected.reset();
      if(i==4)v.m_DRM=nullptr;
      if(i==5)v.m_guiCompositing=false;
      v.SdrMenusCheck();
    }
    v.check(false); v.SdrMenusTry(v.events); assert(v.attempts==1);
    v.enabled=false; v.SdrMenusTry(v.events);
    assert(!v.m_sdrMenusFailed);
    v.enabled=true; v.shaderFails=false; v.SdrMenusTry(v.events); v.check(true);
    v.enabled=false; v.SdrMenusTry(v.events); v.check(false);
  }
  puts("ok: shader, wrong property, read error, missing enum, no connector, lost composite and toggle recovery");
  for(int i=0;i<8;++i) {
    W v;
    window=&v;
    dialog={};
    v.SdrMenusTry(v.events);
    v.enabled=true;
    v.SdrMenusTry(v.events);
    v.Present(true);
    v.SdrMenusCheck();
    v.SdrMenusTry(v.events);
    assert(!pending);
    v.m_sdrMenusShownAt-=2600ms;
    v.SdrMenusTry(v.events);
    assert(pending && !dialog.calls);
    dialog.yes=(i!=1 && i!=2 && i!=3);
    dialog.closed=(i==2);
    dialog.timeout=(i==3);
    if(i==4)dialog.action=[&v]{++v.events;};
    if(i==5)dialog.nested=true;
    if(i==6)dialog.action=[&v]{v.SdrMenusEnd();};
    if(i==7) {
      dialog.busy=true;dispatch();assert(dialog.calls==0);
      dialog.busy=false;v.SdrMenusTry(v.events);
    }
    dispatch();
    const bool keep=i==0 || i==7;
    v.check(keep);
    assert(v.enabled==keep && v.saves==int(!keep) && !pending);
    if(keep){v.SdrMenusTry(v.events);assert(!pending);}
    window=nullptr;
  }
  puts("ok: only a live Yes after settling survives, No, Esc, timeout, replug, nested or lost signal revert, busy dialog retries");
}
