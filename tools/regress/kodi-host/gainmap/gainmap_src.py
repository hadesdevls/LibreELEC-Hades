#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# gainmap_src.py <Kodi tree>: a JPEG photo with a gain map in the slideshow, where gainmap_test.cpp cannot run it
# (HdrPicture.cpp, Kodi's build): .jpg and .jpeg are looked at only where HDR10 goes out (the display takes it, HDR is on
# in the settings) and Kodi has libultrahdr, before anything of the file is read or kept; their segments read in steps
# of 64 KB up to 512 KB; the still made from DecodeToPq() for the display's headroom (DisplayHeadroom(), as for an AVIF
# or a HEIF) with the file's orientation, and a photo whose still cannot be
# made drawn by the slideshow (MarkFailed()); libultrahdr an optional dependency of GBM found by pkg-config, with
# HAVE_LIBULTRAHDR, and HdrGainMap built with the pictures.
# Prints FAIL lines and GAINMAP-SRC PASSED or FAILED (n) last.
import os
import re
import sys

K = sys.argv[1]
fails = []


def need(cond, text):
    if not cond:
        fails.append(text)
        print('FAIL: ' + text)
    else:
        print('ok   ' + text)


def read(rel):
    p = os.path.join(K, rel)
    return open(p, encoding='utf-8').read() if os.path.isfile(p) else ''


def body(text, head):
    # the body of a function whose definition starts with head (to its first closing brace at the start of a line)
    a = text.find(head)
    if a < 0:
        return ''
    b = text.find('\n}\n', a)
    return text[a:b] if b > 0 else ''


hp = read('xbmc/pictures/HdrPicture.cpp')
mime = body(hp, 'std::string MimeOf(')
need(re.search(r'if \(ext == "\.jpg" \|\| ext == "\.jpeg"\)\s*return MIME_JPEG;', mime) is not None and
     'constexpr const char* MIME_JPEG = "image/jpeg";' in hp,
     '.jpg and .jpeg are JPEG photos')
shown = body(hp, 'bool GainMapShown(')
need(re.search(r'return HDRGAINMAP::HasDecoder\(\) && winSystem && winSystem->IsHDRDisplaySettingEnabled\(\) &&\s*'
               r'winSystem->GetDisplayHDRCapabilities\(\)\.SupportsHDR10\(\);', shown) is not None,
     'a gain map is shown where Kodi has libultrahdr, HDR is on for an HDR display and the display takes HDR10')
sig = body(hp, 'HDRSTILL::Signal SignalOfFile(')
gate = sig.find('if (jpeg && !GainMapShown())\n    return HDRSTILL::Signal::NONE;')
need(gate > 0 and 0 < gate < sig.find('g_seen.find(path)') and gate < sig.find('file.Open(path)'),
     'a JPEG is NONE where the gain map is not shown, before the kept answer and before its file is opened')
need(re.search(r'const HDRGAINMAP::JpegFacts facts = ReadJpegFacts\(file\);\s*file\.Close\(\);\s*'
               r'signal = HDRGAINMAP::SignalOf\(StringUtils::ToLower\(URIUtils::GetExtension\(path\)\), facts, true,\s*'
               r'HDRGAINMAP::HasDecoder\(\)\);', sig) is not None,
     'a JPEG\'s answer is the rule of HdrGainMap.h on the segments of its head')
rf = body(hp, 'HDRGAINMAP::JpegFacts ReadJpegFacts(')
need('constexpr size_t JPEG_STEP_BYTES = 64 * 1024;' in hp and 'constexpr size_t JPEG_PROBE_BYTES = 512 * 1024;' in hp and
     'while (head.size() < JPEG_PROBE_BYTES)' in rf and
     'if (!facts.jpeg || facts.complete || got < JPEG_STEP_BYTES)\n      break;' in rf,
     'the head of a JPEG is read in steps of 64 KB, up to its first scan or 512 KB')
mk = body(hp, 'std::string MakeStillFile(')
need(re.search(r'if \(jpeg\)\s*\{\s*std::string why;\s*const double headroom = DisplayHeadroom\(\);\s*'
               r'double weight = 1\.0;\s*'
               r'rendition\.reset\(HDRGAINMAP::DecodeToPq\(data\.data\(\), data\.size\(\), headroom, why, &weight\)\);\s*'
               r'if \(!rendition\)\s*\{\s*CLog::Log\([^;]*;\s*return "";\s*\}\s*frame = rendition\.get\(\);', mk)
     is not None,
     'the still of a JPEG is its HDR rendition for the headroom of the display, and none where it cannot be made')
need('orientation = HDRGAINMAP::ScanJpeg(data.data(), data.size()).orientation;' in mk and
     'options.orientation = orientation >= 1 && orientation <= 8 ? orientation : 1;' in mk,
     'the still of a JPEG takes the orientation of its EXIF')
ss = read('xbmc/pictures/GUIWindowSlideShow.cpp')
need(re.search(r'const std::string still = PICTURES::HDRPICTURE::MakeStillFile\(item->GetPath\(\), hold\);\s*'
               r'if \(still\.empty\(\)\)\s*\{\s*PICTURES::HDRPICTURE::MarkFailed\(item->GetPath\(\)\);', ss) is not None,
     'a photo whose still cannot be made is drawn by the slideshow from then on')

fm = read('cmake/modules/FindLibUltraHDR.cmake')
need('set(${CMAKE_FIND_PACKAGE_NAME}_SEARCH_NAME libuhdr)' in fm and
     'set(${${CMAKE_FIND_PACKAGE_NAME}_MODULE}_COMPILE_DEFINITIONS HAVE_LIBULTRAHDR)' in fm and
     'ALIAS PkgConfig::${${CMAKE_FIND_PACKAGE_NAME}_SEARCH_NAME}' in fm,
     'FindLibUltraHDR.cmake finds libuhdr by pkg-config and defines HAVE_LIBULTRAHDR')
need('list(APPEND PLATFORM_OPTIONAL_DEPS LibUltraHDR)' in read('cmake/platform/linux/gbm.cmake'),
     'libultrahdr is an optional dependency of GBM')
pc = read('xbmc/pictures/CMakeLists.txt')
need('            HdrGainMap.cpp\n' in pc and '            HdrGainMap.h\n' in pc, 'HdrGainMap is built with the pictures')
gm = read('xbmc/pictures/HdrGainMap.cpp')
need(re.search(r'bool HasDecoder\(\)\s*\{\s*#if defined\(HAVE_LIBULTRAHDR\)\s*return true;\s*#else\s*return false;', gm)
     is not None and '#if defined(HAVE_LIBULTRAHDR)\n#include <ultrahdr_api.h>\n#endif' in gm,
     'HdrGainMap.cpp has the decoder only with HAVE_LIBULTRAHDR')

print('GAINMAP-SRC PASSED' if not fails else 'GAINMAP-SRC FAILED (%d)' % len(fails))
sys.exit(1 if fails else 0)
