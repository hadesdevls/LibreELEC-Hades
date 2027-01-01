#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Drive Kodi's physical key path across dialog changes without a display."""
from pathlib import Path
import subprocess
import sys
import tempfile

if not __debug__:
    sys.exit("Assertions must be enabled")

root = Path(sys.argv[1]) / "xbmc"
events = (root / "windowing/XBMC_events.h").read_text()
producer = (root / "platform/linux/input/LibInputKeyboard.cpp").read_text()
consumer = (root / "input/InputManager.cpp").read_text()
windows = (root / "guilib/GUIWindowManager.cpp").read_text()


def section(text, start, end):
    left = text.index(start)
    return text[left:text.index(end, left + len(start))]


assert "OnKeyStroke(newEvent.stroke);" in consumer
assert "if (staleConfirmation(action) || g_application.OnAction(action))" in consumer
assert "return staleConfirmation(action) || ExecuteInputAction(action);" in consumer
assert "dialog->IsModalDialog() && m_mapWindows.contains(dialog->GetID())" in windows
for marker in ("void CGUIWindowManager::RegisterDialog(", "void CGUIWindowManager::RemoveDialog(",
               "void CGUIWindowManager::PreviousWindow(", "void CGUIWindowManager::ActivateWindow_Internal("):
    assert "++m_inputActivation;" in section(windows, marker, "\n}")

program = r'''
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <map>
#include <memory>
#include <vector>

struct XBMC_keysym { uint32_t scancode, sym; };
@STROKE@
enum { XBMC_KEYSTROKE, LOGDEBUG, ACTION_SELECT_ITEM, ACTION_ENTER, NAV, LONG, VOLUME };
struct XBMC_Event { int type; XBMC_KeyStroke stroke; };
struct CLog { template<class... T> static void Log(T&&...) {} };
struct CAppInboundProtocol {
  std::deque<XBMC_KeyStroke> queue;
  void OnEvent(const XBMC_Event& e) { assert(e.type==XBMC_KEYSTROKE); queue.push_back(e.stroke); }
};
struct GUI {
  uint64_t epoch{1};
  GUI& GetWindowManager() {return *this;}
  uint64_t GetInputActivation() const {return epoch;}
  int GetActiveWindowOrDialog() const {return 1;}
} gui;
struct CServiceBroker {
  static inline auto port=std::make_shared<CAppInboundProtocol>();
  static auto GetAppPort(){return port;}
  static GUI* GetGUI(){return &gui;}
};
struct libinput_device {} a,b;
struct CLibInputKeyboard {
  uint32_t m_nextPress{};
  libinput_device* m_pressedDevice{};
  XBMC_Event m_repeatEvent{};
  std::map<libinput_device*,std::vector<int>> m_repeatData{{&a,{400,80}},{&b,{400,80}}};
  int m_repeatRate{};
  struct Timer {
    bool armed{};
    void Stop(bool wait){assert(wait);armed=false;}
    void Start(std::chrono::milliseconds,bool){assert(!armed);armed=true;}
    void RestartAsync(std::chrono::milliseconds){assert(armed);}
  } m_repeatTimer;
  void SendKey(libinput_device*,const XBMC_keysym&,bool,bool);
  void KeyRepeatTimeout();
  void CancelKey();
  void RemoveDevice(libinput_device*);
};
@SEND@
@REPEAT@
constexpr uint32_t KEY_INVALID=0xffff;
struct CKey {
  static constexpr uint32_t MODIFIER_LONG=0x01000000;
  uint32_t code{KEY_INVALID};
  void Reset(){code=KEY_INVALID;}
  bool GetFromEventServer() const {return false;}
  uint32_t GetButtonCode() const {return code;}
};
struct CAction {
  int id;
  int GetID() const {return id;}
};
constexpr uint32_t OK=10, F8=11, ARROW=12, VOL=13;
struct CInputManager {
  CKey m_LastKey,m_pendingKey;
  uint32_t m_pressId{};
  uint64_t m_pressActivation{};
  struct Keyboard {
    bool held{};
    void ProcessKeyUp(){held=false;}
    void ProcessKeyDown(XBMC_keysym&){}
    CKey TranslateKey(XBMC_keysym& key){return {key.sym|(held ? CKey::MODIFIER_LONG:0)};}
  } m_Keyboard;
  struct Handler {
    unsigned presses{}, releases{};
    bool OnKeyPress(const CKey&){++presses;return false;}
    void OnKeyRelease(const CKey&){++releases;}
  } handler;
  std::vector<Handler*> m_keyboardHandlers{&handler};
  struct Translator {
    bool HasLongpressMapping(int,const CKey& key){return (key.code & ~CKey::MODIFIER_LONG)==OK;}
  } translator;
  Translator* m_buttonTranslator=&translator;
  std::vector<int> actions;
  int mapped{ACTION_SELECT_ITEM};
  bool OnKey(const CKey&,uint32_t=0);
  void OnKeyStroke(XBMC_KeyStroke&);
  bool HandleKey(const CKey&,uint64_t=0);
  void drain(){
    auto& q=CServiceBroker::port->queue;
    while(!q.empty()){auto event=q.front();q.pop_front();OnKeyStroke(event);}
  }
};
@CONSUME@
  const auto code=key.code & ~CKey::MODIFIER_LONG;
  CAction action{code==ARROW ? NAV : code==VOL ? VOLUME :
                 code==OK && code!=key.code ? LONG : mapped};
  if(!staleConfirmation(action))actions.push_back(action.id);
  return true;
}

int main()
{
  CInputManager input;
  CLibInputKeyboard keyboard;
  auto press=[&](uint32_t key){keyboard.SendKey(&a,{key,key},true,true);input.drain();};
  auto up=[&](uint32_t key){keyboard.SendKey(&a,{key,key},false,false);input.drain();};
  auto repeat=[&]{keyboard.KeyRepeatTimeout();input.drain();};
  auto expect=[&](std::vector<int> expected){assert(input.actions==expected);input.actions.clear();};
  press(OK);++gui.epoch;up(OK);expect({});
  press(OK);up(ARROW);
  keyboard.SendKey(&b,{OK,OK},false,false);input.drain();
  assert(keyboard.m_repeatTimer.armed && input.handler.releases==3);expect({});
  keyboard.SendKey(&a,{OK,F8},false,false);input.drain();expect({ACTION_SELECT_ITEM});
  for(int mapping : {ACTION_SELECT_ITEM,ACTION_ENTER}) {
    input.mapped=mapping;
    press(F8);++gui.epoch;repeat();
    auto old=keyboard.m_repeatEvent;
    up(F8);
    const auto before=input.handler.presses;
    CServiceBroker::port->OnEvent(old);input.drain();expect({mapping});
    assert(input.handler.presses==before);
    press(F8);up(F8);expect({mapping});
  }
  press(ARROW);++gui.epoch;repeat();up(ARROW);expect({NAV,NAV});
  press(VOL);++gui.epoch;repeat();up(VOL);expect({VOLUME,VOLUME});
  press(OK);input.m_Keyboard.held=true;repeat();repeat();expect({LONG});
  press(OK);up(OK);expect({ACTION_ENTER});
  press(OK);keyboard.CancelKey();input.drain();up(OK);expect({});
  press(OK);keyboard.RemoveDevice(&b);input.drain();assert(keyboard.m_repeatTimer.armed);
  keyboard.RemoveDevice(&a);input.drain();assert(!keyboard.m_repeatTimer.armed);expect({});
  assert(keyboard.m_repeatData.empty());
  std::puts("PASS key release, repeats, remapping, hold, suspend and two devices");
}
'''
program = program.replace("@STROKE@", section(events, "struct XBMC_KeyStroke", "\n};") + "\n};")
program = program.replace("@SEND@", section(producer, "void CLibInputKeyboard::SendKey(",
                                            "XBMCKey CLibInputKeyboard::XBMCKeyForKeysym"))
program = program.replace("@REPEAT@", section(producer, "void CLibInputKeyboard::KeyRepeatTimeout()",
                                              "void CLibInputKeyboard::UpdateLeds("))
program = program.replace("@CONSUME@", section(consumer, "void CInputManager::OnKeyStroke(",
                                               "  // Turn the mouse off, as we"))
with tempfile.TemporaryDirectory() as work:
    src = Path(work) / "stroke.cpp"
    exe = Path(work) / "stroke"
    src.write_text(program)
    subprocess.run(["g++", "-std=c++20", "-Wall", "-Werror", "-O1", "-fsanitize=address,undefined",
                    "-fno-sanitize-recover=all", "-fno-omit-frame-pointer", src, "-o", exe], check=True)
    sys.exit(subprocess.run([exe], timeout=15).returncode)
