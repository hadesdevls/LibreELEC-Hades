#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Check PulseAudio completion, enumeration, startup and late driver notifications."""
from pathlib import Path
import subprocess
import sys
import tempfile

if not __debug__:
    sys.exit("Assertions must be enabled")

file = Path(sys.argv[1]) / "xbmc/cores/AudioEngine/Sinks/AESinkPULSE.cpp"
src = file.read_text()


def section(start, end):
    begin = src.index(start)
    return src[begin:src.index(end, begin)]


code = r'''
#include <array>
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
enum {LOGDEBUG, LOGINFO, LOGERROR, LOGWARNING, PA_OPERATION_RUNNING, PA_OPERATION_DONE,
      PA_OPERATION_CANCELLED, AE_CH_LAYOUT_2_0=2, AE_DEVTYPE_PCM=5, AE_DEVTYPE_IEC958,
      AE_FMT_RAW, PA_ENCODING_PCM, PA_ENCODING_AC3_IEC61937, PA_ENCODING_DTS_IEC61937,
      PA_ENCODING_EAC3_IEC61937, PA_SINK_HARDWARE=1, PA_SINK_NETWORK=2};
struct CAEStreamInfo { enum { STREAM_TYPE_AC3, STREAM_TYPE_DTSHD_CORE, STREAM_TYPE_DTS_1024,
    STREAM_TYPE_DTS_512, STREAM_TYPE_DTS_2048, STREAM_TYPE_EAC3 }; };
struct CLog { template<typename... Args> static void Log(Args&&...) {} };
enum { PA_CONTEXT_UNCONNECTED,PA_CONTEXT_CONNECTING,PA_CONTEXT_AUTHORIZING,
       PA_CONTEXT_SETTING_NAME,PA_CONTEXT_READY,PA_CONTEXT_FAILED,PA_CONTEXT_TERMINATED,
       PA_STREAM_UNCONNECTED,PA_STREAM_CREATING,PA_STREAM_READY,PA_STREAM_FAILED,PA_STREAM_TERMINATED };
struct pa_context { int state=PA_CONTEXT_READY; };
struct pa_stream { int state; };
int pa_context_get_state(pa_context* c){return c->state;}
int pa_stream_get_state(pa_stream* s){return s->state;}
bool PA_CONTEXT_IS_GOOD(int state){return state>=PA_CONTEXT_CONNECTING && state<=PA_CONTEXT_READY;}
const char* ContextStateToString(int){return "context";}
const char* StreamStateToString(int){return "stream";}
struct pa_operation
{
  int state=PA_OPERATION_RUNNING;
  void (*callback)(pa_operation*,void*)=nullptr;
  void* opaque=nullptr;
  int refs=1;
};
struct pa_threaded_mainloop
{
  int signals=0;
  int waits=0;
  std::function<void()> dispatch;
};
struct pa_channel_map { unsigned channels{}; };
struct pa_format_info { int encoding; };
struct pa_sink_port_info { const char* description; };
struct pa_module_info { const char* name; };
struct pa_sink_info
{
  const char* name="bluez-A";
  const char* description="Headset";
  pa_sink_port_info* active_port=nullptr;
  pa_channel_map channel_map{2};
  unsigned n_formats=0;
  pa_format_info** formats=nullptr;
  int flags=0;
  struct { unsigned rate=48000; } sample_spec;
};
void pa_channel_map_init(pa_channel_map* m){m->channels=0;}
struct StringUtils
{
  static bool Contains(const std::string& s,const std::string& t,bool){return s.find(t)!=std::string::npos;}
  static bool EndsWithNoCase(const std::string& s,const std::string& t){return s.ends_with(t);}
};
struct CAEChannelInfo
{
  unsigned channels;
  CAEChannelInfo(unsigned n=0):channels(n){}
  unsigned Count() const {return channels;}
};
CAEChannelInfo PAChannelToAEChannelMap(pa_channel_map map){return map.channels;}
struct CAEDeviceInfo
{
  std::string m_deviceName,m_displayName,m_displayNameExtra;
  std::vector<int> m_dataFormats,m_sampleRates,m_streamTypes;
  CAEChannelInfo m_channels;
  unsigned m_deviceType=0;
  bool m_wantsIECPassthrough=false;
};
using AEDeviceInfoList=std::vector<CAEDeviceInfo>;
const std::array<int,3> defaultDataFormats{1,2,3},defaultSampleRates{44100,48000,96000};
int pa_operation_get_state(pa_operation* op){assert(op->refs==1);return op->state;}
void pa_operation_unref(pa_operation* op){assert(op->refs--==1);}
void pa_operation_set_state_callback(pa_operation* op,void(*cb)(pa_operation*,void*),void* data)
{
  if (op->state!=PA_OPERATION_RUNNING) return;
  op->callback=cb;
  op->opaque=data;
}
void pa_threaded_mainloop_signal(pa_threaded_mainloop* loop,int wait)
{
  assert(!wait && loop);
  ++loop->signals;
}
void pa_threaded_mainloop_wait(pa_threaded_mainloop* loop)
{
  assert(++loop->waits<4);
  int start=loop->signals;
  std::thread worker([&]{loop->dispatch();});
  worker.join();
  assert(loop->signals==start+1);
}
void finish(pa_operation& op,int state)
{
  assert(op.state==PA_OPERATION_RUNNING);
  op.state=state;
  if (op.callback)op.callback(&op,op.opaque);
  op.callback=nullptr;
  op.opaque=nullptr;
}
#define HAS_PIPEWIRE
struct pa_server_info { const char* server_name; };
enum class Server { Missing, Canceled, NoInfo, NoName, Empty, PipeWire, Ready, Delayed };
Server server;
pa_operation serverOp;
using CCriticalSection = std::recursive_mutex;
using pa_subscription_event_type_t = int;
using pa_subscription_mask_t = int;
enum { PA_SUBSCRIPTION_EVENT_FACILITY_MASK=15, PA_SUBSCRIPTION_EVENT_SINK=0,
       PA_SUBSCRIPTION_EVENT_TYPE_MASK=48, PA_SUBSCRIPTION_EVENT_NEW=0,
       PA_SUBSCRIPTION_EVENT_REMOVE=32, PA_SUBSCRIPTION_EVENT_CHANGE=16,
       PA_SUBSCRIPTION_MASK_SINK=1 };
struct CServiceBroker
{
  int changes=0;
  static CServiceBroker* GetActiveAE(){ static CServiceBroker instance; return &instance; }
  void DeviceCountChange(const std::string& device){ assert(device=="PULSE"); ++changes; }
};
using Callback=void(*)(pa_context*,int,uint32_t,void*);
pa_context context;
pa_threaded_mainloop loop;
Callback callback=nullptr;
void* opaque=nullptr;
int step=0;
bool available=true;
bool SetupContext(const char*,const char*,pa_context** c,pa_threaded_mainloop** l)
{
  if (!available) return false;
  *c=&context;
  *l=&loop;
  return true;
}
void pa_threaded_mainloop_lock(pa_threaded_mainloop*){ assert(step++==0); }
void pa_threaded_mainloop_unlock(pa_threaded_mainloop*)
{
  if (server<Server::Ready)
  {
    assert(step==1 && !callback);
    step=4;
  }
  else
    assert(step++==3);
}
pa_operation* pa_context_get_server_info(pa_context* c,
                                       void(*cb)(pa_context*,const pa_server_info*,void*), void* data)
{
  assert(c==&context && step==1 && !loop.waits);
  if (server==Server::Missing) return nullptr;
  serverOp={};
  loop.dispatch=[=]{
    if (server!=Server::Canceled)
    {
      pa_server_info info{"PulseAudio"};
      if (server==Server::NoName) info.server_name=nullptr;
      if (server==Server::Empty) info.server_name="";
      if (server==Server::PipeWire) info.server_name="pipewire";
      cb(c,server==Server::NoInfo ? nullptr : &info,data);
    }
    finish(serverOp,server==Server::Canceled ? PA_OPERATION_CANCELLED : PA_OPERATION_DONE);
  };
  if (server==Server::Ready) loop.dispatch();
  return &serverOp;
}
void pa_context_set_subscribe_callback(pa_context*,Callback fn,void* data)
{
  assert(step++==1);
  callback=fn;
  opaque=data;
}
pa_operation* pa_context_subscribe(pa_context*,int mask,void*,void*)
{
  assert(step++==2 && mask==PA_SUBSCRIPTION_MASK_SINK);
  return nullptr;
}
void notify(int event){ callback(&context,event,1,opaque); }
void pa_threaded_mainloop_stop(pa_threaded_mainloop*)
{
  assert(step++==4);
  if (server<Server::Ready) return;
  // One pending callback runs before the mainloop finishes.
  std::thread late([]{ notify(PA_SUBSCRIPTION_EVENT_REMOVE); });
  late.join();
}
void pa_context_disconnect(pa_context*){ assert(step++==5); }
void pa_context_unref(pa_context*){ assert(step++==6); }
void pa_threaded_mainloop_free(pa_threaded_mainloop*){ assert(step++==7); }
@MONITOR@
@OPERATIONS@
@CALLBACK@
@LIFETIME@
static void TestOperations()
{
  assert(!WaitForOperation(nullptr,&loop,"not started"));
  for (int state : {PA_OPERATION_DONE,PA_OPERATION_CANCELLED})
    for (int wakes : {-1,0,1,2})
    {
      pa_operation op;
      loop={};
      if (wakes<0) finish(op,state);
      loop.dispatch=[&]{
        if (loop.waits<=wakes)
          pa_threaded_mainloop_signal(&loop,0); // unrelated write notification
        else
          finish(op,state);
      };
      assert(WaitForOperation(&op,&loop,"command")==(state==PA_OPERATION_DONE));
      assert(loop.waits==wakes+1 && op.refs==0 && !op.callback);
    }
  for (int state : {PA_CONTEXT_READY,PA_CONTEXT_FAILED,PA_CONTEXT_TERMINATED,PA_CONTEXT_UNCONNECTED})
    for (bool immediate : {false,true})
    {
      loop={};
      context.state=immediate ? state : PA_CONTEXT_CONNECTING;
      loop.dispatch=[&]{
        context.state=loop.waits==1 ? PA_CONTEXT_AUTHORIZING :
                      loop.waits==2 ? PA_CONTEXT_SETTING_NAME : state;
        pa_threaded_mainloop_signal(&loop,0);
      };
      assert(WaitForContext(&context,&loop)==(state==PA_CONTEXT_READY));
      assert(loop.waits==(immediate ? 0 : 3));
    }
  for (int state : {PA_STREAM_READY,PA_STREAM_FAILED,PA_STREAM_TERMINATED,PA_STREAM_UNCONNECTED})
    for (bool immediate : {false,true})
    {
      loop={};
      pa_stream stream{immediate ? state : PA_STREAM_CREATING};
      loop.dispatch=[&]{
        stream.state=state;
        pa_threaded_mainloop_signal(&loop,0);
      };
      assert(WaitForStream(&stream,&loop)==(state==PA_STREAM_READY));
      assert(loop.waits==(immediate ? 0 : 1));
    }
}

static void TestDevices()
{
  for (int n : {-2,-1,0,1,2,3,4})
    for (bool reverse : {false,true})
    {
      pa_operation op;
      AEDeviceInfoList list;
      SinkInfoStruct info;
      info.list=&list;
      loop={};
      loop.dispatch=[&]{
        if (n>=-1)
        {
          for (int j=0;j<n;++j)
          {
            pa_sink_info sink;
            std::string name="sink-"+std::to_string(reverse ? n-1-j : j);
            sink.name=name.c_str();
            if (j==1) sink.description=nullptr;
            pa_format_info pcm{PA_ENCODING_PCM},ac3{PA_ENCODING_AC3_IEC61937};
            pa_format_info* formats[]={&pcm,&ac3};
            sink.formats=formats;
            sink.n_formats=j==0 ? 2 : 1;
            SinkInfoRequestCallback(nullptr,&sink,0,&info);
          }
          SinkInfoRequestCallback(nullptr,nullptr,n==-1 ? -1 : 1,&info);
        }
        assert(loop.signals==0);
        finish(op,n==-2 ? PA_OPERATION_CANCELLED : PA_OPERATION_DONE);
      };
      assert(WaitForOperation(&op,&loop,"enumerate")==(n!=-2));
      assert(loop.waits==1 && op.refs==0);
      if (n==-2) { assert(list.empty()); continue; }
      assert(list.size()==static_cast<size_t>(n>1 ? n+1 : 1));
      assert(list.front().m_deviceName=="Default");
      assert(list.front().m_displayNameExtra=="Bluetooth Audio (PULSEAUDIO)");
      assert(list.front().m_sampleRates.size()==defaultSampleRates.size());
      for (int j=0;n>1 && j<n;++j)
      {
        const auto& d=list[j+1];
        assert(d.m_deviceName=="sink-"+std::to_string(reverse ? n-1-j : j));
        assert(d.m_displayName==(j==1 ? d.m_deviceName : "Headset"));
        assert(d.m_displayNameExtra==d.m_displayName+" (PULSEAUDIO)");
        assert(d.m_channels.Count()==2 && d.m_wantsIECPassthrough);
        assert(d.m_deviceType==static_cast<unsigned>(j==0 ? AE_DEVTYPE_IEC958 : AE_DEVTYPE_PCM));
      }
    }
  for (int flags : {0,1,2,3})
  {
    SinkInfoStruct info;
    pa_sink_info item;
    item.flags=flags;
    item.name="bluez.a2dp_sink";
    SinkInfoCallback(nullptr,&item,0,&info);
    SinkInfoCallback(nullptr,nullptr,1,&info);
    assert(info.device_found && info.samplerate==48000 && info.map.channels==2);
    assert(info.isBTDevice && info.isHWDevice==bool(flags&1) && info.isNWDevice==bool(flags&2));
  }
  ModuleInfoStruct modules;
  pa_module_info module{"module-allow-passthrough"};
  ModuleInfoCallback(nullptr,nullptr,1,&modules);
  assert(!modules.hasAllowPT);
  ModuleInfoCallback(nullptr,&module,0,&modules);
  assert(modules.hasAllowPT);
}
int main()
{
  TestOperations();
  TestDevices();
  {
    available=false;
    CDriverMonitor missing;
    assert(!missing.Start(false));
  }
  assert(step==0);
  available=true;
  for (Server state : {Server::Missing, Server::Canceled, Server::NoInfo, Server::NoName,
                       Server::Empty, Server::PipeWire})
  {
    step=0;
    loop={};
    server=state;
    {
      CDriverMonitor failed;
      assert(!failed.Start(false));
      assert(step==4 && !callback);
      assert(state==Server::Missing || serverOp.refs==0);
    }
    assert(step==8);
  }
  for (int i=0; i<32; ++i)
  {
    step=0;
    loop={};
    server=i%2==0 ? Server::Ready : Server::Delayed;
    auto* audio=CServiceBroker::GetActiveAE();
    audio->changes=0;
    auto monitor=std::make_unique<CDriverMonitor>();
    assert(monitor->Start(true) && callback && opaque);
    assert(serverOp.refs==0 && loop.waits==i%2);
    std::thread worker([]{
      notify(PA_SUBSCRIPTION_EVENT_NEW);
      notify(PA_SUBSCRIPTION_EVENT_CHANGE);
      notify(PA_SUBSCRIPTION_EVENT_NEW | 2);
      notify(PA_SUBSCRIPTION_EVENT_REMOVE);
    });
    worker.join();
    assert(audio->changes==2);
    if (opaque==monitor.get())
    {
      // Do not call through a pointer to a destructing monitor.
      callback=[](pa_context*,int,uint32_t,void*){};
      std::puts("FAIL the callback depends on the monitor during destruction");
      return 1;
    }
    monitor.reset();
    assert(step==8 && audio->changes==2);
  }
  std::puts("PASS operations and startup, sink lists in both orders, no device, cancellation, server errors");
  std::puts("PASS 32 subscriptions, 64 device changes, 32 late notifications ignored");
}
'''
code = code.replace("@MONITOR@", section("class CDriverMonitor\n", "//---"))
code = code.replace("@OPERATIONS@", section("static bool WaitForOperation(", "static AEChannel PAChannelToAEChannel(")
                    + section("static void ModuleInfoCallback(", "static bool SetupContext("))
code = code.replace("@CALLBACK@", section("static void SinkCallback(", "static void SinkChangedCallback("))
code = code.replace("@LIFETIME@", section("static void CloseContext(", "/* PulseAudio class"))
with tempfile.TemporaryDirectory() as folder:
    source = Path(folder) / "monitor.cpp"
    out = Path(folder) / "monitor"
    source.write_text(code)
    subprocess.run(["g++", "-std=c++20", "-Wall", "-Werror", "-O1",
                    "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-pthread",
                    source, "-o", out], check=True)
    sys.exit(subprocess.run([out], timeout=15).returncode)
