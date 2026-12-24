// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Hades
// Exercise the trials of native Dolby Vision themselves: TestDVConverter(), "Dolby Vision at 1080p"
// and "HDR10+ over DisplayPort" from their settings (TriedSettingChanged(), TrySetting()) to what the output
// takes from them (DVRasters(), HDR10PlusSends()), and what they share, RunDVTrial().
// Time advances only in the event loop or in a modal dialog.
#include "DVConverter.h"
#include "DVTrial.h"
#include "HDR10PlusOutput.h"
#include "cores/VideoPlayer/DVDCodecs/Video/DVPlaybackPolicy.h"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <type_traits>
#include <utility>
namespace DV_CONVERTER = KODI::WINDOWING::GBM::DV_CONVERTER;
namespace DV_TRIAL = KODI::WINDOWING::GBM::DV_TRIAL;
using KODI::WINDOWING::GBM::CHDR10PlusOutput;
namespace DV_DISPLAY { enum class Signal {STANDARD,LOW_LATENCY,HDMI14B}; }
struct CWinSystemGbm;
using namespace std::chrono_literals;
constexpr int WINDOW_DIALOG_PROGRESS=1, WINDOW_DIALOG_YES_NO=2, TMSG_MEDIA_PLAY=3,TMSG_MEDIA_STOP=4,
  TMSG_CALLBACK=5;
constexpr int LOGINFO=1,LOGWARNING=2,LOGERROR=3;
constexpr auto DV_TRIAL_PATTERN="/test/visible.mkv",HDR10PLUS_TRIAL_PATTERN="/test/plus.mkv",
  DV_CONVERTER_TESTS="local",
  DV_TRIAL_ANSWERS="answers";
struct CSettings {
  static constexpr auto SETTING_VIDEOSCREEN_HADESDV1080="videoscreen.hadesdv1080";
  static constexpr auto SETTING_VIDEOSCREEN_HADESHDR10PLUSDP="videoscreen.hadeshdr10plusdp";
  bool GetSetting(const char*)const{return true;}
  bool GetBool(const char*)const;
  void SetBool(const char*,bool);
};
constexpr auto RASTER=CSettings::SETTING_VIDEOSCREEN_HADESDV1080,PLUS=CSettings::SETTING_VIDEOSCREEN_HADESHDR10PLUSDP;
namespace KODI::MESSAGING {
struct ThreadMessageCallback {
  void (*callback)(void*);
  void* userptr;
  void (*discard)(void*){nullptr};
};
}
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
  bool noChip{},offers{true},off{},written{true};
  std::map<std::string,bool> on;
  KODI::MESSAGING::ThreadMessageCallback* callback{};
  std::string driver="i915",type="DP",notSent,reason;
  bool plusProperty{true},plusDisplay{true},sent{},refused{};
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
bool CSettings::GetBool(const char* id)const{++state.settingReads;return state.on[id];}
struct CLog { template<class... A> static void Log(A...){} };
struct CDetectedProperty {static void DisplayLooked(){}};
namespace XFILE {struct CFile {static bool Exists(const char* p){return (p==DV_TRIAL_PATTERN || p==HDR10PLUS_TRIAL_PATTERN) && state.loaded;}};}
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
  bool SupportsProperty(std::string_view name)const{assert(name==CHDR10PlusOutput::PROPERTY);return state.plusProperty;}
  std::optional<uint64_t> GetPropertyValue(std::string_view)const{return 0;}
  std::string GetType(){return state.type;}
};
const char* TrialPattern();
struct CDRMAtomic {
  CDRMConnector port;
  CDRMConnector* GetConnector(){return &port;}
  const std::string& DriverName()const{return state.driver;}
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
      state.current=std::make_shared<CFileItem>(TrialPattern(),false);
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
struct CWinSystemBase {virtual ~CWinSystemBase()=default;};
struct CServiceBroker {
  static CWinSystemBase* GetWinSystem();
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
    if(what==TMSG_CALLBACK){
      assert(!state.callback);
      state.callback=static_cast<KODI::MESSAGING::ThreadMessageCallback*>(arg);
      return;
    }
    std::unique_ptr<CFileItem> item(static_cast<CFileItem*>(arg));
    assert(what==TMSG_MEDIA_PLAY && item->path==TrialPattern());
    extern void DuringTrial();
    DuringTrial();
    state.queued=true;
  }
  void SendMsg(int what){
    assert(what==TMSG_MEDIA_STOP && state.current && state.current->path==TrialPattern());
    ++state.stops;state.playing=state.video=false;state.current.reset();
  }
};
struct CWinSystemGbm : CWinSystemBase {
  std::shared_ptr<CDRMAtomic> m_DRM=std::make_shared<CDRMAtomic>();
  mutable std::mutex m_dvConverterLock;
  std::atomic<DV_TRIAL::Way> m_dvTrial{DV_TRIAL::Way::NONE};
  std::atomic<bool> m_dvTrialNative{};
  mutable std::atomic<int> m_dvRaster1080On{-1};
  mutable std::atomic<int> m_hdr10PlusDpOn{-1};
  std::atomic<bool> m_hdr10PlusDpChoice{};
  bool m_dvTrialAnswered{};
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
  const CWinSystemGbm* DisplayInfo()const{return this;}
  bool SupportsHDR10Plus()const{return state.plusDisplay;}
  bool SupportsStandardDolbyVision()const{return true;}
  bool OffersDVRaster1080(const CDRMConnector&)const{return state.offers;}
  bool DVTurnedOff()const{return state.off;}
  DV_DISPLAY::Signal NativeDVSignal()const{return state.signal;}
#include "converter_types.inc"
  void NoteDVTrial(bool,const std::string&);
  void TestDVConverter();
  bool TriedSettingOn(DV_TRIAL::Way)const;
  void TriedSettingChanged(const std::string&,bool);
  void TrySetting(DV_TRIAL::Way);
  bool HDR10PlusOnRequest(CDRMConnector&)const;
  bool HDR10PlusSends(CDRMConnector&)const;
  bool SupportsHdr10PlusDpChoice()const;
  void SetDVConverterDisplay(const std::string&);
  DVBRIDGE::Rasters DVRasters()const;
  void frame(bool presented,bool menu,bool tunnel,bool valid,bool active) {
    bool m_dvSignalling=active,m_dvMenus=menu;
    struct Prepared{bool valid;}m_dvPrepared{valid};
    struct Held{bool value;bool HeldHdr10Tunnel()const{return value;}}m_outputHandover{tunnel};
#include "converter_frame.inc"
  }
  // the output is taken; and a flip while HDR10+ goes out, or does not
  void Taken() {
    auto& connector=m_DRM->port;
#include "converter_choice.inc"
  }
  std::optional<int> HDR10PlusSent()const{return state.sent?std::optional<int>(1):std::nullopt;}
  std::string HdrNotSentCode()const{return state.notSent;}
  void plusFrame() {
    auto* connector=m_DRM->GetConnector();
    struct {bool Committed(std::optional<uint64_t>)const{return state.refused;}}m_hdr10Plus;
#include "converter_plus.inc"
    assert(refused==state.refused);
  }
};
CWinSystemBase* CServiceBroker::GetWinSystem(){return state.win;}
const char* TrialPattern(){
  return state.win->m_dvTrial==DV_TRIAL::Way::HDR10PLUS_DP?HDR10PLUS_TRIAL_PATTERN:DV_TRIAL_PATTERN;
}
#include "converter_methods.inc"
void DuringTrial(){
  // what the trial allows, while it runs and only then
  using DV_TRIAL::Way;
  auto& win=*state.win;
  const Way way=win.m_dvTrial;
  const bool raster=way==Way::RASTER_1080,plus=way==Way::HDR10PLUS_DP;
  assert(raster || plus || way==Way::CONVERTER);
  assert(state.trial==(way==Way::CONVERTER));
  assert((!raster || !state.on[RASTER]) && (!plus || !state.on[PLUS])); // a power cut finds the setting off,
  assert((!raster && !plus) || !win.DVTrialKept(way)); // and no answer
  assert(win.DVRasters()==(raster?DVBRIDGE::Rasters::ONLY_1080:DVBRIDGE::Rasters::ONLY_2160));
  assert(win.HDR10PlusSends(win.m_DRM->port)==plus);
}
// the callback of the setting (CDisplaySettings::OnSettingChanged())
void CSettings::SetBool(const char* id,bool on){
  if(on==state.on[id])return;
  state.on[id]=on;
  state.win->TriedSettingChanged(id,on);
}
// the user turns it on: its trial runs from the loop of the messages, not within the change
void TurnOn(const char* id){
  CSettings().SetBool(id,true);
  assert(state.callback && !state.starts && !state.unavailable && state.win->m_dvTrial==DV_TRIAL::Way::NONE);
  auto* message=std::exchange(state.callback,nullptr);
  message->callback(message->userptr);
  assert(!state.callback); // the Yes that turns it on again starts nothing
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
    state.noChip=true;state.answer=1000ms;
    state.answers="1080p "+B+"\n"; // another display's Yes, which stays
    CWinSystemGbm win;
    win.m_dvConverterVerdict=1;
    state.win=&win;
    state.onFrame=[&]{win.frame(true,false,false,true,false);};
    setup(win);
    TurnOn(RASTER);
    assert(win.m_dvTrial==DV_TRIAL::Way::NONE && !state.queued);
    assert(state.on[RASTER]==expected);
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
    state.on[RASTER]=true;win.m_dvRaster1080On=-1;
    for(const auto s:{DV_DISPLAY::Signal::STANDARD,DV_DISPLAY::Signal::LOW_LATENCY,DV_DISPLAY::Signal::HDMI14B}){
      state.signal=s;
      assert(win.DVRasters()==(s==DV_DISPLAY::Signal::STANDARD?Rasters::BOTH:Rasters::ONLY_2160));
    }
    assert(state.fileReads==1);
  }
  puts("ok: off, one read of the setting for a video and none of the file; on, standard Dolby Vision alone");

  // "HDR10+ over DisplayPort", on a DisplayPort connector of i915. expected: on, kept, and sent to this display
  auto plus=[&](bool expected,auto setup){
    state={};
    state.noChip=true;state.answer=1000ms;
    state.answers="hdr10plus "+B+"\n1080p "+A+"\n"; // another display's Yes, and this one's to another trial
    CWinSystemGbm win;
    state.win=&win;
    auto& port=win.m_DRM->port;
    state.onFrame=[&]{state.sent=win.HDR10PlusSends(port);win.plusFrame();};
    setup(win);
    win.Taken();
    TurnOn(PLUS);
    state.reason=win.m_dvTrialReason;
    assert(win.m_dvTrial==DV_TRIAL::Way::NONE && !state.queued);
    assert(state.on[PLUS]==expected);
    const std::string kept="hdr10plus "+B+"\n1080p "+A+"\n";
    assert(state.answers==(expected?kept+"hdr10plus "+A+"\n":kept));
    assert(win.DVRasters()==Rasters::ONLY_2160);
    state.driver="i915";state.type="DP";
    win.SetDVConverterDisplay("");win.SetDVConverterDisplay(A);
    assert(win.HDR10PlusSends(port)==expected);
    win.SetDVConverterDisplay(B);
    assert(win.HDR10PlusSends(port)==expected);
    win.SetDVConverterDisplay("0000000000000000");
    assert(!win.HDR10PlusSends(port));
  };
  plus(true,[](auto&){}); assert(state.starts==1 && state.questions==1 && state.stops==1 && state.notices==1);
  plus(true,[](auto&){state.driver="xe";});
  plus(false,[](auto&){state.yes=false;state.no=true;}); assert(state.stops==1 && state.notices==1);
  plus(false,[](auto&){state.yes=false;state.timeout=true;state.answer=15000ms;}); assert(state.stops==1);
  plus(false,[](auto&){state.escape=true;}); assert(state.stops==1);
  plus(false,[](auto&){state.written=false;}); assert(state.questions==1);
  puts("ok: HDR10+ over DisplayPort is on after a Yes that was kept, and off after a No, no answer or Esc");
  plus(false,[](auto&){state.onQuestion=[]{state.connected=false;};}); assert(state.stops==1);
  plus(false,[](auto&){state.onQuestion=[]{state.events+=2;};}); assert(state.stops==1);
  plus(false,[](auto&){state.onQuestion=[]{state.display="fedcba9876543210";};}); assert(state.stops==1);
  plus(false,[](auto& w){state.onQuestion=[&w]{state.sent=false;w.plusFrame();};}); assert(state.stops==1);
  plus(false,[](auto&){state.onQuestion=[]{state.stopping=true;};}); assert(state.notices==0);
  for(const auto& [refused,notSent]:std::map<bool,std::string>{{true,""},{false,"noeotf"}}){
    const std::string why=notSent;
    const bool no=refused;
    plus(false,[&](auto& w){state.onFrame=[&w,no,why]{state.refused=no;state.notSent=why;w.plusFrame();};});
    assert(state.now==20s && !state.questions && state.stops==1 && state.unavailable==1);
    assert(state.reason==(no?"refused":why));
  }
  plus(false,[](auto& w){state.onFrame=[&w]{w.frame(true,false,false,true,false);w.plusFrame();};});
  assert(state.now==20s && !state.questions); // native output is not what this one waits for
  puts("ok: ... and after the cable goes, another display, HDR10+ that stops, the driver's no or the end of Kodi");
  plus(false,[](auto&){state.plusDisplay=false;}); assert(!state.starts && state.unavailable==1);
  plus(false,[](auto&){state.plusProperty=false;}); assert(!state.starts && state.unavailable==1);
  plus(false,[](auto&){state.type="HDMI-A";}); assert(!state.starts && state.unavailable==1);
  plus(false,[](auto&){state.driver="nvidia-drm";}); assert(!state.starts && state.unavailable==1);
  plus(false,[](auto&){state.playing=true;}); assert(!state.starts && !state.stops && state.unavailable==1);
  puts("ok: ... and where it cannot be tried, or is not on request, nothing plays");
  {
    state={};
    state.answers="hdr10plus "+A+"\n";
    CWinSystemGbm win;
    state.win=&win;
    auto& port=win.m_DRM->port;
    // the connectors that send it by themselves: no setting is read
    for(const auto& [driver,type]:{std::pair{"i915","HDMI-A"},{"xe","HDMI-A"},{"amdgpu","DP"},{"amdgpu","HDMI-A"},
                                   {"nvidia-drm","DP"},{"nvidia-drm","HDMI-A"}}){
      state.driver=driver;state.type=type;
      assert(win.HDR10PlusSends(port));
      state.plusProperty=false;assert(!win.HDR10PlusSends(port));state.plusProperty=true;
    }
    assert(state.settingReads==0 && state.fileReads==0);
    // off: the setting is read once for a video, its file never, and nothing is sent
    state.driver="i915";state.type="DP";
    for(int video=0;video<3;++video){
      win.m_hdr10PlusDpOn=-1;
      for(int frame=0;frame<1000;++frame)assert(!win.HDR10PlusSends(port));
    }
    assert(state.settingReads==3 && state.fileReads==0);
    // on: the file once; turned off in the middle of a video, the next frame goes without it
    state.on[PLUS]=true;win.m_hdr10PlusDpOn=-1;
    for(int frame=0;frame<1000;++frame)assert(win.HDR10PlusSends(port));
    assert(state.settingReads==4 && state.fileReads==1);
    CSettings().SetBool(PLUS,false);
    assert(!win.HDR10PlusSends(port) && state.answers.empty() && !state.callback);
    // Kodi ends before the trial starts: nothing is left behind
    CSettings().SetBool(PLUS,true);
    auto* message=std::exchange(state.callback,nullptr);
    message->discard(message->userptr);
    assert(!state.starts);
  }
  puts("ok: HDR10+ by itself on every other connector; off, one read of the setting for a video and none of the file");
}
