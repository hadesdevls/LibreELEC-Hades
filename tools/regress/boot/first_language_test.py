# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades (3.0): the language chosen in the first start, put in Kodi as soon as it can be had (hades_language.py,
# LibreELEC-settings-9989), with stand-ins for Kodi (xbmc, xbmcgui), for oe and for log and a clock of its own: at the end
# of the wizard when the repository answers, later when it does not or there is no network, only while Kodi rests and is
# still in English, and nothing pressed in a question that is another one. Also what the page of the network says while it
# has none, in every language of the add-on.
# (3.1.1): a language that the image brings, put at once and without a network as the page of the languages is left, and
# the windows of the wizard before and after it (oe.openWizard()).
# usage: first_language_test.py <the add-on: its folder with resources/>
import ast
import json
import os
import re
import sys
import tempfile
import types
import xml.etree.ElementTree as ET

ADDON = sys.argv[1]
LIB = os.path.join(ADDON, 'resources', 'lib')
ET_EE, EN = 'resource.language.et_ee', 'resource.language.en_gb'
fails = 0


def check(ok, text):
    global fails
    fails += 0 if ok else 1
    print(('ok:   ' if ok else 'FAIL: ') + text)


# ---- a Kodi: a repository that is read when it is asked for and there is a network, and add-ons that it installs once its
# question is answered
class Kodi:
    def __init__(self, **state):
        self.now, self.calls, self.language, self.has = 0.0, [], EN, {EN}
        self.settings = {('libreelec', 'wizard_completed'): 'True'}
        self.window, self.dialog, self.title, self.playing, self.idle, self.dimmed = 10000, 9999, '', False, 100, False
        self.address, self.read_at, self.reading, self.offers, self.deaf, self.installing = '192.168.1.5', None, 5.0, {ET_EE}, 0, None
        self.takes = 6.0
        # (what the image brings, and how long Kodi takes to speak another one)
        self.image, self.loads, self.loading = set(), 0.0, None
        self.__dict__.update(state)

    def pass_time(self, seconds):
        self.now += seconds
        if self.installing and self.now >= self.installing[1]:
            self.has.add(self.installing[0])
            self.installing = None
        if self.loading and self.now >= self.loading[1]:
            self.language, self.loading = self.loading[0], None
        return False

    def builtin(self, text):
        self.calls.append(text)
        name, what = re.fullmatch(r'(\w+)(?:\((.*)\))?', text).groups()
        if name == 'UpdateAddonRepos' and self.address != '127.0.0.1' and self.reading is not None and self.read_at is None:
            self.read_at = self.now + self.reading
        elif name == 'InstallAddon' and self.read_at is not None and self.now >= self.read_at and what in self.offers:
            self.dialog, self.title, self.asked = 10100, 'Add-on required', what
        elif name == 'SendClick' and what == '10100,11' and self.dialog == 10100:
            if self.deaf:
                self.deaf -= 1
                return
            self.dialog = 9999
            if self.title == 'Add-on required':
                self.installing = (self.asked, self.now + self.takes)
            else:
                self.calls.append('SOMEBODY ELSE ANSWERED')
        elif name == 'SetGUILanguage' and what in self.has | self.image:
            self.loading = what, self.now + self.loads
            self.pass_time(0)

    def condition(self, text):
        name, what = re.fullmatch(r'([\w.]+)(?:\((.*)\))?', text).groups()
        return {'System.HasAddon': lambda: what in self.has, 'Window.IsActive': lambda: self.dialog == int(what),
                'System.ScreenSaverActive': lambda: self.dimmed}[name]()


kodi = None
xbmc = types.ModuleType('xbmc')
xbmc.executebuiltin = lambda text, wait=False: kodi.builtin(text)
xbmc.getCondVisibility = lambda text: kodi.condition(text)
xbmc.getInfoLabel = lambda text: kodi.title if text == 'Control.GetLabel(1)' else ''
xbmc.getLocalizedString = lambda i: {24076: 'Add-on required'}.get(i, '')
xbmc.getIPAddress = lambda: kodi.address
xbmc.getGlobalIdleTime = lambda: kodi.idle
xbmc.getSkinDir = lambda: 'skin.estuary'
xbmc.sleep = lambda ms: kodi.pass_time(ms / 1000)
xbmc.Player = type('Player', (), {'isPlaying': lambda self: kodi.playing})
xbmc.Monitor = type('Monitor', (), {'waitForAbort': lambda self, s: kodi.pass_time(s), 'abortRequested': lambda self: False})


def rpc(text):
    asked = json.loads(text)
    if asked['method'] == 'Settings.GetSettingValue' and asked['params'] == {'setting': 'locale.language'}:
        return json.dumps({'id': 1, 'jsonrpc': '2.0', 'result': {'value': kodi.language}} if kodi.language else {'error': {}})
    raise SystemExit(f'FAIL: asked {text}')


xbmc.executeJSONRPC = rpc
gui = types.ModuleType('xbmcgui')
gui.WindowXMLDialog = object
gui.getCurrentWindowId = lambda: kodi.window
gui.getCurrentWindowDialogId = lambda: kodi.dialog
oe = types.ModuleType('oe')
oe.read_setting = lambda module, name, default=None: kodi.settings.get((module, name)) or default
oe.write_setting = lambda module, name, value: kodi.settings.__setitem__((module, name), value)
oe._ = lambda i: f'#{i}'
oe.__cwd__ = ADDON
log = types.ModuleType('log')
log.log = lambda *a: None
log.INFO = log.ERROR = log.WARNING = log.DEBUG = 0
sys.modules.update(xbmc=xbmc, xbmcgui=gui, oe=oe, log=log)
sys.path.insert(0, LIB)
try:
    import hades_language
except ImportError as e:
    check(False, f'the add-on has it ({e})')
    print(f'FAILED ({fails})')
    sys.exit(1)
hades_language.time = types.SimpleNamespace(monotonic=lambda: kodi.now)
WORK = tempfile.TemporaryDirectory()
check(hades_language.IMAGE == '/usr/share/kodi/system/language-addons', 'it looks for the languages of the image where the image has them')
hades_language.IMAGE = WORK.name


def start(wanted=ET_EE, **state):
    global kodi
    kodi = Kodi(**state)
    for there in os.listdir(WORK.name):
        os.remove(os.path.join(WORK.name, there, 'addon.xml'))
        os.rmdir(os.path.join(WORK.name, there))
    for there in kodi.image:
        os.mkdir(os.path.join(WORK.name, there))
        open(os.path.join(WORK.name, there, 'addon.xml'), 'w').close()
    hades_language._tries = 0
    hades_language.want(wanted)
    return kodi


def kept():
    return kodi.settings.get(('hades', 'language'))


# ---- at the end of the wizard
k = start(read_at=0.0)
check(hades_language.after_wizard() == ET_EE and k.language == ET_EE and not kept(), 'the repository was read: Kodi speaks it right away')
check(k.calls.count('SendClick(10100,11)') == 1 and k.now < 15, f'with one answer, in {k.now:.0f} s')
k = start()
check(hades_language.after_wizard() == ET_EE and k.language == ET_EE and k.now < 30, f'it was not read yet: it is read, and Kodi speaks it, in {k.now:.0f} s')
k = start(read_at=0.0, deaf=2)
check(hades_language.after_wizard() == ET_EE, 'a press that is lost while the question comes in is given again')
k = start(address='127.0.0.1')
check(hades_language.after_wizard() == 'no network' and k.now < 2 and not k.calls and kept() == ET_EE,
      'no network: nobody waits for it, and it is kept')
k = start(reading=None)
check(hades_language.after_wizard() == 'not there yet' and k.now < 60 and kept() == ET_EE and k.language == EN,
      f'the repository does not answer: Kodi goes on after {k.now:.0f} s, and it is kept')
k = start(EN)
check(hades_language.after_wizard() == 'nothing to put' and not k.calls, 'English: nothing to do')
k = start('')
check(hades_language.after_wizard() == 'nothing to put' and not k.calls, 'no language chosen: nothing to do')
k = start(has={EN, ET_EE})
check(hades_language.after_wizard() == ET_EE and k.calls == [f'SetGUILanguage({ET_EE})'], 'one that is installed is put without asking for it')

# ---- (3.1.1) one that the image brings: at once, without a network
k = start(address='127.0.0.1', image={ET_EE})
check(hades_language.after_wizard() == ET_EE and k.calls == [f'SetGUILanguage({ET_EE})'] and k.now < 5 and not kept(),
      'one of the image, without a network: nothing is installed nor asked for, and nobody waits')
k = start(address='127.0.0.1', image={ET_EE}, loads=0.4)
done, waits = hades_language.speak(ET_EE), [c for c in k.calls if c.startswith('CancelAlarm(')]
check(done is True and k.language == ET_EE and k.now < 1 and k.calls == [f'SetGUILanguage({ET_EE})'] + waits and len(waits) == 2,
      f'as the page of the languages is left: Kodi speaks it, and its look has been loaded again before anything is opened ({k.now:.1f} s, {k.calls})')
k = start(address='127.0.0.1', image={ET_EE}, language=ET_EE)
check(hades_language.speak(ET_EE) is True and not k.calls, 'Kodi speaks it already: nothing is loaded again')
k = start(has={EN, ET_EE}, language='resource.language.fr_fr')
check(hades_language.speak(EN) is True and k.language == EN, 'English again, from another one: every image has it')
k = start(address='127.0.0.1')
check(hades_language.speak(ET_EE) is False and not k.calls and k.now == 0, 'one that is not here: nobody waits for it')
check(hades_language.speak('') is False and not k.calls, 'none was chosen: none is put')
k = start(image={ET_EE}, language=None)
check(hades_language.speak(ET_EE) is False and not k.calls, 'Kodi does not say which one it has: it is left')
k = start(image={ET_EE}, loads=1e9)
check(hades_language.speak(ET_EE) is False and 29 < k.now < 35, f'Kodi does not take it: the first start goes on after {k.now:.0f} s')
k = start(image={ET_EE})
os.remove(os.path.join(WORK.name, ET_EE, 'addon.xml'))
check(not hades_language.here(ET_EE), 'a folder without an add-on in it is no language')
open(os.path.join(WORK.name, ET_EE, 'addon.xml'), 'w').close()

# ... and the windows around it, as oe.py opens them
opener = [n for n in ast.parse(open(os.path.join(LIB, 'oe.py'), encoding='utf-8').read()).body if getattr(n, 'name', '') == 'openWizard']
check(len(opener) == 1, 'oe.py opens the wizard')
opener[0].decorator_list = []


def opened(speaks, setup=None, takes=True, chosen=ET_EE):
    """what happens, in its order, when the windows of the wizard leave each of these to speak"""
    did, left = [], list(speaks)

    class Wizard:
        def __init__(self, *a, **k):
            self.to_speak = None

        def doModal(self):
            did.append(('window', self.onward, self.setup is setup))
            self.to_speak = left.pop(0) if left else None

    windows = types.SimpleNamespace(wizard=Wizard, mainWindow=lambda *a, **k: did.append('settings'), lang_new=chosen, lang_refused=set())
    home = types.SimpleNamespace(setProperty=lambda name, value: did.append((name, value)))
    env = {'oeWindows': windows, '__cwd__': ADDON, '__oe__': None, 'xbmcgui': types.SimpleNamespace(Window=lambda n: home if n == 10000 else None)}
    was, hades_language.speak = hades_language.speak, lambda addon: did.append(('speaks', addon)) or takes
    exec(compile(ast.Module(opener, []), 'oe.py', 'exec'), env)
    env['openWizard'](setup)
    hades_language.speak = was
    return did, windows.lang_refused


NEXT = ('hades.wizard.onward', '1')
check(opened([]) == ([('window', False, True), 'settings'], set()), 'no other language: one window, as always')
check(opened([ET_EE]) == ([('window', False, True), ('speaks', ET_EE), NEXT, ('window', True, True), 'settings'], set()),
      'another one: Kodi speaks it between two windows, and the second one goes on where the first one was')
check(opened([ET_EE, EN])[0].count(('window', True, True)) == 2, 'and once more, where somebody goes back and chooses another')
check(opened([ET_EE], takes=False)[1] == {ET_EE}, 'one that Kodi does not take is known, so that the wizard does not try it for ever')
asked = types.SimpleNamespace(language=True)
check(opened([], asked)[0] == [('speaks', ET_EE), ('window', False, True), 'settings'], 'asked by the installer: Kodi speaks it before the first window')
check(opened([], types.SimpleNamespace(language=False))[0] == [('window', False, True), 'settings'], 'the installer did not ask it: the first page does')

# ---- later: what service.py calls once a minute
k = start(address='127.0.0.1')
said = [hades_language.put() for _ in range(40)]
check(set(said) == {'no network'} and not k.calls, 'forty minutes without a network: nothing is asked for')
k.address = '10.0.0.7'
check(hades_language.put() == ET_EE and k.language == ET_EE and not kept(), 'the network comes: Kodi speaks it at the next minute')
check(hades_language.put() == 'nothing to put', 'and it is done with')
k = start(read_at=0.0, dimmed=True)
check(hades_language.put() == ET_EE, 'also while the picture is dimmed')
for what, state in (('a video plays', {'playing': True}), ('another window is open', {'window': 10025}),
                    ('a dialog is open', {'dialog': 10101}), ('the remote is in use', {'idle': 1})):
    k = start(read_at=0.0, **state)
    check(hades_language.put() == 'not resting' and not k.calls and kept() == ET_EE, f'{what}: not now, and it is kept')
k = start(read_at=0.0, language='resource.language.fr_fr')
check(hades_language.put() == 'another one' and not k.calls and not kept(), 'somebody chose another one in Kodi: it is left, for good')
k = start(read_at=0.0, language=None)
check(hades_language.put() == 'not told' and not k.calls and kept() == ET_EE, 'Kodi does not say which one it has: not now')
k = start(offers=set())
said = [hades_language.put() for _ in range(200)]
check(said[-1] == 'tried enough' and sum(c.startswith('InstallAddon') for c in k.calls) <= 2 * hades_language.TRIES and kept() == ET_EE,
      'one that no repository has: it is not asked for all day')


# a question of somebody else that comes in the middle: nothing is pressed in it
class Busy(Kodi):
    def builtin(self, text):
        if text.startswith('InstallAddon'):
            self.calls.append(text)
            self.dialog, self.title = 10100, 'Delete the file?'
        else:
            super().builtin(text)


kodi = k = Busy(read_at=0.0)
hades_language._tries = 0
hades_language.want(ET_EE)
hades_language.put()
check(not [c for c in k.calls if c.startswith('SendClick') or 'SOMEBODY' in c] and k.dialog == 10100, 'nothing is pressed in the question of another')

# ---- where it is called from
service = open(os.path.join(ADDON, 'service.py'), encoding='utf-8').read()
first = service[service.index('def first_start'):service.index('def put_language')]
check(0 < first.find('oe.openWizard(') < first.find('put_language(first=True)') < first.find('hades_skin.after_wizard()'),
      'service.py: after the wizard, and before the two looks')
later = service[service.index('def proposals'):service.index('def look_autorun')]
check(0 < later.find('    put_language()') < later.find('    propose_skin()'), 'and once a minute, before what is asked')
wizard = open(os.path.join(LIB, 'oeWindows.py'), encoding='utf-8').read()
check(0 < wizard.find('hades_language.want(lang_new)') < wizard.find("oe.write_setting('libreelec', 'wizard_completed', 'True')"),
      'oeWindows.py: the wizard leaves it said before it says that it is over')
check('InstallAddon(' not in wizard and 'SendClick(' not in wizard, 'and installs nothing itself')

# ---- the page of the network while there is none


def po(lang):
    text = open(os.path.join(ADDON, 'resources', 'language', lang, 'strings.po'), encoding='utf-8').read()
    return {int(m.group(1)): (m.group(2), m.group(3)) for m in re.finditer(
        r'msgctxt "#(\d+)"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"\n(?:\n|\Z)', text)}


NONE = (35200, 35201)
langs = {x: po(x) for x in sorted(os.listdir(os.path.join(ADDON, 'resources', 'language')))}
en = langs.pop(EN)
check(all(i in en for i in NONE), 'what it says while there is no network is in en_gb')
# (those of the clock, 31350, came to the same languages)
whole = [x for x, s in langs.items() if 31350 in s]
bad = [x for x in whole if any(i not in langs[x] or i not in en or langs[x][i][0] != en[i][0] or
                               langs[x][i][1] in ('', en[i][0]) for i in NONE)]
check(len(whole) > 60 and not bad, f'and in the {len(whole)} languages with the texts of Hades {bad}')
SKIN = os.path.join(ADDON, 'resources', 'skins', 'Default', '1080i', 'service-LibreELEC-Settings-%s.xml')
for name in ('wizard', 'mainWindow'):
    said = [c for c in ET.parse(SKIN % name).getroot().iter('control') if c.findtext('label') == '$INFO[Window.Property(nonetwork)]']
    check(len(said) == 1 and 'Integer.IsEqual(Container(1200).NumItems,0)' in said[0].findtext('visible', ''),
          f'{name}: it is there, and only while the list is empty')
connman = open(os.path.join(LIB, 'modules', 'connman.py'), encoding='utf-8').read()
check("setProperty('nonetwork', f'{oe._(35200)}[CR]{oe._(35201)}')" in connman and "setProperty('nonetwork', oe._(35200))" in wizard,
      'and both windows are given the text, in the language of the wizard')

print('ALL PASSED' if not fails else f'FAILED ({fails})')
sys.exit(1 if fails else 0)
