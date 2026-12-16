#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""lipsync_src.py <kodi tree>: "Lip sync with the sound on another output" (audiooutput.hadeslipsync) where Kodi takes
it, checked in the source (lipsync_test.cpp checks utils/LipSync.h itself): an expert setting, off by default; with it
off, the display latency of the render manager is that of advancedsettings.xml alone and nothing else is read
(CRenderManager::LipSyncMs() returns 0 before it reads the outputs or the display) nor chosen again during a video;
on, it is added to it, chosen with the mode's interlacing, and again when the sound outputs or the display change; the
windowing system says the latencies of each EDID it takes the display from; the audio engine says which output it
has open, and whether its card is a USB one and its name; the label and the help in English and in the three Spanish
variants, and where the settings dialog takes them. One line per check, "ok: <check>" or "FAIL: <check>: <why>",
then ALL PASSED or FAILED (n). Each mutant of mutants.py that names this check takes one rule out, and the check of
that rule must fail."""
import re
import sys

K = sys.argv[1]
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


# the setting: a boolean of System > Audio, expert level, off by default
xml = read('system/settings/settings.xml')
m = re.search(r'<setting id="audiooutput\.hadeslipsync" type="boolean" label="63200" help="63201">(.*?)</setting>',
              xml, re.S)
check('setting-expert-off', m is not None and '<level>3</level>' in m.group(1) and
      '<default>false</default>' in m.group(1) and '<control type="toggle" />' in m.group(1),
      'audiooutput.hadeslipsync is not a toggle of the expert level, off by default')
check('setting-name', 'static constexpr auto SETTING_AUDIOOUTPUT_HADESLIPSYNC = "audiooutput.hadeslipsync";' in
      read('xbmc/settings/Settings.h'), 'no CSettings::SETTING_AUDIOOUTPUT_HADESLIPSYNC of that name')

# the render manager
rm = read('xbmc/cores/VideoPlayer/VideoRenderers/RenderManager.cpp')
tweak = body(rm, 'void CRenderManager::UpdateLatencyTweak()')
check('added-to-the-manual-latency', re.search(
      r'const float manual =\s+CServiceBroker::GetSettingsComponent\(\)->GetAdvancedSettings\(\)->GetLatencyTweak\('
      r'refresh,\s+isHDREnabled\);\s+m_latencyTweak = static_cast<double>\(manual\) \+ '
      r'static_cast<double>\(LipSyncMs\(manual\)\);', tweak) is not None,
      'the display latency is not that of advancedsettings.xml plus LipSyncMs(), given that of advancedsettings.xml')
calls = len(re.findall(r'LipSyncMs\(', re.sub(r'//[^\n]*', '', rm)))
check('chosen-only-there', calls == 2 and 'LipSyncMs(manual)' in tweak,
      'LipSyncMs() is called elsewhere than in UpdateLatencyTweak() (%d times in the code, with its definition)'
      % calls)
lip = body(rm, 'int CRenderManager::LipSyncMs(float manualMs)')
off = lip.find('  if (!on && m_lipSyncTold.empty())\n    return 0;\n')
check('off-reads-nothing', lip != '' and off >= 0 and
      lip.find('m_lipSyncOn = on;') >= 0 and lip.find('m_lipSyncOn = on;') < off and
      'settings->GetBool(CSettings::SETTING_AUDIOOUTPUT_HADESLIPSYNC)' in lip and
      all(lip.find(s) > off for s in ('CSoundOutputsInUse::Get(', 'CDrivenDisplayLatency::Get()',
                                       'CDrivenDisplay::Get()', 'GetResInfo()', 'ChooseLipSync(', 'CLog::Log(')),
      'off (and never on), LipSyncMs() does not return 0 before it reads the outputs, the display or the mode')
check('the-mode-interlaced', re.search(r'const bool interlaced =\s+\(CServiceBroker::GetWinSystem\(\)->GetGfxContext\(\)'
                                       r'\.GetResInfo\(\)\.dwFlags &\s+D3DPRESENTFLAG_INTERLACED\) != 0;', lip)
      is not None and re.search(r'ChooseLipSync\(\s+on, manualMs, interlaced,', lip) is not None,
      'the interlacing of the mode in use is not what ChooseLipSync() is given')
check('generations-taken-first', lip.find('m_lipSyncSound = KODI::UTILS::CSoundOutputsInUse::Generation();') >= 0 and
      lip.find('m_lipSyncDisplay = KODI::UTILS::CDrivenDisplayLatency::Generation();') >= 0 and
      max(lip.find('m_lipSyncSound = '), lip.find('m_lipSyncDisplay = ')) < lip.find('CSoundOutputsInUse::Get('),
      'what LipSyncMs() chose with is not marked before it reads it (a change in between would be missed)')
frame = body(rm, 'void CRenderManager::FrameMove()')
again = re.search(r'if \(m_lipSyncOn && \(KODI::UTILS::CSoundOutputsInUse::Generation\(\) != m_lipSyncSound \|\|\s+'
                  r'KODI::UTILS::CDrivenDisplayLatency::Generation\(\) != m_lipSyncDisplay\)\)\s+'
                  r'UpdateLatencyTweak\(\);', frame)
check('chosen-again-on-a-change', again is not None,
      'FrameMove() does not choose again when the outputs or the display change, only while it is on')

# the windowing system: the latencies of each EDID it takes the display from
gbm = read('xbmc/windowing/gbm/WinSystemGbm.cpp')
sets = len(re.findall(r'UTILS::CDrivenDisplay::Set\(driven\);', gbm))
paired = len(re.findall(r'UTILS::CDrivenDisplay::Set\(driven\);\n(?:\s*//[^\n]*\n)*'
                        r'\s*UTILS::CDrivenDisplayLatency::Set\(UTILS::DeclaredLatencyOfEdid\(edid\)\);', gbm))
check('latency-of-each-edid', sets == 3 and paired == sets,
      'the latencies are not said with the display each time (%d displays, %d with their latencies)' % (sets, paired))

# the audio engine: the output it has open, and its card
ae = read('xbmc/cores/AudioEngine/Engines/ActiveAE/ActiveAE.cpp')
pub = body(ae, 'void CActiveAE::PublishSoundOutputs()')
mark = re.search(r'const std::string opened = m_openedDriver \+ \':\' \+ m_openedDevice;\s+'
                 r'for \(SoundOutput& o : outputs\)\s+o\.open = o\.device == opened;', pub)
check('open-output-said', mark is not None and pub.find('CSoundOutputsInUse::Set(outputs)') > mark.start(),
      'the output that the sink has open is not marked before the outputs are published')
check('usb-card-said', 'out.usbCard = d.m_cardOnUsb;' in pub and 'out.cardName = d.m_displayName;' in pub,
      'whether the card is a USB one, and its name, are not published')

# the strings
po = read('addons/resource.language.en_gb/resources/strings.po')


def entry(text, ctx):
    m = re.search(r'msgctxt "#%d"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"\n' % ctx, text)
    return (m.group(1), m.group(2)) if m else None


core = [entry(po, 63200), entry(po, 63201)]
check('core-strings', all(core) and core[0][0] == 'Lip sync with the sound on another output' and
      core[1][0].startswith('Off (the default): '), 'no label 63200 and help 63201 that say it')
estuary = {}
for lang in ('en_gb', 'es_es', 'es_ar', 'es_mx'):
    t = read('addons/skin.estuary/language/resource.language.%s/strings.po' % lang)
    estuary[lang] = [entry(t, 57820), entry(t, 57821)]
same = all(all(estuary[l]) and core[0] and core[1] and estuary[l][0][0] == core[0][0] and
           estuary[l][1][0] == core[1][0] for l in estuary)
check('estuary-strings', same and all(estuary[l][i][1] for l in ('es_es', 'es_ar', 'es_mx') for i in (0, 1)),
      'Estuary 57820 and 57821 are not the core strings in its four languages, translated in the three Spanish ones')
es = {l: estuary[l][1][1] if same else '' for l in estuary}
check('spanish-variants', same and 'vídeo' in es['es_es'] and 'compruébalo' in es['es_es'] and
      'vídeo' not in es['es_ar'] and 'vídeo' not in es['es_mx'] and 'comprobalo' in es['es_ar'] and
      'corregilo' in es['es_ar'] and 'compruébalo' in es['es_mx'],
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
