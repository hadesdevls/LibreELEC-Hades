#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# gainmapheif_src.py <Kodi tree>: an AVIF or a HEIF photo with a gain map of ISO 21496-1 in the slideshow, where
# gainmapheif_test.cpp cannot run it (HdrPicture.cpp, CFFmpegImage, Kodi's build): its rendition made where HDR10 goes
# out (the display takes it, HDR is on in the settings), whatever was said when its file was first read, for the
# headroom of the display (the peak set for the mapping of HDR10 to it where that is on, else its EDID's); the whole
# file read where its head names the gain map but does not hold it; its base of HDR shown as it is where the display
# takes it whole, and where its rendition cannot be made; a base of SDR whose rendition cannot be made drawn by the
# slideshow; the slideshow's SDR rendition of a base of HDR (CFFmpegImage), not for the stills; the gain maps taken
# (ISO's, of the file's picture, not Apple's); HdrGainMapHeif built with the pictures.
# Prints FAIL lines and GAINMAPHEIF-SRC PASSED or FAILED (n) last.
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
out = body(hp, 'bool Hdr10Out(')
need(re.search(r'return winSystem && winSystem->IsHDRDisplaySettingEnabled\(\) &&\s*'
               r'winSystem->GetDisplayHDRCapabilities\(\)\.SupportsHDR10\(\);', out) is not None,
     'HDR10 goes out where HDR is on for an HDR display and the display takes HDR10')
hr = body(hp, 'double DisplayHeadroom(')
need(re.search(r'settings->GetInt\(CSettings::SETTING_VIDEOSCREEN_HADESDVHDR10MAP\) != 0 &&\s*'
               r'settings->GetSetting\(CSettings::SETTING_VIDEOSCREEN_HADESDVHDR10PEAK\)\)\s*'
               r'peak = settings->GetInt\(CSettings::SETTING_VIDEOSCREEN_HADESDVHDR10PEAK\);', hr) is not None and
     re.search(r'if \(const auto info = gbm->DeclaredDisplay\(\)\)\s*'
               r'peak = static_cast<double>\(info->DesiredContentMaxLuminance\(\)\);', hr) is not None and
     'return GAINMAPMATH::Headroom(peak);' in hr,
     'the headroom of the display: of the peak set for the mapping of HDR10 where that is on, else of its EDID\'s')
sig = body(hp, 'HDRSTILL::Signal SignalOfFile(')
need('const bool hdr10 = !jpeg && Hdr10Out();' in sig and
     re.search(r'return jpeg \? it->second\.signal\s*: HDRGAINMAPHEIF::SignalFor\(it->second\.gainMap, hdr10, '
               r'it->second\.signal\);', sig) is not None and
     'const HDRSTILL::Signal shown = jpeg ? signal : HDRGAINMAPHEIF::SignalFor(gainMap, hdr10, signal);' in sig and
     'g_seen[path] = Seen{signal, gainMap};\n  return shown;' in sig,
     'an AVIF or a HEIF with a gain map is shown as HDR10 goes out now, its file read once')
need(re.search(r'gainMap = HDRGAINMAPHEIF::Inspect\(head\.data\(\), head\.size\(\), FormatOf\(mime\)\);\s*'
               r'if \(gainMap\.tmapItem && !gainMap\.gainMap && head\.size\(\) == PROBE_BYTES\)\s*\{\s*'
               r'std::vector<uint8_t> whole;\s*if \(file\.LoadFile\(path, whole\) > 0\)\s*'
               r'gainMap = HDRGAINMAPHEIF::Inspect\(whole\.data\(\), whole\.size\(\), FormatOf\(mime\)\);', sig)
     is not None,
     'the gain map said by the head of the file, by the whole file where the head names it but does not hold it')
need('g_seen[path] = Seen{};' in body(hp, 'void MarkFailed('),
     'a photo whose still cannot be made is drawn by the slideshow from then on')
mk = body(hp, 'std::string MakeStillFile(')
need(re.search(r'const HDRGAINMAPHEIF::Facts gainMap = HDRGAINMAPHEIF::Inspect\(data\.data\(\), data\.size\(\), '
               r'FormatOf\(mime\)\);\s*const double headroom = DisplayHeadroom\(\);\s*'
               r'const double weight = gainMap\.gainMap \? GAINMAPMATH::Weight\(gainMap\.params, headroom\) : 0\.0;\s*'
               r'if \(gainMap\.gainMap && !\(gainMap\.BaseHdr\(\) && weight == 0\.0\)\)', mk) is not None,
     'the still of a photo with a gain map is its rendition, but for a base of HDR the display takes whole')
need(re.search(r'rendition\.reset\(HDRGAINMAPHEIF::Render\(data\.data\(\), data\.size\(\), FormatOf\(mime\), headroom,\s*'
               r'HDRGAINMAPHEIF::Target::PQ, why, &made\)\);\s*if \(rendition\)\s*\{\s*frame = rendition\.get\(\);\s*'
               r'orientation = made\.orientation;', mk) is not None,
     'the rendition made in PQ for the headroom of the display, with the orientation of the photo')
need(re.search(r'else if \(!gainMap\.BaseHdr\(\)\)\s*\{\s*CLog::Log\([^;]*;\s*return "";\s*\}', mk) is not None,
     'a base of SDR whose rendition cannot be made is drawn by the slideshow; one of HDR is shown as it is')
need(re.search(r'image\.emplace\(mime\);\s*(//[^\n]*\n\s*)?image->SetSdrRendition\(false\);\s*'
               r'if \(!image->LoadImageFromMemory\(', mk) is not None,
     'the still of a base of HDR is its base, not its SDR rendition')

fi = read('xbmc/guilib/FFmpegImage.cpp')
lm = body(fi, 'bool CFFmpegImage::LoadImageFromMemory(')
need('  if (m_pFrame && m_sdrRendition)\n    TakeSdrRendition(buffer, bufSize);\n\n  return !(m_pFrame == nullptr);' in lm,
     'the slideshow decodes a photo with a gain map and a base of HDR as its SDR rendition')
ts = body(fi, 'void CFFmpegImage::TakeSdrRendition(')
need('return group->type == AV_STREAM_GROUP_PARAMS_GAIN_MAP;' in ts and
     'if (!GAINMAP::Inspect(buffer, bufSize, format).BaseHdr())\n    return;' in ts and
     'GAINMAP::Render(buffer, bufSize, format, 0.0, GAINMAP::Target::SRGB, why, &made);' in ts and
     re.search(r'av_frame_free\(&m_pFrame\);\s*m_pFrame = sdr;', ts) is not None and
     'm_orientation = static_cast<unsigned int>(made.orientation);' in ts,
     'its SDR rendition (headroom 0) in place of its base, with the orientation of the photo, where FFmpeg read a gain '
     'map')
need('  bool m_sdrRendition = true;\n' in read('xbmc/guilib/FFmpegImage.h'),
     'CFFmpegImage makes the SDR rendition unless told not to')

gm = read('xbmc/pictures/HdrGainMapHeif.cpp')
fg = body(gm, 'bool FindGainMap(')
need('{ return t.first == g->id && t.second == FourCc("tmap"); });' in fg and
     '    if (EntryId(base) == g->id || EntryId(map) == g->id)\n      continue;\n' in fg and
     '    if (!(g->disposition & AV_DISPOSITION_DEFAULT) && !EntryIsDefault(base))\n      continue;\n' in fg,
     'the gain map of the file\'s picture, of a \'tmap\' item of ISO 21496-1, not Apple\'s')
pc = read('xbmc/pictures/CMakeLists.txt')
need('            HdrGainMapHeif.cpp\n' in pc and '            HdrGainMapHeif.h\n' in pc and
     '            GainMapMath.h\n' in pc, 'HdrGainMapHeif and GainMapMath are built with the pictures')

print('GAINMAPHEIF-SRC PASSED' if not fails else 'GAINMAPHEIF-SRC FAILED (%d)' % len(fails))
sys.exit(1 if fails else 0)
