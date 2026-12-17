#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Exercise driver notifications before and during PulseAudio monitor teardown."""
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
#include <atomic>
#include <cassert>
#include <cstdio>
#include <memory>
#include <string>
#include <mutex>
#include <thread>
using CCriticalSection = std::recursive_mutex;
struct pa_context {};
struct pa_operation {};
struct pa_threaded_mainloop {};
struct ServerInfoStruct
{
  pa_threaded_mainloop* m_mainloop{};
  bool m_isInfoSet = true;
  std::string m_serverName = "test";
};
using pa_subscription_event_type_t = int;
using pa_subscription_mask_t = int;
enum { PA_SUBSCRIPTION_EVENT_FACILITY_MASK=15, PA_SUBSCRIPTION_EVENT_SINK=0,
       PA_SUBSCRIPTION_EVENT_TYPE_MASK=48, PA_SUBSCRIPTION_EVENT_NEW=0,
       PA_SUBSCRIPTION_EVENT_REMOVE=32, PA_SUBSCRIPTION_EVENT_CHANGE=16,
       PA_SUBSCRIPTION_MASK_SINK=1, LOGDEBUG=0, LOGINFO=1 };
struct CLog { template<class... A> static void Log(A&&...){} };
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
void pa_threaded_mainloop_unlock(pa_threaded_mainloop*){ assert(step++==3); }
void pa_threaded_mainloop_wait(pa_threaded_mainloop*){ assert(false); }
void ServerInfoCallback(){}
void pa_context_get_server_info(pa_context*,void(*)(),ServerInfoStruct*){}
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
void pa_operation_unref(pa_operation*){}
void notify(int event){ callback(&context,event,1,opaque); }
void pa_threaded_mainloop_stop(pa_threaded_mainloop*)
{
  assert(step++==4);
  // One pending callback runs before the mainloop finishes.
  std::thread late([]{ notify(PA_SUBSCRIPTION_EVENT_REMOVE); });
  late.join();
}
void pa_context_disconnect(pa_context*){ assert(step++==5); }
void pa_context_unref(pa_context*){ assert(step++==6); }
void pa_threaded_mainloop_free(pa_threaded_mainloop*){ assert(step++==7); }
@MONITOR@
@CALLBACK@
@LIFETIME@
int main()
{
  {
    available=false;
    CDriverMonitor missing;
    assert(!missing.Start(false));
  }
  assert(step==0);
  available=true;
  for (int i=0; i<32; ++i)
  {
    step=0;
    auto* audio=CServiceBroker::GetActiveAE();
    audio->changes=0;
    auto monitor=std::make_unique<CDriverMonitor>();
    assert(monitor->Start(true) && callback && opaque);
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
  std::puts("PASS 32 subscriptions, 64 device changes, 32 late notifications ignored");
}
'''
code = code.replace("@MONITOR@", section("class CDriverMonitor\n", "//---"))
code = code.replace("@CALLBACK@", section("static void SinkCallback(", "static void SinkChangedCallback("))
code = code.replace("@LIFETIME@", section("CDriverMonitor::~CDriverMonitor()", "/* PulseAudio class"))
with tempfile.TemporaryDirectory() as folder:
    source = Path(folder) / "monitor.cpp"
    out = Path(folder) / "monitor"
    source.write_text(code)
    subprocess.run(["g++", "-std=c++20", "-Wall", "-Werror", "-O1",
                    "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-pthread",
                    source, "-o", out], check=True)
    sys.exit(subprocess.run([out], timeout=15).returncode)
