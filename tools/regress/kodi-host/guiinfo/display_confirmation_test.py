#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Exercise Kodi's confirmed display scope and prompts with a simulated monitor."""
from pathlib import Path
import re
import subprocess as sp
import sys
import tempfile

if not __debug__:
    sys.exit("Assertions must be enabled")

root = Path(sys.argv[1]).resolve() / "xbmc"
def part(txt,start,end):
    beg=txt.index(start)
    return txt[beg:txt.index(end,beg)]
h=(root/'settings/DisplaySettings.h').read_text()
cpp=(root/'settings/DisplaySettings.cpp').read_text()
gfx=(root/'windowing/GraphicContext.cpp').read_text()
t=(root/'settings/test/TestDisplaySettings.cpp').read_text()
scope=part(h,'  class CConfirmedChange','  bool Load')
decl=cpp[cpp.rindex('namespace\n{',0,cpp.index('thread_local unsigned int s_confirmedChangeDepth')):cpp.index('bool CDisplaySettings::OnSettingChanging')]
func=part(cpp,'  if (settingId == CSettings::SETTING_VIDEOSCREEN_SCREENMODE)\n  {\n    RESOLUTION oldRes','  else if (settingId == CSettings::SETTING_VIDEOSCREEN_10BITSURFACES)')
apply=part(gfx,'void CGraphicContext::ApplyVideoResolution','void CGraphicContext::UpdateInternalStateWithResolution')
assert apply.count('CConfirmedChange')==1 and gfx.count("CConfirmedChange")==1
assert re.search(r'const CDisplaySettings::CConfirmedChange confirmed;\s*CServiceBroker::GetGUI\(\)->GetWindowManager\(\).SendMessage\(GUI_MSG_NOTIFY_ALL, 0, 0, GUI_MSG_WINDOW_RESIZE\);\s*}',apply)
assert func.count("IsChangeConfirmed")==2
names=re.findall(r'TEST\(TestDisplaySettings, (\w+)\)',t)
assert len(names)==2
s=r'''
#include <thread>
#include <string>
#include <memory>
#include <cassert>
#include <iostream>
#define TEST(f,n) void n()
#define EXPECT_TRUE(x) assert(x)
#define EXPECT_FALSE(x) assert(!(x))
struct CSettings {enum {SETTING_VIDEOSCREEN_SCREENMODE,SETTING_VIDEOSCREEN_MONITOR};};
using RESOLUTION=int;
constexpr int RES_WINDOW=-1;
struct CSettingString{ std::string GetValue() const{return "display";} };
struct CWinSystemBase{
 enum class ScreenChange{DONE,REFUSED,MOVED,AS_ALWAYS};
 ScreenChange change;
 bool SupportsScreenMove(){return true;}
 unsigned GetScreenId(const std::string&){return 0;}
 void MoveToScreen(unsigned){}
 void UpdateResolutions(){}
 ScreenChange ChangeScreen(const std::string&,bool){return change;}
 CWinSystemBase& GetGfxContext(){return *this;}
 void SetVideoResolution(int,bool){}
} win;
struct CServiceBroker{static CWinSystemBase* GetWinSystem(){return &win;}};
struct CVariant{CVariant(int){} CVariant(const char*){}};
enum class DialogResponse{CHOICE_YES,CHOICE_NO};
int count=0,ms=0;
DialogResponse reply;
namespace HELPERS{
DialogResponse ShowYesNoDialogText(CVariant,CVariant,CVariant,CVariant,int time){
  ms=time; ++count;return reply;
}}
struct CDisplaySettings{
@SCOPE@
 int current=10;
 bool m_resolutionChangeAborted=false;
 int GetCurrentResolution(){return current;}
 int GetResolutionForScreen(){return 11;}
 int GetResolutionFromString(const std::string&){return 11;}
 void SetCurrentResolution(int v,bool){current=v;}
 bool apply(int settingId){
 auto setting=std::make_shared<CSettingString>();
@FUNC@
 return true;
 }
};
@DECL@
@TESTS@
int main(){
@CALL@
 using Change=CWinSystemBase::ScreenChange;
 constexpr int mode=CSettings::SETTING_VIDEOSCREEN_SCREENMODE,monitor=CSettings::SETTING_VIDEOSCREEN_MONITOR;
 for(bool scoped:{false,true})for(bool accept:{false,true}){
   std::unique_ptr<CDisplaySettings::CConfirmedChange> scope;
   if(scoped)scope=std::make_unique<CDisplaySettings::CConfirmedChange>();
   reply=accept?DialogResponse::CHOICE_YES:DialogResponse::CHOICE_NO;
   for(auto action:{Change::MOVED,Change::AS_ALWAYS,Change::DONE,Change::REFUSED}){
     CDisplaySettings screen;
     win.change=action;count=ms=0;
     bool ask=(action==Change::MOVED || (action==Change::AS_ALWAYS&&!scoped));
     bool kept=screen.apply(monitor);
     assert(count==int(ask) && ms==10000*int(ask));
     assert(kept==(action!=Change::REFUSED&&(!ask||accept)));
     if(!kept){
       win.change=Change::MOVED;
       assert(screen.apply(monitor)&&!screen.m_resolutionChangeAborted&&count==int(ask));
     }
   }
   for(int orig:{10,11,RES_WINDOW}){
     CDisplaySettings screen; screen.current=orig;count=ms=0;
     bool ask=!scoped&&orig==10;
     bool kept=screen.apply(mode);
     assert(count==int(ask) && ms==15000*int(ask));
     assert(kept==(!ask||accept));
   }
 }
 assert(!CDisplaySettings::IsChangeConfirmed());
 std::cout<<"PASS nested, independent thread, 16 monitor, 12 mode, reverts"<<std::endl;
}
'''
for k,v in dict(SCOPE=scope,DECL=decl,FUNC=func,TESTS=t[t.index('TEST('):],CALL='\n'.join(x+'();' for x in names)).items():s=s.replace('@'+k+'@',v)
with tempfile.TemporaryDirectory() as work:
    source = Path(work) / "display.cpp"
    out = Path(work) / "display"
    source.write_text(s)
    sp.run(["g++", "-std=c++20", "-O1", "-fno-omit-frame-pointer",
            "-Wall", "-Wextra", "-Werror", "-pthread", "-fsanitize=address,undefined",
            source, "-o", out], check=True)
    sp.run([out], check=True, timeout=15)
