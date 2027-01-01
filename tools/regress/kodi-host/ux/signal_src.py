# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# signal_src.py <Kodi tree>: in the source (the window system of the player information needs a display), what the
# player information says the display is told (hades.out.signal, the Signal row of "Your TV") where the connector has
# no HDR_OUTPUT_METADATA (issue #55: the HDMI port of an HD 630 with "HDR over HDMI on Intel graphics" off). Such
# a connector cannot send the HDR InfoFrame at all, so the display is told SDR, as the projector is fed; it said "not
# known". Native Dolby Vision keeps "dv". The sentence is given whether the connector names the kernel option of that
# setting (SummaryInput::hdrGmpOffered). Prints FAIL lines and SIGNAL-SRC PASSED or FAILED (n) last.
import os
import re
import sys

K = sys.argv[1]
fails = []


def need(cond, text):
    if not cond:
        fails.append(text)
        print('FAIL: ' + text)


src = open(os.path.join(K, 'xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp'), encoding='utf-8').read()
at = src.find('if (const auto hdr = value("HDR_OUTPUT_METADATA"))')
need(at >= 0, 'the player information reads HDR_OUTPUT_METADATA of the connector')
block = src[at:src.find('// Hades: HDR10+ (SetHDR10Plus()).', at)] if at >= 0 else ''
need(re.search(r'\n      \}\n      else if \(!native\)\n        info\["hades\.out\.signal"\] = "sdr";\n\s*$', block)
     is not None, 'a connector without that property: the display is told SDR, unless it is native Dolby Vision')
# A failed read of a nonzero blob means the signal is unknown, even for a display also playing SDR.
prior = block.split('drmModeGetPropertyBlob(', 1)[0]
need('      {"hades.out.signal", ""},' in src and
     prior.count('info["hades.out.signal"] = "sdr";') == 1 and
     re.search(r'if \(!native && \*hdr == 0\)\s+info\["hades\.out\.signal"\] = "sdr";', prior) is not None,
     'only a zero HDR property implies SDR before the blob is read')
before = src[max(0, at - 900):at]
need(re.search(r'if \(native\)\n\s+info\["hades\.out\.signal"\] = "dv";', before) is not None,
     'native Dolby Vision is said first, as before')
# (3.1) an SDR video that goes out in Dolby Vision: the connector has no HDR metadata in the transport either
tail = src[at:at + 9000]
own = re.search(r'const bool sdrInDV = !native && !tunnel && m_dvMenusSdr;\n\s+if \(sdrInDV\)\n\s+\{\n\s+info\["hades\.out\.signal"\] = "dv";', tail)
need(own is not None and own.start() > tail.find('else if (!native)\n        info["hades.out.signal"] = "sdr";') and
     own.start() < tail.find('asked.signal = info["hades.out.signal"];'),
     'an SDR video in Dolby Vision: the display is told Dolby Vision, before it is held against what the driver says')
need('const bool ordinary = !native && !tunnel && !sdrInDV;' in tail,
     '... and the colour and the range that the driver says there are those of what carries it')
need('elsewhere\n      // it is not known' not in before and 'elsewhere it is not known' not in before,
     'no "not known" for a connector without that property (the rule before)')
need(re.search(r'input\.hdrGmpOffered = OffersBootOption\(CSettings::SETTING_VIDEOSCREEN_HADESHDRGMP\);', src)
     is not None, 'the sentence is told whether the connector names the kernel option of the Intel setting')
feed = src[src.find('// Hades: the kind of signal, for the picture mode of a projector'):]
need(re.search(r'output\.empty\(\) && ReadOutputEotf\(\) == CHDROutputRead::Eotf::NO_PROPERTY\)\n\s+output = "sdr";',
               feed) is not None, 'the projector is fed SDR for such a connector, the same rule')
print('SIGNAL-SRC ' + ('FAILED (%d)' % len(fails) if fails else 'PASSED'))
sys.exit(1 if fails else 0)
