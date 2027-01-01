#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Block a keyboard callback and deliver sleep/wake from the announcement thread."""
from pathlib import Path
import subprocess
import sys
import tempfile

if not __debug__:
    sys.exit("Assertions must be enabled")

base = Path(sys.argv[1]) / "xbmc/platform/linux/input"
source = (base / "LibInputHandler.cpp").read_text()
header = (base / "LibInputHandler.h").read_text()
notify = source[source.index("void CLibInputHandler::Announce("):source.index("bool CLibInputHandler::SetKeymap(")]
loop = source[source.index("void CLibInputHandler::Process()"):source.index("void CLibInputHandler::ProcessEvent(")]
members = header[header.index("  int m_liFd"):header.index("  std::unique_ptr<CLibInputKeyboard>")]
extra = "void ProcessPowerEvents();" if "void ProcessPowerEvents();" in header else ""
if not extra:
    members += "  int m_powerFd{-1};\n"
program = r'''
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <semaphore>
#include <string>
#include <thread>
#include <vector>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <unistd.h>

using namespace std::chrono_literals;
namespace ANNOUNCEMENT { enum AnnouncementFlag { Other=1, System=2 }; }
struct CVariant {};
enum { LOGERROR, LOGWARNING };
struct CLog { template<class... A> static void Log(A&&...){ assert(false); } };
std::atomic<unsigned> locks{0};
struct CountedMutex : std::mutex
{
  void lock() { ++locks; std::mutex::lock(); }
};
struct libinput_event { unsigned id=0; };
struct libinput
{
  int fd;
  std::thread::id owner;
  std::atomic<bool> wrongThread{false};
  unsigned ready=0, delivered=0, cancelled=0;
  libinput_event item;
  std::vector<int> transitions;
  std::binary_semaphore entered{0}, proceed{0}, resumed{0}, complete{0};
  explicit libinput(int input) : fd(input) {}
  void record(int mode)
  {
    if (owner!=std::this_thread::get_id()) wrongThread=true;
    transitions.push_back(mode);
    if (transitions.size()==64) resumed.release();
  }
};
int libinput_dispatch(libinput* li)
{
  li->owner=std::this_thread::get_id();
  eventfd_t n;
  if (eventfd_read(li->fd, &n)==0) li->ready+=n;
  else assert(errno==EAGAIN);
  return 0;
}
libinput_event* libinput_get_event(libinput* li)
{
  if (li->ready==0) return nullptr;
  --li->ready;
  li->item.id=li->delivered+1;
  return &li->item;
}
void libinput_event_destroy(libinput_event* ev) { ev->id=0; }
void libinput_suspend(libinput* li)
{
  assert(li->cancelled==li->transitions.size()/2+1);
  li->record(1);
}
int libinput_resume(libinput* li) { li->record(0); return 0; }

class CLibInputHandler
{
public:
  libinput* m_li;
  @MEMBERS@
  CLibInputHandler* m_keyboard=this;
  void CancelKey() { assert(m_li->owner==std::this_thread::get_id()); ++m_li->cancelled; }
  std::atomic<bool> m_bStop{false};
  void Process();
  @EXTRA@
  void Announce(ANNOUNCEMENT::AnnouncementFlag,const std::string&,const std::string&,const CVariant&);
  void ProcessEvent(libinput_event* ev)
  {
    assert(ev->id==++m_li->delivered);
    if (ev->id==1)
    {
      m_li->entered.release();
      m_li->proceed.acquire();
    }
    if (ev->id==4097)
    {
      m_bStop=true;
      m_li->complete.release();
    }
  }
};
@NOTIFY@
@LOOP@
int main()
{
  for (bool wakeFd : {true,false})
  {
    CLibInputHandler handler;
    handler.m_liFd=eventfd(0,EFD_NONBLOCK|EFD_CLOEXEC);
    assert(handler.m_liFd>=0);
    if (wakeFd)
    {
      handler.m_powerFd=eventfd(0,EFD_NONBLOCK|EFD_CLOEXEC);
      assert(handler.m_powerFd>=0);
    }
    libinput li(handler.m_liFd);
    handler.m_li=&li;
    std::thread owner([&]{handler.Process();});
    assert(eventfd_write(li.fd,1)==0);
    assert(li.entered.try_acquire_for(2s));
    handler.Announce(ANNOUNCEMENT::Other,"","OnSleep",{});
    handler.Announce(ANNOUNCEMENT::System,"","Other",{});
    for (unsigned n=0;n<32;++n)
    {
      handler.Announce(ANNOUNCEMENT::System,"","OnSleep",{});
      handler.Announce(ANNOUNCEMENT::System,"","OnWake",{});
    }
    li.proceed.release();
    assert(li.resumed.try_acquire_for(2s));
    const auto before=locks.load();
    assert(eventfd_write(li.fd,4096)==0);
    assert(li.complete.try_acquire_for(2s));
    owner.join();
    assert(locks.load()==before);
    assert(li.cancelled==32);
    assert(li.delivered==4097 && li.item.id==0 && li.transitions.size()==64);
    for (unsigned i=0;i<64;++i) assert(li.transitions[i]==int(1-i%2));
    close(li.fd);
    if (wakeFd) close(handler.m_powerFd);
    if (li.wrongThread)
    {
      std::puts("FAIL power transition during a blocked keyboard callback");
      return 1;
    }
    std::printf("PASS wake fd %d, 64 ordered transitions, 4097 events, no power locks on input\n",
                int(wakeFd));
  }
}
'''
program = program.replace("@MEMBERS@", members.replace("std::mutex", "CountedMutex"))
program = program.replace("@EXTRA@", extra).replace("@NOTIFY@", notify).replace("@LOOP@", loop)
with tempfile.TemporaryDirectory() as work:
    src = Path(work) / "input.cpp"
    exe = Path(work) / "input"
    src.write_text(program)
    subprocess.run(["g++", "-std=c++20", "-Wall", "-Werror", "-O1", "-pthread",
                    "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                    src, "-o", exe], check=True)
    sys.exit(subprocess.run([exe], timeout=15).returncode)
