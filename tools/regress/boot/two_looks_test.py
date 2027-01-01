# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades (3.0): the two looks, Estuary and Hades, that the LibreELEC settings add-on shows side by side once
# (hades_skin.py, LibreELEC-settings-9926), with stand-ins for Kodi (xbmc, xbmcgui), for oe and for log: asked once, only
# while Kodi rests on its home screen with Estuary, and after the wizard without waiting for the remote to rest; Estuary
# stays with anything but the card of Hades; a video that begins takes it away and it is asked again another day; (3.1)
# with Hades in place and kept, its window to choose the colour opens, once and over nothing else (9964). Also
# its window (Estuary selected, each picture there) and its strings in every language of the add-on.
# usage: two_looks_test.py <the add-on: its folder with resources/> [<folder with the pictures of the recipe>]
import json
import os
import re
import sys
import types
import xml.etree.ElementTree as ET

ADDON = sys.argv[1]
BRAND = sys.argv[2] if len(sys.argv) > 2 else ''
LIB = os.path.join(ADDON, 'resources', 'lib')
fails = 0


def check(ok, text):
    global fails
    fails += 0 if ok else 1
    print(('ok:   ' if ok else 'FAIL: ') + text)


# ---- the strings, in each language that the add-on has all of its texts in
def po(lang):
    text = open(os.path.join(ADDON, 'resources', 'language', lang, 'strings.po'), encoding='utf-8').read()
    return {int(m.group(1)): (m.group(2), m.group(3)) for m in re.finditer(
        r'msgctxt "#(\d+)"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"\n(?:\n|\Z)', text)}


IDS = (31360, 31361, 31362, 31363)
langs = {x: po(x) for x in sorted(os.listdir(os.path.join(ADDON, 'resources', 'language')))}
en = langs['resource.language.en_gb']
check(all(i in en for i in IDS), 'en_gb has the four texts')
# (those of the clock, 31350, came to the same languages)
whole = [x for x, s in langs.items() if 31350 in s and not x.endswith('en_gb')]
bad = [x for x in whole if any(i not in langs[x] or langs[x][i][0] != en[i][0] or not langs[x][i][1] for i in IDS)]
check(len(whole) > 60 and not bad, f'the {len(whole)} languages with the texts of Hades have them translated {bad}')
bad = [x for x in whole if x not in bad and langs[x][31363][1].count('%s') != 1]
check(not bad, f'with one place for the way to the setting {bad}')

# ---- the window
path = os.path.join(ADDON, 'resources', 'skins', 'Default', '1080i', 'service-LibreELEC-Settings-skin.xml')
try:
    window = ET.parse(path).getroot()
except Exception as e:
    check(False, f'the window is there and well formed ({e!r})')
    print(f'FAILED ({fails})')
    sys.exit(1)
check(window.findtext('defaultcontrol') == '101' and window.find('defaultcontrol').get('always') == 'true',
      'Estuary is the card that is selected when it opens')
buttons = {c.get('id'): c for c in window.iter('control') if c.get('type') == 'button'}
check(sorted(buttons) == ['101', '102'] and buttons['101'].findtext('label').startswith('Estuary.') and
      buttons['102'].findtext('label').startswith('Hades.'), 'two cards, named for who has them read aloud')
check(buttons['101'].findtext('onright') == '102' and buttons['102'].findtext('onleft') == '101',
      'left and right go from one to the other')
check(not [c for c in window.iter('onclick')], 'the window does nothing by itself')
art = {t.text for t in window.iter('texture') if t.text and '://' not in t.text}
art |= {t.get('diffuse') for t in window.iter('texture') if t.get('diffuse')}
check(art == {'skin-estuary.jpg', 'skin-hades.jpg', 'skin-mask.png'}, f'its pictures ({sorted(art)})')
if BRAND:
    check(all(os.path.isfile(os.path.join(BRAND, a)) for a in art), 'the recipe has them')

# ---- stand-ins
calls = []
state = {}


class Player:
    def isPlaying(self):
        return state['playing']


class WindowXMLDialog:
    def __new__(cls, xml, folder, skin, *a, **k):
        self = super().__new__(cls)
        self.opened = (xml, folder, skin)
        self.properties = {}
        return self

    def setProperty(self, name, value):
        self.properties[name] = value

    def close(self):
        calls.append('close')
        state['open'].set()

    def doModal(self):
        calls.append('open')
        state['open'].clear()
        self.onInit()
        calls.append(self.properties.get('change'))
        state['dialog'] = 13000
        answer = state['answer']
        if answer == 'video':
            state['playing'] = True
            state['gave_way'] = state['open'].wait(5)
        elif answer is not None:
            self.onClick(answer)
        state['dialog'] = 9999


class Monitor:
    def waitForAbort(self, seconds):
        state['waited'] = state.get('waited', 0) + 1
        for what in state.pop('then', {}).items():
            state.update([what])
        if state.get('seconds'):  # (what there is on the screen, second by second)
            state.update(state['seconds'].pop(0))
        return state['abort']


import threading  # noqa: E402

xbmc = types.ModuleType('xbmc')
xbmc.Player = Player
xbmc.Monitor = Monitor
xbmc.sleep = lambda ms: calls.append('sleep')
xbmc.getSkinDir = lambda: state['skin']
xbmc.getLocalizedString = lambda i: f'<{i}>'
xbmc.getGlobalIdleTime = lambda: state['idle']
xbmc.getCondVisibility = lambda c: {'System.ScreenSaverActive': state['screensaver'],
                                    'System.AddonIsEnabled(skin.hades)': state['hades']}[c]
xbmc.executeJSONRPC = lambda text: calls.append(json.loads(text)) or '{}'
xbmc.executebuiltin = lambda text, wait=False: calls.append(text)
xbmcgui = types.ModuleType('xbmcgui')
xbmcgui.WindowXMLDialog = WindowXMLDialog
xbmcgui.getCurrentWindowId = lambda: state['window']
xbmcgui.getCurrentWindowDialogId = lambda: state['dialog']
log = types.ModuleType('log')
log.INFO = log.ERROR = log.DEBUG = 0
log.log = lambda *a, **k: None
oe = types.ModuleType('oe')
oe.__cwd__ = '/addon'
oe.settings = {}
oe.read_setting = lambda m, s, default=None: oe.settings.get((m, s), default)
oe.write_setting = lambda m, s, v, main_node='settings': oe.settings.__setitem__((m, s), v)
oe._ = lambda i: {31363: 'ANY TIME %s'}.get(i, f'#{i}')
for name, mod in (('xbmc', xbmc), ('xbmcgui', xbmcgui), ('log', log), ('oe', oe)):
    sys.modules[name] = mod
sys.path.insert(0, LIB)
sys.dont_write_bytecode = True
import hades_skin as hs  # noqa: E402

KEY = ('hades', 'skin')
SET = {'jsonrpc': '2.0', 'id': 1, 'method': 'Settings.SetSettingValue',
       'params': {'setting': 'lookandfeel.skin', 'value': 'skin.hades'}}


def fresh(kept=None, **kw):
    calls.clear()
    oe.settings.clear()
    oe.settings[('libreelec', 'wizard_completed')] = 'True'
    if kept:
        oe.settings[KEY] = kept
    state.clear()
    state.update({'playing': False, 'window': 10000, 'dialog': 9999, 'screensaver': False, 'idle': 60, 'answer': None,
                  'skin': 'skin.estuary', 'hades': True, 'abort': False, 'open': threading.Event()})
    state.update(kw)


# 1. asked once; what is not Hades leaves Estuary
for answer, what in ((None, 'closed with Back'), (101, 'Estuary'), (7, 'something that is no card')):
    fresh(answer=answer)
    r = hs.propose()
    check(calls[:2] == ['open', 'ANY TIME <5> > <14206> > <166>'] and SET not in calls and oe.settings.get(KEY) == 'asked',
          f'1: {what}: shown, nothing is changed, and it is kept ({r})')
    n = len(calls)
    check(hs.propose() == 'asked before' and len(calls) == n, f'1: {what}: not shown again')
# 2. Hades is set as its setting sets it, once the question is gone
fresh(answer=102)
r = hs.propose()
check(r == 'skin.hades' and calls.count(SET) == 1 and calls.index(SET) > calls.index('close'),
      f'2: Hades: the setting of the skin, after the window ({r})')
check(oe.settings.get(KEY) == 'asked' and hs.propose() == 'asked before', '2: and kept')
# 3. nobody is asked twice, nor who has chosen another look
for kept in ('asked', 'other'):
    fresh(kept=kept)
    check(hs.propose() == 'asked before' and not calls, f'3: kept as {kept}: not shown')
fresh(skin='skin.other')
check(hs.propose() == 'another look' and not calls and oe.settings.get(KEY) == 'other', '3: another skin: never asked')
state['skin'] = 'skin.estuary'
check(hs.propose() == 'asked before' and not calls, '3: nor when Estuary comes back')
fresh(hades=False)
check(hs.propose() == 'no Hades' and not calls and KEY not in oe.settings, '3: without Hades there is nothing to choose')
# 4. a video that begins takes it away: no answer, and asked again
fresh(answer='video')
r = hs.propose()
check(state.get('gave_way') is True and SET not in calls and oe.settings.get(KEY) == 'later',
      f'4: a video begins: the window goes away ({r})')
check(hs.propose() == 'not resting' and calls.count('open') == 1, '4: not while it plays')
state.update({'playing': False, 'answer': 101})
check(hs.propose() == 'skin.estuary' and calls.count('open') == 2 and oe.settings.get(KEY) == 'asked', '4: once more after it')
# 5. only while Kodi rests on its home screen
for what, kw in (('a video plays', {'playing': True}), ('a dialog is open', {'dialog': 10100}),
                 ('another window', {'window': 10025}), ('a key pressed 2 s ago', {'idle': 2}),
                 ('the screensaver', {'screensaver': True})):
    fresh(**kw)
    r = hs.propose()
    check(r == 'not resting' and not calls and KEY not in oe.settings, f'5: {what}: not now, nothing kept ({r})')
# 6. after the wizard: as soon as it is gone, though the remote was just used
fresh(idle=0, dialog=13000, then={'dialog': 9999}, answer=101)
r = hs.after_wizard()
check(r == 'skin.estuary' and state['waited'] == 1, f'6: asked right after the wizard ({r}, {state["waited"]})')
fresh(window=10025)
check(hs.after_wizard(seconds=3) == 'not resting' and state['waited'] == 3 and KEY not in oe.settings,
      '6: somebody who went elsewhere is asked another day')
fresh(abort=True)
check(hs.after_wizard() == 'stopping' and not calls, '6: not while Kodi stops')
fresh()
oe.settings.pop(('libreelec', 'wizard_completed'))
check(hs.propose() == 'not resting' and not calls, '6: nor before the wizard')
# 7. two at once
fresh()
with hs._ASKING:
    check(hs.propose() == 'busy' and not calls, '7: one question at a time')
# 8. the service: after the wizard, and before the other questions of each minute; what goes wrong in it stays there
svc = open(os.path.join(ADDON, 'service.py'), encoding='utf-8').read()
check('threading.Thread(target=first_start).start()' in svc and
      re.search(r'def first_start\(\):\n(?:    #.*\n)*    oe\.openWizard\(.*\)\n    put_language\(first=True\)\n    try:\n        import hades_skin\n'
                r'        hades_skin\.after_wizard\(\)\n    except Exception', svc) is not None, '8: after the wizard, in the language that was chosen in it')
# (none of them in a clean start)
check(re.search(r'def proposals\(\):\n(?:    #.*\n)*    if is_clean\(\):\n        return\n    put_language\(\)\n    propose_skin\(\)\n', svc) is not None and
      re.search(r'def propose_skin\(\):\n(?:    #.*\n)*    try:\n        import hades_skin\n        hades_skin\.propose\(\)\n'
                r'    except Exception', svc) is not None, '8: the first of the questions of each minute')
# 9. (3.1) the colour of Hades: with the look in place, and kept
ASK, KEEP, KEPT = 'ActivateWindow(1125)', {'skin': 'skin.hades', 'dialog': 10100}, {'dialog': 9999}
for what, seconds, asked, waits in (
        ('it takes a while, and is kept', [{}, {}, KEEP, {}, {}, KEPT, {}], True, 7),
        ('the question comes a second after the look', [{'skin': 'skin.hades'}, {'dialog': 10100}, {}, KEPT, {}], True, 5),
        ('Estuary came back', [KEEP, {}, {'skin': 'skin.estuary', **KEPT}, {}], False, 3),
        ('a video began', [KEEP, {'playing': True, **KEPT}, {}], False, 2),
        ('Kodi stops', [KEEP, {'abort': True, **KEPT}, {}], False, 2),
        ('somebody went elsewhere, and is back', [KEEP, {'window': 10025, **KEPT}, {}, {'window': 10000}, {}], True, 5),
        ('the look never came', [], False, 60)):
    fresh(answer=102, seconds=[dict(s) for s in seconds])
    r = hs.propose()
    check(r == 'skin.hades' and calls.count(ASK) == asked and state.get('waited') == waits and
          (not asked or calls.index(ASK) > calls.index(SET)), f"9: the colour: {what}: {'asked' if asked else 'not asked'} ({state.get('waited')})")
for answer in (None, 101):
    fresh(answer=answer, seconds=[{'skin': 'skin.hades'}])
    hs.propose()
    check(ASK not in calls and 'waited' not in state, '9: the colour: not with Estuary')
print('ALL PASSED' if not fails else f'FAILED ({fails})')
sys.exit(1 if fails else 0)
