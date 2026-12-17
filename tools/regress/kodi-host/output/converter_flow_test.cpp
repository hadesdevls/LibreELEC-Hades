// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Hades
// Exercise TestDVConverter itself. Time advances only in the event loop or in a modal dialog.
#include "DVConverter.h"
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
using namespace std::chrono_literals;
constexpr int WINDOW_DIALOG_PROGRESS=1, WINDOW_DIALOG_YES_NO=2, TMSG_MEDIA_PLAY=3,TMSG_MEDIA_STOP=4;
constexpr int LOGINFO=1,LOGWARNING=2,LOGERROR=3;
constexpr auto DV_CONVERTER_PATTERN="/test/visible.mkv",DV_CONVERTER_TESTS="local";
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
  std::string chip="A",display="screen";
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
struct CLog { template<class... A> static void Log(A...){} };
struct CDetectedProperty {static void DisplayLooked(){}};
namespace XFILE {struct CFile {static bool Exists(const char*){return state.loaded;}};}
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
    DV_CONVERTER::Identity id; id.valid=true;id.key=state.chip;return id;
  }
  static void SetConverterTrial(bool value) {assert(value!=state.trial);state.trial=value;}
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
      state.current=std::make_shared<CFileItem>(DV_CONVERTER_PATTERN,false);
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
  assert(ms==15000 && state.trial && state.video);
  ++state.questions;
  Wait(state.answer);
  if(state.onQuestion)state.onQuestion();
  if(state.nested)++yesBox.count;
  if(state.replace)yesBox.text="other";
  cancel=state.escape;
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
  void PostMsg(int what,int,int,void* arg) {
    std::unique_ptr<CFileItem> item(static_cast<CFileItem*>(arg));
    assert(what==TMSG_MEDIA_PLAY && item->path==DV_CONVERTER_PATTERN && state.trial);
    state.queued=true;
  }
  void SendMsg(int what){
    assert(what==TMSG_MEDIA_STOP && state.current && state.current->path==DV_CONVERTER_PATTERN);
    ++state.stops;state.playing=state.video=false;state.current.reset();
  }
};
struct CWinSystemGbm {
  std::shared_ptr<CDRMAtomic> m_DRM=std::make_shared<CDRMAtomic>();
  std::mutex m_dvConverterLock;
  std::atomic<bool> m_dvConverterTrial{}, m_dvConverterTrialNative{};
  std::optional<uint64_t> m_dvConverterVerdict{1};
  DV_CONVERTER::Identity m_dvConverterId=COutputHandover::ConverterIdentity(m_DRM->port);
  std::string m_dvConverterDisplay="screen",m_dvConverterTrialReason;
  uint64_t m_dvConverterChanges{};
  bool m_dvConverterKeptRead{true};
  std::vector<DV_CONVERTER::Kept> m_dvConverterKept{{"A","screen",false,7}};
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
  void NoteDVConverterTrial(bool,const std::string&);
  void TestDVConverter();
  void frame(bool presented,bool menu,bool tunnel,bool valid,bool active) {
    bool m_dvSignalling=active,m_dvMenus=menu;
    struct Prepared{bool valid;}m_dvPrepared{valid};
    struct Held{bool value;bool HeldHdr10Tunnel()const{return value;}}m_outputHandover{tunnel};
#include "converter_frame.inc"
  }
};
#include "converter_methods.inc"
int main() {
  auto run=[](int startup, int response, int expected, auto setup) {
    state={};
    CWinSystemGbm win;
    state.start=std::chrono::milliseconds(startup);
    state.answer=std::chrono::milliseconds(response);
    state.onFrame=[&]{win.frame(true,false,false,true,false);};
    setup(win);
    win.TestDVConverter();
    assert(!state.queued && !state.trial && !win.m_dvConverterTrial);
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
  run(0,900,-1,[](auto& w){state.onQuestion=[&w]{w.NoteDVConverterTrial(false,"lost");w.NoteDVConverterTrial(true,{});};});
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
}
