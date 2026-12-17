# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
from pathlib import Path
import sys
q=Path(sys.argv[1])
d=Path(sys.argv[2])
b=q/'tools/dvbridge'
g=q/'xbmc/windowing/gbm'
f=(g/'WinSystemGbmGLESContext.cpp').read_text()
def block(source,start,end):
    i=source.index(start)
    j=source.index(end,i)
    return source[i:j+len(end)]+'\n'
h=(b/'dvbridge_render.h').read_text()
types=block(h,'struct dvbridge_view {','\n};')+block(h,'struct dvbridge_picture_info {','\n};')
types+=block((b/'dvbridge_upscale.h').read_text(),'enum dvbridge_upscale_method {','\n};')
types+=block((b/'dvbridge_placebo.h').read_text(),'enum dvbridge_hdr10_curve {','\n};')
types+=block((b/'dvbridge_upscale.c').read_text(),'const char *dvbridge_upscale_name(int method)\n{','\n}')
(d/'processing_types.inc').write_text(types)
(d/'processing_method.inc').write_text(block(f,'std::pair<std::string, std::string> CWinSystemGbmGLESContext::VideoProcessing() const','\n}'))
(d/'menu_methods.inc').write_text(''.join(block(f,'void CWinSystemGbmGLESContext::SdrMenus'+name+'(','\n}') for name in ('KeepStep','AskKeep','Revert','Try','Check','End')))
(d/'menu_present.inc').write_text(block(f,'  if (m_sdrMenus && rendered &&','    m_sdrMenusCheck = true;'))
m=(g/'WinSystemGbm.cpp').read_text()
trial=block(m,'void CWinSystemGbm::NoteDVConverterTrial(bool native,','\n}')
trial+=block(m,'void CWinSystemGbm::TestDVConverter()', '\n}')
trial=trial.replace('std::chrono::steady_clock::now()', 'Clock::now()').replace('std::this_thread::sleep_for(', 'Wait(')
(d/'converter_methods.inc').write_text(trial)
frame=block(f,'        if (presented && !m_dvSignalling)','          m_dvSignalling = true;')
(d/'converter_frame.inc').write_text(frame+'        }\n')
c=(b/'dvbridge_render.c').read_text()
(d/'cache_types.inc').write_text(types[:types.index('enum dvbridge_upscale_method')])
(d/'cache_get.inc').write_text(block(c,'const struct dvbridge_picture_info *dvbridge_render_picture_info(', '\n}'))
(d/'cache_write.inc').write_text(block(c[c.index('/* Keep the processing with the pixels'):], '        if (kept < 0)', '        r->hdr10_whole = true;'))
