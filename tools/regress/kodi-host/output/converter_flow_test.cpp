// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Hades
// Exercise the trials of native Dolby Vision themselves: TestDVConverter(), "Dolby Vision at 1080p",
// "HDR10+ over DisplayPort", "Dolby Vision for 3D films shown in 2D" and "Try Dolby Vision on this display" from their
// settings (TriedSettingChanged(), TrySetting()) to what the output takes from them (DVRasters(), HDR10PlusSends(),
// SendsDVProfile20(), DVDisplayInfo()), and what they share, RunDVTrial().
// Time advances only in the event loop or in a modal dialog.
#include "DVConverter.h"
#include "DVDisplaySignal.h"
#include "DVTrial.h"
#include "HDR10PlusOutput.h"
#include "cores/VideoPlayer/DVDCodecs/Video/DVPlaybackPolicy.h"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <format>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <string>
#include <type_traits>
#include <utility>
namespace DV_CONVERTER = KODI::WINDOWING::GBM::DV_CONVERTER;
namespace DV_TRIAL = KODI::WINDOWING::GBM::DV_TRIAL;
using KODI::WINDOWING::GBM::CHDR10PlusOutput;
namespace DV_DISPLAY = KODI::WINDOWING::GBM::DV_DISPLAY;
namespace UTILS = KODI::UTILS;
struct CWinSystemGbm;
using namespace std::chrono_literals;
constexpr int WINDOW_DIALOG_PROGRESS=1, WINDOW_DIALOG_YES_NO=2, TMSG_MEDIA_PLAY=3,TMSG_MEDIA_STOP=4,
  TMSG_CALLBACK=5;
constexpr int LOGINFO=1,LOGWARNING=2,LOGERROR=3;
constexpr auto DV_TRIAL_PATTERN="/test/visible.mkv",HDR10PLUS_TRIAL_PATTERN="/test/plus.mkv",
  DV_PROFILE20_TRIAL_PATTERN="/test/film.mkv",
  DV_CONVERTER_TESTS="local",
  DV_TRIAL_ANSWERS="answers";
struct CSettings {
  static constexpr auto SETTING_VIDEOSCREEN_HADESDV1080="videoscreen.hadesdv1080";
  static constexpr auto SETTING_VIDEOSCREEN_HADESHDR10PLUSDP="videoscreen.hadeshdr10plusdp";
  static constexpr auto SETTING_VIDEOSCREEN_HADESDVTRYDISPLAY="videoscreen.hadesdvtrydisplay";
  static constexpr auto SETTING_VIDEOSCREEN_HADESDVPROFILE20="videoscreen.hadesdvprofile20";
  bool GetSetting(const char*)const{return true;}
  bool GetBool(const char*)const;
  void SetBool(const char*,bool);
};
constexpr auto RASTER=CSettings::SETTING_VIDEOSCREEN_HADESDV1080,PLUS=CSettings::SETTING_VIDEOSCREEN_HADESHDR10PLUSDP,
  TRY=CSettings::SETTING_VIDEOSCREEN_HADESDVTRYDISPLAY,FILM=CSettings::SETTING_VIDEOSCREEN_HADESDVPROFILE20;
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
  bool noChip{},offers{true},off{},native{true},written{true};
  std::map<std::string,bool> on;
  KODI::MESSAGING::ThreadMessageCallback* callback{};
  std::string driver="i915",type="DP",notSent,reason;
  bool plusProperty{true},plusDisplay{true},sent{},refused{};
  int settingReads{},fileReads{},closed{};
  DV_DISPLAY::Signal signal{DV_DISPLAY::Signal::STANDARD};
  std::string answers;
  bool report{},reportEscape{},reportWritten{true};
  int offered{},shown{};
  std::string saved;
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
struct StringUtils {
  template<class... A> static std::string Format(std::string_view text,A&&... a){return std::vformat(text,std::make_format_args(a...));}
};
struct CSysInfo {
  static std::string GetOsPrettyNameWithVersion(){return "LibreELEC Hades 3.0";}
  static std::string GetKernelVersionFull(){return "7.4.0";}
};
struct CHadesPanelActions {
  static std::string SaveReport(const std::string& what,const std::string& text){
    assert(what=="display");
    state.saved=text;
    return state.reportWritten?"/logs/report.txt":"";
  }
};
struct CGUIDialogTextViewer {static void ShowForFile(const std::string& path,bool){assert(path=="/logs/report.txt");++state.shown;}};
using namespace KODI::UTILS;
#include "dolby_reader.inc"
std::unique_ptr<CDisplayInfo> CDisplayInfo::Create(const std::vector<uint8_t>& edid,bool) {
  auto info=std::unique_ptr<CDisplayInfo>(new CDisplayInfo(edid));
  info->m_make="TST";info->m_model="Test TV";
  return info;
}
void CDisplayInfo::DiInfoDeleter::operator()(di_info*) {}
CDisplayInfo::~CDisplayInfo()=default;
// a display with a Dolby Vision block of a version, and QS; its serial number is in its base block, twice
std::shared_ptr<const UTILS::CDisplayInfo> Display(unsigned version,bool qs=true,uint8_t product=0x5b) {
  std::vector<uint8_t> edid(256),data;
  std::fill_n(edid.begin()+1,6,255);
  const std::string serial="SERIAL-4711";
  edid[12]=0x15;edid[13]=0xcd;edid[14]=product;edid[15]=0x07;
  edid[57]=0xff;std::copy(serial.begin(),serial.end(),edid.begin()+59);
  edid[126]=1;
  if(qs)data={0xe2,0,0x40};
  if(version==2)data.insert(data.end(),{0xeb,1,0x46,0xd0,0,0x40,0,3,0,0,0,0});
  else data.insert(data.end(),{0xe9,1,0x46,0xd0,0,uint8_t(version<<5|1),0,0,0,0});
  edid[128]=2;edid[129]=3;edid[130]=4+data.size();
  std::copy(data.begin(),data.end(),edid.begin()+132);
  for(int at:{0,128})edid[at+127]=-std::accumulate(edid.begin()+at,edid.begin()+at+127,0);
  return UTILS::CDisplayInfo::Create(edid,false);
}
bool CSettings::GetBool(const char* id)const{++state.settingReads;return state.on[id];}
struct CLog { template<class... A> static void Log(A...){} };
struct CDetectedProperty {static void DisplayLooked(){}};
namespace XFILE {struct CFile {static bool Exists(const char* p){return (p==DV_TRIAL_PATTERN || p==HDR10PLUS_TRIAL_PATTERN || p==DV_PROFILE20_TRIAL_PATTERN) &&
  state.loaded;}};}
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
  if(t.s=="66616"){
    assert(ms==0 && !state.playing);
    ++state.offered;
    cancel=state.reportEscape;
    return state.report;
  }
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
  std::string Get(uint32_t id)const{return id==66136?"Saved in {0:s}":std::to_string(id);}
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
  mutable std::atomic<int> m_dvDisplayOn{-1},m_dvProfile20On{-1};
  bool m_dvDisabled{};
  std::atomic<bool> m_hdr10PlusDpChoice{},m_dvTryDisplayChoice{};
  mutable std::mutex m_infoLock;
  mutable std::shared_ptr<const UTILS::CDisplayInfo> m_dvInfo=Display(2),m_dvTried,m_dvTriedOf;
  DVBRIDGE::RasterSize m_dvRaster;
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
  std::shared_ptr<const UTILS::CDisplayInfo> DVDisplayInfo()const;
  bool SupportsDVTryDisplayChoice()const;
  void OfferDVDisplayReport(const std::string&);
  const CWinSystemGbm* DisplayInfo()const{return this;}
  bool SupportsHDR10Plus()const{return state.plusDisplay;}
  bool OffersDVRaster1080(const CDRMConnector&)const{return state.offers;}
  bool DVTurnedOff()const{return state.off;}
  bool SupportsNativeDVOutput(bool)const{return state.native;}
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
  return state.win->m_dvTrial==DV_TRIAL::Way::HDR10PLUS_DP?HDR10PLUS_TRIAL_PATTERN:
    state.win->m_dvTrial==DV_TRIAL::Way::PROFILE_20?DV_PROFILE20_TRIAL_PATTERN:DV_TRIAL_PATTERN;
}
#include "converter_methods.inc"
void DuringTrial(){
  // what the trial allows, while it runs and only then
  using DV_TRIAL::Way;
  auto& win=*state.win;
  const Way way=win.m_dvTrial;
  const bool raster=way==Way::RASTER_1080,plus=way==Way::HDR10PLUS_DP,display=way==Way::DISPLAY,
    film=way==Way::PROFILE_20;
  assert(raster || plus || display || film || way==Way::CONVERTER);
  assert(state.trial==(way==Way::CONVERTER));
  assert((!raster || !state.on[RASTER]) && (!plus || !state.on[PLUS])); // a power cut finds the setting off,
  assert((!display || !state.on[TRY]) && (!film || !state.on[FILM]));
  assert((!raster && !plus && !display && !film) || !win.DVTrialKept(way)); // and no answer
  assert(win.DVRasters()==(raster?DVBRIDGE::Rasters::ONLY_1080:DVBRIDGE::Rasters::ONLY_2160));
  assert(win.HDR10PlusSends(win.m_DRM->port)==plus);
  assert(win.DVDisplayInfo()->DolbyVisionTried()==display);
  assert(win.SendsDVProfile20()==film);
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

  // "Dolby Vision for 3D films shown in 2D", with a pattern of its own. expected: on, kept, and sent to this display
  auto film=[&](bool expected,auto setup){
    state={};
    state.noChip=true;state.answer=1000ms;
    const std::string before="profile20 "+B+"\n1080p "+A+"\n";
    state.answers=before;
    CWinSystemGbm win;
    state.win=&win;
    state.onFrame=[&]{win.frame(win.SendsDVProfile20(),false,false,true,false);};
    setup(win);
    TurnOn(FILM);
    assert(win.m_dvTrial==DV_TRIAL::Way::NONE && !state.queued);
    assert(state.on[FILM]==expected);
    assert(state.answers==(expected?before+"profile20 "+A+"\n":before));
    for(const auto& [key,yes]:{std::pair{A,expected},{B,expected},{std::string("0000000000000000"),false}}){
      win.SetDVConverterDisplay("");win.SetDVConverterDisplay(key);
      assert(win.SendsDVProfile20()==yes);
    }
    assert(win.DVRasters()==Rasters::ONLY_2160);
  };
  film(true,[](auto&){}); assert(state.starts==1 && state.questions==1 && state.stops==1 && state.notices==1);
  film(true,[](auto& w){w.m_dvDisabled=true;state.native=false;}); // (one that failed before is tried again)
  film(false,[](auto&){state.yes=false;state.no=true;}); assert(state.stops==1 && state.notices==1);
  film(false,[](auto&){state.yes=false;state.timeout=true;state.answer=15000ms;}); assert(state.stops==1);
  film(false,[](auto&){state.escape=true;}); assert(state.stops==1);
  film(false,[](auto&){state.written=false;}); assert(state.questions==1);
  puts("ok: Dolby Vision for 3D films in 2D is on after a Yes that was kept, and off after a No, no answer or Esc");
  film(false,[](auto&){state.onQuestion=[]{state.connected=false;};}); assert(state.stops==1);
  film(false,[](auto&){state.onQuestion=[]{state.events+=2;};}); assert(state.stops==1);
  film(false,[](auto&){state.onQuestion=[]{state.display="fedcba9876543210";};}); assert(state.stops==1);
  film(false,[](auto&){state.onFrame=[]{};}); assert(state.now==20s && state.stops==1 && state.unavailable==1);
  film(false,[](auto& w){state.onFrame=[&w]{if(state.now==0s)w.NoteDVTrial(false,"mode");};}); assert(state.unavailable==1);
  film(false,[](auto&){state.onQuestion=[]{state.stopping=true;};}); assert(state.notices==0);
  film(false,[](auto&){state.loaded=false;}); assert(!state.playing && !state.questions && !state.stops);
  film(false,[](auto&){state.native=false;}); assert(!state.starts && state.unavailable==1);
  film(false,[](auto&){state.off=true;}); assert(!state.starts && state.unavailable==1);
  film(false,[](auto&){state.playing=true;}); assert(!state.starts && !state.stops && state.unavailable==1);
  film(false,[](auto& w){w.m_dvConverterDisplay=state.display="";}); assert(!state.starts);
  puts("ok: ... and after the cable goes, another display, no frame in 20 s or the end of Kodi; where it cannot be tried "
       "nothing plays");
  {
    // off: the setting is read once for a video, its file never; on, the file once, and turned off while a film
    // plays, that one goes on as it is
    state={};
    state.answers="profile20 "+A+"\n";
    CWinSystemGbm win;
    state.win=&win;
    for(int video=0;video<3;++video){
      win.m_dvProfile20On=-1;
      for(int call=0;call<1000;++call)assert(!win.SendsDVProfile20());
    }
    assert(state.settingReads==3 && state.fileReads==0);
    state.on[FILM]=true;win.m_dvProfile20On=-1;
    for(int call=0;call<1000;++call)assert(win.SendsDVProfile20());
    assert(state.settingReads==4 && state.fileReads==1);
    state.playing=true;
    CSettings().SetBool(FILM,false);
    assert(win.SendsDVProfile20() && state.answers.empty());
    win.m_dvProfile20On=-1;
    assert(!win.SendsDVProfile20());
  }
  puts("ok: 3D films in 2D off, one read of the setting for a video and none of the file");

  // "Try Dolby Vision on this display", whose block is of version 4. expected: on, kept, and taken as Standard
  auto tried=[&](bool expected,auto setup){
    state={};
    state.noChip=true;state.answer=1000ms;
    const std::string before="display "+B+"\n1080p "+A+"\n";
    state.answers=before;
    CWinSystemGbm win;
    state.win=&win;
    win.m_dvInfo=Display(4);win.m_dvTryDisplayChoice=true;
    state.onFrame=[&]{win.frame(win.DVDisplayInfo()->SupportsStandardDolbyVision(),false,false,true,false);};
    setup(win);
    TurnOn(TRY);
    assert(win.m_dvTrial==DV_TRIAL::Way::NONE && !state.queued);
    assert(state.on[TRY]==expected);
    assert(state.answers==(expected?before+"display "+A+"\n":before));
    assert(state.offered==int(expected));
    // what the next video finds: this display, the one that said Yes before, one that nobody asked, a known one
    for(const auto& [key,yes]:{std::pair{A,expected},{B,expected},{std::string("0000000000000000"),false}}){
      const auto raw=win.m_dvInfo=Display(4,true,key[0]);
      win.SetDVConverterDisplay("");win.SetDVConverterDisplay(key);
      const auto info=win.DVDisplayInfo();
      assert(info->DolbyVisionTried()==yes && info->SupportsStandardDolbyVision()==yes);
      assert(yes || info==raw);
      assert(!raw->DolbyVisionTried() && !raw->SupportsStandardDolbyVision() && info->Edid()==raw->Edid());
    }
    win.SetDVConverterDisplay(A);
    win.m_dvInfo=Display(2);
    assert(win.DVDisplayInfo()==win.m_dvInfo);
    win.m_dvInfo=nullptr;
    assert(!win.DVDisplayInfo());
  };
  tried(true,[](auto&){}); assert(state.starts==1 && state.questions==1 && state.stops==1 && state.notices==1);
  tried(false,[](auto&){state.yes=false;state.no=true;}); assert(state.stops==1 && state.notices==1);
  tried(false,[](auto&){state.yes=false;state.timeout=true;state.answer=15000ms;}); assert(state.stops==1);
  tried(false,[](auto&){state.escape=true;}); assert(state.stops==1);
  tried(false,[](auto&){state.written=false;}); assert(state.questions==1);
  puts("ok: Dolby Vision on a display of an unknown block is on after a Yes that was kept, and off after a No, no answer or Esc");
  tried(false,[](auto&){state.onQuestion=[]{state.connected=false;};}); assert(state.stops==1);
  tried(false,[](auto&){state.onQuestion=[]{state.events+=2;};}); assert(state.stops==1);
  tried(false,[](auto&){state.onQuestion=[]{state.display="fedcba9876543210";};}); assert(state.stops==1);
  tried(false,[](auto&){state.onFrame=[]{};}); assert(state.now==20s && state.stops==1 && state.unavailable==1);
  tried(false,[](auto& w){state.onFrame=[&w]{if(state.now==0s)w.NoteDVTrial(false,"rate");};}); assert(state.unavailable==1);
  tried(false,[](auto&){state.onQuestion=[]{state.stopping=true;};}); assert(state.notices==0);
  puts("ok: ... and after the cable goes, another display, no frame in 20 s, or the end of Kodi");
  tried(false,[](auto& w){w.m_dvInfo=Display(2);}); assert(!state.starts && state.unavailable==1);
  tried(false,[](auto& w){w.m_dvInfo=Display(4,false);}); assert(!state.starts && state.unavailable==1);
  tried(false,[](auto& w){w.m_dvTryDisplayChoice=false;}); assert(!state.starts && state.unavailable==1);
  tried(false,[](auto&){state.off=true;}); assert(!state.starts && state.unavailable==1);
  tried(false,[](auto&){state.playing=true;}); assert(!state.starts && !state.stops && state.unavailable==1);
  tried(false,[](auto& w){w.m_dvConverterDisplay=state.display="";}); assert(!state.starts);
  puts("ok: ... and to a known display, one without the RGB range, or an output that cannot, nothing plays");
  {
    state={};
    state.answers="display "+A+"\n";
    CWinSystemGbm win;
    state.win=&win;
    auto videos=[&](int n){
      auto first=win.DVDisplayInfo();
      for(int video=0;video<n;++video){
        win.m_dvDisplayOn=-1;
        for(int call=0;call<1000;++call)assert(win.DVDisplayInfo()==first);
      }
      return first;
    };
    // a display whose block is known, or without one: nothing is read, whatever the setting says
    for(const bool on:{false,true}){
      state.on[TRY]=on;
      for(const unsigned version:{0u,1u,2u}){
        win.m_dvInfo=Display(version);win.m_dvDisplayOn=-1;
        assert(videos(3)==win.m_dvInfo);
      }
    }
    assert(state.settingReads==0 && state.fileReads==0);
    // off, a display of an unknown block: the setting is read once for a video, the file never
    state.on[TRY]=false;
    win.m_dvInfo=Display(4);win.m_dvDisplayOn=0;
    assert(videos(3)==win.m_dvInfo);
    assert(state.settingReads==3 && state.fileReads==0);
    // on: the file once for a video, and one copy of the display for all
    state.on[TRY]=true;win.m_dvDisplayOn=-1;
    assert(videos(3)->DolbyVisionTried());
    assert(state.settingReads==7 && state.fileReads==4);
    // turned off while a video plays: that one goes on as it is, and the next is as before
    state.playing=true;
    CSettings().SetBool(TRY,false);
    assert(state.answers.empty() && win.DVDisplayInfo()->DolbyVisionTried());
    win.m_dvDisplayOn=-1;
    assert(win.DVDisplayInfo()==win.m_dvInfo);
    // with none, at once
    state.playing=false;state.on[TRY]=true;state.answers="display "+A+"\n";win.m_dvDisplayOn=-1;
    assert(win.DVDisplayInfo()->DolbyVisionTried());
    CSettings().SetBool(TRY,false);
    assert(win.DVDisplayInfo()==win.m_dvInfo && !state.callback);
  }
  puts("ok: a known display is asked nothing; off, one read of the setting for a video and none of the file");
  tried(true,[](auto&){state.reportEscape=state.report=true;}); assert(state.saved.empty() && !state.shown && state.notices==1);
  tried(true,[](auto&){state.report=true;state.reportWritten=false;}); assert(!state.shown && state.notices==2);
  tried(true,[](auto&){}); assert(state.saved.empty() && !state.shown && state.notices==1);
  tried(true,[](auto& w){state.report=true;w.m_dvRaster={1920,1080};}); assert(state.shown==1 && state.notices==2);
  // (all that it says: neither of the two serial numbers of the EDID, nor anything of the person)
  assert(state.saved==
    "A display with a Dolby Vision block of an unknown version shows Dolby Vision\n\n"
    "System: LibreELEC Hades 3.0\nGraphics driver: i915, kernel 7.4.0\nDisplay: TST Test TV\n"
    "Sent: Dolby Vision Standard at 1920x1080\n"
    "Seen: the test pattern, with its colours right (the person said Yes)\n"
    "EDID: 256 bytes, 2 blocks; the base block counts 1 extension; blocks: 0 base; 1 CTA rev 3; the Dolby OUI 46 d0 00 "
    "at byte 137 (block 1, at 9); Dolby VSVDB in block 1 at 7: e9 01 46 d0 00 81 00 00 00 00 (version 4 of 10 bytes, "
    "not known)\n");
  puts("ok: the report is offered after a Yes alone, saved and shown only when asked, and says what it says here");
}
