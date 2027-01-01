# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades (3.0): the menu of the systems of this computer in the LibreELEC settings add-on (LibreELEC-settings-9932 and
# 9933), System > Boot menu: what turns it on and off, which system starts when nobody chooses, which ones are in it, what
# says that the computer starts another system first (nothing here changes that), and the boot menus as plain text. Each is
# a request for the init, whose names, words and results are read in the init of the tree. The strings are looked at in
# every language. modules/system.py is imported with stand-ins for Kodi (xbmc, xbmcgui, oe, log, hostname, timezone,
# os_tools). Then each of its mutations (MUTANTS: a copy of the add-on with one rule of system.py changed) must fail a
# check, and the test go on to its end.
# usage: systems_settings_test.py <the add-on: its folder with resources/> <the init of the tree> <hades-verity>
import glob
import os
import re
import shutil
import subprocess
import sys
import tempfile
import types

ADDON, INIT, VERITY = sys.argv[1:4]
LIB = os.path.join(ADDON, 'resources', 'lib')
fails = 0


def check(ok, text):
    global fails
    fails += 0 if ok else 1
    print(('ok:   ' if ok else 'FAIL: ') + text)


def finish():
    print('ALL PASSED' if fails == 0 else f'{fails} FAILED')
    sys.exit(0 if fails == 0 else 1)


# ---- the strings
def po_entries(path):
    text = open(path, encoding='utf-8').read()
    out = {}
    for m in re.finditer(r'^msgctxt "#(\d+)"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"$', text, re.M):
        out.setdefault(int(m.group(1)), []).append((m.group(2), m.group(3)))
    return out


QUESTION, IDS = range(34700, 34703), (*range(34703, 34715), 35202)
mutant = os.environ.get('SYSTEMS_SETTINGS_MUTANT') == '1'
folders = {re.search(r'resource\.language\.([^/]+)/', p).group(1): p
           for p in glob.glob(os.path.join(ADDON, 'resources', 'language', '*', 'strings.po')) if not mutant or '.en_gb/' in p}
english = {n: v[0][0].replace('\\"', '"') for n, v in po_entries(folders['en_gb']).items()}
if not mutant:
    wrong, langs, screen = [], 0, 0
    source = po_entries(folders['en_gb'])
    for lang, p in sorted(folders.items()):
        entries = po_entries(p)
        # (31641 is in every language of the settings, 31840 in those of the screen of the init)
        ids = [*(QUESTION if entries.get(31840) else ()), *(IDS if entries.get(31641) else ())]
        langs, screen = langs + bool(entries.get(31641)), screen + bool(entries.get(31840))
        for n in ids:
            e = entries.get(n, [])
            if len(e) != 1 or len(source.get(n, [])) != 1 or e[0][0] != source[n][0][0] or bool(e[0][1]) != (lang != 'en_gb'):
                wrong.append(f'{lang} {n}')
            elif lang != 'en_gb' and any(e[0][0].count(x) != e[0][1].count(x) for x in ('%s', '%', '[CR]')):
                wrong.append(f'{lang} {n}: %s, [CR]')
    check(langs >= 72 and screen >= 20 and not wrong,
          f'the strings, once each, translated with the same %s: 34703 to 34714 and 35202 in {langs} languages, 34700 to 34702 in the '
          f'{screen} of the screen of the init ({", ".join(wrong[:4])})')


# ---- stand-ins for Kodi
class Dialog:
    calls, answers = [], []

    def ok(self, heading, text):
        Dialog.calls.append(('ok', text))

    def textviewer(self, heading, text):
        Dialog.calls.append(('textviewer', text))

    def notification(self, heading, text, *more):
        Dialog.calls.append(('notification', text))

    def select(self, heading, items, preselect=-1, **kw):
        Dialog.calls.append(('select', list(items), preselect))
        return Dialog.answers.pop(0) if Dialog.answers else preselect

    def multiselect(self, heading, items, preselect=(), **kw):
        Dialog.calls.append(('multiselect', list(items), list(preselect)))
        return Dialog.answers.pop(0) if Dialog.answers else None


log = types.SimpleNamespace(INFO=1, WARNING=2, ERROR=3, DEBUG=0, log=lambda m, l=1: None, log_function=lambda *a, **k: (lambda f: f))
xbmcgui = types.SimpleNamespace(Dialog=Dialog, Window=object, DialogProgress=object, DialogProgressBG=object,
                                DLG_YESNO_YES_BTN=11, DLG_YESNO_NO_BTN=10, ListItem=object)
oe = types.SimpleNamespace(_=lambda n: english.get(n, f's{n}'), notify=lambda t, m, icon='icon': Dialog.calls.append(('notify', m)),
                           read_setting=lambda *a: None, write_setting=lambda *a: None, winOeMain=None,
                           xbmcm=types.SimpleNamespace(abortRequested=lambda: False))
xbmc = types.SimpleNamespace(getLocalizedString=lambda n: f'k{n}', executebuiltin=lambda s: None, Monitor=object)
for name, mod in (('xbmc', xbmc), ('xbmcgui', xbmcgui), ('log', log), ('oe', oe), ('hostname', types.SimpleNamespace()),
                  ('timezone', types.SimpleNamespace()), ('os_tools', types.SimpleNamespace(execute=lambda *a, **k: None))):
    sys.modules[name] = mod
os.environ.pop('CONFIG_CACHE', None)
sys.path.insert(0, LIB)
sys.path.insert(0, os.path.join(LIB, 'modules'))
import defaults  # noqa: E402
import system  # noqa: E402

# ---- the contract with the init and with hades-bootnext
init = open(INIT, encoding='utf-8').read()
d = defaults.system
check(d.get('SYSTEMS_START') == '/dev/.hades_systems' and d.get('NEXT_START') == '/run/hades-bootnext' and
      '>/dev/.hades_systems\n' in init and all(f'echo "{x}=' in init for x in ('menu', 'text')),
      'the add-on reads what the init says of the menu, and hades-bootnext of the firmware')
check(r's/^on default=\(hades\|ask\|windows\|[0-9a-f]\{64\}\) systems=[0-9a-z,]*$/' in init and
      'local f=$HADES_REQ/systems' in init and 'local f=$HADES_REQ/menutext' in init and '[ "$line" = off ]' in init,
      'the init takes the requests "systems" and "menutext"')
RESULTS = ('systems on: done', 'systems on: not allowed', 'systems on: failed', 'systems off: done', 'systems off: failed',
           'systems $gave: $name', 'systems away: ', 'menutext $line: done', 'menutext $line: failed')
missing = [x for x in RESULTS if not re.search('hades_(request_result|systems_tell) "' + re.escape(x), init)]
check(not missing, f'the init leaves the results that are told ({missing or "all"})')

STEAM, FEDORA, OLD = 'a' * 64, 'b' * 64, 'c' * 64
SAID = ('uefi=yes\ncurrent=0003\ncurrent_name=LibreELEC Hades\norder=0003,0001,0000,0002\nnext=0003\nnext_name=LibreELEC Hades\n'
        'windows=0000\nwindows_name=Windows Boot Manager\nwritable=yes\n'
        f'other=0001|{STEAM}|ask|SteamOS\nother=0002|{FEDORA}|yes|Fedora [Linux] | 44\n')
FED = 'Fedora (Linux) | 44'
NAMES = 'systems_menu', 'systems_default', 'systems_shown', 'systems_first', 'menu_text'
work = tempfile.mkdtemp(prefix='systems-settings-')
try:
    s = system.system(None)
    group = s.struct['bootmenu']
    st = group['settings']
    for name, path in (('SEAL_STATE', 'seal'), ('SEAL_REQUESTS', 'requests'), ('SEAL_OTHERS', 'hades-boot-allowed'),
                       ('SYSTEMS_START', 'systems'), ('NEXT_START', 'next'), ('PROTECTION', 'protection'), ('SEAL_START', 'start')):
        setattr(s, name, os.path.join(work, path))
    s.VERITY = VERITY
    R = s.SEAL_REQUESTS

    def put(path, text):
        with open(path, 'w', encoding='utf-8') as f:
            f.write(text)

    def req(name='systems'):
        try:
            return open(os.path.join(R, name)).read()
        except OSError:
            return None

    class Item:
        def __init__(self, value):
            self.v = value

        def getProperty(self, name):
            return self.v

        def setProperty(self, name, value):
            self.v = value

    def start(menu='menu=off\ntext=off\n', said=SAID, requests=None, wait=True, allowed=''):
        """a start of the system: what the init and the firmware said; and what is shown then"""
        shutil.rmtree(R, ignore_errors=True)
        for path, text in ((s.SYSTEMS_START, menu), (s.NEXT_START, said)):
            if text is None:
                if os.path.exists(path):
                    os.remove(path)
            else:
                put(path, text)
        for name, line in (requests or {}).items():
            s.seal_request(name, line)
        subprocess.run([VERITY, 'put' if allowed else 'drop', work, 'hades-boot-allowed'], input=allowed.encode(), check=True)
        # (load_boot_menu_wait, which asks the menus themselves)
        group.pop('hidden', None)
        if not wait:
            group['hidden'] = 'true'
        return shown()

    def shown():
        s.load_systems()
        return [n for n in NAMES if 'hidden' not in st[n]]

    def do(what, *answers):
        Dialog.calls.clear()
        Dialog.answers[:] = answers
        what()
        return Dialog.calls

    ON = f'menu=on\ntext=off\ndefault={STEAM}\nsystem=windows\nsystem={STEAM}\n'
    BOTH = f'{STEAM} SteamOS\n'
    ASKED, NEXT, BACK = english[31625], english[32975], english[31634]

    # ---- what is shown
    orders = [v['order'] for v in st.values()]
    check(len(set(orders)) == len(orders) and all(callable(getattr(s, st[n]['action'], None)) for n in NAMES),
          'a place and an action of its own for each')
    check(start() == ['systems_menu', 'menu_text'] and st['systems_menu']['value'] == '0', 'off, with other systems: what turns it on')
    check(start(menu=None) == [] and 'hidden' not in group, 'the init said nothing (Live): none of it')
    check(start(said='uefi=no\n') == [] and start(said=None) == [], 'no UEFI: none of it')
    check(start(said=SAID.split('windows=')[0]) == ['menu_text'], 'no other system: only the menus as text')
    check(start(wait=False) == ['systems_menu', 'menu_text'] and 'hidden' not in group and 'hidden' in st['boot_menu_wait'],
          'menus whose wait is not known: the group is shown, without the wait')
    check(start() and 'hidden' not in st['boot_menu_wait'], 'and with it where it is known')
    check(start(ON, allowed=BOTH) == ['systems_menu', 'systems_default', 'systems_shown', 'menu_text'] and
          st['systems_menu']['value'] == '1' and st['systems_default']['name'] == f'{english[34705]}: SteamOS' and
          st['systems_shown']['name'] == f'{english[34706]}: Windows, SteamOS', 'on: which one by itself, and which ones')
    one = SAID.replace('windows=0000', 'windows=').replace(f'other=0002|{FEDORA}|yes|Fedora [Linux] | 44\n', '')
    check(start(ON, one) == ['systems_menu', 'systems_default', 'menu_text'], 'one other system: there is nothing to choose of which ones')
    check(start(ON, SAID.replace('next=0003', 'next=0000')) == list(NAMES), 'another system starts first: it is said')
    check(start(ON, SAID.split('windows=')[0]) == ['systems_menu', 'systems_default', 'menu_text'] and
          st['systems_default']['name'] == f'{english[34705]}: LibreELEC Hades', 'on, and none of them there: it can be turned off')

    # ---- turned on and off
    start()
    item = Item('1')
    calls = do(lambda: s.set_systems_menu(item))
    check(req() == f'on default=windows systems=windows,{STEAM},{FEDORA}\n' and calls == [('ok', ASKED)] and item.v == '1',
          f'on: all of them, asked for at the computer ({req()!r})')
    check(shown() == ['systems_menu', 'systems_default', 'systems_shown', 'menu_text'] and st['systems_menu']['value'] == '1' and
          st['systems_shown']['name'].endswith(f': Windows, SteamOS, {FED}'), 'what the next start will be is shown, no name as markup')
    calls = do(lambda: s.set_systems_menu(Item('0')))
    check(req() is None and calls == [('notify', BACK)] and shown() == ['systems_menu', 'menu_text'], 'off again: the request is taken back')
    start(said=SAID.replace('next=0003', 'next=0001'))
    calls = do(lambda: s.set_systems_menu(Item('1')))
    check(req() == f'on default={STEAM} systems={STEAM},windows,{FEDORA}\n' and
          calls == [('ok', ASKED), ('textviewer', english[34710])], 'SteamOS starts first today: it is the one by itself; how to put this one first')
    put(s.PROTECTION, 'level=none seal=off notices=off ask=off entry=off\n')
    start()
    calls = do(lambda: s.set_systems_menu(Item('1')))
    check(req() and calls == [('notify', NEXT)], f'with every protection off, nobody is asked ({calls})')
    os.remove(s.PROTECTION)
    start(ON, allowed=BOTH)
    calls = do(lambda: s.set_systems_menu(Item('0')))
    check(req() == 'off\n' and calls == [('notify', NEXT)] and shown() == ['systems_menu', 'menu_text'], 'off where it is on: from the next start')
    calls = do(lambda: s.set_systems_menu(Item('1')))
    check(req() is None and calls == [('notify', BACK)] and st['systems_default']['name'].endswith(': SteamOS'), 'and on again: as it was')

    # ---- which one, and which ones
    calls = do(s.choose_systems_default)
    check(calls == [('select', ['Windows', 'SteamOS', 'LibreELEC Hades', english[35202]], 1)] and req() is None, 'if nobody chooses: closed, nothing changes')
    calls = do(s.choose_systems_default, 2)
    check(req() == f'on default=hades systems=windows,{STEAM}\n' and calls[1:] == [('notify', NEXT)] and
          st['systems_default']['name'].endswith(': LibreELEC Hades'), 'LibreELEC Hades: from the next start, nobody is asked')
    calls = do(s.choose_systems_default, 1)
    check(req() is None and calls[1:] == [('notify', BACK)], 'the one of now again: no request is left')
    calls = do(s.choose_systems_default, 3)
    check(req() == f'on default=ask systems=windows,{STEAM}\n' and calls[1:] == [('notify', NEXT)] and
          st['systems_default']['name'] == f'{english[34705]}: {english[35202]}', 'wait until someone chooses a system')
    check(do(s.choose_systems_default) == [('select', ['Windows', 'SteamOS', 'LibreELEC Hades', english[35202]], 3)]
          and req() == f'on default=ask systems=windows,{STEAM}\n', 'cancel keeps the manual choice')
    do(s.choose_systems_shown, [0])
    check(req() == 'on default=ask systems=windows\n', 'manual choice survives a change in the systems shown')
    do(s.choose_systems_shown, [0, 1])
    calls = do(s.choose_systems_default, 1)
    check(req() is None and calls[1:] == [('notify', BACK)], 'switch back to the timed choice')
    start(ON.replace(f'default={STEAM}', 'default=ask'), allowed=BOTH)
    check(do(s.choose_systems_default, 3)[0][-1] == 3 and req() is None, 'the saved choice after a restart')
    start(ON, allowed=BOTH)
    calls = do(s.choose_systems_default, 7)
    check(req() is None and len(calls) == 1, 'an answer that is not in the list chooses nothing')
    calls = do(s.choose_systems_shown)
    check(calls == [('multiselect', ['Windows', 'SteamOS', FED], [0, 1])] and req() is None, 'which ones: closed, nothing changes')
    calls = do(s.choose_systems_shown, [2, 1])
    check(req() == f'on default={STEAM} systems={STEAM},{FEDORA}\n' and calls[1:] == [('ok', ASKED)], 'one that nobody allowed: it is asked')
    calls = do(s.choose_systems_shown, [0])
    check(req() == 'on default=hades systems=windows\n' and calls[1:] == [('notify', NEXT)],
          'without the one that started by itself: LibreELEC Hades does')
    calls = do(s.choose_systems_shown, [])
    check(req() == 'off\n' and shown() == ['systems_menu', 'menu_text'], 'none: no menu')
    start(ON, SAID.replace(f'|{STEAM}|', f'|{OLD}|'), allowed=BOTH)
    do(s.choose_systems_shown, [0, 2])
    check(req() == f'on default=hades systems=windows,{FEDORA}\n', 'a system that is not there any more is not asked for')

    # ---- as text; where another one starts first; a request that cannot be made
    start(ON, allowed=BOTH)
    item = Item('1')
    calls = do(lambda: s.set_menu_text(item))
    check(req('menutext') == 'on\n' and calls == [('notify', NEXT)] and st['menu_text']['value'] == '1', 'the menus as text')
    calls = do(lambda: s.set_menu_text(Item('0')))
    check(req('menutext') is None and calls == [('notify', BACK)] and st['menu_text']['value'] == '0', 'and drawn again')
    start(ON.replace('text=off', 'text=on'), allowed=BOTH)
    do(lambda: s.set_menu_text(Item('0')))
    check(req('menutext') == 'off\n', 'drawn, where they are text')
    check(do(s.show_systems_first) == [('textviewer', english[34710])] and 'never changes' in english[34710], 'how to put it first, and who does')
    start()
    os.symlink(work, R)
    item, text = Item('1'), Item('1')
    calls = do(lambda: (s.set_systems_menu(item), s.set_menu_text(text)))
    check(calls == [('ok', english[31626])] * 2 and item.v == text.v == '0' and not os.path.exists(os.path.join(work, 'systems.part')),
          'a folder of requests that is a link: nothing written, said, and the switches as they were')
    os.remove(R)

    # ---- the results
    put(s.SEAL_STATE, 'sealed\n')
    for line, want in (('systems on: done', ('notify', english[31648])), ('systems off: done', ('notify', english[31648])),
                       ('systems on: not allowed (nobody allowed it at the computer)', ('notify', english[34711])),
                       ('systems on: failed (menu)', ('notify', english[31649])),
                       ('systems: not a request (taken as nothing)', ('notify', english[31649])),
                       ('menutext on: done', ('notify', english[31648])), ('menutext off: failed (x)', ('notify', english[31649])),
                       ('systems back: Steam[OS]', ('notification', english[34712] % 'Steam(OS)')),
                       ('systems clock: Windows', ('notification', english[34713] % 'Windows')),
                       ('systems away: 100% Linux', ('notification', english[34714] % '100% Linux'))):
        os.makedirs(R, exist_ok=True)
        put(os.path.join(R, 'result'), line + '\n')
        calls = do(s.tell_seal)
        check(calls == [want] and not os.path.exists(os.path.join(R, 'result')), f'the result "{line[:40]}" is told once ({calls})')
finally:
    shutil.rmtree(work, ignore_errors=True)

MUTANTS = [
    ('Y1', 'the first system of the list by itself, not the one that starts first today',
     "        found.sort(key=lambda entry: entry[0] != first)\n", ''),
    ('Y2', 'another system by itself where the one that was chosen is gone',
     "default if default in systems else 'hades', systems, text", "default if default in systems else next(iter(systems), 'hades'), systems, text"),
    ('Y3', 'what the next start will be is not shown',
     "        if line:\n            on, default, systems = True,",
     "        if False:\n            on, default, systems = True,"),
    ('Y4', 'asked for again as it is already', "        elif now[0] and (default, systems) == now[1:3]:\n", "        elif False:\n"),
    ('Y5', 'said that nobody is asked for a system that nobody allowed',
     "any(s != 'windows' and s not in allowed for s in systems)", 'False'),
    ('Y6', 'the names of the firmware as markup', "return name.replace('[', '(').replace(']', ')')\n", 'return name\n'),
    ('Y7', 'a switch that stays where nothing was asked for',
     "        if not done:\n            listItem.setProperty('value', '0' if on else '1')\n", ''),
    ('Y8', 'no word of another system that starts first', '        if first:\n', '        if False:\n'),
    ('Y9', 'the menu stays with no system',
     "            line = 'off' if self.systems_state()[0][0] else None\n", '            line = None\n'),
    ('Y10', 'shown with no word of the init',
     "        except (OSError, TypeError):\n            return None\n        said = {key",
     "        except (OSError, TypeError):\n            lines = []\n        said = {key"),
    ('Y11', 'that it did not start is not told', "'systems (back|clock|away): (.+)$'", "'systems (clock|away): (.+)$'"),
    ('Y12', 'a no at the computer is told as a failure', "        ('systems on: not allowed', 34711),\n", ''),
    ('Y13', 'a system of before by itself, which is not in the menu', "default if default == 'ask' or default in chosen else 'hades', chosen", 'default, chosen'),
]
if not mutant and not fails:
    src = open(os.path.join(LIB, 'modules', 'system.py'), encoding='utf-8').read()
    for name, what, old, new in MUTANTS:
        if src.count(old) != 1:
            check(False, f'mutation {name} ({what}): its text is {src.count(old)} times in system.py')
            continue
        tmp = tempfile.mkdtemp(prefix='systems-mut-')
        try:
            shutil.copytree(os.path.join(ADDON, 'resources'), os.path.join(tmp, 'resources'), ignore=lambda folder, names: [
                n for n in names if n.startswith('resource.language.') and n != 'resource.language.en_gb'])
            with open(os.path.join(tmp, 'resources', 'lib', 'modules', 'system.py'), 'w', encoding='utf-8') as f:
                f.write(src.replace(old, new))
            run = subprocess.run([sys.executable, '-I', '-B', os.path.abspath(__file__), tmp, INIT, VERITY],
                                 env=dict(os.environ, SYSTEMS_SETTINGS_MUTANT='1'), capture_output=True, text=True)
            out = run.stdout.splitlines()
            bad = [x for x in out if x.startswith('FAIL')]
            check(run.returncode == 1 and bad and out[-1] == f'{len(bad)} FAILED' and not run.stderr,
                  f'mutation {name} caught: {what} -> {(bad or [run.stderr[-200:]])[0][6:120]}')
        finally:
            shutil.rmtree(tmp, ignore_errors=True)
finish()
