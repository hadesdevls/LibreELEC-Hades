#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# enginenow_src.py <Kodi tree>: what the picture engine says that it does, and why, in the source, what
# enginenow_test.cpp cannot run: every code of EngineNow.h has its words, the reasons that Estuary also shows with the
# same string as Estuary, and the settings that are named with the name they have; the words are there, in English and
# in Spanish, with the same numbers in them; it is all told on the pass of what is published, twice a second at most,
# page or no page, from what was just worked out; the times of a step-down are told where the drawing is lowered, in
# the three places that lower it, and are of the video that plays; and what happened to a video has its reason too.
# Prints FAIL lines and ENGINENOW-SRC PASSED or FAILED (n) last.
import os
import re
import sys
import xml.etree.ElementTree as ET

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


def code(text):
    text = re.sub(r'/\*.*?\*/', ' ', text, flags=re.S)
    text = re.sub(r'(?m)(^|\s)//.*$', ' ', text)
    return re.sub(r'\s+', ' ', text)


def body(text, head):
    a = text.find(head)
    b = text.find('\n}\n', a)
    return code(text[a:b]) if a >= 0 and b > 0 else ''


def strings(rel):
    return {int(n): (s, t) for n, s, t in re.findall(
        r'(?m)^msgctxt "#(\d+)"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"', read(rel))}


NOW = code(read('xbmc/utils/EngineNow.h'))
TEXT = code(read('xbmc/utils/EngineNowText.cpp'))
LEDGER = code(read('xbmc/utils/PlaybackLedger.h'))
GBM = read('xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp')
DRAWS = read('xbmc/cores/VideoPlayer/VideoRenderers/LinuxRendererGLES.cpp')
VARS = ET.fromstring(read('addons/skin.estuary/xml/Variables.xml') or '<x/>')

# ---- the words
tables = {name: dict((c, (int(n), bool(e))) for c, n, e in re.findall(r'\{"(\w+)", (\d+)(, Of::ESTUARY)?\}', rows))
          for name, rows in re.findall(r'constexpr Word (\w+)\[\] = \{(.*?)\};', TEXT)}
what, why, settings = (tables.get(n, {}) for n in ('WHAT', 'WHY', 'SETTINGS'))
way = NOW[NOW.find('inline Now Way('):NOW.find('inline Now Decide(')]
decide = NOW[NOW.find('inline Now Decide('):NOW.find('class CTold')]
done = {c for call in re.findall(r'\b(?:full|other)\(([^,;]*)', way) for c in re.findall(r'(?<!== )"(\w+)"', call)}
done |= {c for c in re.findall(r'(?<!== )"(\w+)"', re.search(r'now\.what = ([^;]*);', decide)[1])}
need(len(done) == 23 and done == set(what), 'each of the %d things that are done has its words%s' % (
    len(done), ''.join(' ' + c for c in sorted(done ^ set(what)))))


def skin(name, prop):
    found = {}
    for var in VARS.iter('variable'):
        if var.get('name') == name:
            for value in var:
                word = re.search(r'\$(ADDON\[skin\.estuary |LOCALIZE\[)(\d+)\]', value.text or '')
                for c in re.findall(r'\(%s\),(\w+)\)' % re.escape(prop), value.get('condition') or ''):
                    found[c] = (int(word[2]), word[1].startswith('ADDON'))
    return found


reasons = skin('HadesDVReasonVar', 'hades.dv.reason')
need(len(reasons) == 42 and all(why.get(c) == w for c, w in reasons.items()),
     'the %d reasons of Dolby Vision are told as Estuary tells them%s' % (
         len(reasons), ''.join(' ' + c for c, w in reasons.items() if why.get(c) != w)))
untold = skin('HadesHdrWhyVar', 'hades.sum.arg')
need(len(untold) == 7 and all(why.get(c) == w for c, w in untold.items()), 'and those of an HDR that does not arrive')
plus = skin('HadesSumVar', 'hades.sum.arg') or {}
for var in VARS.iter('variable'):
    for value in var:
        if 'hdr10plus_not_sent' in (value.get('condition') or ''):
            word = re.search(r'\$LOCALIZE\[(\d+)\]', value.text or '')
            arg = re.search(r'\(hades\.sum\.arg\),(\w+)\)', value.get('condition'))
            plus['plus' + arg[1]] = (int(word[1]), False)
plus = {c: w for c, w in plus.items() if c.startswith('plus')}
need(len(plus) == 5 and all(why.get(c) == w for c, w in plus.items()), 'and those of an HDR10+ that does not')
codes = {c for call in re.findall(r'\bother\([^,;]*, ([^;()]*)', way) for c in re.findall(r'(?<!== )"(\w+)"', call)} - {'plus'}
codes |= set(re.findall(r'\bcause\.other = "(\w+)"', way))
codes |= {c for text in re.findall(r'\blowered = ([^;]*);', decide) for c in re.findall(r'"(\w+)"', text)}
codes |= set(re.findall(r'over\.lowered = "(\w+)"', TEXT))
codes |= {c for text in re.findall(r'(?:Cause::Other\(|cause\.(?:other|lowered) = )([^;]*);', LEDGER)
          for c in re.findall(r'"(\w+)"', text)}
need(len(codes) == 22 and codes <= set(why) | set(settings),
     'each of the %d reasons of its own has its words%s' % (
         len(codes), ''.join(' ' + c for c in sorted(codes - set(why) - set(settings)))))
labels = {}
for s in ET.fromstring(read('system/settings/settings.xml') or '<x/>').iter('setting'):
    labels[s.get('id')] = s.get('label')
NAMED = {'madeplus': 'hadesdvfromhdr10plusmode', 'madehdr10': 'hadesdvfromhdr10', 'madehlg': 'hadeshlgasdv',
         'menusdv': 'hadesdvsdrvideo', 'menusexpand': 'hadesdvsdrexpand', 'sdrhdr10': 'hadessdrashdr10',
         'mapped': 'hadeshdr10adapt'}
need(set(settings) == set(NAMED) and
     all(labels.get('videoscreen.' + s) == str(settings[c][0]) for c, s in NAMED.items()),
     'a setting is named with its own name%s' % ''.join(
         ' ' + c for c, s in NAMED.items() if labels.get('videoscreen.' + s) != str(settings.get(c, (0,))[0])))
kodi = strings('addons/resource.language.en_gb/resources/strings.po')
estuary = strings('addons/skin.estuary/language/resource.language.en_gb/strings.po')
spanish = strings('system/language-overlay/resource.language.es_es/strings.po')
used = [w for t in tables.values() for w in t.values()]
used += [(int(n), False) for n in re.findall(r'Text\((\d+)\)', TEXT)]
used += [(int(n), False) for n in re.findall(r'What::STEP: return Text\(entry\.count > 0 \? (\d+) : \d+\)',
                                             code(read('xbmc/utils/PlaybackWatch.cpp')))]
missing = sorted({n for n, e in used if n not in (estuary if e else kodi)})
need(len(used) > 80 and not missing, 'every string is there%s' % ''.join(' %d' % n for n in missing))
own = range(67770, 67788)
fields = re.compile(r'\{[^}]*\}')
need(all(n in kodi and n in spanish and spanish[n][0] == kodi[n][0] and spanish[n][1] and
         sorted(fields.findall(kodi[n][0])) == sorted(fields.findall(spanish[n][1])) for n in own),
     'the new ones in Spanish too, with the same numbers in them')
need([fields.findall(kodi.get(n, ('',))[0]) for n in (67776, 67782, 67783)] ==
     [['{0:.1f}', '{1:.1f}'], ['{0:s}'], ['{0:d}', '{1:d}']], 'and of the kind that they are given')

# ---- the pass
info = body(GBM, 'void CWinSystemGbmGLESContext::PublishDVInfo(bool force)')
at = info.find('TellEngineNow(info, now);')
need(code(GBM).count('TellEngineNow(info, now);') == 1 and
     0 < info.find('m_dvPublishTime = now;') < info.find('info["hades.dv.layers"] = m_dvConvertBridge->ConversionLayers();')
     < info.find('info["hades.dv.step"] =') < at < info.find('home->SetProperty(key, value);') <
     info.find('WatchPlayback(info, now);'),
     'it is told once for each time that something is published, from what was worked out, and before what looks at it')
tell = body(GBM, 'void CWinSystemGbmGLESContext::TellEngineNow(')
need(0 < tell.find('m_engineNow = ENGINE::Decide(facts);') < tell.find('m_engineTold.Take(video,') <
     tell.find('ENGINE::Publish(m_engineTold, info);'), 'what is told is what held')
keys = re.search(r'for \(const char\* key : \{([^}]*)\}\) info\[key\] = "";', TEXT)
need(keys is not None and set(re.findall(r'"([\w.]+)"', keys[1])) ==
     {'hades.now.' + k for k in ('state', 'what', 'why', 'code', 'since', 'was')} ==
     set(re.findall(r'"(hades\.now\.\w+)"', TEXT)), 'every key is always set, so that none is left of another video')
need('facts.step = m_dvStepBase; facts.guiStep = m_dvStepLevel;' in tell and
     'facts.step = facts.guiStep = m_stereoLevel;' in tell and
     'facts.stepSet = m_dvStepForced >= 0;' in tell and 'facts.stepSet = m_convStep.Forced() >= 0;' in tell,
     'the level is the one that the pictures are drawn at, with and without something over them')
need('m_hdr10AdaptShownNs.load(std::memory_order_relaxed) <= 1000000000)' in tell,
     'a picture is said to be mapped where one was drawn so in the last second')
need('m_upscaleRequested && !UpscalerUsable();' in tell, 'an upscaler is said to be off where it was asked for')
need(re.search(r'if \(video != m_stepTookVideo\) \{ m_stepTookVideo = video; m_dvStepTook = m_convStepTook = m_chromaTook = \{\}; '
               r'm_chromaLowered = false; \}',
               tell) is not None, 'the times are of this video')
took = body(GBM, 'void CWinSystemGbmGLESContext::StepTook::Take(')
need('if (step.changed && step.to > step.from)' in took and 'step.knownMs[0] > 0.0 ? step.knownMs[0]' in took,
     '... where the drawing was lowered, of a picture at full quality')
need(body(GBM, 'void CWinSystemGbmGLESContext::DVStepReport(').count('m_dvStepTook.Take(step);') == 1 and
     body(GBM, 'void CWinSystemGbmGLESContext::ConvStepReport(').count('m_convStepTook.Take(step);') == 1,
     '... of native output and of a rebuilt picture')
chroma = code(DRAWS)
need(chroma.count('window->KodiChromaLowered(false);') == 1 and
     re.search(r'if \(m_chroma\.Presented\(outcome\.late, periodMs\)\) \{.{0,700}?window->KodiChromaLowered\(true\); m_reloadShaders = true;',
               chroma) is not None and
     re.search(r'if \(m_chroma\.Timed\(ms, periodMs\)\) \{.{0,700}?lowered\(w\.averageMs, w\.periodMs\); m_reloadShaders = true;',
               chroma) is not None, '... and of the ordinary renderer, which begins each video with its best filter')

# ---- what happened
watch = code(read('xbmc/utils/PlaybackWatch.cpp'))
need('facts.step = m_engineStep; facts.cause = m_engineNow.cause;' in body(GBM, 'void CWinSystemGbmGLESContext::WatchPlayback(')
     and 'happened.step = facts.step; happened.cause = facts.cause;' in watch and
     'happened.sourceShort = m_meter.Now() == State::SHORT;' in watch and
     'info[row.why] = ENGINE_NOW::WhyText(entry->cause);' in watch, 'what happened is told with its reason')

if fails:
    print('ENGINENOW-SRC FAILED (%d)' % len(fails))
    sys.exit(1)
print('ENGINENOW-SRC PASSED')
