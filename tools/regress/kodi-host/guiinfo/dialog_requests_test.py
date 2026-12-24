#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Test Kodi's abortable requests and modal loop with a controlled queue.

Pass the root of a patched Kodi tree. The waiter throws on a missed
notification so the failure can be distinguished from a canceled request.
"""
from pathlib import Path
import subprocess
import sys
import tempfile

if not __debug__:
    sys.exit("Assertions must be enabled")

tree = Path(sys.argv[1]).resolve() / "xbmc"

def between(path,first,last):
    text=(tree/path).read_text()
    start=text.index(first)
    return text[start:text.index(last,start)]
fn=between('messaging/ApplicationMessenger.cpp','int CApplicationMessenger::SendMsgAbortable(', 'int CApplicationMessenger::SendMsg(')
gui=between('guilib/GUIDialog.cpp','void CGUIDialog::Open_Internal(', 'void CGUIDialog::Open(const std::string')
opened=between('guilib/GUIDialog.cpp','void CGUIDialog::Open(bool ', 'void CGUIDialog::Render()')
hdr=between('messaging/ApplicationMessenger.h','int SendMsgAbortable(uint32_t messageId,',');')+');'
request = between("dialogs/GUIDialogSelect.h", "  struct Request\n", "  void Reset();")
select = between("dialogs/GUIDialogSelect.cpp", "bool CGUIDialogSelect::ShowSelection(",
                 "void CGUIDialogSelect::Reset()")
handler = between("guilib/GUIWindowManager.cpp", "  case TMSG_GUI_DIALOG_SELECT:",
                  "  case TMSG_GUI_WINDOW_CLOSE:")
base=r'''
#include "messaging/ThreadMessage.h"
#include <cassert>
#include <functional>
#include <iostream>
#include <thread>
#include <optional>
#include <chrono>
#include <atomic>
#include <future>
#include <stdexcept>
#include <mutex>
using namespace std::chrono_literals;
struct CEvent
{
  std::atomic<bool> flag{false};
  CEvent(bool=true) {}
  bool Signaled() const { return flag.load(); }
  void Set() { flag = true; }
};
namespace XbmcThreads
{
struct CEventGroup
{
  std::vector<CEvent*> events;
  CEventGroup(std::initializer_list<CEvent*> e):events(e){}
  CEvent* wait()
  {
    auto until=std::chrono::steady_clock::now()+350ms;
    do
    {
      for(auto* e:events) if(e->Signaled()) return e;
      std::this_thread::sleep_for(25us);
    }while(std::chrono::steady_clock::now()<until);
    throw std::runtime_error("wait without completion");
  }
};
}
struct CSingleExit { explicit CSingleExit(int) {} };
struct CWinSystemBase { int GetGfxContext() const { return 0; } };
struct CThread
{
  CEvent stop;
  static CThread* GetCurrentThread();
  static auto GetCurrentThreadId() {return std::this_thread::get_id();}
  CEvent& GetStopWaitEvent() {return stop;}
};
CThread worker;
CThread* CThread::GetCurrentThread() { return &worker; }
constexpr int TMSG_GUI_DIALOG_OPEN=1, TMSG_GUI_DIALOG_OK=2, TMSG_GUI_DIALOG_SELECT=5;
constexpr int GUI_MSG_WINDOW_INIT=3, ANIM_TYPE_WINDOW_CLOSE=4;
class CGUIDialog;
namespace KODI::MESSAGING
{
thread_local CEvent* t_stop=nullptr;
struct CApplicationMessenger
{
  std::thread::id m_guiThreadId{std::this_thread::get_id()};
  std::atomic<bool> m_bStop{false};
  std::atomic<ThreadMessage*> pending{nullptr};
  bool refuse=false;
  bool IsProcessThread() const {return std::this_thread::get_id()==m_guiThreadId;}
  int SendMsg(uint32_t,int,int,void*,std::string){return 7;}
  bool Enqueue(ThreadMessage* msg)
  {
    if(refuse) {delete msg;return false;}
    assert(!pending.load());pending=msg;return true;
  }
  std::unique_ptr<ThreadMessage> next()
  {
    auto until=std::chrono::steady_clock::now()+1s;
    do
    {
      if(auto* m=pending.exchange(nullptr)) return std::unique_ptr<ThreadMessage>(m);
      std::this_thread::yield();
    }while(std::chrono::steady_clock::now()<until);
    throw std::runtime_error("no message");
  }
  static bool claim(ThreadMessage& msg){return !msg.claimed->exchange(true);}
  static void cleanup(ThreadMessage& msg){msg.waitEvent->Set();}
  static void done(ThreadMessage& msg){msg.SetResult(1);msg.waitEvent->Set();}
  @HEAD@
};
}
using namespace KODI::MESSAGING;
CApplicationMessenger app;
std::function<void()> loop;
int loops,initializations;
struct WindowManager
{
  bool Initialized(){return true;}
  void RegisterDialog(CGUIDialog*){}
  bool ProcessRenderLoop(bool)
  {
    ++loops;
    if(loop)loop();
    return loops<4;
  }
};
struct GUI
{
  WindowManager windows;
  WindowManager& GetWindowManager(){return windows;}
};
struct CServiceBroker
{
  static CWinSystemBase* GetWinSystem(){static CWinSystemBase win;return &win;}
  static CApplicationMessenger* GetAppMessenger(){return &app;}
  static GUI* GetGUI(){static GUI gui;return &gui;}
};
struct CGUIMessage
{
  CGUIMessage(int,int,int) {}
  void SetStringParam(const std::string&) {}
};
class CGUIDialog
{
public:
  bool m_active=false, m_closing=false, m_windowLoaded=true;
  bool IsAnimating(int) const {return false;}
  void OnMessage(const CGUIMessage&){++initializations;}
  void Close(bool) {m_active=false;}
  void Open_Internal(bool,const std::string&);
  void Open(bool,const std::string& = "");
  @MEMBER@
};
namespace KODI::MESSAGING
{
@FN@
}
@GUI@
@OPENED@
void dispatch(CGUIDialog& d, ThreadMessage& msg)
{
  @DISPATCH@
}
using CFileItemPtr = std::shared_ptr<int>;
using CVariant = std::string;
constexpr int WINDOW_DIALOG_SELECT=42;

struct CGUIDialogSelect : CGUIDialog
{
  @REQUEST@
  struct List
  {
    std::vector<CFileItemPtr> items;
    void AddItems(std::vector<CFileItemPtr>&& next) {items=std::move(next);}
  } list;
  List* m_vecList{&list};
  std::string title, m_countdown;
  std::vector<int> selected;
  bool m_handlingRequest{false}, multiple{false}, details{false}, confirmed{false};
  int timeout{};
  void Reset() {list.items.clear();selected.clear();title.clear();m_countdown.clear();timeout=0;confirmed=false;}
  bool IsDialogRunning() const {return m_active;}
  void SetMultiSelection(bool value) {multiple=value;}
  void SetHeading(const CVariant& value) {title=value;}
  void SetAutoClose(int ms) {timeout=ms;}
  void SetUseDetails(bool value) {details=value;}
  void SetSelected(const std::vector<int>& value) {selected=value;}
  bool IsConfirmed() const {return confirmed;}
  const std::vector<int>& GetSelectedItems() const {return selected;}
};
@SELECT@

struct SelectionQueue
{
  CGUIDialogSelect dialog;
  bool Initialized() const {return true;}
  template<class T> T* GetWindow(int id) {assert(id==WINDOW_DIALOG_SELECT);return &dialog;}

  void deliver(ThreadMessage* pMsg)
  {
    switch (pMsg->dwMessage)
    {
@HANDLER@
    default: assert(false);
    }
    app.cleanup(*pMsg);
  }
};

int main()
{
  int failures=0;
  auto check=[&](bool cond,const char* label)
  {
    std::cout<<(cond?"PASS ":"FAIL ")<<label<<std::endl;
    failures+=!cond;
  };
  auto submit=[&](std::shared_ptr<int> p,CEvent* scope=nullptr)
  {
    worker.stop.flag=false;
    return std::async(std::launch::async,[p=std::move(p),scope]()mutable{
      t_stop=scope;
      return app.SendMsgAbortable(TMSG_GUI_DIALOG_OK,-1,-1,std::move(p),worker.stop);
    });
  };
  auto wait=[](auto& f){try{return f.get();}catch(const std::runtime_error&){return -9;}};
  check(app.SendMsgAbortable(TMSG_GUI_DIALOG_OK,0,0,std::make_shared<int>(0),worker.stop)==7,
        "main thread sends directly");
  app.refuse=true;
  auto rejected=submit(std::make_shared<int>(1));
  check(wait(rejected)==-1,"stop between precheck and enqueue");
  app.refuse=false;
  for(int stage=0;stage<5;++stage)
  {
    CEvent server;
    auto p=std::make_shared<int>(12);
    std::weak_ptr<int> weak=p;
    auto f=submit(std::move(p),stage==3?&server:nullptr);
    auto m=app.next();
    if(stage==0)
    {
      assert(app.claim(*m)); app.done(*m);
      check(wait(f)==1,"normal reply");
    }
    if(stage==1)
    {
      worker.stop.Set();
      check(wait(f)==-1 && !app.claim(*m),"stop before dispatch");
    }
    if(stage==2 || stage==3)
    {
      assert(app.claim(*m));
      (stage==2?worker.stop:server).Set();
      check(wait(f)==-1 && !weak.expired() && *static_cast<int*>(m->lpVoid)==12,
            stage==2?"thread stop after claim":"server stop after claim");
      app.done(*m);
    }
    if(stage==4)
    {
      ThreadMessage a(*m),b; b=std::move(a); ThreadMessage c; c=b;
      ThreadMessage d(std::move(c)); m.reset();
      check(!weak.expired() && app.claim(d),"move and copy retain payload");
      app.done(d);assert(wait(f)==1);
    }
    m.reset();
    check(weak.expired(),"last owner released");
  }
  CGUIDialog d;
  for(int stage=0; stage<4; ++stage)
  {
    worker.stop.flag=false; loops=0; initializations=0; loop=nullptr;
    auto runner=std::async(std::launch::async,[&]{d.Open(true);});
    auto msg=app.next();
    if(stage==0)
    {
      worker.stop.Set(); runner.get();
      check(!app.claim(*msg) && !d.m_active,"dialog stopped before claim");
      continue;
    }
    assert(app.claim(*msg));
    if(stage==1)
    {
      worker.stop.Set(); runner.get();
    }
    if(stage==2)
      loop=[&]{if(loops==1){worker.stop.Set(); runner.get();}};
    if(stage==3)
      loop=[&]{if(loops==2)d.Close(true);};
    dispatch(d,*msg);
    app.done(*msg);
    if(stage==3)runner.get();
    if(stage==1)check(!d.m_active && loops<4,"stop between claim and window init");
    if(stage==2)check(!d.m_active && loops<4,"stop with dialog running");
    if(stage==3)check(initializations==1 && loops==2 && !d.m_active,"fresh dialog on same window");
    if(d.m_active)d.Close(true);
  }
  // A stop already requested by a server must not put another dialog in the queue.
  {
    CEvent server;
    server.Set();
    auto f=submit(std::make_shared<int>(0),&server);
    check(wait(f)==-1 && app.pending.load()==nullptr,"no enqueue for a stopped service");
    delete app.pending.exchange(nullptr);
  }
  // Simulate shutdown after enqueue. Cleanup signals the waiter without a result.
  {
    auto f=submit(std::make_shared<int>(0));
    auto msg=app.next();
    app.cleanup(*msg);
    msg.reset();
    check(wait(f)==-1,"queue cleanup wakes the sender");
  }
  // A second thread asks for the same window and then leaves. It must
  // neither cancel the active dialog nor keep the other waiter running.
  {
    CEvent first,second;
    d.m_active=false; initializations=loops=0;
    auto start=[&](CEvent& stop){
      return std::async(std::launch::async,[&]{
        return app.SendMsgAbortable(TMSG_GUI_DIALOG_OPEN,-1,1,
                                    std::shared_ptr<void>(&d,[](void*){}),stop);
      });
    };
    auto x=start(first);
    auto a=app.next();
    assert(app.claim(*a));
    bool stayed=false;
    loop=[&]{
      if(loops==1){
        auto y=start(second);
        auto b=app.next();
        assert(app.claim(*b));
        second.Set();
        assert(wait(y)==-1);
        dispatch(d,*b);
        app.done(*b);
      }
      if(loops==2){
        stayed=d.m_active;
        d.Close(true);
      }
    };
    dispatch(d,*a);
    app.done(*a);
    check(wait(x)==1&&stayed&&initializations==1&&loops==2&&!d.m_active,
          "the canceled second opening leaves the first one alone");
  }
  // The outer request owns the choice until the GUI has captured its result.
  // Stop either sender at a controlled point in the nested event loop.
  SelectionQueue queue;
  auto& choice=queue.dialog;
  using Request=CGUIDialogSelect::Request;
  auto make=[](bool multi) {
    auto request=std::make_shared<Request>();
    request->heading=multi?"First":"Second";
    request->multiple=request->useDetails=multi;
    request->items.push_back(std::make_shared<int>(multi?10:20));
    request->autoClose=multi?0:500;
    if (multi) request->countdown="{} left";
    if (multi) request->items.push_back(std::make_shared<int>(11));
    request->selected={0};
    return request;
  };
  auto send=[&](std::shared_ptr<Request> request,CEvent& stop) {
    return std::async(std::launch::async,[request=std::move(request),&stop] {
      return app.SendMsgAbortable(TMSG_GUI_DIALOG_SELECT,-1,-1,request,stop);
    });
  };
  for(int stage=0;stage<5;++stage)
  {
    initializations=loops=0;
    CEvent first,second;
    auto outer=make(true);
    auto x=send(outer,first);
    auto a=app.next();
    assert(app.claim(*a));
    if(stage==4)
    {
      first.Set();
      check(wait(x)==-1,"stop a selection before initialization");
      queue.deliver(a.get());
      check(initializations==0&&!choice.m_active,"no dialog for an abandoned request");
      continue;
    }
    loop=[&]{
      if(loops!=1)return;
      if(stage==3)
      {
        first.Set();
        check(wait(x)==-1,"stop a selection in its modal loop");
        return;
      }
      if(stage==2)choice.Close(true);
      auto y=send(make(false),second);
      auto b=app.next();
      assert(app.claim(*b));
      if(stage==1)
      {
        second.Set();
        check(wait(y)==-1,"stop the nested sender");
      }
      queue.deliver(b.get());
      if(stage!=1)check(wait(y)==0,"busy selector declines the second request");
      check(choice.title=="First"&&choice.multiple&&choice.details&&choice.timeout==0&&choice.m_countdown=="{} left"&&
            choice.list.items.size()==2&&*choice.list.items[1]==11&&
            choice.selected==std::vector<int>{0},"retain the choices of the first request");
      choice.confirmed=true;
      choice.selected={1};
      choice.Close(true);
    };
    queue.deliver(a.get());
    if(stage<3)check(wait(x)==1&&outer->selected==std::vector<int>{1},"own answer");
    check(!choice.m_active&&!choice.m_handlingRequest&&initializations==1&&loops<=2,
          "leave the selector reusable");
  }
  loop=nullptr;
  std::cout<<"FAILURES "<<failures<<std::endl;
  return failures!=0;
}
'''
member='std::atomic<bool> m_abandoned{false};'
dispatch='assert(msg.lpVoid==&d); d.Open(msg.param2,msg.strParam);'
if 'DialogAbandoned()' in (tree/'messaging/ThreadMessage.h').read_text():
    member=''
    base=base.replace('void Open_Internal(bool,const std::string&);','void Open_Internal(bool,const std::string&,const std::atomic<bool>*);').replace('void Open(bool,const std::string& = "");','void Open(bool,const std::string& = "",const std::atomic<bool>* = nullptr);')
    dispatch='assert(msg.lpVoid==&d); d.Open(msg.param2,msg.strParam,msg.DialogAbandoned());'
    assert '->Open(pMsg->param2, pMsg->strParam, pMsg->DialogAbandoned())' in (tree/'guilib/GUIWindowManager.cpp').read_text()
for name,code in dict(REQUEST=request,SELECT=select,HANDLER=handler,HEAD=hdr,FN=fn,GUI=gui,OPENED=opened,MEMBER=member,DISPATCH=dispatch).items():
    base=base.replace('@'+name+'@',code)

# Check the full sequence. A successful exit alone does not show that the
# nested callers ran or that both cancellations released their waiters.
expected = [
    "main thread sends directly",
    "stop between precheck and enqueue",
    "normal reply",
    "last owner released",
    "stop before dispatch",
    "last owner released",
    "thread stop after claim",
    "last owner released",
    "server stop after claim",
    "last owner released",
    "move and copy retain payload",
    "last owner released",
    "dialog stopped before claim",
    "stop between claim and window init",
    "stop with dialog running",
    "fresh dialog on same window",
    "no enqueue for a stopped service",
    "queue cleanup wakes the sender",
    "the canceled second opening leaves the first one alone",
]
for nested in ("busy selector declines the second request", "stop the nested sender",
               "busy selector declines the second request"):
    expected.extend([nested, "retain the choices of the first request", "own answer",
                     "leave the selector reusable"])
expected.extend(["stop a selection in its modal loop", "leave the selector reusable",
                 "stop a selection before initialization", "no dialog for an abandoned request"])


def verify(output):
    required = ["PASS " + name for name in expected] + ["FAILURES 0"]
    if output.splitlines() != required:
        raise ValueError("incomplete or unexpected dialog results")
    print(f"PASS {len(expected)} dialog checks including overlapping selections")


with tempfile.TemporaryDirectory() as work:
    source = Path(work) / "dialogs.cpp"
    out = Path(work) / "dialogs"
    source.write_text(base)
    subprocess.run(["g++", "-std=c++20", "-O1", "-fno-omit-frame-pointer",
                    "-Wall", "-Wextra", "-Werror", "-pthread", "-fsanitize=address,undefined",
                    "-I", tree, source, "-o", out], check=True)
    result = subprocess.run([out], stdout=subprocess.PIPE, text=True, timeout=15)
    print(result.stdout, end="", flush=True)
    result.check_returncode()
    verify(result.stdout)
