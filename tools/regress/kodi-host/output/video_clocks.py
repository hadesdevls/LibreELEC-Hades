#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Use the renderer collectors with ready, late, valid and invalid GPU results."""
import sys,re
from pathlib import Path
root=Path(sys.argv[1]); v=root/'xbmc/cores/VideoPlayer/VideoRenderers';g=root/'xbmc/windowing/gbm'
f=(g/'WinSystemGbmGLESContext.cpp').read_text()
lr=(v/'LinuxRendererGLES.cpp').read_text()
print(r'''
#include <array>
#include <iostream>
#include <utility>
#include <cstdint>
using GLuint=unsigned;using GLuint64=uint64_t;
constexpr int GL_QUERY_RESULT_AVAILABLE_EXT=1,GL_QUERY_RESULT_EXT=2;
namespace HADES_SCOPES{enum class FilmFrame{DIRECT};unsigned told=0;void FrameTimed(double,FilmFrame,bool){++told;}}
struct Timer{
 GLuint begin=0,end=0;
 bool pending=false,invalid=false,path=true,layered=false;
 uint64_t load=1;
};
struct Check{
 unsigned valid=0,invalid=0,waits=0;
 bool ready=false;
 double sum=0;
 std::array<Timer,4> slots{};
 unsigned idx=0;
 struct {bool Timing(){return true;}} m_chroma;
 void DVPathUntimed(bool,bool,uint64_t){++invalid;}
 void available(GLuint,int,GLuint* out){*out=ready;}
 void result(GLuint id,int,GLuint64* out){if(!ready)++waits;*out=id*1000000ULL;}
''')
for kind,name,arr in [('DV','DVGpuTimerCollect','dvGpu'),('converted','ConvTimerCollect','conv'),('chroma','ChromaTimerCollect','chroma')]:
    s=lr if kind=='chroma' else f
    i=s.index('::'+name+'(')
    s=s[i:s.index('\n}',i)]
    a=s.index('  for (size_t n = 0;')
    b=s.index('    // (Hades: a higher clock of the GPU first') if kind=='converted' else s.index('    const double ms =')
    invalidate=s.index('  if (disjoint)\n')
    s0=s[invalidate:a]
    assert s0.count('timer.invalid = true;')==1
    s=s0+s[a:b]
    assert s.count('if (!available)')==1 and s.count('finish <= start')==1
    s=s.replace('m_'+arr+'Timers','slots').replace('m_'+arr+'TimerIndex','idx')
    s=s.replace('m_glGetQueryObjectuivEXT(','this->available(').replace('m_glGetQueryObjectui64vEXT(','result(').replace('q.getUiv(','this->available(').replace('q.getUi64v(','result(')
    print('void '+kind+'(bool disjoint){')
    print(s)
    print('++valid; sum+=double(finish-start)/1e6;}}')
print(r'''
};
int main(){
 int errors=0,n=0;
 for(auto fn:{&Check::DV,&Check::converted,&Check::chroma}){
   ++n;
   for(bool delayed:{false,true})for(bool lost:{false,true}){
     Check t;HADES_SCOPES::told=0;
     t.slots[0]={1,99,true};t.idx=1;t.ready=!delayed;
     (t.*fn)(lost);
     t.slots[1]={2,7,true};t.idx=2;t.ready=true;
     (t.*fn)(false);
     bool ok=t.sum==(lost?5:103)&&t.valid==(lost?1u:2u)&&t.waits==0&&t.invalid==unsigned(lost&&n==1)&&HADES_SCOPES::told==(n==2?t.valid:0);
     errors+=!ok;
     std::cout<<(ok?"PASS":"FAIL")<<" path="<<n<<" delayed="<<delayed<<" lost="<<lost<<" total="<<t.sum<<" waits="<<t.waits<<" untimed="<<t.invalid<<"\n";
   }
 }
 if(!errors && n==3)std::cout<<"VIDEO CLOCKS PASSED\n";
 return errors!=0 || n!=3;
}
''')
