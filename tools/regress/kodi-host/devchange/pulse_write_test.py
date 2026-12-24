#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Run the PulseAudio writer against a clock and output controlled by the test."""
from pathlib import Path
import subprocess
import sys
import tempfile


source = (Path(sys.argv[1]) / "xbmc/cores/AudioEngine/Sinks/AESinkPULSE.cpp").read_text()


def section(first, last):
    begin = source.index(first)
    return source[begin:source.index(last, begin)]


code = r'''
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

enum { LOGERROR, PA_SEEK_RELATIVE, PA_STREAM_READY, PA_STREAM_FAILED, PA_STREAM_TERMINATED };
struct CLog { template<class... T> static void Log(T&&...) {} };
struct CSingleExit {explicit CSingleExit(std::mutex&){}};
using pa_usec_t=uint64_t;
constexpr pa_usec_t PA_USEC_INVALID=~pa_usec_t{0};
constexpr pa_usec_t PA_USEC_PER_SEC=1000000;
struct pa_context {} context;
struct pa_mainloop_api;
struct pa_time_event;
using Alarm=void(*)(pa_mainloop_api*,pa_time_event*,const timeval*,void*);
struct pa_time_event
{
  pa_usec_t due=PA_USEC_INVALID;
  Alarm alarm=nullptr;
  void* data=nullptr;
  bool live=false;
} event;
struct pa_mainloop_api { void (*time_free)(pa_time_event*); };
struct pa_stream
{
  int state=PA_STREAM_READY;
  int64_t space=0;
  int result=0;
  std::vector<uint8_t> written;
} stream;
struct pa_threaded_mainloop
{
  bool held=false;
  bool stopped=false;
  int signals=0;
  int waits=0;
  int alarms=0;
  bool failTimer=false;
  int releases=0;
  int flushes=0;
  pa_usec_t now=100000;
  pa_usec_t reads=0;
  std::function<void()> dispatch;
  std::function<void()> onRelease;
} loop;
struct CAESinkPULSE
{
  pa_context* m_Context=&context;
  pa_stream* m_Stream=&stream;
  pa_threaded_mainloop* m_MainLoop=&loop;
  pa_time_event* m_writeTimer=nullptr;
  bool m_IsAllocated=true, m_IsStreamPaused=false, m_passthrough=false;
  unsigned m_BufferSize=38400, m_BytesPerSecond=192000, m_periodSize=4096;
  size_t m_requestedBytes=0;
  double m_maxLatency=0.2;
  struct {unsigned m_frameSize=4;} m_format;
  std::mutex m_sec;
  void Pause(bool p){assert(!p && !loop.held);m_IsStreamPaused=p;}
  bool WaitForWrite();
  unsigned int AddPackets(uint8_t**,unsigned int,unsigned int);
  static void StreamRequestCallback(pa_stream*,size_t,void*);
  void Deinitialize();
};
void pa_threaded_mainloop_lock(pa_threaded_mainloop* l)
{
  assert(l==&loop && !l->held && !l->stopped);
  l->held=true;
}
void pa_threaded_mainloop_unlock(pa_threaded_mainloop* l)
{
  assert(l==&loop && l->held && event.due==PA_USEC_INVALID);
  l->held=false;
  if (l->onRelease)
  {
    auto pending=std::exchange(l->onRelease,{});
    std::thread worker([&]{
      pa_threaded_mainloop_lock(l);
      pending();
      pa_threaded_mainloop_unlock(l);
    });
    worker.join();
  }
}
void pa_threaded_mainloop_signal(pa_threaded_mainloop* l,int wait)
{
  assert(l==&loop && l->held && !wait);
  ++l->signals;
}
void pa_threaded_mainloop_wait(pa_threaded_mainloop* l)
{
  assert(l==&loop && l->held && event.live && event.due>l->now && event.due!=PA_USEC_INVALID);
  assert(++l->waits<10);
  int signals=l->signals;
  if (l->dispatch) l->dispatch();
  else
  {
    l->now=event.due;
    event.due=PA_USEC_INVALID;
    event.alarm(nullptr,&event,nullptr,event.data);
  }
  assert(l->signals>signals);
}
pa_usec_t pa_rtclock_now(){assert(loop.held);++loop.reads;return loop.now;}
int pa_stream_get_state(pa_stream* s){assert(loop.held && s==&stream);return s->state;}
pa_time_event* pa_context_rttime_new(pa_context* c,pa_usec_t due,Alarm fn,void* data)
{
  assert(c==&context && loop.held && !event.live && due>loop.now);
  ++loop.alarms;
  if (loop.failTimer) return nullptr;
  event={due,fn,data,true};
  return &event;
}
void pa_context_rttime_restart(pa_context* c,pa_time_event* e,pa_usec_t due)
{
  assert(c==&context && loop.held && e==&event && e->live);
  e->due=due;
}
pa_mainloop_api* pa_threaded_mainloop_get_api(pa_threaded_mainloop* l)
{
  assert(l==&loop && l->held);
  static pa_mainloop_api api{[](pa_time_event* e){
    assert(loop.held && e==&event && event.live && event.due==PA_USEC_INVALID);
    ++loop.releases;
    event={};
  }};
  return &api;
}
int pa_stream_write(pa_stream* s,const void* data,size_t length,void*,int offset,int flags)
{
  assert(s==&stream && s->state==PA_STREAM_READY && loop.held && s->space>0);
  assert(!offset && flags==PA_SEEK_RELATIVE && length>0 && length<=4096);
  if (s->result) return s->result;
  const auto* bytes=static_cast<const uint8_t*>(data);
  s->written.insert(s->written.end(),bytes,bytes+length);
  s->space-=static_cast<int64_t>(length);
  return 0;
}
int pa_stream_flush(pa_stream*,void*,void*){assert(loop.held);return ++loop.flushes;}
void WaitForOperation(int,pa_threaded_mainloop*,const char*){}
void pa_threaded_mainloop_stop(pa_threaded_mainloop*){assert(!loop.held && !event.live);loop.stopped=true;}
void pa_threaded_mainloop_free(pa_threaded_mainloop*){assert(loop.stopped);}
void pa_stream_disconnect(pa_stream*){assert(loop.stopped);}
void pa_stream_unref(pa_stream*){}
void pa_context_disconnect(pa_context*){assert(loop.stopped);}
void pa_context_unref(pa_context*){}
@WRITE@
@TEARDOWN@
void refill(CAESinkPULSE& sink,int n)
{
  stream.space+=n;
  assert(loop.held && stream.space>0);
  sink.StreamRequestCallback(&stream,stream.space,&sink);
}
int main()
{
  std::vector<uint8_t> data(16384);
  for (size_t i=0;i<data.size();++i) data[i]=(i*31+i/4096)%251;
  auto* input=data.data();
  for (int n:{2048,4096,8192})
  {
    stream={};loop={};
    CAESinkPULSE sink;
    sink.m_IsStreamPaused=true;
    pa_threaded_mainloop_lock(&loop);
    refill(sink,4096);
    pa_threaded_mainloop_unlock(&loop);
    loop.onRelease=[&]{refill(sink,n);};
    assert(sink.AddPackets(&input,2048,0)==1024 && !sink.m_IsStreamPaused);
    assert(sink.m_requestedBytes==static_cast<size_t>(n));
    for (int j=0;j<n;j+=2048)
      assert(sink.AddPackets(&input,512,1024+j/4)==512);
    assert(!sink.m_requestedBytes && stream.space==0 && stream.written.size()==4096u+n);
    assert(std::equal(stream.written.begin(),stream.written.end(),data.begin()));
    assert(!loop.waits && !loop.alarms && !loop.reads);
    sink.Deinitialize();
    assert(!loop.releases && loop.flushes==1);
  }

  for (int end:{PA_STREAM_READY,PA_STREAM_FAILED,PA_STREAM_TERMINATED})
  {
    stream={};loop={};
    CAESinkPULSE sink;
    assert(!sink.AddPackets(&input,0,0) && !loop.alarms);
    assert(!sink.AddPackets(&input,512,0));
    assert(loop.now==300000 && loop.waits==1 && !loop.held && stream.written.empty());
    sink.m_BufferSize=76800;
    const auto limit=loop.now+400000;
    loop.dispatch=[&]{
      assert(event.due==limit);
      loop.now+=1000;
      if (loop.waits==4) refill(sink,4096);
      if (loop.waits==4) stream.state=end;
      pa_threaded_mainloop_signal(&loop,0);
    };
    auto frames=sink.AddPackets(&input,512,7);
    assert(loop.alarms==1 && loop.waits==4 && !loop.held);
    if (end==PA_STREAM_READY)
    {
      assert(frames==512 && stream.written.size()==2048);
      assert(std::equal(stream.written.begin(),stream.written.end(),data.begin()+28));
      stream.result=-1;
      assert(!sink.AddPackets(&input,512,7) && sink.m_requestedBytes==2048);
      stream.result=0;
      assert(sink.AddPackets(&input,512,7)==512 && !sink.m_requestedBytes);
      loop.dispatch={};
      const auto before=loop.now;
      assert(!sink.AddPackets(&input,512,7) && loop.now-before==400000);
    }
    else
    {
      assert(!frames && stream.written.empty());
      assert(!sink.AddPackets(&input,512,0) && loop.waits==4 && stream.written.empty());
    }
    sink.Deinitialize();
    assert(loop.releases==1 && !event.live && !sink.m_writeTimer && !sink.m_requestedBytes);
    assert(!sink.AddPackets(&input,512,0));
  }

  {
    loop={};stream={};
    CAESinkPULSE packet;
    pa_threaded_mainloop_lock(&loop);
    refill(packet,256);
    pa_threaded_mainloop_unlock(&loop);
    assert(packet.AddPackets(&input,1024,0)==1024);
    assert(!packet.m_requestedBytes && stream.written.size()==4096);
    assert(!packet.AddPackets(&input,1024,0) && loop.waits==1);
    packet.Deinitialize();
  }
  loop={};stream={};
  CAESinkPULSE sink;
  loop.failTimer=true;
  assert(!sink.AddPackets(&input,512,0) && !loop.held && !loop.waits && !event.live);
  sink.Deinitialize();
  std::puts("PASS pending writes, packet boundaries, deadlines, terminal states and teardown");
}
'''
code = code.replace("@WRITE@", section("void CAESinkPULSE::StreamRequestCallback(",
                                        "void CAESinkPULSE::Drain("))
code = code.replace("@TEARDOWN@", section("void CAESinkPULSE::Deinitialize(",
                                           "void CAESinkPULSE::GetDelay("))
with tempfile.TemporaryDirectory() as folder:
    unit = Path(folder) / "writer.cpp"
    out = Path(folder) / "writer"
    unit.write_text(code)
    subprocess.run(["g++", "-std=c++20", "-Wall", "-Werror", "-O1", "-pthread",
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                    "-fno-omit-frame-pointer", unit, "-o", out], check=True)
    sys.exit(subprocess.run([out], timeout=15).returncode)
