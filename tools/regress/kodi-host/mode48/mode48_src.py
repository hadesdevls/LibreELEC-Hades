#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""mode48_src.py <kodi tree> <mode48_choice.cpp>: "Try 48 Hz on this display" (videoscreen.hadestry48hz) where Kodi
takes it, checked in the source; mode48_test.cpp checks windowing/Mode48.h itself, and mode48_choice.cpp Kodi's choice
of the tree with the setting off and on (Resolution.cpp, Mode48Trial.cpp and the functions of CDisplaySettings and
CGraphicContext that it takes from the tree). Here: an expert setting, off by default, whose turning off forgets the
answers; the window system says which display it takes, each time; the 48 Hz mode is made by the window system and the
DRM code as mode48_choice.cpp has it (CWinSystemGbm::DoubledMode(), MakeDoubled(), the name of a mode), made again at
each change of mode from the 24 Hz mode it was made of, and what became of it is told once; every loop over the
resolutions of the list stops at its size (the places of the made ones are after it); a made mode is never changed in
place, nor changed again during the video; the strings in English and in the three Spanish variants, and where the
settings dialog takes them. One line per check, "ok: <check>" or "FAIL: <check>: <why>", then ALL PASSED or FAILED (n).
Each mutant of mutants.py that names this check takes one rule out, and the check of that rule must fail."""
import glob
import os
import re
import sys

K = sys.argv[1]
CHOICE = sys.argv[2]
fails = 0


def check(name, ok, why):
    global fails
    if ok:
        print('ok: %s' % name)
    else:
        fails += 1
        print('FAIL: %s: %s' % (name, why))


def read(rel):
    return open('%s/%s' % (K, rel), encoding='utf-8').read()


def code(text):
    """text without its comments (// to the end of the line and /* */), as the compiler reads it"""
    text = re.sub(r'/\*.*?\*/', ' ', text, flags=re.S)
    return re.sub(r'//[^\n]*', '', text)


def body(text, head):
    """the body of the function whose definition starts with head: from its { to the } that closes it"""
    i = text.find(head)
    if i < 0:
        return ''
    i = text.index('{', i)
    depth = 0
    for j in range(i, len(text)):
        if text[j] == '{':
            depth += 1
        elif text[j] == '}':
            depth -= 1
            if depth == 0:
                return text[i:j + 1]
    return ''


def flat(text):
    return re.sub(r'\s+', ' ', code(text)).strip()


# the setting: a boolean of System > Display, expert level, off by default, where the window system is GBM
xml = read('system/settings/settings.xml')
m = re.search(r'<setting id="videoscreen\.hadestry48hz" type="boolean" label="63202" help="63203">(.*?)</setting>',
              xml, re.S)
check('setting-expert-off', m is not None and '<level>3</level>' in m.group(1) and
      '<default>false</default>' in m.group(1) and '<control type="toggle" />' in m.group(1) and
      re.search(r'<requirement>\s*<and>\s*<condition>HAVE_GBM</condition>\s*<condition>HAS_GLES</condition>\s*'
                r'</and>\s*</requirement>', m.group(1)) is not None,
      'videoscreen.hadestry48hz is not a toggle of the expert level, off by default, with GBM and GLES')
check('setting-name', 'static constexpr auto SETTING_VIDEOSCREEN_HADESTRY48HZ = "videoscreen.hadestry48hz";' in
      read('xbmc/settings/Settings.h'), 'no CSettings::SETTING_VIDEOSCREEN_HADESTRY48HZ of that name')
init = body(read('xbmc/settings/Settings.cpp'), 'void CSettings::InitializeISettingCallbacks()')
reg = re.search(r'GetSettingsManager\(\)->RegisterCallback\(\s*&CDisplaySettings::GetInstance\(\),\s*\{([^}]*)\}\);',
                init)
check('callback-registered', reg is not None and 'CSettings::SETTING_VIDEOSCREEN_HADESTRY48HZ' in reg.group(1),
      'CDisplaySettings is not told of the changes of the setting')

# turned off, the answers go
ds = read('xbmc/settings/DisplaySettings.cpp')
changed = code(body(ds, 'void CDisplaySettings::OnSettingChanged('))
check('off-forgets', re.search(r'else if \(settingId == CSettings::SETTING_VIDEOSCREEN_HADESTRY48HZ\)\s*\{\s*'
                               r'if \(!std::static_pointer_cast<const CSettingBool>\(setting\)->GetValue\(\)\)\s*'
                               r'KODI::WINDOWING::MODE48::CMode48::Forget\(\);\s*\}', changed) is not None,
      'turning the setting off does not forget the answers (CMode48::Forget())')

# the made ones are of the list they were made with
for fn in ('void CDisplaySettings::ReplaceCustomResolutions(', 'void CDisplaySettings::ClearCustomResolutions()'):
    b = code(body(ds, fn))
    lock = b.find('std::unique_lock lock(m_critical);')
    new = b.find('m_doubled.NewList();')
    check('new-list-%s' % ('replace' if 'Replace' in fn else 'clear'), lock >= 0 and new > lock,
          '%s) does not make the resolutions made with the list before of no place, under the lock of the list'
          % fn.split('::')[1])

# Kodi's choice goes on as without the setting from a made mode, and a video in one never changes the mode again for a
# frame rate corrected during it
rm = code(read('xbmc/cores/VideoPlayer/VideoRenderers/RenderManager.cpp'))
check('no-switch-from-made', re.search(r'if \(m_fileModeChosen && res != current && '
                                       r'!CDisplaySettings::IsDoubled\(current\)\)', rm) is not None,
      'a video in a made 48 Hz mode changes the mode again during it (CRenderManager::UpdateResolution())')

# the change to a made mode is followed, at the end of the change, whether it was made or not
gc = read('xbmc/windowing/GraphicContext.cpp')
internal = code(body(gc, 'void CGraphicContext::SetVideoResolutionInternal('))
tail = re.search(r'if \(CDisplaySettings::IsDoubled\(res\)\)\s*KODI::WINDOWING::MODE48::CMode48::Changed\(res, '
                 r'switched\);\s*\}$', internal)
check('changed-at-the-end', tail is not None and internal.count('CMode48::') == 1,
      'SetVideoResolutionInternal() does not tell CMode48::Changed() of a made mode once, at its end')
check('res-info-of-the-place', re.search(r'const RESOLUTION_INFO CGraphicContext::GetResInfo\(RESOLUTION res\) const\s*'
                                         r'\{\s*return ResInfo\(res, false\);\s*\}', gc) is not None and
      'RESOLUTION_INFO info = CDisplaySettings::GetInstance().GetResolutionInfo(res);' in
      body(gc, 'const RESOLUTION_INFO CGraphicContext::ResInfo(RESOLUTION res, bool output, bool shaped) const'),
      'CGraphicContext::GetResInfo() is not the resolution of its place (mode48_choice.cpp takes it so)')

# the window system says which display it takes, each time it takes one
gbm = read('xbmc/windowing/gbm/WinSystemGbm.cpp')
lat = len(re.findall(r'UTILS::CDrivenDisplayLatency::Set\(UTILS::DeclaredLatencyOfEdid\(edid\)\);', gbm))
paired = len(re.findall(r'UTILS::CDrivenDisplayLatency::Set\(UTILS::DeclaredLatencyOfEdid\(edid\)\);\n'
                        r'(?:\s*//[^\n]*\n)*\s*KODI::WINDOWING::MODE48::CMode48::SetDisplay\(edid\);', gbm))
check('display-of-each-edid', lat == 3 and paired == lat and gbm.count('CMode48::SetDisplay(') == 3,
      'the display is not said with each EDID taken (%d EDIDs, %d with the display)' % (lat, paired))

# the 48 Hz mode of the window system, as mode48_choice.cpp has it
choice = open(CHOICE, encoding='utf-8').read()
tree = flat(body(gbm, 'bool CWinSystemGbm::DoubledMode(RESOLUTION base, bool ntsc, RESOLUTION_INFO& made) const'))
test = flat(body(choice, '  bool DoubledMode(RESOLUTION base, bool ntsc, RESOLUTION_INFO& made) const override'))
for a, b in (('!m_DRM || ', ''), ('CDisplaySettings::IsDoubled(base)', 'MODE48::CDoubledModes<RESOLUTION_INFO>::Is(base)'),
             ('m_DRM->DoubledModeInfo(', 'DoubledModeInfo(')):
    tree = tree.replace(a, b)
test = test.replace('++g.doubled; ', '')
check('doubled-mode-as-tested', tree != '' and tree == test,
      'CWinSystemGbm::DoubledMode() is not as mode48_choice.cpp has it')
check('outcome-of-the-drm', re.search(r'int CWinSystemGbm::DoubledModeOutcome\(\) const\s*\{\s*return m_DRM \? '
                                      r'm_DRM->DoubledModeOutcome\(\) : KODI::WINDOWING::MODE48::OUTCOME_PENDING;\s*\}',
                                      gbm) is not None, 'CWinSystemGbm::DoubledModeOutcome() is not the DRM code\'s')

# a made mode is never changed in place: that needs the mode of its strId, which a made one has not
facts = code(body(gbm, 'RESOLUTION_IN_PLACE::Facts CWinSystemGbm::ResolutionInPlaceFacts('))
check('never-in-place', 'const int index = res.strId.empty() ? -1 : std::atoi(res.strId.c_str());' in facts and
      'facts.modeOfRes = mode != nullptr;' in facts,
      'a resolution without a strId (a made one) may be changed in place')

# the DRM code: the mode made of the 24 Hz mode, at twice its clock
drm = read('xbmc/windowing/gbm/drm/DRMUtils.cpp')
make = code(body(drm, 'bool MakeDoubled(const drmModeModeInfo& base, bool ntsc, drmModeModeInfo& made)'))
fields = ('clock = static_cast<int>(base.clock)', 'hdisplay = base.hdisplay', 'hsyncStart = base.hsync_start',
          'hsyncEnd = base.hsync_end', 'htotal = base.htotal', 'vdisplay = base.vdisplay',
          'vsyncStart = base.vsync_start', 'vsyncEnd = base.vsync_end', 'vtotal = base.vtotal', 'flags = base.flags')
check('made-at-twice-the-clock', all('timing.%s;' % f in make for f in fields) and
      re.search(r'const std::optional<MODE48::Timing> doubled = MODE48::Doubled\(timing, ntsc\);\s*if \(!doubled\)\s*'
                r'return false;\s*made = base;\s*made\.clock = static_cast<uint32_t>\(doubled->clock\);\s*'
                r'made\.vrefresh = 48;\s*made\.type = DRM_MODE_TYPE_USERDEF;\s*return true;', make) is not None,
      'MakeDoubled() is not the 24 Hz mode at the clock of MODE48::Doubled(), as mode48_choice.cpp has it')
info = code(body(drm, 'bool CDRMUtils::DoubledModeInfo(int place, bool ntsc, RESOLUTION_INFO& info)'))
check('made-info-as-tested', re.search(r'const std::vector<drmModeModeInfo> modes = GetConnectorModes\(\);\s*'
                                       r'if \(place < 0 \|\| place >= static_cast<int>\(modes\.size\(\)\)\)\s*'
                                       r'return false;\s*drmModeModeInfo made;\s*if \(!MakeDoubled\(modes\['
                                       r'static_cast<size_t>\(place\)\], ntsc, made\)\)\s*return false;\s*'
                                       r'info = GetResolutionInfo\(&made\);\s*info\.strDoubledFrom = KODI::WINDOWING::'
                                       r'MODE48::DoubledFrom\(\s*place, static_cast<int>\(modes\[static_cast<size_t>'
                                       r'\(place\)\]\.clock\), ntsc\);\s*return true;', info) is not None,
      'CDRMUtils::DoubledModeInfo() is not as mode48_choice.cpp has it')
resinfo = code(body(drm, 'RESOLUTION_INFO CDRMUtils::GetResolutionInfo(drmModeModeInfoPtr mode)'))
check('mode-name-as-tested', re.search(r'res\.strMode =\s*StringUtils::Format\("\{\}x\{\}\{\} @ \{:\.6f\} Hz", '
                                       r'res\.iScreenWidth, res\.iScreenHeight,', resinfo) is not None,
      'the name of a mode is not as mode48_choice.cpp makes it ("{}x{}{} @ {:.6f} Hz")')

# made again at each change of mode, of the mode at its place, which must be the same; in the slot not in use
setmode = code(body(drm, 'bool CDRMUtils::SetMode(const RESOLUTION_INFO& res)'))
again = re.search(
    r'if \(!res\.strDoubledFrom\.empty\(\)\)\s*\{\s*int place = -1;\s*int clock = 0;\s*bool ntsc = false;\s*'
    r'drmModeModeInfo\* slot = m_mode == &m_doubled\[0\] \? &m_doubled\[1\] : &m_doubled\[0\];\s*'
    r'const drmModeModeInfo\* base = nullptr;\s*'
    r'if \(KODI::WINDOWING::MODE48::ParseDoubledFrom\(res\.strDoubledFrom, place, clock, ntsc\) &&\s*'
    r'place < m_connector->GetModesCount\(\)\)\s*base = m_connector->GetModeForIndex\(place\);\s*'
    r'if \(!base \|\| static_cast<int>\(base->clock\) != clock \|\| base->hdisplay != res\.iScreenWidth \|\|\s*'
    r'base->vdisplay != res\.iScreenHeight \|\| !MakeDoubled\(\*base, ntsc, \*slot\)\)\s*\{\s*'
    r'CLog::LogF\([^;]*;\s*m_connector->ForgetBefore\(\{was\}\);\s*return false;\s*\}\s*m_mode = slot;\s*'
    r'm_doubledOutcome\.store\(KODI::WINDOWING::MODE48::OUTCOME_PENDING, std::memory_order_release\);\s*\}\s*'
    r'else\s*m_mode = m_connector->GetModeForIndex\(std::atoi\(res\.strId\.c_str\(\)\)\);', setmode)
check('made-again-at-each-change', again is not None,
      'CDRMUtils::SetMode() does not make the mode again of the same 24 Hz mode at its place, in the slot not in use')
reselect = code(body(drm, 'void CDRMUtils::ReselectMode(const drmModeModeInfo* mode)'))
check('reselect-made', re.search(r'^\{\s*if \(mode && \(mode == &m_doubled\[0\] \|\| mode == &m_doubled\[1\]\)\)\s*\{\s*'
                                 r'm_mode = mode == &m_doubled\[0\] \? &m_doubled\[0\] : &m_doubled\[1\];\s*return;\s*\}',
                                 reselect) is not None, 'ReselectMode() does not select a made mode again')
shown = code(body(drm, 'void CDRMUtils::DoubledModeShown(bool shown)'))
check('outcome-told-once', re.search(r'if \(m_mode != &m_doubled\[0\] && m_mode != &m_doubled\[1\]\)\s*return;\s*'
                                     r'int pending = KODI::WINDOWING::MODE48::OUTCOME_PENDING;\s*'
                                     r'm_doubledOutcome\.compare_exchange_strong\(\s*pending, shown \? '
                                     r'KODI::WINDOWING::MODE48::OUTCOME_SHOWN\s*: KODI::WINDOWING::MODE48::'
                                     r'OUTCOME_REFUSED,\s*std::memory_order_acq_rel\);', shown) is not None,
      'what became of a made mode is not told once, the first time, and only of a made mode')
atomic = read('xbmc/windowing/gbm/drm/DRMAtomic.cpp')
commit = code(body(atomic, 'bool CDRMAtomic::DrmAtomicCommit('))
settle = code(body(atomic, 'void CDRMAtomic::SettleModeset('))
check('atomic-outcomes', re.search(r'if \(\(flags & DRM_MODE_ATOMIC_ALLOW_MODESET\) != 0 && !fellBack\)\s*'
                                   r'DoubledModeShown\(true\);', commit) is not None and
      re.search(r'if \(outcome == CModesetRetry::Outcome::TAKEN\)\s*DoubledModeShown\(true\);\s*'
                r'else if \(outcome == CModesetRetry::Outcome::GIVEN_UP \|\|\s*\(outcome == CModesetRetry::Outcome::'
                r'AGAIN && refusals > CModesetRetry::QUICK\)\)\s*DoubledModeShown\(false\);\s*\}$', settle) is not None,
      'the atomic commit does not tell that a made mode is on the output, or refused past the quick retries')
legacy = code(body(read('xbmc/windowing/gbm/drm/DRMLegacy.cpp'),
                   'bool CDRMLegacy::SetVideoMode(const RESOLUTION_INFO& res, struct gbm_bo* bo)'))
check('legacy-outcomes', re.search(r'DoubledModeShown\(false\);\s*return false;', legacy) is not None and
      re.search(r'DoubledModeShown\(true\);\s*return true;\s*\}$', legacy) is not None,
      'the legacy commit does not tell that a made mode is on the output, or refused')

# every loop over the resolutions of the list stops at its size: the places of the made ones are after it
uses = []
for path in sorted(glob.glob('%s/xbmc/**/*.cpp' % K, recursive=True)):
    text = code(open(path, encoding='utf-8', errors='replace').read())
    for mm in re.finditer(r'ResolutionInfoSize\(\)', text):
        line = text[text.rfind('\n', 0, mm.start()) + 1:text.find('\n', mm.end())]
        uses.append((os.path.relpath(path, K), line.strip()))
unbounded = [u for u in uses if not re.search(r'<\s*(?:static_cast<[A-Za-z_]+>\(|\([A-Za-z_ ]+\)\s*)?'
                                              r'(?:CDisplaySettings::GetInstance\(\)|[A-Za-z_]+)\.ResolutionInfoSize\(\)',
                                              u[1]) and
             not re.search(r'ResolutionInfoSize\(\) - 1\)', u[1]) and
             not u[1].startswith('size_t CDisplaySettings::ResolutionInfoSize() const')]
check('lists-bounded', len(uses) >= 10 and not unbounded,
      'a use of the size of the list is no bound of a loop: %s' % '; '.join('%s: %s' % u for u in unbounded[:3]))
# ... and a made one is reached only through its names, where they are taken (each use is read in a check above, or in
# the code that mode48_choice.cpp takes from the tree): one more anywhere is a loop or a list that may meet one
NAMES = (r'\b(IsDoubled|IsLiveDoubled|DoubledFallback|DoubledStart|StartOf|RES_HADES_DOUBLED|FIRST_DOUBLED|CDoubledModes|AddDoubled|'
         r'm_doubled|0x48000)\b')
WHERE = {'xbmc/cores/VideoPlayer/VideoRenderers/RenderManager.cpp': 1, 'xbmc/settings/DisplaySettings.cpp': 19,
         'xbmc/settings/DisplaySettings.h': 7, 'xbmc/windowing/GraphicContext.cpp': 2, 'xbmc/windowing/Mode48.h': 10,
         'xbmc/windowing/Mode48Trial.cpp': 5, 'xbmc/windowing/Resolution.cpp': 1, 'xbmc/windowing/Resolution.h': 2,
         'xbmc/windowing/gbm/WinSystemGbm.cpp': 1, 'xbmc/windowing/gbm/drm/DRMUtils.cpp': 10,
         'xbmc/windowing/gbm/drm/DRMUtils.h': 1}
where = {}
for path in sorted(glob.glob('%s/xbmc/**/*' % K, recursive=True)):
    if path.endswith(('.cpp', '.h')):
        n = len(re.findall(NAMES, code(open(path, encoding='utf-8', errors='replace').read())))
        if n:
            where[os.path.relpath(path, K)] = n
check('made-reached-where-taken', where == WHERE,
      'the made resolutions are named elsewhere, or otherwise: %s' %
      '; '.join('%s: %d for %d' % (p, where.get(p, 0), WHERE.get(p, 0)) for p in sorted(set(where) | set(WHERE))
                if where.get(p, 0) != WHERE.get(p, 0)))
allowed = code(body(gc, 'void CGraphicContext::GetAllowedResolutions(std::vector<RESOLUTION> &res)'))
check('allowed-of-the-list', re.search(r'for \(size_t r = \(size_t\) RES_CUSTOM; r < CDisplaySettings::GetInstance\(\)'
                                       r'\.ResolutionInfoSize\(\); r\+\+\)', allowed) is not None and
      'Doubled' not in allowed, 'the allowed resolutions are not those of the list alone')

# the times of the question
trial = read('xbmc/windowing/Mode48Trial.cpp')
check('times', 'constexpr int ASK_SECONDS = 15;' in trial and
      'constexpr std::chrono::milliseconds OUTCOME_WAIT{30000};' in trial and
      'CVariant{CGUIUtils::GetHadesString(63207, 57827)}, ASK_SECONDS * 1000);' in trial,
      'the question does not close itself after 15 s, or the mode is not followed for 30 s')
check('built', re.search(r'set\(SOURCES[^)]*Mode48Trial\.cpp', read('xbmc/windowing/CMakeLists.txt')) is not None,
      'Mode48Trial.cpp is not built')

# the strings
po = read('addons/resource.language.en_gb/resources/strings.po')


def entry(text, ctx):
    e = re.search(r'msgctxt "#%d"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"\n' % ctx, text)
    return (e.group(1), e.group(2)) if e else None


core = [entry(po, n) for n in range(63202, 63208)]
check('core-strings', all(core) and core[0][0] == 'Try 48 Hz on this display' and
      core[1][0].startswith('Off (the default): ') and 'Risk: ' in core[1][0] and '15 seconds' in core[1][0] and
      core[2][0] == '48 Hz' and '{0} seconds' in core[3][0] and core[4][0] == 'Go back' and
      core[5][0] == 'Keep 48 Hz', 'no label 63202, help 63203 and question 63204 to 63207 that say it')
estuary = {}
for lang in ('en_gb', 'es_es', 'es_ar', 'es_mx'):
    t = read('addons/skin.estuary/language/resource.language.%s/strings.po' % lang)
    estuary[lang] = [entry(t, n) for n in range(57822, 57828)]
same = all(core) and all(all(estuary[l]) and all(estuary[l][i][0] == core[i][0] for i in range(6)) for l in estuary)
check('estuary-strings', same and all(estuary[l][i][1] for l in ('es_es', 'es_ar', 'es_mx') for i in range(6)) and
      all(estuary[l][3][1].count('{0}') == 1 for l in ('es_es', 'es_ar', 'es_mx')),
      'Estuary 57822 to 57827 are not the core strings in its four languages, translated in the three Spanish ones')
es = {l: estuary[l][1][1] if same else '' for l in estuary}
check('spanish-variants', same and 'vídeo' in es['es_es'] and 'pulsa Atrás' in es['es_es'] and '47,952' in es['es_es'] and
      'vídeo' not in es['es_ar'] and 'esperá' in es['es_ar'] and 'presioná' in es['es_ar'] and
      'vídeo' not in es['es_mx'] and 'presiona Atrás' in es['es_mx'] and '47.952' in es['es_mx'],
      'the Spanish of Spain, of Argentina and of Mexico are not each their own')
check('strings-taken', re.search(r'if \(labelId >= 63200 && labelId <= 63219\)\s+return CGUIUtils::GetHadesString\('
                                 r'labelId, labelId - 63200 \+ 57820\);',
                                 read('xbmc/settings/dialogs/GUIDialogSettingsBase.cpp')) is not None,
      'the settings dialog does not take 63200 and on from Estuary\'s 57820 and on')

if fails:
    print('FAILED (%d)' % fails)
else:
    print('ALL PASSED')
sys.exit(1 if fails else 0)
