# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades (3.0): the windows of the LibreELEC settings add-on in the drawing of Hades (LibreELEC-settings-9973 to 9978): the
# settings, the wizard of the first start and the code of a Bluetooth device. Their drawing changed, not what they do, and
# an add-on's window has to stand in the skin that the person has. So: every control that the program asks for by its number
# is there, of its kind; the arrows reach everything that can be chosen and lead back from it (the pages of the wizard with
# its real class and stand-ins for Kodi); the letters are ones that Kodi makes for any skin, as the Hades skin has them; the
# pictures are in the recipe or in Kodi itself; no colour goes by a name, which another skin may not have, and none is
# LibreELEC's blue; and there is a mark for each step, with the names of this one and the next. And the first page of the
# wizard has the languages in itself: every one that the add-on has and the image can write, by its own name; choosing one
# turns the page into it, and a text that it does not have is said in English.
# usage: settings_windows_test.py <the add-on: its folder with resources/> <LibreELEC tree: the recipe and the skin> <Kodi tree>
import ast
import filecmp
import json
import os
import re
import sys
import types
import unicodedata
import xml.etree.ElementTree as ET

ADDON, TREE, KODI = sys.argv[1:4]
LIB = os.path.join(ADDON, 'resources', 'lib')
RECIPE = os.path.join(TREE, 'packages/mediacenter/LibreELEC-settings')
SKIN = os.path.join(TREE, 'packages/mediacenter/kodi-theme-Hades/overlay')
fails = 0


def check(ok, text):
    global fails
    fails += 0 if ok else 1
    print(('ok:   ' if ok else 'FAIL: ') + text)


def read(*path):
    return open(os.path.join(*path), encoding='utf-8').read()


# ---- 1. the controls that the program asks for
CONTROLS = {
    'mainWindow': {1000: 'list', 1100: 'list', 1200: 'list', 1300: 'list', 1301: 'label', 1400: 'textbox', 1500: 'button',
                   1501: 'button', 1900: 'group', 1090: 'button', 1091: 'button', 1092: 'button', 1093: 'button',
                   1097: 'scrollbar', 1098: 'scrollbar', 1099: 'scrollbar', 1999: 'button'},
    'wizard': {32300: 'label', 1390: 'label', 1391: 'label', 1392: 'label', 1201: 'list', 1097: 'scrollbar', 1396: 'grouplist', 1397: 'group', 1398: 'group', 1399: 'textbox',
               1400: 'textbox', 1401: 'button', 1402: 'button', 1403: 'label', 1404: 'label', 1406: 'radiobutton',
               1407: 'radiobutton', 1000: 'list', 1200: 'list', 1500: 'button', 1501: 'button', 1098: 'scrollbar'},
    'getPasskey': {1700: 'label', 1701: 'label', 1702: 'label', 1703: 'label', 1704: 'progress'}}
WINDOW_ID = {'mainWindow': ('3033', '1000'), 'wizard': ('5535', '1201'), 'getPasskey': ('5533', '2000')}
CLASS = {'mainWindow': 'mainWindow', 'wizard': 'wizard', 'pinkeyWindow': 'getPasskey'}
windows, controls = {}, {}
for name in CONTROLS:
    root = ET.parse(os.path.join(ADDON, 'resources', 'skins', 'Default', '1080i', f'service-LibreELEC-Settings-{name}.xml')).getroot()
    windows[name] = root
    controls[name] = {}
    for c in root.iter('control'):
        if c.get('id'):
            controls[name].setdefault(int(c.get('id')), []).append(c)
    wrong = {n: [c.get('type') for c in controls[name].get(n, [])] for n, kind in CONTROLS[name].items()
             if {c.get('type') for c in controls[name].get(n, [])} != {kind}}
    check(not wrong, f'{name}: its {len(CONTROLS[name])} controls are there, each of its kind {wrong}')
    check(set(controls[name]) == set(CONTROLS[name]), f'{name}: and no other has a number {set(controls[name]) - set(CONTROLS[name])}')
    check((root.get('id'), root.findtext('defaultcontrol')) == WINDOW_ID[name], f'{name}: its number, and what has the focus first')


def asked(node):
    """the numbers of controls in a piece of the program: getControl(1500), 'id': 1500, self.guiList = 1100, a list of them"""
    number = lambda a: isinstance(a, ast.Constant) and type(a.value) is int and a.value > 99
    for n in ast.walk(node):
        if isinstance(n, ast.Call) and getattr(n.func, 'attr', '') in ('getControl', 'setFocusId') and n.args:
            yield from (a.value for a in ast.walk(n.args[0]) if number(a))
        elif isinstance(n, ast.Dict):
            yield from (v.value for k, v in zip(n.keys, n.values) if isinstance(k, ast.Constant) and k.value == 'id' and number(v))
        elif isinstance(n, ast.Assign) and isinstance(n.targets[0], ast.Attribute) and re.match('gui|wiz', n.targets[0].attr):
            yield from (a.value for a in ast.walk(n.value) if number(a))


source = ast.parse(read(LIB, 'oeWindows.py'))
classes = {n.name: n for n in source.body if isinstance(n, ast.ClassDef)}
for cls, name in CLASS.items():
    want = set(asked(classes[cls]))
    check(len(want) > 3 and not want - set(controls[name]), f'{name}: the {len(want)} that its class asks for {sorted(want - set(controls[name]))}')
everywhere = set().union(*controls.values())
want = {}
for f in sorted(os.listdir(os.path.join(LIB, 'modules'))):
    if f.endswith('.py'):
        want.update(dict.fromkeys(asked(ast.parse(read(LIB, 'modules', f))), f))
check(len(want) > 3 and not set(want) - everywhere, f'the {len(want)} that the pages ask for {[(n, want[n]) for n in set(want) - everywhere]}')

if fails:  # (what follows needs them)
    sys.exit(f'FAILED ({fails})')

# ---- 2. the arrows. Those of a window, as Kodi takes them: to a control that can be chosen now, or else nowhere
CHOSEN = ('list', 'button', 'radiobutton')
WAYS = ('onup', 'ondown', 'onleft', 'onright')


def ways(name):
    return {n: {w: int(c[0].findtext(w)) for w in WAYS if (c[0].findtext(w) or '').isdigit()} for n, c in controls[name].items()}


def walk(edges, shown, start):
    seen, todo = {start}, [start]
    while todo:
        for to in edges.get(todo.pop(), {}).values():
            if to in shown and to not in seen:
                seen.add(to)
                todo.append(to)
    return seen


def both_ways(what, edges, shown, start):
    there = walk(edges, shown, start)
    back = [n for n in there if start not in walk(edges, shown, n)]
    check(there == set(shown) and not back,
          f'{what}: the arrows reach {sorted(shown)} from {start}, and lead back {sorted(set(shown) - there)} {back}')


for kind in (1100, 1200, 1300):
    edges = ways('mainWindow')
    edges[1000]['onright'] = kind  # (onFocus() of the program: to the list of the page)
    both_ways(f'the settings, a page with the list {kind}', edges, {1000, kind}, 1000)
    if kind == 1100:
        both_ways('the settings of one connection', edges, {1000, kind, 1500, 1501}, 1000)
        check(edges[1100].get('onright') == 1500 and edges[1000].get('onleft') == 1500, 'Save is to the right of the list and to the left of the menu')
for bar, kind in ((1097, 1100), (1098, 1200), (1099, 1300)):
    page = controls['mainWindow'][kind][0].findtext('pagecontrol')
    b = controls['mainWindow'][bar][0]
    check(page == str(bar) and b.findtext('onleft') == b.findtext('onright') == str(kind), f'the list {kind} has its bar, which leads back to it')
    clicks = [[o.text for o in c.findall('onclick')] for n in (1090, 1091, 1092, 1093) for c in controls['mainWindow'][n]]
    check([f'SetFocus({kind})', f'PageDown({bar})'] in clicks and [f'SetFocus({kind})', f'PageUp({bar})'] in clicks,
          f'and its two arrows for the mouse, which turn its page')
check(controls['wizard'][1200][0].findtext('pagecontrol') == '1098', 'the networks of the wizard have their bar')
check(controls['wizard'][1201][0].findtext('pagecontrol') == '1097', 'and so have its languages')

# the wizard: its real class, with controls that keep what they are told
state = {}
languages = controls['wizard'][1201][0]
ROWS = int(languages.findtext('height')) // int(languages.find('itemlayout').get('height'))


class Row:
    def __init__(self, label):
        self.label, self.properties = label, {}

    def setProperty(self, name, value):
        self.properties[name] = value

    def getProperty(self, name):
        return self.properties.get(name, '')


class Control:
    def __init__(self, number):
        self.number, self.label, self.visible, self.ways, self.text = number, '', True, {}, ''
        self.rows, self.first, self.at = [], 0, 0

    # a list, which shows ROWS of its rows, and moves as Kodi's does to show the one that is selected
    def reset(self):
        self.rows, self.first, self.at = [], 0, 0

    def addItem(self, row):
        self.rows.append(row)

    def size(self):
        return len(self.rows)

    def getListItem(self, n):
        return self.rows[n]

    def selectItem(self, n):
        self.at = n
        self.first = min(n, self.first) if n < self.first else max(self.first, n - ROWS + 1)

    def getSelectedItem(self):
        return self.rows[self.at]

    def setLabel(self, text, *a, **k):
        self.label = text

    def setText(self, text):
        self.text = text

    def setVisible(self, on):
        self.visible = on

    def setSelected(self, on):
        self.on = on

    def controlUp(self, c):
        self.ways['onup'] = c.number

    def controlDown(self, c):
        self.ways['ondown'] = c.number

    def controlLeft(self, c):
        self.ways['onleft'] = c.number

    def controlRight(self, c):
        self.ways['onright'] = c.number


class Window:
    def __init__(self, *a, **k):
        pass

    def __new__(cls, *a, **k):
        self = super().__new__(cls)
        self.kept, self.properties = {}, {}
        return self

    def getControl(self, number):
        if number not in controls['wizard']:
            raise RuntimeError(f'Non-Existent Control {number}')
        kind = controls['wizard'][number][0].get('type')
        control = self.kept.setdefault(number, Control(number))
        if kind != 'textbox' and control.text:
            raise AttributeError(f'{number} is a {kind}: setText')
        if kind == 'textbox' and control.label:
            raise AttributeError(f'{number} is a {kind}: setLabel')
        return control

    def setProperty(self, name, value):
        self.properties[name] = value

    def setFocusId(self, number):
        state['focus'] = number

    def getFocusId(self):
        return state['focus']

    def close(self):
        state['closed'] = True


settings = {}
quiet = types.SimpleNamespace(log=lambda *a, **k: None, DEBUG=0, INFO=1, ERROR=2, log_function=lambda *a, **k: (lambda f: f))
kodi = types.SimpleNamespace(executeJSONRPC=lambda q: json.dumps({'result': {'value': state['kodi']}} if json.loads(q)['params'] ==
                                                                 {'setting': 'locale.language'} else {}), executebuiltin=lambda *a: None, getCondVisibility=lambda c: True)
oe = types.SimpleNamespace(XBMC_USER_HOME='/none', ARCHITECTURE='', DISTRIBUTION='', VERSION='', BUILD='', BOOT_STATUS='', dictModules={},
                           read_setting=lambda m, s, default=None: settings.get((m, s), default),
                           write_setting=lambda m, s, v, main_node='settings': settings.__setitem__((m, s), v),
                           remove_node=lambda m: [settings.pop(k) for k in list(settings) if k[0] == m],
                           xbmcm=types.SimpleNamespace(waitForAbort=lambda s: False),
                           _=lambda n: {32300: 'Welcome to LibreELEC', 32310: 'Language:'}.get(n, f'#{n}'))
state['kodi'] = 'resource.language.en_gb'
# (3.1.1: the home window of Kodi, which has the sign between two windows of the wizard, and the languages that are here)
home = types.SimpleNamespace(clearProperty=lambda name: state['said'].append(name))
state['here'], state['said'] = set(), []
sys.modules['hades_language'] = types.SimpleNamespace(in_use=lambda: state['kodi'] or None, here=lambda addon: addon in state['here'])
env = {'xbmcgui': types.SimpleNamespace(WindowXMLDialog=Window, ListItem=Row, Window=lambda n: home if n == 10000 else None), 'lang_refused': set(), 'xbmc': kodi, 'json': json, 'oe': oe, 'log': quiet, 'xbmcDialog': None, 'lang_new': '',
       'strModule': '', 'prevModule': '', 'defaults': types.SimpleNamespace(wizard={'order': ['connman', 'system', 'netaccess', 'services']})}
exec(compile(ast.Module([n for n in source.body if getattr(n, 'name', '') in ('wizard', 'in_colours') or
                         isinstance(n, ast.Assign) and n.targets[0].id == 'COLOURS'], []), 'oeWindows.py', 'exec'), env)

network = [n for n in ast.walk(ast.parse(read(LIB, 'modules', 'connman.py'))) if isinstance(n, ast.FunctionDef) and n.name == 'do_wizard']
check(len(network) == 1, 'the page of the networks is there')
network[0].decorator_list = []
pages = {'oe': oe}
exec(compile(ast.Module(network, []), 'connman.py', 'exec'), pages)


class Page:
    ENABLED = True

    def __init__(self, draw):
        self.draw = draw

    def do_init(self):
        pass

    def do_wizard(self):
        oe.winOeMain.set_wizard_title('title')
        oe.winOeMain.set_wizard_text('text of [COLOR blue]root[/COLOR]')
        self.draw(oe.winOeMain)


def chosen(kind, count):
    def draw(w):
        for n in range(1, count + 1):
            getattr(w, f'set_wizard_{kind}_{n}')(f'{kind} {n}', None, '')
    return draw


oe.dictModules = {'connman': Page(None), 'system': Page(chosen('button', 2)), 'netaccess': Page(chosen('radiobutton', 2)),
                  'services': Page(chosen('radiobutton', 1)), 'display': Page(chosen('button', 1)), 'updates': types.SimpleNamespace(ENABLED=True),
                  'about': Page(lambda w: None)}
oe.dictModules['connman'].do_wizard = lambda: pages['do_wizard'](types.SimpleNamespace(menu_connections=lambda *a: None))
w = oe.winOeMain = env['wizard']('x', ADDON, 'Default', oeMain=oe)
drawn = ways('wizard')
STEPS = env['wizard'].STEPS
LIT = re.compile(r'\[COLOR FFFFDEB3\](.*?)\[/COLOR\]')


def shown():
    """what can be chosen now, as the window of the file and the program leave it"""
    have = lambda n: n in w.kept and w.kept[n].label != ''
    there = {n for n in (1401, 1402, 1406, 1407) if n in w.kept and w.kept[n].visible}
    there |= {n for n in (1500, 1501) if have(n) and w.kept[n].visible}
    return there | ({1200} if have(1391) else set()) | ({1201} if not have(1392) else set())


def page(what, want):
    edges = {n: {**e, **(w.kept[n].ways if n in w.kept else {})} for n, e in drawn.items()}
    now = shown()
    check(now == want, f'the wizard, {what}: it has {sorted(want)} {sorted(now)}')
    both_ways(f'the wizard, {what}', edges, now, 1500)
    up = [edges[n].get('onup') for n in (1500, 1501) if n in now]
    check(set(up) <= now - {1500, 1501} or now <= {1500, 1501}, f'the wizard, {what}: Up from the buttons is a choice of that page {up}')


w.onInit()
check(w.kept[1399].text == 'Welcome to LibreELEC Hades' and w.kept[32300].label == '',
      f'the wizard has the name of this system whole, once ({w.kept[1399].text}, {w.kept[32300].label})')

# its languages: all those of the add-on, each one marked when it is the one there is, and the image has the letters of each
folders = {d[len('resource.language.'):] for d in os.listdir(os.path.join(ADDON, 'resources', 'language'))}
AGAIN = {'en_au', 'en_nz', 'en_us', 'prs'}  # (English, and Dari, which is fa_af)
offered = dict(w.LANGUAGES)
check(set(offered) == folders - AGAIN and AGAIN <= folders and len(w.LANGUAGES) == len(offered) == len(set(offered.values())),
      f'the {len(offered)} languages that can be chosen are the ones there are {sorted(set(offered) ^ (folders - AGAIN))}')
# (the fonts of Kodi, and the scripts that hades-fonts brings beside them)
SCRIPTS = {'LATIN', 'MODIFIER', 'GREEK', 'CYRILLIC', 'ARMENIAN', 'HEBREW', 'ARABIC', 'HANGUL', 'CJK', 'HIRAGANA', 'KATAKANA'}
SCRIPTS |= {s.upper() for s in re.findall(r'noto-sans-(\w+)', re.search(r'PKG_DEPENDS_UNPACK="([^"]*)"', read(os.path.dirname(RECIPE), 'hades-fonts', 'package.mk'))[1])}
boxes = {name for name in offered.values() for c in name if c.isalpha() and unicodedata.name(c).split()[0] not in SCRIPTS}
check(not boxes, f'each one by letters that the image has {sorted(boxes)}')
plain = lambda name: ''.join(c for c in unicodedata.normalize('NFD', name) if not unicodedata.combining(c)).casefold().replace('ø', 'o').replace('\u02bb', '')
check([plain(n) for n in offered.values()] == sorted(plain(n) for n in offered.values()), 'by their names, in their order')


def marked():
    return [r.getProperty('code') for r in w.kept[1201].rows if r.getProperty('chosen') == '1']


rows = w.kept[1201]
at = list(offered).index('en_gb')
check([(r.getProperty('code'), r.label) for r in rows.rows] == list(offered.items()), 'the page has them')
check(marked() == ['en_gb'] and rows.at == at and rows.first < at < rows.first + ROWS - 1 and state['focus'] == 1201,
      f'on the one there is, marked and with others before and after it in sight ({marked()}, {rows.at}, {rows.first})')
said = dict(state)
page('the languages', {1201, 1500})
rows.at = list(offered).index('es_ar')
w.kept[1399].text = w.kept[1400].text = ''
w.onClick(1201)
check(settings.get(('system', 'language')) == env['lang_new'] == 'resource.language.es_ar' and marked() == ['es_ar'] and state['focus'] == 1500
      and w.kept[1399].text == 'Welcome to LibreELEC Hades' and w.kept[1400].text == '#34950' and w.wizards == [],
      f'choosing another keeps it, marks it, says the page again and leads to Next {settings}, {marked()}')
w.onInit()
check(marked() == ['es_ar'] and rows.at == list(offered).index('es_ar') and state['focus'] == 1201, 'the page opened again is on the one that was chosen')
rows.at = at
w.onClick(1201)
check(settings.get(('system', 'language')) == '' and env['lang_new'] == 'resource.language.en_gb' and marked() == ['en_gb'], 'English again: none is kept')
env['lang_new'] = ''
settings.clear()
for kodi_has, on, mark in (('resource.language.de_de', 'de_de', ['de_de']), ('resource.language.en_us', 'en_gb', []), ('', 'en_gb', [])):
    state['kodi'] = kodi_has
    w.onInit()
    check(rows.at == list(offered).index(on) and marked() == mark, f'with Kodi in "{kodi_has}" it is on {on} ({marked()})')
state['kodi'] = 'resource.language.en_gb'
w.onInit()
line = ['Language'] + [f'#{STEPS.get(m)}' for m in ('connman', 'system', 'netaccess', 'services', 'display', 'about')]
tour = (('the language', {1201, 1500}), ('the networks', {1200, 1500, 1501}), ('two choices', {1401, 1402, 1500, 1501}),
        ('two switches', {1406, 1407, 1500, 1501}), ('one switch', {1406, 1500, 1501}), ('one choice', {1401, 1500, 1501}),
        ('the end', {1500, 1501}))


def marks():
    return [w.properties.get(f'step.{n + 1}', '') for n in range(len(line))]


for n, (what, want) in enumerate(tour):
    if n:
        # (the language there is leads on, as Next)
        w.onClick(1500 if n > 1 else 1201)
        check(w.kept[32300].label == 'Welcome to LibreELEC Hades', f'the wizard, {what}: where one is, at the top')
        check('[COLOR FFF7F6F2]root[/COLOR]' in w.kept[1400].text or n == 1, f'the wizard, {what}: a word to type is white in any skin')
    page(what, want)
    steps = w.properties.get('steps', '')
    check(LIT.sub(r'\1', steps).split('    ') == line[n:n + 2] and LIT.findall(steps) == [line[n]], f'the wizard, {what}: its name lit, and that of the next ({steps})')
    check(marks() == ['done'] * n + ['now'] + ['next'] * (len(line) - n - 1), f'the wizard, {what}: a mark for each step, with this one lit {marks()}')
w.onClick(1501)
check(LIT.findall(w.properties['steps']) == [line[-2]] and marks() == ['done'] * (len(line) - 2) + ['now', 'next'],
      f'the wizard, back from the end: the page before it, of the same steps ({w.properties["steps"]}, {marks()})')
page('back from the end', {1401, 1500, 1501})

# (3.1.1) another language that is here: this window ends before the next page, and the one after it begins there
NEW = 'resource.language.es_ar'


def chooses(code, **now):
    """a wizard just opened, where that language is chosen and the page is left"""
    state.update({'kodi': 'resource.language.en_gb', 'here': {NEW}, 'said': [], 'closed': False, **now})
    settings.clear()
    env['lang_new'] = ''
    oe.winOeMain = n = env['wizard']('x', ADDON, 'Default', oeMain=oe)
    n.onInit()
    n.kept[1201].at = list(offered).index(code)
    n.onClick(1201)
    if not n.wizards:  # (the one there is leads on by itself)
        n.onClick(1500)
    return n


n = chooses('es_ar')
check(n.to_speak == NEW and state['closed'] and not n.visible and not n.getControl(1390).label and n.wizards == [],
      f'another language: its window ends with what Kodi is to speak, on the page of the languages ({n.to_speak}, {n.wizards})')
state.update(kodi=NEW, closed=False, focus=0, said=[])
oe.winOeMain = n = env['wizard']('x', ADDON, 'Default', oeMain=oe)
n.onward = True
n.onInit()
check(n.to_speak is None and not state['closed'] and n.getControl(1392).label == '1' and len(n.wizards) == 1,
      f'the window after it is on the page of the networks ({n.wizards})')
check(state['said'] == ['hades.wizard.onward'] and state['focus'] in (1200, 1500), f'it takes back the sign that kept it dark, and the remote is somewhere ({state["said"]}, {state["focus"]})')
w = n
page('the networks, in the language that was chosen', {1200, 1500, 1501})
n.onClick(1501)
check(1201 in shown() and marked() == ['es_ar'], 'Back from there: the languages, all the same')
n.kept[1201].at = list(offered).index('en_gb')
state['here'] = {NEW, 'resource.language.en_gb'}
n.onClick(1201)
n.onClick(1500)
check(n.to_speak == 'resource.language.en_gb' and state['closed'], f'and another one from there is spoken too ({n.to_speak})')
for what, code, now in (('the one that Kodi has', 'en_gb', {}), ('one that is not here', 'es_ar', {'here': set()}), ('one while Kodi does not say what it has', 'es_ar', {'kodi': ''})):
    n = chooses(code, **now)
    check(n.to_speak is None and not state['closed'] and len(n.wizards) == 1, f'{what}: the wizard goes on in the same window')
env['lang_refused'].add(NEW)
n = chooses('es_ar')
check(n.to_speak is None and len(n.wizards) == 1, 'nor is one that Kodi did not take asked for again')
env['lang_refused'].clear()
sign = "xbmcgui.Window(10000).setProperty('hades.wizard.onward', '1')"
dark = [v for c in windows['wizard'].iter('control') for v in c.findall('visible') if v.text and 'hades.wizard.onward' in v.text]
fades = [a.get('condition') for a in windows['wizard'].iter('animation') if a.get('type') == 'WindowOpen' or a.text == 'WindowOpen']
check(read(LIB, 'oe.py').count(sign) == 1 and len(dark) == 1 and fades == ['String.IsEmpty(Window(home).Property(hades.wizard.onward))'],
      f'between the two, the page is dark and the window does not fade in again ({len(dark)}, {fades})')
w = oe.winOeMain = env['wizard']('x', ADDON, 'Default', oeMain=oe)
state.update(kodi='resource.language.en_gb', here=set())
settings.clear()
env['lang_new'] = ''
w.onInit()
oe.BOOT_STATUS = 'SAFE'
w.onInit()
check(1201 not in shown() and state['focus'] == 1500, 'the wizard after Kodi failed: no languages, but Next')
check(w.properties['steps'] == '' and marks() == [''] * len(line) and w.kept[1399].text == '[COLOR FFFF8A7A]#32393[/COLOR]', 'the wizard after Kodi failed: said at the top, without steps')
have = {f[:-3] for f in os.listdir(os.path.join(LIB, 'modules')) if f.endswith('.py') and 'def do_wizard(' in read(LIB, 'modules', f)}
check(set(STEPS) == have, f'every page of the wizard has its name in that line {sorted(set(STEPS) ^ have)}')

# ---- 3. the letters: ones that Kodi makes for a skin without them, and those of the Hades skin the same as there
code = read(KODI, 'xbmc', 'guilib', 'GUIFontManager.cpp')
made = {m[1]: (int(m[2]), int(m[3] or 0)) for m in re.finditer(r'HadesFont\{"(\w+)", (\d+), \w+(?:, (\d+))?(?:, [\d.]+f)?\}', code)}
own = {}
for font in ET.parse(os.path.join(SKIN, 'xml', 'Font.xml')).getroot().find('fontset').iter('font'):
    own[font.findtext('name')] = (int(font.findtext('size')), int(font.findtext('weight') or 400))
for name, root in windows.items():
    used = {f.text for f in root.iter('font')} - {'-'}
    check(used and not used - set(made), f'{name}: its letters are made by Kodi for any skin {sorted(used - set(made))}')
    other = {f: (made[f], own[f]) for f in used & set(own) & set(made) if made[f] != own[f]}
    check(not other, f'{name}: and are those of the Hades skin {other}')
    bare = [c.get('id') or c.findtext('label') for c in root.iter('control')
            if c.get('type') in ('label', 'textbox', 'button', 'radiobutton') and c.findtext('visible') != 'false'
            and (c.findtext('font') is None or c.find('textcolor') is None and c.findtext('font') != '-')]
    check(not bare, f'{name}: every text says its letter and its colour, which each skin has its own of {bare}')

# ... and all the rest that the defaults of a skin would fill where a control does not say it
TEXT = {'font', 'textcolor', 'shadowcolor', 'align', 'aligny'}
PRESSED = TEXT | {'textoffsetx', 'textoffsety', 'textwidth', 'angle', 'wrapmultiline', 'scrollspeed', 'focusedcolor', 'disabledcolor',
                  'pulseonselect', 'texturefocus', 'texturenofocus'}
SAID = {'image': {'aspectratio', 'colordiffuse', 'bordertexture', 'bordersize', 'fadetime'},
        'label': TEXT | {'textoffsetx', 'textoffsety', 'angle', 'wrapmultiline', 'scroll', 'scrollspeed', 'haspath'},
        'textbox': TEXT | {'autoscroll', 'wholelines', 'pagecontrol'}, 'button': PRESSED,
        'radiobutton': PRESSED | {'radioposx', 'radioposy', 'radiowidth', 'radioheight'} |
        {f'textureradio{a}{b}' for a in ('on', 'off') for b in ('focus', 'nofocus', 'disabled')},
        'list': {'orientation', 'scrolltime', 'pagecontrol', 'preloaditems'},
        'grouplist': {'orientation', 'align', 'itemgap', 'usecontrolcoords', 'scrolltime', 'pagecontrol'},
        'scrollbar': {'texturesliderbackground', 'texturesliderbar', 'texturesliderbarfocus', 'textureslidernib', 'textureslidernibfocus',
                      'showonepage', 'orientation'},
        'progress': {'texturebg', 'lefttexture', 'midtexture', 'righttexture', 'overlaytexture', 'reveal'}, 'group': set()}
for name, root in windows.items():
    unsaid, seen = set(), 0
    for c in root.iter('control'):
        if c.findtext('visible') == 'false':
            continue
        seen += 1
        kind = c.get('type')
        want = SAID[kind] if c.findtext('font') != '-' else {'texturefocus', 'texturenofocus', 'pulseonselect'}
        unsaid |= {f'{kind} {c.get("id") or ""}: {tag}' for tag in want - {t.tag for t in c}}
    check(seen > 5 and not unsaid, f'{name}: its {seen} controls leave nothing to the defaults of a skin {sorted(unsaid)[:6]}')

# ---- 4. the pictures
brand = {f for f in os.listdir(os.path.join(RECIPE, 'brand')) if f.endswith(('.png', '.jpg'))}
brand |= {f for f in os.listdir(os.path.join(RECIPE, 'brand', 'media')) if f.endswith('.png')}
SYSTEM = 'special://xbmc/system/hades/'
for name, root in windows.items():
    used, inside, full = set(), set(), 0
    for c in root.iter('control'):
        for t in c:
            if not isinstance(t.tag, str) or 'texture' not in t.tag:
                continue
            for picture in (t.text, t.get('fallback'), t.get('diffuse')):
                if picture and picture != '-':
                    (inside if picture.startswith(SYSTEM) else used).add(picture)
            full += t.tag == 'texture' and bool(t.text) and (t.text.endswith('.jpg') or (c.findtext('width'), c.findtext('height')) == ('1920', '1080'))
    gone = {p for p in inside if not os.path.isfile(os.path.join(KODI, 'system', 'hades', p[len(SYSTEM):]))}
    check(inside and not gone, f'{name}: its shapes are in Kodi, for any skin {sorted(gone)}')
    gone = {p for p in used if '$INFO[' in p and not [b for b in brand if b.startswith(p.split('$')[0]) and b.endswith(p.split(']')[-1])]}
    gone |= {p for p in used if '$INFO[' not in p and p not in brand}
    check(not gone, f'{name}: its pictures are in the recipe {sorted(gone)}')
    unsure = [t.text for t in root.iter('texture') if t.text and '$INFO[' in t.text and not t.get('fallback')]
    check(not unsure, f'{name}: one that depends on what is connected has another in its place {unsure}')
    check(full == 1, f'{name}: one picture as large as the screen ({full})')
for f in ('switch-on', 'switch-on-focus', 'switch-off', 'switch-off-focus', 'lock', 'back', 'selected'):
    check(filecmp.cmp(os.path.join(RECIPE, 'brand', 'media', f + '.png'), os.path.join(SKIN, 'media', 'hades', f + '.png'), shallow=False),
          f'{f}.png is that of the Hades skin')
recipe = re.search(r'for f in (arrowdown\.png[^;]*); do', read(RECIPE, 'package.mk'))
away = set(re.findall(r'[\w-]+\.(?:png|jpg)', recipe[1])) - brand if recipe else set()
programs = ''.join(read(d, f) for d, _, fs in os.walk(ADDON) for f in fs if f.endswith(('.py', '.xml')) and 'language' not in d)
named = [f for f in sorted(away) if re.search(rf'(?<![\w-]){re.escape(f)}', programs)]
check(len(away) > 15 and not named, f'the {len(away)} pictures that the recipe takes away for good are named nowhere {named}')
notices = set(re.findall(r"oe\.notify\([^\n]*, '(\w+)'\)", programs)) | {'icon'}
check(all(f'{n}.png' in brand or n == 'icon' for n in notices) and not {'icon.png', 'fanart.png'} & away, f'the icons of its notices stay {sorted(notices)}')

# ---- 5. the colours: by their number, neither blue nor green, and those written in the texts too
def plain(colour):
    red, green, blue = (int(colour[n:n + 2], 16) for n in (2, 4, 6))
    return blue - red <= 0x14 and green - red <= 0x14


HEX = re.compile('[0-9A-F]{8}')
for name, root in windows.items():
    used = {e.text for e in root.iter() if isinstance(e.tag, str) and e.tag.endswith('color') and e.text}
    used |= {v for e in root.iter() for a, v in e.attrib.items() if a == 'colordiffuse'}
    bad = sorted(c for c in used if not HEX.fullmatch(c) or not plain(c))
    check(len(used) > 3 and not bad, f'{name}: its {len(used)} colours are numbers, of the greys and the warm one of Hades {bad}')
used = set(re.findall(r'\[COLOR ([^\]{]+)\]', read(LIB, 'oeWindows.py'))) | set(env.get('COLOURS', {}).values())
bad = sorted(c for c in used if not HEX.fullmatch(c) or not plain(c))
check(used and not bad, f'and those that the program writes {bad}')
texts = set()
for lang in os.listdir(os.path.join(ADDON, 'resources', 'language')):
    texts |= set(re.findall(r'\[COLOR ([^\]]+)\]', read(ADDON, 'resources', 'language', lang, 'strings.po')))
check(texts and texts <= set(env.get('COLOURS', {})), f'those of its texts, in every language, have one of those in their place {sorted(texts - set(env.get("COLOURS", {})))}')
main = ast.unparse(classes['mainWindow'])
check("in_colours(oe._(setting['InfoText']))" in main, 'also in the explanation of a setting')

# ---- 6. the texts that the windows ask for
english = set(re.findall(r'msgctxt "#(\d+)"', read(ADDON, 'resources', 'language', 'resource.language.en_gb', 'strings.po')))
want = set(re.findall(r'\$ADDON\[service\.libreelec\.settings (\d+)\]', ''.join(ET.tostring(r, encoding='unicode') for r in windows.values())))
check(len(want) > 8 and not want - english, f'the {len(want)} texts of the windows are in the catalogue {sorted(want - english)}')

# ... and what is said before Kodi has the language chosen (oe.py): every text of the first start, whole
program = ast.parse(read(LIB, 'oe.py'))
taken = [n for n in program.body if getattr(n, 'name', '') in ('_', 'chosen_text') or isinstance(n, ast.Assign) and getattr(n.targets[0], 'id', '') == 'chosen_texts']
opened = []


def reading(path, **k):
    opened.append(path)
    return open(path, **k)


def catalogue(lang):
    blocks = [b for b in read(ADDON, 'resources', 'language', f'resource.language.{lang}', 'strings.po').split('\n\n') if b.startswith('msgctxt "#')]
    whole = lambda text: re.sub(r'\\(.)', lambda m: '\n' if m[1] == 'n' else m[1], text)
    # (a long one may go on in the lines that follow)
    line = lambda b, what: ''.join(s.strip()[1:-1] for s in re.split(r'^msg\w+ ', b[b.index('\n' + what + ' ') + 1:], flags=re.M)[1].splitlines() if s.strip()[:1] == '"')
    return {int(re.search(r'msgctxt "#(\d+)"', b)[1]): (whole(line(b, 'msgid')), whole(line(b, 'msgstr'))) for b in blocks}


base = {n: a for n, (a, b) in catalogue('en_gb').items()}
kept = {}
told = {'os': os, 're': re, 'open': reading, '__cwd__': ADDON, 'read_setting': lambda m, s: kept.get(s), 'with_own_name': lambda n, text: text,
        '__addon__': types.SimpleNamespace(getLocalizedString=lambda n: base[n])}
exec(compile(ast.Module(taken, []), 'oe.py', 'exec'), told)
STEP_TEXTS = [32300, 32303, 32307, 32310, 34950, *STEPS.values()]
wrong, english = [], 0
for lang in offered:
    kept['language'] = '' if lang == 'en_gb' else f'resource.language.{lang}'
    own = {} if lang == 'en_gb' else catalogue(lang)
    for n in base:
        want = own.get(n, ('', ''))[1] or base[n]
        english += n in STEP_TEXTS and want == base[n] and lang != 'en_gb'
        wrong += [] if told['_'](n) == want != '' else [(lang, n)]
check(not wrong and english, f'the {len(base)} texts of the {len(offered)} languages come whole, and in English the ones that they do not have {wrong[:4]}')
check(len(opened) == len(offered) - 1, f'and each catalogue is read once ({len(opened)})')
kept['wizard_completed'] = 'True'
check(told['_'](32310) == base[32310], 'with the first start done, it is Kodi that says them')

print('ALL PASSED' if not fails else f'FAILED ({fails})')
sys.exit(1 if fails else 0)
