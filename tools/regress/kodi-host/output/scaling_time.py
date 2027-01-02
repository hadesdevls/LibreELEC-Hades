#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Exercise the scaler, timer ring and cached view with a controlled GPU clock."""
from pathlib import Path
import sys,re
root=Path(sys.argv[1]).resolve()
G=root/'xbmc/windowing/gbm'
V=root/'xbmc/cores/VideoPlayer/VideoRenderers'
f=(G/'WinSystemGbmGLESContext.cpp').read_text()
h=(G/'WinSystemGbmGLESContext.h').read_text()
d=(V/'DVBridgeGLES.cpp').read_text()
def between(s,a,b):
    i=s.index(a)
    return s[i:s.index(b,i)]
def method(s,name):
    pat=r'^(?:bool|void|int) (?:CWinSystemGbmGLESContext|CDVBridgeGLES)::'+name+r'\(.*?^\}'
    v=re.findall(pat,s,re.M|re.S)
    assert len(v)==1,name
    return re.sub(r'(?:CWinSystemGbmGLESContext|CDVBridgeGLES)::','',v[0])
def emit(s): print(s.replace("std::chrono::steady_clock::now()", "t"))
emit(r'''
#include "xbmc/windowing/gbm/GPUClockRaise.h"
#include "xbmc/windowing/gbm/GpuDisjoint.h"
#include "xbmc/windowing/gbm/DVConvertStep.h"
#include "xbmc/windowing/gbm/DVHalvingChoice.h"
#include "xbmc/windowing/gbm/DVPathChoice.h"
#include "xbmc/utils/Stereo3DVideo.h"
#include "xbmc/cores/VideoPlayer/VideoRenderers/DVConversionWay.h"
#include "xbmc/cores/VideoPlayer/VideoRenderers/PictureExtras.h"
#include "xbmc/cores/VideoPlayer/VideoRenderers/UpscalerChoice.h"
#include <chrono>
#include <array>
#include <atomic>
#include <iostream>
#include <cstdlib>
#include <utility>
using namespace KODI::WINDOWING::GBM;
using namespace std::chrono_literals;
using GLuint=unsigned;
using GLuint64=uint64_t;
constexpr int GL_QUERY_RESULT_AVAILABLE_EXT=1, GL_QUERY_RESULT_EXT=2,GL_TIMESTAMP_EXT=3;
constexpr int LOGINFO=0, AVCOL_TRC_SMPTE2084=1, AVCOL_TRC_ARIB_STD_B67=2;
constexpr int DVBRIDGE_UPSCALE_OFF=0, DVBRIDGE_HDR10_TARGET_HDR10=1;
struct VideoPicture { int iWidth=1920, iHeight=1080, color_transfer=1; };
struct CLog { template<typename... T> static void Log(T&&...) {} };
struct StringUtils { template<typename... T> static std::string Format(T&&...) {return {};} };
enum dvbridge_halving {DVBRIDGE_HALVING_NONE,DVBRIDGE_HALVING_APART,DVBRIDGE_HALVING_IN_READER};
const char* dvbridge_upscale_name(int m){return m?"selected":nullptr;}
namespace DVBRIDGE { unsigned VideoNumber(){return 1;} }
struct CSpecialProtocol { static std::string TranslatePath(const char*){return {};} };
struct CKeptGLState { CKeptGLState(){} };
struct Driver {
  struct {int gpu=1;} gl, *m_gl=&gl;
  struct Shader {int method=0,num_hooks=1;} m_upscaler;
  bool m_renderer=true,fail=false;
  unsigned m_convertSerial=0, loads=0;
  int m_convertAskedWidth=3840,m_convertAskedHeight=2160,m_convertAsked=1;
  bool m_convertDrawn=true,m_convertDrawnNow=true;
  int m_convertPath=1,m_convertRequest=1;
  struct {int view=0;} base; int m_convertAskedEye=0;
  DVBRIDGE::CConversionWay m_convertWay; bool m_convertAtOnce=false; // (kept in a texture)
  bool SameView(int a,int b) {return a==b;}
  void TakeStaleGLErrors(const char*){}
  void dvbridge_render_set_upscaler(bool,Shader*){}
  void dvbridge_upscale_free(Shader* ptr){ptr->method=0;}
  bool dvbridge_upscale_load(Shader* ptr,int,int m,const char*,char*,size_t) {
    ++loads; if(fail)return false;ptr->method=m;return true;
  }
''')
emit(method(d,'SetUpscaler'))
emit("bool reused(unsigned serial, int view=1,int width=3840,int height=2160){")
emit(between(method(d,'PreparePlain'),'  const bool again','  SamplePasses();'))
emit(r'''
  return false;
 }
};
namespace KODI::RENDERING { int OutputFramebuffer(){return 0;} }
struct Window {
  struct {bool enabled=true; int target=1;} m_dvConvertMapping;
  struct {uint32_t n=0;uint32_t Video() const {return n;}} m_hdr10Adapt;
  std::atomic<int64_t> m_hdr10AdaptShownNs{0};
  uint32_t m_hdr10AdaptStatsVideo=UINT32_MAX;
  struct DVTimer {bool upscaled=false;}; std::array<DVTimer,4> m_dvGpuTimers{};
  CGpuDisjoint m_gpuDisjoint;
  CGpuDisjoint::Reader m_hdr10AdaptDisjoint;
  std::chrono::steady_clock::time_point t{1000s};
  std::atomic<int> m_upscaleMethod{0};
  std::atomic<bool> m_upscaleNative{false},m_upscaleDisabled{false};
  bool m_upscaleConfirmOverload=false;
  bool m_conversionCopied=false,m_upscaleRequested=false,m_upscaleSmall=false;
  std::string m_upscaleTold;
  double period=1000.0/60;
  unsigned warnings=0,reads=0,waits=0,marks=0,notices=0;
  bool lost=false;
  std::array<bool,9> available{};
  std::array<GLuint64,9> timestamp{};
  GLuint64 tick=1;
  bool UpscalerUsable()const{return !m_upscaleDisabled;}
  void DisableUpscaler(const char*,bool warn){
   m_upscaleMethod=0;
   if(!m_upscaleDisabled.exchange(true)&&warn) ++warnings;
  }
  void BridgeUpscaler(){}
  // the form of the picture is told to the bridge between the two (3.0: conversion_way_test.cpp, atonce_test.c)
  struct Bridge {bool fresh=true;void SetLinkLevels(float){} void SetConversionTarget(int,bool,int,bool){} bool ConversionDrawnNow()const{return fresh;}
    bool halved=false,asRead=false; void SetHalving(bool on){asRead=on;}
    dvbridge_halving Halving()const{return !halved?DVBRIDGE_HALVING_NONE:asRead?DVBRIDGE_HALVING_IN_READER:DVBRIDGE_HALVING_APART;}}
    m_bridge,*m_dvConvertBridge=&m_bridge;
  struct Layer {unsigned width=3840,height=2160,video=7;} layer;
  int view=0,shiftX=0,shiftY=0;
  // (3.1.1) the levels of the picture's own fidelity: the image's own rule (CDVConvertStep), with the GPU times of this clock
  struct dvbridge_plain {int step=0;} plain;
  CDVConvertStep m_convStep; CDVFrameLoad m_convLoad; CDVConvertStep::Frame m_convStepDrawn;
  CDVHalvingChoice m_halving; CDVHalvingChoice::Pick m_halvingPick;
  KODI::UTILS::STEREO3D::Role m_stereoRole=KODI::UTILS::STEREO3D::Role::NONE;
  struct {bool retried=false;bool Retried(unsigned)const{return retried;}} m_stereoUpload;
  bool m_convUpscaled=false,m_convDrawnNow=false,timers=true;
  int m_stereoLevel=0,lowest=0,convOpen=0; unsigned m_plainStepVideo=0,ladder=0x7,convMarks=0;
  double took=0; int64_t flip=0;
  int GpuTimestampBits()const{return timers?64:0;}
  void ConvTimerCollect(){}
  int ConvStepLevel(uint64_t format,unsigned l,bool own){return m_convStep.Level(format,l,nullptr,own);}
  void ConvTimerMark(bool begin,const CDVConvertStep::Frame& frame,bool own){
    if(!own||convOpen!=(begin?0:1))std::abort();
    convOpen=begin;++convMarks;
    if(!begin&&frame.valid){
      m_halving.Timed(m_halvingPick,took,period);
      m_convStep.Timed(frame,took,period,false,m_halvingPick.Comparing());
    }
  }
  // (the picture of draw() on the screen: late where it took longer than four fifths of its refresh, one in eight)
  void Shown(){
    lowest=std::max(lowest,m_stereoLevel);m_convStep.Committed(m_convStepDrawn);
    flip+=static_cast<int64_t>((took>0.8*period&&convMarks%16==0?2:1)*period*1e6);m_convStep.Flipped(flip,period);
  }
  bool UseLimitedColor(){return false;}
  int GetOutputCodeBits(){return 10;}
  float LinkLevels(){return 0;}
  bool ConversionOfWindow(const Layer&,int,int,int){return true;}
  // what the pictures have besides (KODI::PICTURE_EXTRAS::CMeter, the image's own): sharpened where it is asked for and was
  // not taken back
  KODI::PICTURE_EXTRAS::CMeter m_bridgeExtras;
  unsigned m_bridgeExtrasSerial=0,taken=0;
  bool sharpen=false,late=false;
  bool Sharpened(){
    m_bridgeExtras.Has(false,sharpen&&!m_bridgeExtras.Out(KODI::PICTURE_EXTRAS::Extra::SHARPNESS));
    return m_bridgeExtras.Any();
  }
  void BridgeExtraTaken(KODI::PICTURE_EXTRAS::Extra,const std::string&){
    late=late||m_upscaleDisabled; // (never after the upscaler)
    ++taken;
  }
  // a higher clock of the GPU first (GPUPOWER::CGPUPowerProfile::Waits()): what is answered, and what was told
  KODI::CLOCK_FIRST::Answer clock=KODI::CLOCK_FIRST::Answer::NO;
  unsigned clockAsked=0,clockTold=0,clockBehind=0;double clockLate=-1,clockMs=0;
  KODI::CLOCK_FIRST::Answer ClockFirst(GPUPOWER::PaceReport::From from,bool down,bool behind,double part,double ms){
    if(from!=GPUPOWER::PaceReport::From::UPSCALER)std::abort();
    ++(down?clockAsked:clockTold);clockBehind+=!down&&behind;clockLate=part;clockMs=ms;
    return down?clock:KODI::CLOCK_FIRST::Answer::NO;
  }
  // (3.1) the last picture timed, for the smoothing tried by itself
  unsigned int m_upscaledTimes=0;
  double m_upscaledMs=0;
  KODI::UPSCALER::PaceRun m_upscalePace;
  KODI::CLOCK_FIRST::CHold m_upscaleHold;
  void ConversionTimesDisjoint(){}
  void ConversionPassTimes(bool, std::chrono::steady_clock::time_point){}
  bool GpuDisjointLost(CGpuDisjoint::Reader& r) {
     return m_gpuDisjoint.Lost(r,[&]{++notices;return std::exchange(lost,false);});
  }
  std::string GpuTimerAbsence(){return "none";}
  double DVRefreshPeriodMs(){return period;}
  bool m_glGetQueryObjectuivEXT_ok=true;
  void Ready(GLuint id,int which,GLuint* out){
    if (which!=GL_QUERY_RESULT_AVAILABLE_EXT) std::abort();
    *out=available.at(id);
  }
  void m_glGetQueryObjectui64vEXT(GLuint id,int which,GLuint64* out){
    if(which!=GL_QUERY_RESULT_EXT)std::abort();
    ++reads; if(!available.at(id))++waits;
    *out=timestamp.at(id);
  }
  void m_glQueryCounterEXT(GLuint id,int which){
    if(which!=GL_TIMESTAMP_EXT)std::abort();
    ++marks;timestamp.at(id)=tick;available.at(id)=false;
  }
  Window(){m_bridgeExtras.Start(KODI::PICTURE_EXTRAS::CMeter::Measure::GPU_TIME);unsigned id=1;for(auto& q:m_hdr10AdaptTimers){q.begin=id++;q.end=id++;}}
  void advance(bool ready=true){
    if(ready) available.fill(true);
    m_gpuDisjoint.Frame();
  }
''')
emit(between(h,"  struct Hdr10AdaptStats\n","  void Hdr10AdaptTimerMark("))
emit("Hdr10AdaptStats m_upscaleStats{};")
emit(method(f,"HalvingAsk"))
emit(method(f,"HalvingDrew"))
emit(method(f,"TakeUpscaler"))
emit(method(f,'BridgeExtrasNew'))
emit(method(f,'Hdr10AdaptStatsLog'))
emit(method(f,'UpscaleStatsLog'))
if 'time_point now)' in method(f,'UpscaleStatsLog'):
    emit('void UpscaleStatsLog(bool end) { UpscaleStatsLog(end, t); }')
emit(method(f,'UpscaleTimed'))
emit(method(f,'Hdr10AdaptTimerCollect').replace('!m_glGetQueryObjectuivEXT','!m_glGetQueryObjectuivEXT_ok').replace("m_glGetQueryObjectuivEXT(","Ready("))
one_line=lambda s: re.sub(r',\s+bool',', bool',s)
mark=one_line(method(f,'Hdr10AdaptTimerMark'))
if "bool upscaled," in mark:
    mark=mark.replace('bool adapted, bool upscaled, bool extras)','bool adapted = false, bool upscaled = true, bool extras = false)')
    assert "(bool begin, bool adapted = false, bool upscaled = true, bool extras = false);" in one_line(h)
emit(mark[:mark.index('  if (!m_hdr10AdaptTimersMade)')]+mark[mark.index('  auto& timer ='):])
plain=method(f,'RenderPlainMapping')
emit("void draw(double ms,bool adaptedPicture, bool prepared=true, bool copied=true){")
emit("const bool mapped=prepared; m_dvConvertMapping.enabled=adaptedPicture; const unsigned serial=0; const bool extras=Sharpened();")
emit(between(plain,'  const bool adapted =','  // Hades: the 3D LUT'))
emit("tick+=static_cast<GLuint64>(ms*1e6+0.5);took=ms;(void)drawn;")
emit("const dvbridge_halving halving=m_dvConvertBridge->Halving();")
final=plain[plain.index(';',plain.index('  const bool copied ='))+1:plain.index("  // Hades: the upscaler's shaders failed")]
assert 'Hdr10AdaptTimerMark(false);' in final and 'UpscaleStatsLog(false' in final and 'Hdr10AdaptStatsLog(false' in final

emit(final)
emit(r'''
 }
 void select(int method, bool mapped=true, bool native=false){
    TakeUpscaler(method,method,KODI::UPSCALER::From::HD,{},!mapped&&!native,mapped,nullptr,native,native);
 }
''')
emit(' void poll(bool ready=true){advance(ready); '+('Hdr10AdaptTimerCollect();' if 'void Hdr10AdaptTimerCollect();' in h else 'Hdr10AdaptTimerCollect(m_upscaleStats);')+'}')
emit(r'''
};
''')

emit(r'''
unsigned failures=0,total=0;
void check(bool ok,const char* message){
  ++total;
  if(!ok)++failures;
  std::cout<<(ok?"PASS ":"FAIL ")<<message<<"\n";
}
int main(){
  for(int m=1;m<=7;++m){
    bool ok=KODI::UPSCALER::ShadersRun(m,1920,1080,3840,2160)
        && !KODI::UPSCALER::ShadersRun(m,1920,1080,1920,1080);
    check(ok,("1080p geometry method "+std::to_string(m)).c_str());
  }
  for(bool adapted:{false,true}){
    for(int m=0;m<=7;++m){
      bool ok=true;
      for(int hz:{24,50,60,120})for(double fraction:{0.3,0.84,0.86,1.45}){
        Window w;w.period=1000.0/hz;w.select(m);
        for(int i=0;i<=250;++i){
          w.advance();w.t=std::chrono::steady_clock::time_point(1000s)+40ms*i;
          w.draw(w.period*fraction,adapted);
          if(i==249 && w.warnings)ok=false;
        }
        bool slow=m!=0 && fraction>=0.85;
        if(w.warnings!=unsigned(slow)||w.waits||w.marks!=(adapted||m?502u:0u)||w.reads!=(adapted||m?500u:0u))ok=false;
      }
      check(ok,((adapted?std::string("HDR10 adapted "):std::string("mapped SDR "))+
        "method "+std::to_string(m)+" 4 rates x 4 costs, one timer per draw").c_str());
    }
  }
  // A GPU that is clearly too slow is known from its pictures in a row: the video loses pictures until then. The
  // pictures drawn and the seconds until the scaler stops, a new one every 1/24 s, or when the GPU is done with it.
  for(int hz:{24,60,120}) {
    for(double fraction:{1.5,1.7,2.5,4.0,12.0}) {
      Window w;w.period=1000.0/hz;w.select(3);
      const auto from=w.t;const double cost=w.period*fraction;
      unsigned drawn=0;
      while(!w.warnings && w.t-from<30s) {
        w.advance();w.draw(cost,false);++drawn;
        w.t+=std::chrono::microseconds(static_cast<int64_t>(1000*std::max(cost,1000.0/24)));
      }
      const double seconds=std::chrono::duration<double>(w.t-from).count();
      std::cout<<"too slow: "<<hz<<" Hz, "<<cost<<" ms a picture: "<<(w.warnings?"stopped":"still on")<<" after "
               <<drawn<<" pictures, "<<seconds<<" s\n";
      check(w.warnings==1&&!w.waits&&seconds<8,("stopped early at "+std::to_string(hz)+" Hz, "+
        std::to_string(cost)+" ms").c_str());
    }
  }
  {
    auto draws=[](Window& w,int n,double ms){
      for(int i=0;i<n;++i){w.advance();w.draw(ms,false);w.t+=40ms;}
    };
    Window recovers;recovers.select(3);recovers.period=1000.0/24;
    draws(recovers,26,recovers.period*1.8);draws(recovers,474,recovers.period*0.3);
    check(!recovers.warnings,"a GPU slow for its first 1.9 s of work and fast after it keeps the scaler");
    Window spikes;spikes.select(3);spikes.period=1000.0/60;
    for(int i=0;i<60;++i){draws(spikes,7,40);draws(spikes,60,4);}
    check(!spikes.warnings,"7 slow pictures in a row, again and again, keep the scaler");
    Window twice;twice.select(3);twice.period=20;
    draws(twice,3,900);draws(twice,1,4);draws(twice,4,900);draws(twice,200,4);
    check(!twice.warnings,"long pictures apart are no run");
    Window crosses;crosses.select(3);crosses.period=1000.0/24;
    draws(crosses,230,4);draws(crosses,28,75);
    check(crosses.warnings==1,"a run goes on over the end of a window of 10 s");
  }
  for(unsigned count:{23u,24u}) {
    Window w;w.select(1);w.m_upscaleStats.start=w.t;
    w.m_upscaleStats.mapped=count;w.m_upscaleStats.timed=count;w.period=20;w.m_upscaleStats.gpuSumMs=count*17;
    w.t+=10s;w.UpscaleStatsLog(false);
    check(w.warnings==(count>=24),"boundary at 85 percent, 23 then 24 samples");
  }
  {
    Window w;w.select(1);w.period=0;
    for(int i=0;i<200;++i){w.advance();w.draw(110,false);w.t+=120ms;}
    check(!w.warnings,"unknown refresh never disables");
  }
  {
    Window w;w.select(1);
    for(int i=0;i<40;++i){w.advance(false);w.draw(23,false);w.t+=500ms;}
    check(w.marks==8 && !w.waits && !w.reads && !w.warnings,"ring full does not wait or invent measurements");
  }
  {
    Window w;w.select(1);w.draw(123,false);w.lost=true;w.poll();
    check(!w.m_upscaleStats.timed,"ready on disjoint dropped");
  }
  {
    Window w;w.select(1);w.draw(123,false);w.lost=true;w.poll(false);
    w.draw(5,false);w.poll();
    std::cout<<"disjoint all ready after delay: "<<w.m_upscaleStats.timed<<" times, "<<w.m_upscaleStats.gpuSumMs<<" ms\n";
    check(w.m_upscaleStats.timed==1&&w.m_upscaleStats.gpuSumMs==5&&!w.waits,"late invalid sample dropped, new valid one retained");
  }
  {
    Window w;w.select(1);w.draw(5,false);w.poll(false);w.poll();
    check(w.m_upscaleStats.timed==1&&w.m_upscaleStats.gpuSumMs==5&&!w.waits,"ordinary delayed sample retained");
  }
  {
    Window w;w.select(1);w.draw(5,false);w.poll();w.draw(5,false);w.poll();
    w.select(2);
    check(w.m_upscaleStats.timed==0,"mapped method starts its own window");
  }
  {
    Window w;w.select(1,false);w.draw(100,false);w.select(2,false);w.poll();
    check(!w.m_upscaleStats.timed,"old pending sample kept out of new method");
  }
  {
    Window w;w.select(1);w.advance();w.draw(5,true);
    w.select(0);w.advance();w.draw(5,true);
    check(w.m_hdr10AdaptStats.timed==1&&w.m_hdr10AdaptStats.gpuSumMs==5,"adaptation still measured after scaler removed");
  }
  {
    Window w;w.select(1);w.draw(40,false);w.poll();w.t+=20s;w.select(1);
    check(w.m_upscaleStats.timed==1,"same mapped method keeps history on reconfiguration");
  }
  {
    Window w;w.select(3);w.period=1000.0/60;
    for(int i=0;i<24;++i){w.advance();w.draw(i==0?500:4,false);w.t+=40ms;}
    w.t+=10s;w.advance();w.draw(4,false);
    const bool resumed=!w.warnings && !w.waits && w.reads==48;
    for(int i=0;i<250;++i){w.advance();w.t+=40ms;w.draw(4,false);}
    check(resumed&&!w.warnings&&!w.waits,"one long start followed by 23 fast draws and a pause");
  }
  {
    auto sample=[](Window& w,double peak,double rest){
      auto& s=w.m_upscaleStats;
      s.start=w.t;s.mapped=s.timed=24;s.gpuMaxMs=peak;s.gpuSumMs=rest+peak;
      w.t+=10s;w.UpscaleStatsLog(false);
    };
    Window steady;steady.select(3);steady.period=20;
    sample(steady,600,23*17);
    check(steady.warnings==1,"sustained at threshold even without the largest draw");
    Window twice;twice.select(3);twice.period=20;
    sample(twice,500,23*4);
    bool first=!twice.warnings;
    sample(twice,500,23*4);
    check(first&&twice.warnings==1,"two overloaded windows are conclusive");
    Window pair;pair.select(3);pair.period=20;
    sample(pair,250,250+22*4);
    check(pair.warnings==1,"two equal spikes in the same window are not isolated");
    Window fresh;fresh.select(3);fresh.period=20;
    sample(fresh,500,23*4);
    fresh.select(4);sample(fresh,500,23*4);
    check(!fresh.warnings,"a method change starts with its own evidence");
    Window smooth;smooth.select(2);smooth.period=20;
    sample(smooth,500,23*4);sample(smooth,4,23*4);sample(smooth,500,23*4);
    check(!smooth.warnings,"an ordinary window clears an earlier peak");
    Window slow;slow.select(2);slow.period=20;
    sample(slow,500,23*4);sample(slow,18,23*18);
    check(slow.warnings==1,"a slow window after one peak still stops the scaler");
  }
  // Sharpened too: that goes before the upscaler where the GPU does not keep up with both, and the upscaler is measured
  // again without it
  for(double scaler:{0.5,1.2}) {
    Window w;w.select(3);w.period=1000.0/24;w.sharpen=true;
    unsigned drawn=0,taken=0;
    for(int i=0;i<600;++i){
      w.advance();w.draw(w.period*(scaler+(w.sharpen&&!w.taken?0.6:0.0)),false);w.t+=40ms;++drawn;
      if(w.taken&&!taken)taken=drawn;
    }
    std::cout<<"sharpened, the upscaler alone "<<scaler<<" of a refresh: not sharpened after "<<taken<<" pictures\n";
    // (48 pictures to warm up and a window of 48, at most: ChromaStepDown.h)
    check(w.taken==1&&!w.late&&taken<=96&&w.warnings==(scaler>1)&&!w.waits,
          scaler>1?"sharpened and too slow without it: both go, the sharpening first":
                   "sharpened and fast without it: only the sharpening goes");
  }
  {
    Window w;w.select(3);w.period=1000.0/24;w.sharpen=true;
    for(int i=0;i<600;++i){w.advance();w.draw(w.period*0.6,false);w.t+=40ms;}
    check(!w.taken&&!w.warnings&&w.m_bridgeExtras.Any(),"sharpened and fast: nothing goes");
    auto slow=[&]{auto& s=w.m_upscaleStats;s={};s.start=w.t;s.mapped=s.timed=24;s.gpuMaxMs=50;s.gpuSumMs=24*w.period;
      w.t+=10s;w.UpscaleStatsLog(false);};
    slow();const bool first=w.taken==1&&!w.warnings&&!w.Sharpened();
    slow();
    check(first&&!w.late&&w.taken==1&&w.warnings==1,"the line of every 10 s takes the sharpening back first");
  }
  // The clock of the GPU first: while it is found out whether a higher one does, neither the sharpening nor the
  // upscaler goes
  {
    using KODI::CLOCK_FIRST::Answer;
    auto play=[](Window& w,int n,double part){
      for(int i=0;i<n;++i){w.advance();w.draw(w.period*part,false);w.t+=40ms;}
    };
    for(double part:{0.9,1.6}) {
      Window no;no.select(3);no.period=1000.0/24;unsigned at=0;
      for(unsigned i=1;i<=600&&!at;++i){play(no,1,part);if(no.warnings)at=i;}
      Window w;w.select(3);w.period=1000.0/24;w.clock=Answer::YES;
      play(w,at,part);
      const bool waits=!w.warnings&&w.clockAsked==1&&w.m_upscaleMethod==3;
      play(w,300,0.4);
      check(at&&no.clockAsked==1&&waits&&!w.warnings&&w.clockTold>=6&&w.clockBehind<=at/48+1&&w.clockLate==0,
            "the clock helps: the upscaler stays, and what it takes is told every 48 pictures");
      Window f;f.select(3);f.period=1000.0/24;f.clock=Answer::YES;
      play(f,at,part);f.clock=Answer::NO;
      unsigned more=0;while(!f.warnings&&more<600){play(f,1,part);++more;}
      check(f.warnings==1&&more<=at&&f.clockAsked==2,"the clock does not help: the upscaler goes with the next window");
      Window ever;ever.select(3);ever.period=1000.0/24;ever.clock=Answer::YES;
      unsigned all=0;while(!ever.warnings&&all<9000){play(ever,1,part);++all;}
      check(ever.warnings==1&&ever.clockAsked==17,"it does not wait for ever");
      Window soon;soon.select(3);soon.period=1000.0/24;soon.clock=Answer::ASKED;
      play(soon,at+4,part);const bool still=!soon.warnings&&soon.clockAsked==5;soon.clock=Answer::NO;play(soon,1,part);
      check(still&&soon.warnings==1,"the clock is not known yet: asked with each picture, and it goes with the answer");
    }
    Window w;w.select(3);w.period=1000.0/24;w.sharpen=true;w.clock=Answer::YES;w.Sharpened();
    auto slow=[&]{auto& s=w.m_upscaleStats;s={};s.start=w.t;s.mapped=s.timed=24;s.gpuMaxMs=50;s.gpuSumMs=24*w.period;
      w.t+=10s;w.UpscaleStatsLog(false);};
    slow();const bool kept=!w.taken&&!w.warnings;w.clock=Answer::NO;slow();const bool first=w.taken==1&&!w.warnings&&!w.Sharpened();slow();
    check(kept&&first&&w.warnings==1,"the clock before the sharpening, and that before the upscaler");
    // one long start is no reason for it
    Window one;one.select(3);one.period=20;auto& s=one.m_upscaleStats;
    s.start=one.t;s.mapped=s.timed=24;s.gpuMaxMs=500;s.gpuSumMs=500+23*4;one.t+=10s;one.UpscaleStatsLog(false);
    check(!one.warnings&&one.clockAsked==0,"one long start asks for nothing");
  }
  {
    Driver d;std::string why;
    bool ok=d.SetUpscaler(3,why);d.m_convertSerial=6;
    for (int i=0;i<2000;++i)ok=ok&&d.SetUpscaler(3,why)&&d.reused(6);
    check(ok&&d.loads==1&&!d.reused(7)&&!d.reused(6,2)&&!d.reused(0),"one load across 2000 repeats, view and serial respected");
    ok=d.SetUpscaler(0,why);
    check(ok&&!d.reused(6),"off redraws same paused picture");
    d.m_convertSerial=8;ok=d.SetUpscaler(1,why);
    check(ok&&!d.reused(8),"on redraws same paused picture");
    d.m_convertSerial=9;d.fail=true;ok=d.SetUpscaler(2,why);
    check(!ok&&!d.reused(9),"failed shader change discards previous result");
  }
  // (3.1.1) the fidelity of an HDR10 or HLG picture, lowered where it does not keep up, after what it has besides: a
  // picture at 60 Hz, 14.5 ms of 16.7; the upscaler or the sharpening, 8 ms more; and its levels 1 and 2
  {
    auto film=[](Window& w,int n,double scale=1){
      const double cost[]={14.5,13.7,6.4};
      bool first=true;
      for(int i=0;i<n;++i){
        const bool scaler=w.m_upscaleMethod!=0;
        const bool sharp=w.sharpen&&!w.m_bridgeExtras.Out(KODI::PICTURE_EXTRAS::Extra::SHARPNESS);
        w.advance();w.draw(scale*(cost[std::min(w.m_stereoLevel,2)]+(scaler||sharp?8:0)),false);w.Shown();
        first=first&&!((scaler||sharp)&&w.m_stereoLevel);
        w.t+=16667us;
      }
      return first;
    };
    auto automatic=[](Window& w,bool on=true){w.period=1000.0/60;w.m_convStep.Configure(-1,on);w.m_convStep.Restart();};
    Window slow;automatic(slow);film(slow,1800);
    check(slow.m_stereoLevel==2&&!slow.convOpen,"a picture of HDR10 that does not keep up is drawn at its level 2");
    Window fast;automatic(fast);film(fast,1800,0.3);
    check(fast.lowest==0&&fast.convMarks==3600,"... one that keeps up is timed, and stays at level 0");
    Window scaler;automatic(scaler);scaler.select(3);const bool order=film(scaler,2400);
    check(order&&scaler.warnings==1&&scaler.m_stereoLevel==2,"the upscaler goes before its fidelity");
    Window sharp;automatic(sharp);sharp.sharpen=true;const bool sharpFirst=film(sharp,2400);
    check(sharpFirst&&sharp.taken==1&&sharp.m_stereoLevel==2,"... and so does the sharpening");
    Window as;automatic(as);as.ladder=1;film(as,1800);
    check(!as.lowest&&!as.convMarks,"a picture without levels is not timed for them");
    Window again;automatic(again);again.m_bridge.fresh=false;film(again,1800);
    check(!again.lowest,"a picture shown again says nothing of what one takes");
    Window eye;automatic(eye);eye.m_stereoUpload.retried=true;film(eye,1800);
    check(!eye.lowest,"... nor one whose eyes went to the GPU twice");
    Window never;automatic(never,false);film(never,1800);
    check(!never.lowest,"never lowered where the setting says so");
    // shown at half its size: 14.5 ms through a texture of its own size, and 9 halved as it is read
    auto half=[](Window& w,int n){
      for(int i=0;i<n;++i){w.advance();w.draw(w.m_bridge.asRead?9:14.5,false);w.Shown();w.t+=16667us;}
    };
    Window read;automatic(read);read.m_bridge.halved=true;half(read,1800);
    check(read.m_bridge.asRead&&!read.lowest,"a picture halved as it is read where that is the faster, before its fidelity");
    Window other;automatic(other);other.m_bridge.halved=true;other.select(3);half(other,20);
    check(!other.m_bridge.asRead&&!other.m_halving.Next(other.m_halvingPick.format,0,true).Comparing(),
          "... and not asked while the upscaler draws it");
  }
  std::cout<<"checks="<<total<<" failures="<<failures<<"\n";
  return failures!=0;
}
''')
