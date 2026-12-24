# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Hades (2.0): the sources of the choice test of "Try 48 Hz on this display" (mode48_choice.cpp), from a Kodi tree.

  prep.py <kodi tree> <out dir> now|before

now: the tree's windowing/Resolution.cpp and windowing/Mode48Trial.cpp as they are (the time that a mode is waited
for on the output, 30 s, made 0.4 s), and extracted.cpp: the functions of settings/DisplaySettings.cpp and
windowing/GraphicContext.cpp that the choice goes through, each taken whole from the tree.
before: the same with the code of "Try 48 Hz on this display" taken out, each piece found exactly once and nothing
of it left: Kodi's choice before it, against which the setting off must change nothing.
Both: gc_flags.h (the D3DPRESENTFLAG_* of windowing/GraphicContext.h) and inc/, where each header of Kodi that the
test stands in for includes mode48_world.h.
"""
import os
import re
import sys

TREE, OUT, KIND = sys.argv[1], sys.argv[2], sys.argv[3]
if KIND not in ('now', 'before'):
    sys.exit('prep.py: now or before')


def die(what):
    print('FAIL: prep.py: ' + what)
    sys.exit(3)


def read(rel):
    with open(os.path.join(TREE, rel), encoding='utf-8') as f:
        return f.read()


def write(rel, text):
    path = os.path.join(OUT, rel)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w', encoding='utf-8') as f:
        f.write(text)


def once(text, old, new, where):
    n = text.count(old)
    if n != 1:
        die('%s: the text is there %d times, not once: %r' % (where, n, old[:120]))
    return text.replace(old, new)


# ---------------------------------------------------------------------------------------------- Resolution.cpp
RES = 'xbmc/windowing/Resolution.cpp'
res = read(RES)
STRIP_RES = [
    ('#include "windowing/Mode48Trial.h"\n', ''),
    ('''  // (Hades: where the display is in a 48 Hz mode made for the video before, Kodi's choice goes on
  // from the choice that it was made for, of its size: Kodi's own choice that it stood in for, or
  // for native Dolby Vision, that choice without it (windowing/Mode48Trial.h), so that the same
  // video chosen again gets the same mode)
  RESOLUTION res = CDisplaySettings::GetInstance().DoubledStart(
      CServiceBroker::GetWinSystem()->GetGfxContext().GetVideoResolution());
''', '''  RESOLUTION res = CServiceBroker::GetWinSystem()->GetGfxContext().GetVideoResolution();
'''),
    ('  bool byOverride = true; // (Hades: for "Try 48 Hz on this display", below)\n', ''),
    ('      byOverride = false;\n', ''),
    ('''  // (Hades: ... before the size of native Dolby Vision's transport, for "Try 48 Hz on this
  // display", below)
  const RESOLUTION beforeTransport = res;
''', ''),
]
if KIND == 'before':
    for old, new in STRIP_RES:
        res = once(res, old, new, RES)
    # SizedWithoutDV(), whole, with its comment
    m = re.search(r'// Hades: "Try 48 Hz on this display" \(windowing/Mode48Trial\.h\): the resolution that a video in\n'
                  r'(?://[^\n]*\n)*RESOLUTION SizedWithoutDV\(int width, int height, RESOLUTION res\)\n\{\n'
                  r'(?:(?!\n\}\n)[\s\S])*\n\}\n\n', res)
    if not m or res.count('RESOLUTION SizedWithoutDV(') != 1:
        die(RES + ': SizedWithoutDV() is not there once')
    res = res[:m.start()] + res[m.end():]
    # the choice, with its comment
    m = re.search(r'  // Hades: "Try 48 Hz on this display" \(expert, off by default\)[^\n]*\n(?:  //[^\n]*\n)*'
                  r'  res = KODI::WINDOWING::MODE48::CMode48::Choose\(\n(?:      [^\n]*\n)+?\n', res)
    if not m or res.count('CMode48::Choose(') != 1:
        die(RES + ': the choice of CMode48::Choose() is not there once')
    res = res[:m.start()] + res[m.end():]
    for word in ('MODE48', 'Mode48', 'Doubled', 'byOverride', 'beforeTransport', 'SizedWithoutDV', '48 Hz'):
        if word in res:
            die(RES + ': "%s" is left in the code before' % word)
write('Resolution.cpp', res)

# ---------------------------------------------------------------------------------------------- Mode48Trial.cpp
if KIND == 'now':
    trial = read('xbmc/windowing/Mode48Trial.cpp')
    trial = once(trial, 'constexpr std::chrono::milliseconds OUTCOME_WAIT{30000};',
                 'constexpr std::chrono::milliseconds OUTCOME_WAIT{400};', 'Mode48Trial.cpp')
    write('Mode48Trial.cpp', trial)

# ---------------------------------------------------------------------------------------------- gc_flags.h
gc = read('xbmc/windowing/GraphicContext.h')
m = re.search(r'#define D3DPRESENTFLAG_INTERLACED[\s\S]*?#define D3DPRESENTFLAG_MODEMASK[^)]*\)', gc)
if not m:
    die('GraphicContext.h: the D3DPRESENTFLAG_* are not there')
write('gc_flags.h', '#pragma once\n// (prep.py: from xbmc/windowing/GraphicContext.h)\n' + m.group(0) + '\n')


# ---------------------------------------------------------------------------------------------- extracted.cpp
def body_end(text, at):
    """The end of the block whose first brace is at or after at: strings, characters and comments skipped."""
    i = text.index('{', at)
    depth = 0
    n = len(text)
    while i < n:
        c = text[i]
        if c == '/' and text.startswith('//', i):
            i = text.index('\n', i)
        elif c == '/' and text.startswith('/*', i):
            i = text.index('*/', i) + 1
        elif c in '"\'':
            j = i + 1
            while text[j] != c:
                j += 2 if text[j] == '\\' else 1
            i = j
        elif c == '{':
            depth += 1
        elif c == '}':
            depth -= 1
            if depth == 0:
                return i + 1
        i += 1
    die('a block does not end')


def function(text, signature, where):
    """A function whose signature is a whole line of text, with its body."""
    starts = [m.start() for m in re.finditer('^' + re.escape(signature) + '$', text, re.M)]
    if len(starts) != 1:
        die('%s: "%s" is there %d times, not once' % (where, signature, len(starts)))
    return text[starts[0]:body_end(text, starts[0])] + '\n'


DS = 'xbmc/settings/DisplaySettings.cpp'
GC = 'xbmc/windowing/GraphicContext.cpp'
ds = read(DS)
gcc = read(GC)
parts = ['// (prep.py: taken from %s and %s, %s)\n#include "mode48_world.h"\n\n#include <cfloat>\n#include <map>\n'
         '#include <mutex>\n\nnamespace\n{\n' % (DS, GC, KIND)]
for line in ('const RESOLUTION_INFO EmptyResolution;', 'RESOLUTION_INFO EmptyModifiableResolution;'):
    if len(re.findall('^' + re.escape(line) + '$', ds, re.M)) != 1:
        die(DS + ': "%s" is not there once' % line)
    parts.append(line + '\n')
parts.append(function(ds, 'float square_error(float x, float y)', DS))
parts.append(function(ds, 'std::string ModeFlagsToString(unsigned int flags, bool identifier)', DS))
parts.append('} // namespace\n\n')

DOUBLED_CONST = '''  // Hades: one made for a video (AddDoubled())
  if (IsDoubled(resolution))
  {
    std::unique_lock lock(m_critical);
    const RESOLUTION_INFO* info = m_doubled.Of(resolution);
    return info ? *info : EmptyResolution;
  }
'''
DOUBLED_MODIFIABLE = '''  // Hades: one made for a video (AddDoubled()), as a copy: it is never changed (a calibration
  // made in it is not kept; it has the one of the mode that it is made of)
  if (IsDoubled(resolution))
  {
    std::unique_lock lock(m_critical);
    const RESOLUTION_INFO* info = m_doubled.Of(resolution);
    EmptyModifiableResolution = info ? *info : RESOLUTION_INFO();
    return EmptyModifiableResolution;
  }
'''
for signature in ('const RESOLUTION_INFO& CDisplaySettings::GetResolutionInfo(size_t index) const',
                  'const RESOLUTION_INFO& CDisplaySettings::GetResolutionInfo(RESOLUTION resolution) const',
                  'RESOLUTION_INFO& CDisplaySettings::GetResolutionInfo(size_t index)',
                  'RESOLUTION_INFO& CDisplaySettings::GetResolutionInfo(RESOLUTION resolution)',
                  'size_t CDisplaySettings::ResolutionInfoSize() const'):
    f = function(ds, signature, DS)
    if KIND == 'before' and signature.endswith('(RESOLUTION resolution) const'):
        f = once(f, DOUBLED_CONST, '', DS + ' ' + signature)
    elif KIND == 'before' and signature.endswith('(RESOLUTION resolution)'):
        f = once(f, DOUBLED_MODIFIABLE, '', DS + ' ' + signature)
    parts.append(f + '\n')
if KIND == 'now':
    m = re.search(r'^static_assert\(RES_HADES_DOUBLED == KODI::WINDOWING::MODE48::FIRST_DOUBLED,\n[^\n]*;\n', ds, re.M)
    if not m:
        die(DS + ': the static assertion of the places is not there')
    parts.append(m.group(0) + '\n')
    for signature in ('RESOLUTION CDisplaySettings::AddDoubled(const RESOLUTION_INFO& info,\n'
                      '                                        const std::string& question,\n'
                      '                                        RESOLUTION fallback,\n'
                      '                                        RESOLUTION start,\n'
                      '                                        RESOLUTION current)',
                      'bool CDisplaySettings::IsDoubled(RESOLUTION res)',
                      'bool CDisplaySettings::IsLiveDoubled(RESOLUTION res) const',
                      'RESOLUTION CDisplaySettings::DoubledFallback(RESOLUTION res) const',
                      'RESOLUTION CDisplaySettings::DoubledStart(RESOLUTION res) const'):
        parts.append(function(ds, signature, DS) + '\n')
for signature in ('RESOLUTION CDisplaySettings::FindBestMatchingResolution(const std::map<RESOLUTION, RESOLUTION_INFO> '
                  '&resolutionInfos, int width, int height, float refreshrate, unsigned flags)',
                  'RESOLUTION CDisplaySettings::GetResolutionFromString(const std::string &strResolution)',
                  'std::string CDisplaySettings::GetStringFromResolution(RESOLUTION resolution, '
                  'float refreshrate /* = 0.0f */)'):
    parts.append(function(ds, signature, DS) + '\n')
f = function(gcc, 'bool CGraphicContext::IsValidResolution(RESOLUTION res)', GC)
if KIND == 'before':
    f = once(f, '''  // Hades: ... and one made for a video, with the list that the display has now
  // (CDisplaySettings::AddDoubled())
  return CDisplaySettings::GetInstance().IsLiveDoubled(res);
''', '  return false;\n', GC)
parts.append(f + '\n')
f = function(gcc, 'void CGraphicContext::GetAllowedResolutions(std::vector<RESOLUTION> &res)', GC)
# (counted by the world: mode48_world.h)
parts.append(once(f, 'CGraphicContext::GetAllowedResolutions(', 'CGraphicContext::AllowedResolutionsOfTree(', GC))
text = ''.join(parts)
if KIND == 'before':
    for word in ('MODE48', 'Doubled', 'm_doubled'):
        if word in text:
            die('extracted.cpp: "%s" is left in the code before' % word)
write('extracted.cpp', text)

# ---------------------------------------------------------------------------------------------- inc/
WORLD = ['ServiceBroker.h', 'application/Application.h', 'dialogs/GUIDialogKaiToast.h', 'dialogs/GUIDialogYesNo.h',
         'filesystem/File.h',
         'guilib/GUIComponent.h', 'guilib/GUIUtils.h', 'guilib/GUIWindowManager.h', 'jobs/JobManager.h',
         'messaging/helpers/DialogHelper.h', 'resources/LocalizeStrings.h', 'resources/ResourcesComponent.h',
         'settings/AdvancedSettings.h', 'settings/DisplaySettings.h',
         'settings/Settings.h', 'settings/SettingsComponent.h', 'utils/Digest.h', 'utils/StringUtils.h',
         'utils/Variant.h', 'utils/log.h', 'windowing/GraphicContext.h', 'windowing/WinSystem.h',
         'windowing/gbm/WinSystemGbm.h', 'GraphicContext.h']
for h in WORLD:
    write('inc/' + h, '#pragma once\n#include "mode48_world.h"\n')
write('inc/Resolution.h', '#pragma once\n#include "windowing/Resolution.h"\n')
write('inc/Mode48Trial.h', '#pragma once\n#include "windowing/Mode48Trial.h"\n')
print('prep.py: %s: %d functions taken from the tree' % (KIND, text.count('\n}\n')))
