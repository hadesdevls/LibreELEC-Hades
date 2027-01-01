#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Exercise the live keyboard and the settings callback with controlled XKB failures."""
from pathlib import Path
import subprocess
import sys
import tempfile

if not __debug__:
    sys.exit("Assertions must be enabled")

root = Path(sys.argv[1]) / "xbmc/platform/linux/input"
source = (root / "LibInputKeyboard.cpp").read_text()
header = (root / "LibInputKeyboard.h").read_text()
settings = (root / "LibInputSettings.cpp").read_text()
handler = (root / "LibInputHandler.cpp").read_text()


def section(text, start, stop):
    begin = text.index(start)
    return text[begin:text.index(stop, begin + len(start))]


# Keep the decision to translate a key, the entire handoff and the repeat path.
# A fake translator makes the first symbol depend on the map and checks its state.
program = r'''
#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>
enum { LOGERROR, LOGDEBUG, LOGWARNING, XKB_KEYMAP_COMPILE_NO_FLAGS, XKB_CONTEXT_NO_FLAGS, XKB_LOG_LEVEL_DEBUG,
  XKB_MOD_NAME_CTRL, XKB_MOD_NAME_ALT, XKB_MOD_NAME_SHIFT, XKB_MOD_NAME_LOGO, XKB_LED_NAME_NUM,
  XKB_LED_NAME_CAPS, XKB_LED_NAME_SCROLL, XBMC_KEYSTROKE };
int xkbLogger;
struct CLog {template<class... A> static void Log(A&&...) {}};
struct xkb_rule_names {const char *rules,*model,*layout,*variant,*options;};
struct xkb_context {};
struct xkb_keymap {std::string name;};
struct xkb_state {xkb_keymap *map;};
struct xkb_compose_table {};
struct xkb_compose_state {};
using xkb_mod_index_t=unsigned;
using xkb_led_index_t=unsigned;
thread_local int fail=0;
xkb_context* xkb_context_new(int){return fail==3 ? nullptr : new xkb_context;}
void xkb_context_set_log_level(xkb_context*,int){}
void xkb_context_set_log_fn(xkb_context*,int*){}
xkb_keymap* xkb_keymap_new_from_names(xkb_context* ctx,xkb_rule_names* n,int){
  assert(ctx);return (fail==1 || std::string(n->layout)=="missing") ? nullptr : new xkb_keymap{n->layout};
}
xkb_state* xkb_state_new(xkb_keymap* map){assert(map);return fail==2 ? nullptr : new xkb_state{map};}
unsigned xkb_keymap_mod_get_index(xkb_keymap* m,int i){return i+10*(m->name=="es");}
unsigned xkb_keymap_led_get_index(xkb_keymap* m,int i){return i+20*(m->name=="es");}
void xkb_context_unref(xkb_context* x){delete x;}
void xkb_keymap_unref(xkb_keymap* x){delete x;}
void xkb_state_unref(xkb_state* x){delete x;}
void xkb_compose_table_unref(xkb_compose_table* x){delete x;}
void xkb_compose_state_unref(xkb_compose_state* x){delete x;}
struct libinput_device {} a;
struct XBMC_keysym { uint32_t scancode,sym; };
struct XBMC_KeyStroke {enum class Phase {DOWN,UP,REPEAT,CANCEL};XBMC_keysym keysym;uint32_t id;Phase phase;};
struct XBMC_Event {int type;XBMC_KeyStroke stroke;};
struct CAppInboundProtocol {
 std::vector<XBMC_KeyStroke> keys;
 void OnEvent(XBMC_Event e) {assert(e.type==XBMC_KEYSTROKE);keys.push_back(e.stroke);}
};
struct CServiceBroker {
 static inline auto port=std::make_shared<CAppInboundProtocol>();
 static auto GetAppPort(){return port;}
};
struct CTimer {
 template<class Callback> explicit CTimer(Callback) {}
 bool armed{};
 void Stop(bool b){assert(b);armed=false;}
 void Start(std::chrono::milliseconds,bool){assert(!armed);armed=true;}
 void RestartAsync(std::chrono::milliseconds){assert(armed);}
};

enum {LIBINPUT_KEY_STATE_PRESSED=1};
int libinput_event_keyboard_get_key_state(bool pressed){return pressed;}
struct CSetting {
  std::string id;
  virtual ~CSetting()=default;
  const std::string& GetId() const{return id;}
};
struct CSettingString : CSetting {
  std::string value;
  const std::string& GetValue() const{return value;}
};
struct CLibInputKeyboard {
  CLibInputKeyboard(const std::string& layout)
    : m_repeatTimer([]{}) {
@START@
    m_repeatData[&a]={400,80};
  }
  bool PrepareKeymap(const std::string&);
  bool SetKeymap(const std::string&);
  void SendKey(libinput_device*,const XBMC_keysym&,bool,bool);
  void KeyRepeatTimeout();
  void CancelKey();
  void RemoveDevice(libinput_device*);
  void ProcessKey(bool e) {
@GUARD@
    assert(m_state->map==m_keymap.get());
    for (int i=0;i<4;++i)
      assert(m_modindex[i]==xkb_keymap_mod_get_index(m_keymap.get(),XKB_MOD_NAME_CTRL+i));
    for (int i=0;i<3;++i)
      assert(m_ledindex[i]==xkb_keymap_led_get_index(m_keymap.get(),XKB_LED_NAME_NUM+i));
    SendKey(&a,{23,m_keymap->name=="es" ? 11u : 10u},pressed,pressed);
  }
@MEMBERS@
};
@MAP@
@SEND@
@REPEAT@
struct CLibInputHandler {
  CLibInputKeyboard *m_keyboard;
  bool PrepareKeymap(const std::string&);
  bool SetKeymap(const std::string&);
};
@HANDLER@
struct CLibInputSettings {
  static constexpr const char* SETTING_INPUT_LIBINPUTKEYBOARDLAYOUT="layout";
  CLibInputHandler *m_libInputHandler;
  bool OnSettingChanging(const std::shared_ptr<const CSetting>&);
  void OnSettingChanged(const std::shared_ptr<const CSetting>&);
};
@SETTINGS@
int main(){
  using Phase=XBMC_KeyStroke::Phase;
  auto& keys=CServiceBroker::port->keys;
  CLibInputKeyboard k("us");
  CLibInputHandler handler{&k};
  CLibInputSettings ui{&handler};
  auto option=std::make_shared<CSettingString>();
  option->id="layout";
  assert(ui.OnSettingChanging(nullptr));
  assert(ui.OnSettingChanging(std::make_shared<CSetting>()));
  auto wrong=std::make_shared<CSetting>();
  wrong->id="layout";
  assert(!ui.OnSettingChanging(wrong));
  for(int fault : {1,2,3}){
    keys.clear();
    k.ProcessKey(true);
    k.KeyRepeatTimeout();
    assert(keys.size()==2 && keys[1].phase==Phase::REPEAT);
    auto old=k.m_state.get();
    option->value="es";
    fail=fault;
    assert(!ui.OnSettingChanging(option));
    fail=0;
    option->value="us";
    assert(ui.OnSettingChanging(option)); // Kodi validates the rollback without committing it.
    k.ProcessKey(false);
    assert(!k.m_repeatTimer.armed && keys.size()==3 && keys.back().phase==Phase::UP);
    assert(keys.front().id==keys.back().id);
    k.ProcessKey(true);
    assert(k.m_state.get()==old && keys.size()==4 && keys.back().keysym.sym==10);
    k.ProcessKey(false);
  }

  // Another callback vetoes the change after validation.
  option->value="es";
  assert(ui.OnSettingChanging(option));
  assert(!k.SetKeymap("other"));
  k.ProcessKey(true);
  assert(keys.back().keysym.sym==10);
  option->value="us";
  assert(ui.OnSettingChanging(option));
  k.ProcessKey(false);
  k.ProcessKey(true);
  assert(keys.back().keysym.sym==10);

  option->value="es";
  assert(ui.OnSettingChanging(option));
  ui.OnSettingChanged(option);
  k.KeyRepeatTimeout();
  k.ProcessKey(false);
  assert(keys.back().keysym.sym==10 && !k.m_repeatTimer.armed);
  k.ProcessKey(true);
  assert(keys.back().keysym.sym==11);
  k.ProcessKey(false);
  assert(!k.SetKeymap("es"));
  for(auto name:{"us","es","us"}){
    option->value=name;
    assert(ui.OnSettingChanging(option));
    ui.OnSettingChanged(option);
  }
  k.ProcessKey(true);
  assert(keys.back().keysym.sym==10);
  k.ProcessKey(false);

  // A saved layout that cannot be loaded at all must remain recoverable.
  CLibInputKeyboard fallback("missing");
  fallback.ProcessKey(true);
  assert(fallback.m_keymap && fallback.m_keymap->name=="us");
  fallback.ProcessKey(false);
  fail=3;
  CLibInputKeyboard offline("es");
  fail=0;
  size_t n=keys.size();
  offline.ProcessKey(true);
  assert(keys.size()==n && offline.m_leds==0);
  assert(offline.PrepareKeymap("es") && offline.SetKeymap("es"));
  offline.ProcessKey(true);
  assert(keys.size()==n+1 && keys.back().keysym.sym==11);
  offline.ProcessKey(false);

  keys.clear();
  std::atomic<bool> go{false};
  std::thread writer([&]{
    while(!go.load()) std::this_thread::yield();
    for(int i=0;i<4096;i++){
      option->value=(i%2) ? "es" : "us";
      fail=i%3==0 ? i%9/3+1 : 0;
      assert(ui.OnSettingChanging(option)==(fail==0));
      if(!fail) ui.OnSettingChanged(option);
    }
    fail=0;
    option->value="es";
    assert(ui.OnSettingChanging(option));
    ui.OnSettingChanged(option);
  });
  go=true;
  for(int i=0;i<4096;i++){
    k.ProcessKey(true);
    k.KeyRepeatTimeout();
    k.ProcessKey(false);
    assert(!k.m_repeatTimer.armed && keys.size()==3);
    for(auto &key:keys)
      assert(key.keysym.sym==keys[0].keysym.sym && key.id==keys[0].id);
    keys.clear();
  }
  writer.join();
  k.ProcessKey(true);
  assert(keys.size()==1 && keys.back().keysym.sym==11);
  k.ProcessKey(false);
  puts("PASS keyboard layout, 3 XKB failures, veto, held key, 4096 changes");
}
'''
start = section(source, "  const auto load = [this]", "  // We do not ship")
start = start[:start.index("  const std::string layout =")] + start[start.index("  if (!load(layout))"):]
for token, value in (
        ("@START@", start),
        ("@MEMBERS@", section(header, "  struct XkbContextDeleter", "\n};")),
        ("@GUARD@", section(source, "  const bool pressed = libinput_event_keyboard_get_key_state(e)",
                            "  const uint32_t evkey")),
        ("@MAP@", section(source, "void CLibInputKeyboard::XkbContextDeleter", "void CLibInputKeyboard::ProcessKey(")),
        ("@SEND@", section(source, "void CLibInputKeyboard::SendKey(", "XBMCKey CLibInputKeyboard::XBMCKeyForKeysym")),
        ("@REPEAT@", section(source, "void CLibInputKeyboard::KeyRepeatTimeout(", "void CLibInputKeyboard::UpdateLeds(")),
        ("@HANDLER@", section(handler, "bool CLibInputHandler::SetKeymap(", "void CLibInputHandler::Start()")),
        ("@SETTINGS@", settings[settings.index("bool CLibInputSettings::OnSettingChanging("):])):
    assert program.count(token) == 1
    if token == "@GUARD@":
        value = "\n".join("  " + line if line else "" for line in value.splitlines())
    program = program.replace(token, value)

with tempfile.TemporaryDirectory() as work:
    src = Path(work) / "layout.cpp"
    exe = Path(work) / "layout"
    src.write_text(program)
    subprocess.run(["g++", "-std=c++20", "-pthread", "-Wall", "-Werror", "-O1",
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                    "-fno-omit-frame-pointer", src, "-o", exe], check=True)
    sys.exit(subprocess.run([exe], timeout=20).returncode)
