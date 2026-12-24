// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Hades
// Exercise the trials of native Dolby Vision themselves: TestDVConverter(), "Dolby Vision at 1080p"
// (TryDVRaster1080() and what native output takes from it, DVRasters()) and what they share, RunDVTrial().
// Time advances only in the event loop or in a modal dialog.
#include "DVConverter.h"
#include "DVTrial.h"
#include "cores/VideoPlayer/DVDCodecs/Video/DVPlaybackPolicy.h"
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <type_traits>
namespace DV_CONVERTER = KODI::WINDOWING::GBM::DV_CONVERTER;
namespace DV_TRIAL = KODI::WINDOWING::GBM::DV_TRIAL;
namespace DV_DISPLAY { enum class Signal {STANDARD,LOW_LATENCY,HDMI14B}; }
struct CWinSystemGbm;
using namespace std::chrono_literals;
constexpr int WINDOW_DIALOG_PROGRESS=1, WINDOW_DIALOG_YES_NO=2, TMSG_MEDIA_PLAY=3,TMSG_MEDIA_STOP=4;
constexpr int LOGINFO=1,LOGWARNING=2,LOGERROR=3;
constexpr auto DV_TRIAL_PATTERN="/test/visible.mkv",DV_CONVERTER_TESTS="local",
  DV_TRIAL_ANSWERS="answers";
struct CSettings {
  static constexpr auto SETTING_VIDEOSCREEN_HADESDV1080="videoscreen.hadesdv1080";
  bool GetSetting(const char*)const{return true;}
  bool GetBool(const char*)const;
  void SetBool(const char*,bool);
};
struct CVariant {
  std::string s;
  CVariant(std::string x):s(std::move(x)){}
  CVariant(int x):s(std::to_string(x)){}
};
struct CFileItem {
  std::string path;
  CFileItem(std::string p,bool):path(std::move(p)){}
  std::string GetPath() const {return path;}
  void SetLabel(const std::string&) {}
};
struct Sim {
  std::chrono::milliseconds now{},start{0},answer{1000};
  unsigned events{5},port{9};
  bool stopping{},playing{},video{},queued{},trial{},connected{true},loaded{true};
  bool yes{true},no{},escape{},timeout{},cancel{},busy{},replace{},nested{},wrongStart{},plugOnOpen{};
  int starts{},questions{},stops{},writes{},notices{},unavailable{};
  bool noChip{},offers{true},off{},written{true},on{};
  int settingReads{},fileReads{},closed{};
  DV_DISPLAY::Signal signal{DV_DISPLAY::Signal::STANDARD};
  std::string answers;
  CWinSystemGbm* win{};
  std::string chip="A",display="0123456789abcdef";
  std::shared_ptr<CFileItem> current;
  std::function<void()> onQuestion,onFrame;
} state;
struct Clock {
  static auto now(){return state.now;}
};
void Wait(std::chrono::milliseconds howLong){state.now+=howLong;}
std::string DVConverterString(int n){return std::to_string(n);}
std::string DVConverterDisplayKey(const std::string& v){return v;}
struct CGUIUtils { static std::string GetHadesString(int,int){return "";} };
struct StringUtils { static std::string Format(std::string x,const std::string& v){return x+v;} };
bool CSettings::GetBool(const char*)const{++state.settingReads;return state.on;}
struct CLog { template<class... A> static void Log(A...){} };
struct CDetectedProperty {static void DisplayLooked(){}};
namespace XFILE {struct CFile {static bool Exists(const char* p){return p==DV_TRIAL_PATTERN && state.loaded;}};}
DV_TRIAL::Kept ReadDVTrialAnswers(){++state.fileReads;return DV_TRIAL::ReadKept(state.answers);}
bool WriteDVText(const char* path,const std::string& text){
  assert(path==DV_TRIAL_ANSWERS);
  if(state.written)state.answers=text;
  return state.written;
}
namespace KODI::MESSAGING::HELPERS {
  void ShowOKDialogText(CVariant,CVariant){++state.unavailable;}
}
struct CGUIDialogKaiToast {
  enum {Warning,Info,Error};
  static void QueueNotification(int,std::string,std::string){++state.notices;}
};
struct CDRMConnector {
  unsigned GetId() const{return state.port;}
  bool IsConnected() const{return state.connected;}
  std::optional<uint64_t> ReadPropertyValue(std::string_view key)const{assert(key==DV_CONVERTER::PROPERTY);return 1;}
  std::string GetEDID()const{return state.display;}
};
struct CDRMAtomic {
  CDRMConnector port;
  CDRMConnector* GetConnector(){return &port;}
};
struct COutputHandover {
  static DV_CONVERTER::Identity ConverterIdentity(const CDRMConnector&) {
    DV_CONVERTER::Identity id; id.valid=!state.noChip;id.key=state.noChip?"":state.chip;return id;
  }
  static void SetConverterTrial(bool value) {state.trial=value;}
};
struct CApplicationPlayer {
  bool IsPlaying()const{return state.playing;}
  bool IsPlayingVideo()const{return state.video;}
};
struct Application {
  auto CurrentFileItemPtr()const{return state.current;}
  bool IsStopping()const{return state.stopping;}
} g_application;
struct CGUIDialogProgress {
  void SetHeading(CVariant){}
  void SetText(CVariant){}
  void ShowProgressBar(bool){}
  void Open(){if(state.plugOnOpen) ++state.events;}
  void Close(){}
  bool IsCanceled()const{return state.cancel;}
  void Progress(){
    if(state.queued){
      state.queued=false;state.video=state.playing=true;
      state.current=std::make_shared<CFileItem>(DV_TRIAL_PATTERN,false);
    }
    if(state.now>=state.start)state.onFrame();
  }
} progressBox;
struct CGUIDialogYesNo {
  unsigned count{};
  bool IsDialogRunning()const{return state.busy;}
  void Reset(){}
  unsigned GetClosed(std::string& h,std::string& t)const{h=head;t=text;return count;}
  bool IsAutoClosed()const{return state.timeout;}
  bool IsDeclined()const{return state.no;}
  std::string head,text;
  static bool ShowAndGetInput(CVariant,CVariant,bool&,CVariant,CVariant,int);
} yesBox;
bool CGUIDialogYesNo::ShowAndGetInput(CVariant h,CVariant t,bool& cancel,CVariant,CVariant,int ms) {
  yesBox.head=h.s;yesBox.text=t.s;
  ++yesBox.count;
  if(ms==0){
    ++state.starts;
    if(state.wrongStart)yesBox.text="other";
    return true;
  }
  extern void DuringTrial();
  DuringTrial();
  assert(ms==15000 && state.video);
  ++state.questions;
  Wait(state.answer);
  if(state.onQuestion)state.onQuestion();
  if(state.nested)++yesBox.count;
  if(state.replace)yesBox.text="other";
  cancel=state.escape;
  if(cancel)++state.closed;
  return state.yes;
}
struct CServiceBroker {
  static CServiceBroker* GetGUI(){static CServiceBroker g;return &g;}
  static CServiceBroker GetAppComponents(){return {};}
  CServiceBroker& GetWindowManager(){return *this;}
  template<class T>T* GetComponent(){static T p;return &p;}
  template<class T>T* GetWindow(int) {
    if constexpr(std::is_same_v<T,CGUIDialogProgress>) return &progressBox;
    else return &yesBox;
  }
  static CServiceBroker* GetAppMessenger(){return GetGUI();}
  static CServiceBroker* GetSettingsComponent(){return GetGUI();}
  CSettings* GetSettings(){static CSettings s;return &s;}
  static CServiceBroker& GetResourcesComponent(){return *GetGUI();}
  CServiceBroker& GetLocalizeStrings(){return *this;}
  std::string Get(uint32_t id)const{return std::to_string(id);}
  void PostMsg(int what,int,int,void* arg) {
    std::unique_ptr<CFileItem> item(static_cast<CFileItem*>(arg));
    assert(what==TMSG_MEDIA_PLAY && item->path==DV_TRIAL_PATTERN);
    extern void DuringTrial();
    DuringTrial();
    state.queued=true;
  }
  void SendMsg(int what){
    assert(what==TMSG_MEDIA_STOP && state.current && state.current->path==DV_TRIAL_PATTERN);
    ++state.stops;state.playing=state.video=false;state.current.reset();
  }
};
struct CWinSystemGbm {
  std::shared_ptr<CDRMAtomic> m_DRM=std::make_shared<CDRMAtomic>();
  mutable std::mutex m_dvConverterLock;
  std::atomic<DV_TRIAL::Way> m_dvTrial{DV_TRIAL::Way::NONE};
  std::atomic<bool> m_dvTrialNative{};
  mutable std::atomic<int> m_dvRaster1080On{-1};
  bool m_dvRaster1080Answered{};
  std::optional<uint64_t> m_dvConverterVerdict{1};
  DV_CONVERTER::Identity m_dvConverterId=COutputHandover::ConverterIdentity(m_DRM->port);
  std::string m_dvConverterDisplay=state.display,m_dvTrialReason;
  mutable uint64_t m_dvConverterChanges{};
  bool m_dvConverterKeptRead{true};
  std::vector<DV_CONVERTER::Kept> m_dvConverterKept{{"A","0123456789abcdef",false,7}};
  std::vector<DV_CONVERTER::Kept> ReadDVConverterTests(){return {};}
  bool WriteDVConverterTests(const std::vector<DV_CONVERTER::Kept>& v){
    assert(!state.trial && !state.playing && v.size()==1);++state.writes;return true;
  }
  void RefreshDVConverter(CDRMConnector&,bool){}
  void UpdateDVConverterTested(){}
  bool DisplayDisconnected() const{return !state.connected;}
  unsigned DVMenusHotplugs()const{return state.events;}
  CWinSystemGbm* DVDisplayInfo(){return this;}
  bool SupportsStandardDolbyVision()const{return true;}
  bool OffersDVRaster1080(const CDRMConnector&)const{return state.offers;}
  bool DVTurnedOff()const{return state.off;}
  DV_DISPLAY::Signal NativeDVSignal()const{return state.signal;}
#include "converter_types.inc"
  void NoteDVTrial(bool,const std::string&);
  void TestDVConverter();
  void TryDVRaster1080();
  void SetDVConverterDisplay(const std::string&);
  DVBRIDGE::Rasters DVRasters()const;
  void frame(bool presented,bool menu,bool tunnel,bool valid,bool active) {
    bool m_dvSignalling=active,m_dvMenus=menu;
    struct Prepared{bool valid;}m_dvPrepared{valid};
    struct Held{bool value;bool HeldHdr10Tunnel()const{return value;}}m_outputHandover{tunnel};
#include "converter_frame.inc"
  }
};
#include "converter_methods.inc"
void DuringTrial(){
  // what the trial allows, while it runs and only then
  const bool raster=state.win->m_dvTrial==DV_TRIAL::Way::RASTER_1080;
  assert(raster || state.win->m_dvTrial==DV_TRIAL::Way::CONVERTER);
  assert(state.trial==!raster);
  assert(!raster || !state.on); // a power cut finds the setting off, and no answer
  assert(!raster || !state.win->DVTrialKept(DV_TRIAL::Way::RASTER_1080));
  assert(state.win->DVRasters()==(raster?DVBRIDGE::Rasters::ONLY_1080:DVBRIDGE::Rasters::ONLY_2160));
}
// as the callback of the setting does (CDisplaySettings::OnSettingChanged(), DVRaster1080Changed()):
// off, the answer of this display goes; on, the trial would be queued
void CSettings::SetBool(const char*,bool on){
  if(on==state.on)return;
  state.on=on;
  if(!on && !state.win->m_dvRaster1080Answered)state.win->KeepDVTrial(DV_TRIAL::Way::RASTER_1080,false);
  assert(!on || state.win->m_dvRaster1080Answered);
}
int main() {
  auto run=[](int startup, int response, int expected, auto setup) {
    state={};
    CWinSystemGbm win;
    state.win=&win;
    state.start=std::chrono::milliseconds(startup);
    state.answer=std::chrono::milliseconds(response);
    state.onFrame=[&]{win.frame(true,false,false,true,false);};
    setup(win);
    win.TestDVConverter();
    assert(!state.queued && !state.trial && win.m_dvTrial==DV_TRIAL::Way::NONE);
    assert(state.writes==int(expected>=0));
    assert(win.m_dvConverterKept.size()==1 && win.m_dvConverterKept[0].works==(expected==1));
    if(expected<0) assert(win.m_dvConverterKept[0].when==7);
  };
  for(int delay:{0,2000,5000,12000}){
    run(delay,499,-1,[](auto&){});
    assert(state.questions==1 && state.stops==1);
    run(delay,500,1,[](auto&){});
    assert(state.questions==1 && state.stops==1);
    std::printf("ok: after %d ms startup, 499 ms rejected and 500 ms accepted\n",delay);
  }
  run(0,600,0,[](auto& w){w.m_dvConverterKept[0].works=true;state.yes=false;state.no=true;});
  run(0,15000,0,[](auto& w){w.m_dvConverterKept[0].works=true;state.yes=false;state.timeout=true;});
  run(0,900,-1,[](auto&){state.escape=true;});
  run(0,900,-1,[](auto&){state.replace=true;});
  run(0,900,-1,[](auto&){state.nested=true;});
  run(0,900,-1,[](auto&){state.wrongStart=true;}); assert(state.questions==0);
  run(0,900,-1,[](auto&){state.busy=true;}); assert(state.starts==0);
  puts("ok: No and timeout can revoke a Yes, Esc and replaced, nested or busy dialogs preserve previous results");
  run(0,900,-1,[](auto&){state.onQuestion=[]{state.events+=2;};});
  run(0,900,-1,[](auto&){state.onQuestion=[]{state.chip="B";};});
  run(0,900,-1,[](auto&){state.onQuestion=[]{state.port++;};});
  run(0,900,-1,[](auto&){state.onQuestion=[]{state.display="other";};});
  run(0,900,-1,[](auto&){state.onQuestion=[]{state.connected=false;};});
  run(0,900,-1,[](auto& w){state.onQuestion=[&w]{w.NoteDVTrial(false,"lost");w.NoteDVTrial(true,{});};});
  run(0,900,-1,[](auto&){state.plugOnOpen=true;});assert(state.stops==1);
  puts("ok: A-B-A, new converter, port or EDID, disconnect, DV loss and return, hotplug before playback");
  for(int i=0;i<5;++i){
    run(0,900,-1,[i](auto& win){state.onFrame=[&win,i]{win.frame(i!=0,i==1,i==2,i!=3,i==4);};});
    assert(state.questions==0 && state.unavailable==1 && state.stops==1 && state.now==20s);
  }
  run(0,900,-1,[](auto&){state.onQuestion=[]{state.current=std::make_shared<CFileItem>("another",false);};});
  assert(state.stops==0 && state.playing);
  run(0,900,-1,[](auto&){state.cancel=true;}); assert(state.stops==1);
  run(0,900,-1,[](auto&){state.loaded=false;});assert(!state.playing && !state.questions && !state.stops);
  puts("ok: 20 s with no video frame, menus, HDR tunnel, invalid frame or old signal, replacement video, cancellation, absent chart");

  // "Dolby Vision at 1080p": turned on by the user, its callback runs the trial. expected: on and kept.
  using DVBRIDGE::Rasters;
  const std::string A="0123456789abcdef",B="fedcba9876543210";
  auto raster=[&](bool expected,auto setup){
    state={};
    state.noChip=true;state.on=true;state.answer=1000ms;
    state.answers="1080p "+B+"\n"; // another display's Yes, which stays
    CWinSystemGbm win;
    win.m_dvConverterVerdict=1;
    state.win=&win;
    state.onFrame=[&]{win.frame(true,false,false,true,false);};
    setup(win);
    win.TryDVRaster1080();
    assert(win.m_dvTrial==DV_TRIAL::Way::NONE && !state.queued);
    assert(state.on==expected);
    const std::string kept="1080p "+B+"\n";
    assert(state.answers==(expected?kept+"1080p "+A+"\n":kept));
    // what the next video gets, on this display, on the one that said Yes before, and on one that nobody asked
    state.signal=DV_DISPLAY::Signal::STANDARD;
    win.SetDVConverterDisplay("");win.SetDVConverterDisplay(A);
    assert(win.DVRasters()==(expected?Rasters::BOTH:Rasters::ONLY_2160));
    win.SetDVConverterDisplay(B);
    assert(win.DVRasters()==(expected?Rasters::BOTH:Rasters::ONLY_2160));
    win.SetDVConverterDisplay("0000000000000000");
    assert(win.DVRasters()==Rasters::ONLY_2160);
  };
  raster(true,[](auto&){}); assert(state.starts==1 && state.questions==1 && state.stops==1 && state.notices==1);
  raster(false,[](auto&){state.yes=false;state.no=true;}); assert(state.stops==1 && state.notices==1);
  raster(false,[](auto&){state.yes=false;state.timeout=true;state.answer=15000ms;}); assert(state.stops==1);
  raster(false,[](auto&){state.escape=true;}); assert(state.stops==1);
  raster(false,[](auto&){state.answer=499ms;}); assert(state.stops==1);
  raster(false,[](auto&){state.written=false;}); assert(state.questions==1);
  puts("ok: Dolby Vision at 1080p is on after a Yes that was kept, and off after a No, no answer, Esc or a press at once");
  raster(false,[](auto&){state.onQuestion=[]{state.connected=false;};}); assert(state.stops==1);
  raster(false,[](auto&){state.onQuestion=[]{state.events+=2;};}); assert(state.stops==1);
  raster(false,[](auto&){state.onQuestion=[]{state.display="fedcba9876543210";};}); assert(state.stops==1);
  raster(false,[](auto&){state.onFrame=[]{};}); assert(state.now==20s && state.stops==1 && state.unavailable==1);
  raster(false,[](auto& w){state.onFrame=[&w]{if(state.now==0s)w.NoteDVTrial(false,"mode");};}); assert(state.unavailable==1);
  raster(false,[](auto&){state.onQuestion=[]{state.stopping=true;};}); assert(state.notices==0);
  puts("ok: ... and after the cable goes, another display, no frame in 20 s, or the end of Kodi");
  raster(false,[](auto&){state.signal=DV_DISPLAY::Signal::LOW_LATENCY;}); assert(!state.starts && state.unavailable==1);
  raster(false,[](auto&){state.off=true;}); assert(!state.starts && state.unavailable==1);
  raster(false,[](auto&){state.offers=false;}); assert(!state.starts && state.unavailable==1);
  raster(false,[](auto&){state.playing=true;}); assert(!state.starts && !state.stops && state.unavailable==1);
  raster(false,[](auto& w){w.m_dvConverterDisplay=state.display="";}); assert(!state.starts);
  puts("ok: ... and where it cannot be tried nothing plays");
  {
    // off: the setting is read once for a video, its file never, and the answer is 3840x2160
    state={};
    state.answers="1080p "+A+"\n";
    CWinSystemGbm win;
    state.win=&win;
    for(int video=0;video<3;++video){
      win.m_dvRaster1080On=-1;
      for(int frame=0;frame<1000;++frame)assert(win.DVRasters()==Rasters::ONLY_2160);
    }
    assert(state.settingReads==3 && state.fileReads==0);
    // on, for a display that said Yes: the standard signal alone goes out so
    state.on=true;win.m_dvRaster1080On=-1;
    for(const auto s:{DV_DISPLAY::Signal::STANDARD,DV_DISPLAY::Signal::LOW_LATENCY,DV_DISPLAY::Signal::HDMI14B}){
      state.signal=s;
      assert(win.DVRasters()==(s==DV_DISPLAY::Signal::STANDARD?Rasters::BOTH:Rasters::ONLY_2160));
    }
    assert(state.fileReads==1);
  }
  puts("ok: off, one read of the setting for a video and none of the file; on, standard Dolby Vision alone");
}
