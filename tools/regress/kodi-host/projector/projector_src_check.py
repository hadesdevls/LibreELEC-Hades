#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""projector_src_check.py: what no host test of the projector control runs, read in its source
(xbmc/network/ProjectorControl.cpp): every notice that the control gives (Notify()) is made of strings that are
translated, a string of the control (Text(), the core strings 62700-62769 with their Estuary twins) or a word of
the player information (Word(), an Estuary string, whose English is only its fallback), and of names (the brand, a
mode, an address): no English text of its own, which a Spanish interface would show as it is (1.2: "picture mode"
and "lens memory" in the notice of a command the projector refused). Hades 1.2.3: the anamorphic mode of a JVC sent
after its lens memory, the kind of signal refined by whether a video plays and by the gamut the renderer feeds, the band
of a scope picture told to the renderer and to the skin, the slides of Estuary for each step of it in the windows at
the top and the bottom of the screen, the subtitles kept in it, and the defaults of the new settings. 3.0: the window
of the projector's own controls (dialogs/GUIDialogHadesProjector.cpp), its texts, where it opens from and its place in
both skins.

usage: projector_src_check.py <Kodi tree> <overlay/xml of the Hades skin>
Prints "ok: ..." or "FAIL: ..." for each check and "PROJECTOR-SRC PASSED" or "PROJECTOR-SRC FAILED (n)".
"""
import pathlib
import re
import sys

src = (pathlib.Path(sys.argv[1]) / 'xbmc/network/ProjectorControl.cpp').read_text(encoding='utf-8')
fails = 0
checks = 0


def check(ok, what):
    global fails, checks
    checks += 1
    fails += not ok
    print(('ok: ' if ok else 'FAIL: ') + what)


def argument(text, at):
    """the text between the parenthesis at `at` and the one that closes it (strings taken whole)"""
    depth, i, out = 0, at, []
    while i < len(text):
        c = text[i]
        if c == '"':
            j = i + 1
            while text[j] != '"':
                j += 2 if text[j] == '\\' else 1
            out.append(text[i:j + 1])
            i = j + 1
            continue
        if c == '(':
            depth += 1
        elif c == ')':
            depth -= 1
            if depth == 0:
                return ''.join(out)[1:]
        out.append(c)
        i += 1
    return None


calls = [m.start() for m in re.finditer(r'(?<![:\w])Notify\(', src)]
check(len(calls) >= 5, f'the notices of the control are found in its source ({len(calls)} calls of Notify())')
for at in calls:
    line = src.count('\n', 0, at) + 1
    arg = argument(src, at + len('Notify'))
    if arg is None:
        check(False, f'line {line}: the call of Notify() is read to its end')
        continue
    # (the English of a word of the player information is its fallback only)
    rest = re.sub(r'Word\(\d+,\s*"(?:[^"\\]|\\.)*"\)', 'Word()', arg)
    # (": " between two of them is no text)
    texts = [x for x in re.findall(r'"(?:[^"\\]|\\.)*"', rest) if re.search(r'[A-Za-z]', x)]
    check(not texts, f'line {line}: the notice has no English text of its own'
                     f'{": " + ", ".join(texts) if texts else ""}')
    ids = [int(x) for x in re.findall(r'Text\((\d+)\)', arg)]
    check(all(62700 <= i <= 62769 or 66358 <= i <= 66427 for i in ids),
          f'line {line}: its strings are strings of the control ({ids})')


# Hades: the thread of the control sleeps while it is off, and the test of the connection can be cancelled and is
# waited for a bounded time
def body(text, signature):
    at = text.find(signature)
    if at < 0:
        return ''
    start = text.index('{', at)
    depth = 0
    for i in range(start, len(text)):
        if text[i] == '{':
            depth += 1
        elif text[i] == '}':
            depth -= 1
            if depth == 0:
                return text[start:i + 1]
    return ''


process = body(src, 'void CProjectorControl::Process(')
check(re.search(r'int ms = ControlWaitMs\(!m_configRead \|\| m_config\.Active\(\) \|\| m_testAsked != 0\);', process) and
      re.search(r'if \(ms < 0\)\s*m_wake\.Wait\(\);', process),
      'while the control is off its thread waits until it is woken (ControlWaitMs(), m_wake.Wait())')
# (Hades 1.2.3: ... and it runs, with no projector, while the player controls are always kept in a band)
hdr = (pathlib.Path(sys.argv[1]) / 'xbmc/network/ProjectorControl.h').read_text(encoding='utf-8')
check(re.search(r'return brand != Brand::NONE \|\| osd == static_cast<int>\(OsdSafe::ALWAYS\);', hdr) and
      re.search(r'RegisterCallback\([^;]*CSettings::SETTING_VIDEOSCREEN_HADESPROJECTOROSD,', src),
      'the thread runs with no projector where the player controls are always kept in a band, and that setting wakes it')
changed = body(src, 'void CProjectorControl::OnSettingChanged(')
check(changed.rstrip('}').rstrip().endswith('m_wake.Set();') and 'SETTING_VIDEOSCREEN_HADESPROJECTOR,' in src,
      'turning the control on wakes the thread (OnSettingChanged() of the protocol sets m_wake)')
action = body(src, 'void CProjectorControl::OnSettingAction(')
check('WaitOnEvent' not in action, 'the test is not waited for under the busy dialog, which cannot be cancelled')
check('GetWindow<CGUIDialogProgress>' in action and 'progress->SetCanCancel(true);' in action and
      'progress->IsCanceled()' in action, 'the test is waited for with a progress that can be cancelled')
check(re.search(r'const int limitMs = TestWaitMs\(Timeouts\(\)\);', action) and
      re.search(r'if \(elapsedMs >= limitMs\)\s*break;', action), 'the test is waited for TestWaitMs() at most')
check('m_testAsked.compare_exchange_strong(asked, 0)' in action and re.search(r'm_testStop = true;', action),
      'a test given up is taken back, or stopped')
check('if (m_testDoneNumber == number)' in action, 'the answer of a test given up is never shown for the next one')
check('MakeSession(config, &m_testStop, {}, Written::ALL)' in body(src, 'std::string CProjectorControl::RunTest('),
      'the talk of the test stops when it is given up')
check(re.search(r'm_bStop = true;\s*m_stopTalk = true;\s*m_testStop = true;\s*m_wake\.Set\(\);\s*StopThread\(true\);',
                body(src, 'CProjectorControl::~CProjectorControl(')),
      'a talk or a test that runs while Kodi stops is stopped')
# every string of the control, in the core and in Estuary, translated
tree = pathlib.Path(sys.argv[1])
core = (tree / 'addons/resource.language.en_gb/resources/strings.po').read_text(encoding='utf-8')
langs = {l: (tree / f'addons/skin.estuary/language/resource.language.{l}/strings.po').read_text(encoding='utf-8')
         for l in ('en_gb', 'es_es', 'es_ar', 'es_mx')}


def entry(t, i):
    m = re.search(r'msgctxt "#%d"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"' % i, t)
    return m.groups() if m else None


ids = sorted({int(x) for x in re.findall(r'\bText\((\d+)\)', src)})
# (3.0: those from 66358 are in the core alone, translated by the files that Hades lays over those of Kodi)
overlays = {l: (tree / f'system/language-overlay/resource.language.{l}/strings.po').read_text(encoding='utf-8')
            for l in ('es_es', 'es_ar', 'es_mx')}
bad = []
for i in ids:
    c = entry(core, i)
    if i >= 66358:
        bad += [f'{i}/{l}' for l, t in overlays.items() if not c or not entry(t, i) or entry(t, i)[0] != c[0] or not entry(t, i)[1]]
        continue
    for l, t in langs.items():
        e = entry(t, 54700 + i - 62700)
        if not c or not e or e[0] != c[0] or (l != 'en_gb' and not e[1]):
            bad.append(f'{i}/{l}')
dialog = (tree / 'xbmc/dialogs/GUIDialogHadesProjector.cpp').read_text(encoding='utf-8')
bad += [f'{i}/{l}' for i in (*range(66358, 66450), *range(66900, 66931)) for l, t in overlays.items()
        if not entry(core, i) or not entry(t, i) or entry(t, i)[0] != entry(core, i)[0] or not entry(t, i)[1]]
check(ids and not bad, f'the {len(ids)} strings of the control are in the core and in Estuary, translated'
                       f'{": not " + ", ".join(bad) if bad else ""}')
# ... and the words of the player information that it uses (Word(): Estuary's alone), translated
words = sorted({int(x) for x in re.findall(r'\bWord\((\d+),', src)})
badw = [f'{i}/{l}' for i in words for l, t in langs.items() if not entry(t, i) or (l != 'en_gb' and not entry(t, i)[1])]
check(words and not badw, f'the {len(words)} words of the player information that it uses are in Estuary, translated'
                          f'{": not " + ", ".join(badw) if badw else ""}')

# ---- Hades 1.2.3 (requests of a JVC NZ800 owner): what no host test runs of the three changes
tick = body(src, 'void CProjectorControl::Tick(')
send = body(src, 'void CProjectorControl::Send(')
# the anamorphic mode of a JVC: after its lens memory (an installation mode recalls one of its own), never before it
memory_at = send.find('result = session->SetLensMemory(memory);')
anam_at = send.find('result = session->SetAnamorphic(anamorphic);')
check(0 <= memory_at < anam_at, 'the anamorphic mode is sent after the lens memory in a talk')
check(re.search(r'SetLensMemory\(memory\);.*?m_sentAnamorphic = ANAMORPHIC_UNKNOWN;.*?SetAnamorphic\(anamorphic\)', send,
                re.S), 'a lens memory recalled marks the anamorphic mode as unknown, so the one of its class is sent again')
check(re.search(r'const bool anamorphicDue = config\.lens && lens\.anamorphic != NO_ANAMORPHIC &&\s*'
                r'lens\.anamorphic != m_sentAnamorphic && \(!lensWaits \|\| lensDue\);', tick),
      'the anamorphic mode waits for a lens memory that waits (the quiet time of a lens that moved)')
check('AnamorphicModesOf(config.brand) ? value : NO_ANAMORPHIC' in src,
      'an anamorphic mode is read only for a protocol that has it (JVC)')
# the menus and SDR in a wide gamut: the kind of signal refined with whether a video plays and the gamut fed
check(re.search(r'KindOf\(fed\.signalAge < 2\.0 \? fed\.signal : Signal::NONE, playing,\s*'
                r'fed\.gamutAge < 2\.0 \? fed\.gamut : 0,', tick) and 'm_signal.Update(now, kind' in tick,
      'the kind followed is the signal refined by whether a video plays (IsPlayingVideo: paused is playing) and its gamut')
check(re.search(r'const bool playing = player && player->IsPlayingVideo\(\);', tick),
      'whether a video plays is IsPlayingVideo() (a video paused with its controls shown plays)')
rm = (tree / 'xbmc/cores/VideoPlayer/VideoRenderers/RenderManager.cpp').read_text(encoding='utf-8')
check(re.search(r'if \(PROJECTOR::GamutWanted\(\)\)\s*PROJECTOR::FeedGamut\(m_pRenderer->SdrGamutOut\(\)\);', rm) and
      'SetGamutWanted(config.brand != Brand::NONE);' in tick,
      'the renderer feeds the gamut of its SDR picture while the control is on')
gles = (tree / 'xbmc/cores/VideoPlayer/VideoRenderers/LinuxRendererGLES.h').read_text(encoding='utf-8')
# (2.0: an SDR video drawn into the container that videoscreen.hadessdrgamut asks for says that container, as a
# mapped one does: 1 BT.2020, 2 DCI-P3, which KindOf() of ProjectorPolicy.h takes)
check(re.search(r'return m_passthroughHDR \|\| !m_sdrWide\s*\? 0\s*'
                r': m_sdrWideMapped \|\| m_sdrWidePlain \? m_sdrContainer\s*: 1;', gles),
      "Kodi's GLES renderer says the gamut it drew the SDR picture into (BT.2020, or the container of a mapping or "
      "of an SDR video drawn into a wide one)")
# the player controls and the subtitles inside a scope picture: told to the skin and the renderer at both ends of Tick()
check(tick.count('FollowOsd(config, playing,') == 2 and
      'FollowOsd(config, playing, config.lens && ShowsScope(m_lens.Now()));' in tick,
      'the band is followed both where no projector is (always) and where one is (its scope picture)')
follow = body(src, 'void CProjectorControl::FollowOsd(')
check('SetSafeBand(band);' in follow and '"SetProperty(hades.osd.insetsteps,{},home)"' in follow and
      '"ClearProperty(hades.osd.insetsteps,home)"' in follow and 'TMSG_EXECUTE_BUILT_IN' in follow,
      'the band goes to the renderer and, on the thread of the interface, to the skin (hades.osd.insetsteps)')
check(re.search(r'now - m_osdToldAt < OSD_RETELL_SECONDS', follow),
      'the skin is told again while there is a band (a skin loaded again has lost it)')
# (2.0: the crop of a Matroska file may be told to the overlays before the video rectangle, kodi-9706)
# (3.0: and first to the shape of the user's screen, which narrows the view whether there is a band or not)
check(len(re.findall(r'const bool shape = SubtitleShape\(view\);\s*const bool band = SubtitleBand\(view\) \|\| shape;\s*'
                     r'(?:m_overlays\.SetContainerCrop\([^;\n]*\);[^\n]*\n\s*)?'
                     r'm_overlays\.SetVideoRect\(src, dst, view\);\s*'
                     r'(?://[^\n]*\n\s*)?m_overlays\.SetBitmapsKeptInView\(m_pRenderer->ActiveAreaZoomed\(\) \|\| band\);',
                     rm)) == 2,
      'both places that place the subtitles narrow their view to the band, and keep bitmap subtitles inside it')
sb = body(rm, 'bool SubtitleBand(')
check('gfx.IsFullScreenVideo()' in sb and 'RenderStereoMode::MONO' in sb and 'PROJECTOR::InsetOf(band, frame)' in sb,
      'the subtitles are narrowed only in a fullscreen video in 2D, by the inset of the band')
# the skin: each step of InsetSteps() has its slide, both ways, and the windows at the top and the bottom take them
skin = tree / 'addons/skin.estuary/xml'
anim = (skin / 'Includes_Animations.xml').read_text(encoding='utf-8')


def include(name):
    m = re.search(r'<include name="%s">(.*?)</include>' % name, anim, re.S)
    return m.group(1) if m else ''


steps = [4, 8, 16, 32, 64, 128]
for name, sign in (('HadesOsdInsetDown', ''), ('HadesOsdInsetUp', '-')):
    inc = include(name)
    got = [(int(a), int(b)) for a, b in re.findall(
        r'<animation effect="slide" end="0,(-?\d+)" time="0" condition="String\.Contains\(Window\(Home\)\.Property\('
        r'hades\.osd\.insetsteps\),_(\d+)_\)">Conditional</animation>', inc)]
    check(got == [(int(sign + str(s)), s) for s in steps], f'{name}: a slide of each step 4 to 128, {"up" if sign else "down"} ({got})')
where = {'VideoOSD.xml': ('HadesOsdInsetUp', 1), 'DialogSeekBar.xml': ('HadesOsdInsetUp', 3),
         'Custom_1109_TopBarOverlay.xml': ('HadesOsdInsetDown', 2), 'DialogNotification.xml': ('HadesOsdInsetDown', 1),
         'DialogVolumeBar.xml': ('HadesOsdInsetDown', 1)}
for f, (name, n) in where.items():
    t = (skin / f).read_text(encoding='utf-8')
    other = 'HadesOsdInsetDown' if name == 'HadesOsdInsetUp' else 'HadesOsdInsetUp'
    check(t.count('<include>%s</include>' % name) == n and other not in t, f'{f}: {n} x {name}, none the other way')
inc = (skin / 'Includes.xml').read_text(encoding='utf-8')
touch = re.search(r'<include name="TouchBackOSDButton">(.*?)</control>\s*</include>', inc, re.S)
check(touch and '<include>HadesOsdInsetDown</include>' in touch.group(1), 'the back button of the touch mode slides down')
# the settings: each new one at the default that changes nothing, and the anamorphic modes only for JVC
xml = (tree / 'system/settings/settings.xml').read_text(encoding='utf-8')


def setting(sid):
    m = re.search(r'<setting id="%s"[^>]*>(.*?)</setting>' % re.escape(sid), xml, re.S)
    return m.group(1) if m else ''


for sid, default in (('videoscreen.hadesprojectormodemenus', '-2'), ('videoscreen.hadesprojectormodesdr2020', '-2'),
                     ('videoscreen.hadesprojectormodesdrp3', '-2'), ('videoscreen.hadesprojectoranamorphicnarrow', '-1'),
                     ('videoscreen.hadesprojectoranamorphicwide', '-1'), ('videoscreen.hadesprojectoranamorphicwidest', '-1'),
                     ('videoscreen.hadesprojectorosd', '1')):
    check(f'<default>{default}</default>' in setting(sid), f'{sid}: default {default}')
check(all('<condition setting="videoscreen.hadesprojector" operator="is">1</condition>' in setting(s)
          for s in ('videoscreen.hadesprojectoranamorphicnarrow', 'videoscreen.hadesprojectoranamorphicwide',
                    'videoscreen.hadesprojectoranamorphicwidest')), 'the anamorphic modes are shown for JVC only')
check('<dependency type' not in setting('videoscreen.hadesprojectorosd'),
      'the player controls inside a scope picture is shown with no projector chosen too (always, by hand)')
check('<dependency type="visible" setting="videoscreen.hadesprojector">1</dependency>' in setting('videoscreen.hadesprojectorstereo') and
      '<default>true</default>' in setting('videoscreen.hadesprojectorstereo'), 'switched to 3D: for JVC only, on')
gl = (tree / 'xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp').read_text(encoding='utf-8')
check(re.search(r'const STEREO::Shown shown = StereoOutputShown\(\);\s*PROJECTOR::FeedUntoldStereo\(KODI::GUILIB::STEREO_OUTPUT::WholeEyesFrame'
                r'\(m_nWidth, m_nHeight\)\s*\? PROJECTOR::UntoldStereo::NONE\s*'
                r': shown == STEREO::Shown::SIDE_BY_SIDE_UNTOLD \? PROJECTOR::UntoldStereo::SIDE_BY_SIDE\s*'
                r': shown == STEREO::Shown::OVER_UNDER_UNTOLD \? PROJECTOR::UntoldStereo::TOP_AND_BOTTOM\s*'
                r': PROJECTOR::UntoldStereo::NONE\);', gl), 'only for 3D that the display is told nothing of')
# ---- 3.0: the projector's own controls, and the projector with the PC
app = (tree / 'xbmc/application/ApplicationMessageHandling.cpp').read_text(encoding='utf-8')
for msg, does in (('POWERDOWN', 'if (m_app.SetExitCode(EXITCODE_POWERDOWN))'), ('HIBERNATE', 'CServiceBroker::GetPowerManager().Hibernate();'),
                  ('SUSPEND', 'CServiceBroker::GetPowerManager().Suspend();')):
    check(re.search(r'case TMSG_%s:\s*(?://[^\n]*\n\s*)*if \((?:TV::HoldPower\(TMSG_%s\) \|\| )?PROJECTOR::HoldPower\(TMSG_%s\)\)\s*break;\s*%s' % (msg, msg, msg, re.escape(does)), app),
          f'{msg.lower()}: the projector is told first')
check(re.search(r'case TMSG_RESET:\s*PROJECTOR::PcRestarts\(\);\s*if \(m_app\.SetExitCode\(EXITCODE_REBOOT\)\)', app),
      'a restart is no going off')
power = (tree / 'xbmc/powermanagement/PowerManager.cpp').read_text(encoding='utf-8')
wake = body(power, 'void CPowerManager::OnWake(')
check(0 <= wake.find('WaitForNet()') < wake.find('PROJECTOR::PcWoke();'), 'the projector is turned on once the network is back')
for sid, default in (('poweron', 'false'), ('poweroff', 'false'), ('hours', 'false'), ('hourslimit', '0')):
    check(f'<default>{default}</default>' in setting('videoscreen.hadesprojector' + sid),
          f'videoscreen.hadesprojector{sid}: default {default}: nothing is sent that nobody chose')
check(re.search(r'<default></default>|<default/>|<default />', setting('videoscreen.hadesprojectorkinds')) and
      '<level>4</level>' in setting('videoscreen.hadesprojectorkinds'),
      'videoscreen.hadesprojectorkinds: nothing by default, and never shown as it is written')
display = (tree / 'xbmc/settings/DisplaySettings.cpp').read_text(encoding='utf-8')
where = (tree / 'xbmc/settings/Settings.h').read_text(encoding='utf-8')
own = re.findall(r'SETTING_VIDEOSCREEN_HADESPROJECTOR(?:CONTROLS|KINDS|POWERON|POWEROFF|HOURS|HOURSLIMIT)\s*=\s*"([^"]+)"', where)
check(len(own) == 6 and all(f'"{n}"' in display for n in own),
      f'each of them is among those that a reset of the picture settings knows ({len(own)})')
# the question at the TV when a projector that is of somebody else would be turned off: no answer is no
ask = body(src, 'void CProjectorControl::AskAtTheTv(')
check(re.search(r'ASK_SECONDS \* 1000\) ==\s*KODI::MESSAGING::HELPERS::DialogResponse::CHOICE_YES;', ask) and 'm_answer = yes ? 1 : -1;' in ask,
      'turned off only by a yes')
# ---- 3.0: its controls at the TV, as the settings of the picture of a video
D = 'CGUIDialogHadesProjector::'
check(re.search(r'if \(!on \|\| Yes\(66411, 66412\)\)\s*Ask\(POWER,', body(dialog, D + 'AddPower(')), 'turning it off by hand asks first')
everything = body(dialog, D + 'AddAll(')
check('return !hand->GetValue() || !FilmPlays() || Yes(66437, 66439);' in everything,
      'moving the lens by hand asks first while a film plays')
parts = [int(x) for x in re.findall(r'(?:Part|items)\((?:category, |)(\d{5})\)', everything)]
check(parts == [66431, 66432, 66433, 66434, 66407, 66434],
      f'by parts: light, picture, lens, by the kind of film, and turning it on and off ({parts})')
check('if (m_more)\n      items(picture, PROJECTOR::Part::MORE);' in everything and
      'm_more = CViewStateSettings::GetInstance().GetSettingLevel() >= SettingLevel::Advanced;' in body(dialog, D + 'OnInitWindow('),
      'the advanced ones are in sight from the beginning at that level, and where they are asked for')
check('MemoryText(' in body(dialog, D + 'AddLens(') and 'SetSelected' not in dialog,
      'no lens memory is marked as the one of now: the projector does not say which it is')
# (it never waits for the projector: what is asked goes to the thread of the control)
check('Request(ask)' in body(dialog, D + 'Ask(') and not re.search(r'CSession|MakeSession|WaitOnEvent|Sleep\(', dialog),
      'nothing in its window waits for the projector')
refresh = body(dialog, D + 'Refresh(')
check(0 <= refresh.find('LookAtIt()') < refresh.find('if (m_inside > 0)\n    return;') < refresh.find('Build();') and
      'shape != m_shape && !m_delayedSetting' in refresh,
      'its rows are made again only outside of what one of them runs, and once a change that waits is out')
check(re.findall(r'(?:\+\+|--)m_inside|m_inside\s*[-+]?=', body(dialog, D + 'OnMessage(')) == ['++m_inside', '--m_inside'] ==
      re.findall(r'(?:\+\+|--)m_inside|m_inside\s*[-+]?=(?!=)', dialog),
      'and it knows when one of them runs: counted in a message alone, since the window opens in one')
check('if (!control->GetControl()->HasFocus())\n    SET_CONTROL_FOCUS(control->GetID(), 0);' in body(dialog, D + 'FocusWanted('),
      'a row made again has the focus again, though its number is the one of before')
check('m_wanted = First();' in refresh and 'FocusWanted();' in refresh and 'm_wanted.clear();' in body(dialog, D + 'OnAction('),
      'the first row has the focus once it is there, until somebody moves')
check(re.search(r'if \(power && off\)\s*AddPower\([^;]*;\s*AddKinds\([^;]*;\s*if \(power && !off\)\s*AddPower\(', everything),
      'with the projector off, turning it on goes first')
check('if (m_following || !setting)\n    return;' in body(dialog, D + 'OnSettingChanged('),
      'what the projector says is not asked of it again')
check('NotTaken(id, done.ask, done.outcome);' in refresh and 'OutcomeText(outcome)' in body(dialog, D + 'NotTaken('),
      'what it does not take says why')
kept = ''.join(body(dialog, D + part + '(') for part in ('AddKept', 'AddKind', 'AddKindItem', 'AddPower', 'AddSetUp'))
check(kept.count('return Unlocked();') == dialog.count('return Unlocked();') == 7 and dialog.count('Settings()->Set') == 6,
      f'what is kept in the settings of Kodi asks for their code, where they are locked ({kept.count("return Unlocked();")})')
# without a projector, or with one that does not answer, it is chosen here and its address written
rows = body(dialog, D + 'InitializeSettings(')
check('if (!IsSetUp())\n    AddSetUp(Part(category, 62700));' in rows and
      re.search(r'AddAll\(category\);\s*(?://[^\n]*\n\s*)?if \(IsLost\(\)\)\s*AddSetUp\(Part\(category, 62700\)\);', rows) and
      'IsSetUp(), IsLost()' in re.sub(r'\s+', ' ', body(dialog, D + 'Shape(')), 'its window lets one choose the projector')
address = [set_[1] for set_ in re.findall(r'<setting id="videoscreen\.hadesprojector(address|password)".*?<control type="edit"([^>]*)>', (
    tree / 'system/settings/settings.xml').read_text(encoding='utf-8'), re.S)]
check(len(address) == 2 and all('delayed="true"' in a for a in address) and
      'true, hidden, label, true, true, label + 1)' in re.sub(r'\s+', ' ', body(dialog, D + 'AddSetUp(')) and
      'any_of(m_settingControls, typed) ? TYPING : DELAY' in body(dialog, D + 'GetDelayMs('),
      'an address that is typed with a keyboard is looked at once it is whole')
ids = sorted({int(x) for x in re.findall(r'(?<![\d.])(6[36]\d{3})(?!\d)', dialog)})
check(len(ids) > 30 and all(entry(core, i) for i in ids), f'its {len(ids)} texts are those of Kodi')
# where it opens from
read = lambda p: (tree / p).read_text(encoding='utf-8')
manager = read('xbmc/guilib/GUIWindowManager.cpp')
check('Add(new CGUIDialogHadesProjector);' in manager and 'DestroyWindow(WINDOW_DIALOG_HADES_PROJECTOR);' in manager and
      '{"hadesprojector", WINDOW_DIALOG_HADES_PROJECTOR}' in read('xbmc/input/WindowTranslator.cpp') and
      'GUIDialogHadesProjector.cpp' in read('xbmc/dialogs/CMakeLists.txt'), 'its window is one of those of Kodi, with a name for the skins')
check('ActivateWindow(WINDOW_DIALOG_HADES_PROJECTOR)' in body(read('xbmc/network/ProjectorDialog.cpp'), 'void ShowProjectorControls('),
      'it opens from Settings > System > Projector')
menu = read('xbmc/video/dialogs/GUIDialogVideoSettings.cpp')
check('if (PROJECTOR::ChosenBrand() != PROJECTOR::Brand::NONE)\n    AddButton(groupVideoStream, SETTING_VIDEO_HADES_PROJECTOR, 66405, '
      'SettingLevel::Basic);' in menu and
      re.search(r'settingId == SETTING_VIDEO_HADES_PROJECTOR\)\s*\{[^}]*Close\(\);[^}]*WINDOW_DIALOG_HADES_PROJECTOR, 0\);', menu),
      'and from the video settings of the player, where there is a projector')
# in both skins, with the film in view; and the player controls make way for it, as for the video settings
theme = pathlib.Path(sys.argv[2])
for name, place, layouts in (('Estuary', skin, ('DialogSettingsMiddle', 'DialogSettingsAside')),
                             ('Hades', theme, ('HadesSettingsMiddle', 'HadesSettingsAside'))):
    pages = {f: (place / f).read_text(encoding='utf-8') for f in ('DialogSettings.xml', 'Includes_SettingsDialog.xml', 'VideoOSD.xml', 'MusicOSD.xml')}
    named = dict(re.findall(r'<expression name="(\w+)">([^<]*)</expression>', pages['Includes_SettingsDialog.xml']))
    aside = re.findall(r'<include condition="\$EXP\[(\w+)\]">%s</include>' % layouts[1], pages['DialogSettings.xml'])
    middle = re.findall(r'<include condition="!\$EXP\[(\w+)\]">%s</include>' % layouts[0], pages['DialogSettings.xml'])
    said = named.get(aside[0], '') if len(aside) == 1 else ''
    check(aside == middle and all(f'Window.IsActive({w})' in said.split(' | ') for w in ('hadesprojector', 'hadespicture')),
          f'{name}: at the side of the picture, a film or the interface ({said})')
    for which in layouts:
        m = re.search(r'<include name="%s">(.*?)\n\t</include>' % which, pages['Includes_SettingsDialog.xml'], re.S)
        text = m.group(1) if m else ''
        # (the list and its rows of the Hades skin are in an include of their own)
        rows = 'HadesSettingsSheet' if 'content="HadesSettingsSheet"' in text else ''
        m = re.search(r'<include name="%s">(.*?)\n\t</include>' % rows, pages['Includes_SettingsDialog.xml'], re.S) if rows else None
        got = {n for n in ('5', '6') if re.search(r'<control type="\w+" id="%s">' % n, text + (m.group(1) if m else ''))}
        check(got == {'5', '6'} and re.search(r'<param name="header_id"(?: value="2" />|>2<)', text),
              f'{name}, {which}: its list, its heading and its help ({sorted(got)})')
        check('!Window.IsVisible(sliderdialog)' in text, f'{name}, {which}: out of sight under a slider')
    check('Window.IsVisible(osdvideosettings) | Window.IsVisible(hadesprojector)' in pages['VideoOSD.xml'] and
          '!Window.IsActive(osdvideosettings) + !Window.IsActive(hadesprojector)' in pages['MusicOSD.xml'],
          f'{name}: the player controls make way for it')
aside = re.search(r'<include name="DialogSettingsAside">(.*?)\n\t</include>', (skin / 'Includes_SettingsDialog.xml').read_text(encoding='utf-8'), re.S)
check(aside and '<param name="darken_bg" value="false" />' in aside.group(1) and '<right>40</right>' in aside.group(1),
      'Estuary: nothing darkens the film')
# (the drawing of a controller is there without one: it was never out of sight, and the help never in it)
for name, place in (('Estuary', skin), ('Hades', theme)):
    helps = re.findall(r'<control type="textbox" id="6">.*?</control>', (place / 'Includes_SettingsDialog.xml').read_text(encoding='utf-8'), re.S)
    check(len(helps) == 2 and not any('Control.IsVisible(100)' in h for h in helps) and
          sum('<visible>!Window.IsActive(peripheralsettings)</visible>' in h for h in helps) == 1, f'{name}: the help is in sight ({len(helps)})')
timers = (skin / 'Timers.xml').read_text(encoding='utf-8')
# (nothing over them: neither this window, which takes the keys, nor any other that does)
osd = re.search(r'<name>autoclosevideoosd</name>.*?</timer>', timers, re.S)
osd = osd.group(0) if osd else ''
check(re.search(r'<start reset="true">[^<]* \+ Window\.IsModalDialogTopmost\(videoosd\)</start>', osd) and
      '<reset>Window.IsActive(videoosd) + [!Window.IsModalDialogTopmost(videoosd) |' in osd,
      'Estuary: the player controls do not go by themselves under it')
# the help of its settings says all that there is
for l, t in langs.items():
    said = entry(t, 55705)
    check(said and said[0] == entry(core, 63705)[0] and all(w in (said[0] if l == 'en_gb' else said[1]) for w in (
        ('light', 'picture', 'lens', 'power') if l == 'en_gb' else ('luz', 'imagen', 'lente', 'encendido'))),
          f'{l}: the help of the settings of the projector says its light, its picture, its lens and its power')
print(f'{checks} checks')
print('PROJECTOR-SRC PASSED' if not fails else f'PROJECTOR-SRC FAILED ({fails})')
sys.exit(1 if fails else 0)
