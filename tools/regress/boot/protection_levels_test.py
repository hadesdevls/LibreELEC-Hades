# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades (3.0): how much LibreELEC Hades protects this computer, in the LibreELEC settings add-on (LibreELEC-settings-9913,
# 9927, 9928 and 9929): the one choice of System > Seal and each part of it; what starts by itself, told once, turned off
# and on; a start with nothing of the person's; whether a copy of the settings is the one that was made; and another build
# on a computer with Secure Boot on and off. Also the contract with the init: the words of the requests, of their results
# and of what it says of a start. Then each of its mutations (MUTANTS: a copy of the add-on with one rule changed) must
# fail a check.
# The add-on is imported with stand-ins for Kodi; hades-verity and hades-autorun are those of the tree.
# usage: protection_levels_test.py <the add-on: its folder with resources/> <the init of the tree>
#                                  <hades-verity, compiled for this computer> <the folder with hades-autorun>
import glob
import hashlib
import io
import json
import os
import re
import shutil
import sqlite3
import subprocess
import sys
import tempfile
import types

ADDON, INIT, VERITY, AUTORUN = sys.argv[1:5]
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
IDS = (*range(34623, 34631), *range(34639, 34647), 34657, 34659, 34663, 34665, 34666, 34667, 34670, 34671, 34675, 34686, 34687, 34689, 34690, 34691, 35242, 35243)
# (the ones that only the screen of the start says: in the languages that its font can draw)
SCREEN = (34633, 34634, 34662, 34664, 34672, 34677, 34678, 34679, 34680, 34681, 35241, 35244)
KEEP = {34629: ('LibreELEC',), 34630: ('LibreELEC', 'Samba', 'SSH'), 34671: ('your-storage',), 34686: ('LibreELEC Hades',),
        34687: ('LibreELEC Hades',), 34689: ('LibreELEC Hades', 'Secure Boot'), 34634: ('LibreELEC Hades',),
        34672: ('LibreELEC Hades',), 34677: ('LibreELEC Hades', 'Secure Boot'), 34678: ('Secure Boot',),
        34679: ('LibreELEC Hades', 'Secure Boot'), 34681: ('Secure Boot',), 35241: ('→',), 35244: ('LibreELEC > ',), 35243: ('LibreELEC Hades',)}


def po_entries(path):
    text = open(path, encoding='utf-8').read()
    out = {}
    for m in re.finditer(r'^msgctxt "#(\d+)"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"$', text, re.M):
        out.setdefault(int(m.group(1)), []).append((m.group(2), m.group(3)))
    return out


def unescape(s):
    return s.replace('\\"', '"').replace('\\\\', '\\')


folders = {re.search(r'resource\.language\.([^/]+)/', p).group(1): po_entries(p) for p in
           glob.glob(os.path.join(ADDON, 'resources', 'language', 'resource.language.*', 'strings.po'))}
english = {n: unescape(v[0][0]) for n, v in folders.get('en_gb', {}).items() if len(v) == 1 and v[0][1] == ''}
check(all(n in english for n in IDS + SCREEN), 'strings: in English, once each, msgstr empty')
langs = sorted(l for l, e in folders.items() if l != 'en_gb' and e.get(34622))
drawn = [l for l in langs if folders[l].get(34600)]
wrong = []
for lang in langs:
    for n in IDS + (SCREEN if lang in drawn else ()):
        e = folders[lang].get(n, [])
        t = unescape(e[0][1]) if len(e) == 1 else ''
        if not t or unescape(e[0][0]) != english.get(n) or re.findall('%.', t) != re.findall('%.', english.get(n, '')) or \
                t.count('[CR]') != english[n].count('[CR]') or any(w not in t for w in KEEP.get(n, ())) or t == english[n] and ' ' in t:
            wrong.append(f'{lang} {n}')
check(len(langs) >= 71 and len(drawn) >= 19 and not wrong, f'strings: in {len(langs)} languages, once each, translated, with '
      f'the same %s and the names as they are; those of the screen in {len(drawn)} ({", ".join(wrong[:4])})')
check(not any(31910 in e for e in folders.values()), 'strings: the one that sent people away from another build is gone')
check(not re.search(r'danger|unsafe|insecure|suspicious|malicious|virus|harm|warning|attack|!',
                    ' '.join(english.get(n, '') for n in IDS + SCREEN), re.I), 'strings: nothing alarms or accuses')
if fails and os.environ.get('PROTECTION_LEVELS_DRAFT') != '1':
    finish()


# ---- stand-ins for Kodi
class Item:
    def __init__(self, label='', label2='', **values):
        self.label, self.label2, self.values = label, label2, values

    def getProperty(self, name):
        return self.values.get(name, '')

    def setProperty(self, name, value):
        self.values[name] = value

    def __repr__(self):
        return f'{self.label} | {self.label2}'


class Dialog:
    calls = []
    answers = []

    def answer(self, none):
        return Dialog.answers.pop(0) if Dialog.answers else none

    def yesno(self, heading, text, **kw):
        Dialog.calls.append(('yesno', text, kw.get('defaultbutton')))
        return self.answer(False)

    def ok(self, heading, text):
        Dialog.calls.append(('ok', text))

    def textviewer(self, heading, text):
        Dialog.calls.append(('textviewer', text))

    def notification(self, heading, text, *a):
        Dialog.calls.append(('notification', text))

    def select(self, heading, items, **kw):
        Dialog.calls.append(('select', [str(i) if isinstance(i, str) else repr(i) for i in items], kw.get('preselect', -1)))
        return self.answer(-1)

    def browse(self, *a, **kw):
        Dialog.calls.append(('browse',))
        return ''


class Corner:
    def create(self, heading, text):
        Dialog.calls.append(('corner', text))

    def update(self, *a):
        pass

    def close(self):
        Dialog.calls.append(('corner closed',))


NOTIFY, LOG, SETTINGS, RPC, WAITED, KODI, RAN = [], [], {}, [], [], {}, []


def rpc(line):
    asked = json.loads(line)
    RPC.append((asked['method'], asked.get('params')))
    return json.dumps(KODI.get(asked['method'], {'result': 'OK'}))


class Abort(Exception):
    pass


class Kodi:
    aborts = 0

    def abortRequested(self):
        return False

    def waitForAbort(self, seconds):
        WAITED.append(seconds)
        Kodi.aborts -= 1
        return Kodi.aborts == 0


# (where Kodi has them: of the profile that is open)
PLACES = {'special://profile/guisettings.xml': '/storage/.kodi/userdata/guisettings.xml'}


def text(n):
    return english.get(n, f's{n}')


log = types.SimpleNamespace(INFO=1, WARNING=2, ERROR=3, DEBUG=0, log=lambda m, l=1: LOG.append((l, m)),
                            log_function=lambda *a, **k: (lambda f: f))
xbmc = types.SimpleNamespace(getLocalizedString=lambda n: f'k{n}', executebuiltin=lambda s: None, Monitor=object, executeJSONRPC=rpc,
                             getCondVisibility=lambda c: False)
xbmcgui = types.SimpleNamespace(Dialog=Dialog, Window=object, WindowXMLDialog=object, DialogProgress=Corner, DialogProgressBG=Corner,
                                DLG_YESNO_YES_BTN=11, DLG_YESNO_NO_BTN=10, ListItem=Item)
oe = types.SimpleNamespace(_=text, notify=lambda t, m, icon='icon': NOTIFY.append(m), dictModules={},
                           read_setting=lambda module, name, default=None: SETTINGS.get((module, name), default),
                           write_setting=lambda module, name, value: SETTINGS.__setitem__((module, name), value),
                           winOeMain=types.SimpleNamespace(close=lambda: None), xbmcm=Kodi(),
                           reboot_counter=lambda n, t: Dialog.answers.pop(0) if Dialog.answers else 0)
for name, mod in (('xbmc', xbmc), ('xbmcgui', xbmcgui), ('log', log), ('oe', oe), ('xbmcvfs', types.SimpleNamespace(translatePath=lambda p: PLACES[p])),
                  ('hostname', types.SimpleNamespace()), ('timezone', types.SimpleNamespace()),
                  ('syspath', types.SimpleNamespace()), ('dbus_utils', types.SimpleNamespace()),
                  ('os_tools', types.SimpleNamespace(execute=lambda *a, **k: RAN.append(a)))):
    sys.modules[name] = mod
os.environ.pop('CONFIG_CACHE', None)
sys.path[:0] = [os.path.join(LIB, 'modules'), LIB, ADDON]
import defaults  # noqa: E402
import hades_protect as P  # noqa: E402
import hades_update  # noqa: E402
import service  # noqa: E402
import system  # noqa: E402
import updates  # noqa: E402

system.xbmcDialog = Dialog()
S, d = system.system, defaults.system
init = open(INIT, encoding='utf-8').read()

# ---- the contract with the init
func = {m[1]: m[2] for m in re.finditer(r'^(\w+)\(\) ?\{(.*?)^\}', init, re.M | re.S)}
check('/dev/.hades_protection' in init and d['PROTECTION'] == defaults.updates['HADES_PROTECTION'] == '/dev/.hades_protection' and
      'level=' in func['hades_protection_say'], 'contract: where the init says what is in force')
check(d['SEAL_REQUESTS'] == '/storage/.hades-requests' and '"$HADES_REQ/protect"' in init.replace('$d/', '$HADES_REQ/') and
      '"$HADES_REQ/clean"' in init.replace('$d/', '$HADES_REQ/') and '"$HADES_REQ/autorun"' in init.replace('$d/', '$HADES_REQ/'),
      'contract: the requests protect, clean and autorun')
for line in ('protect: done', 'protect: not allowed (', 'protect: failed (', 'protect: not a request', 'clean: failed (',
             'clean: not a request'):
    check(line in init, f'contract: the result "{line}"')
check(all(f'/dev/.hades_{n}' in init and d[k] == f'/dev/.hades_{n}' for n, k in (('autorun', 'AUTORUN_NEW'), ('clean', 'CLEAN'))) and
      'hades-autorun' in init and d['AUTORUN_SEEN'] == '/flash/hades-autorun' and d['AUTORUN'] == '/usr/lib/libreelec/hades-autorun',
      'contract: what is new, a clean start, and the list of what was seen')
check('.hades-starts' in init and d['STARTS'] == '/storage/.hades-starts' and '>/dev/.hades_trial' in init and d['TRIAL'] == '/dev/.hades_trial' and 'hades-copies' in init and
      defaults.updates['HADES_COPIES'] == '/flash/hades-copies', 'contract: the count of starts, and the sums of the copies')

# (in a start with nothing of the person's, what the settings ask of the next one goes to the storage of the drive)
real = os.path.exists
os.path.exists = lambda p: p == '/dev/.hades_clean' or real(p)
clean = types.ModuleType('defaults_clean')
exec(compile(open(os.path.join(LIB, 'defaults.py'), encoding='utf-8').read(), 'defaults.py', 'exec'), clean.__dict__)
os.path.exists = real
moved = {'SEAL_REQUESTS', 'AUTORUN_ROOT', 'STARTS', 'CRYPT_REQUEST', 'XBMC_RESET_FILE', 'LIBREELEC_RESET_FILE', 'BACKUP_DESTINATION', 'RESTORE_DIR'}
moved_too = {'LOCAL_UPDATE_DIR', 'HADES_STATE', 'HADES_MANUAL', 'HADES_APPROVAL', 'HADES_TRUST', 'HADES_RESTORE_DIR', 'HADES_DRIVE', 'HADES_KEPT'}
for mine, theirs, want in ((clean.system, d, moved), (clean.updates, defaults.updates, moved_too)):
    differ = {k for k in theirs if mine[k] != theirs[k]}
    # (one that is a list of places: those of the storage move, those of the boot partition do not)
    where = lambda v: tuple(map(where, v)) if isinstance(v, tuple) else (
        v if not v.startswith('/storage') else '/storage/your-storage' + v.removeprefix('/storage'))
    check(differ == want and all(mine[k] == where(theirs[k]) for k in want),
          f'clean: what the next start reads is on the drive, and nothing else changes ({sorted(differ ^ want)})')

work = tempfile.mkdtemp(prefix='protection-levels-')
try:
    s, u = S(None), updates.updates(None)
    oe.dictModules.update(system=s, updates=u)
    st = s.struct['seal']['settings']
    flash, dev, storage, prog = (os.path.join(work, n) for n in ('flash', 'dev', 'storage', 'prog'))
    for p in (flash, dev, storage, prog):
        os.mkdir(p)
    for n in 'hades-autorun', 'hades-autorun.table':
        shutil.copy2(os.path.join(AUTORUN, n), os.path.join(prog, n))
    s.SEAL_STATE, s.SEAL_START = os.path.join(dev, 'seal'), os.path.join(dev, 'hades_seal')
    s.SEAL_REQUESTS, s.VERITY = os.path.join(work, 'requests'), VERITY
    s.SEAL_UNSEALED, s.SEAL_OTHERS = os.path.join(flash, 'hades-unsealed'), os.path.join(flash, 'hades-boot-allowed')
    s.SCRIPTS_START, s.SYSTEM_START = os.path.join(dev, 'hades_scripts'), os.path.join(dev, 'hades_system')
    s.SYSTEM_FILE, s.IOMMU_GROUPS = os.path.join(flash, 'SYSTEM'), os.path.join(work, 'groups')
    s.SB_RENEW, s.EFIVARS = os.path.join(work, 'none'), os.path.join(work, 'efivars')
    s.PROTECTION = u.HADES_PROTECTION = os.path.join(dev, 'hades_protection')
    s.AUTORUN, s.AUTORUN_NEW = os.path.join(prog, 'run'), os.path.join(dev, 'hades_autorun')
    s.AUTORUN_SEEN, s.AUTORUN_ROOT = os.path.join(flash, 'hades-autorun'), storage
    s.CLEAN, s.STARTS = os.path.join(dev, 'hades_clean'), os.path.join(storage, '.hades-starts')
    s.TRIAL = os.path.join(dev, 'hades_trial')
    s.INTERNAL_DISKS = os.path.join(work, 'internal-disks')
    u.HADES_COPIES, u.HADES_DRIVE = os.path.join(flash, 'hades-copies'), work
    R = s.SEAL_REQUESTS

    def put(path, text, mode='w'):
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, mode) as f:
            f.write(text)

    def program(path, text):
        put(path, '#!/bin/sh\n' + text)
        os.chmod(path, 0o755)

    def drop(*paths):
        for p in paths:
            if os.path.lexists(p):
                os.remove(p)

    def req(name):
        try:
            return open(os.path.join(R, name)).read()
        except OSError:
            return None

    def keep(path, text):
        subprocess.run([VERITY, 'put', *os.path.split(path)], input=text.encode(), check=True)

    def start(level='parts', seal='on', notices='on', ask='off', dma='off', entry='on'):
        '''what the init said of this start, and nothing asked for yet'''
        put(s.PROTECTION, f'level={level} seal={seal} notices={notices} ask={ask} entry={entry}\n')
        put(s.SEAL_STATE, ('sealed' if seal == 'on' else 'unsealed') + '\nsecureboot=no\n')
        put(s.SEAL_START, 'sealed\n' if seal == 'on' else 'not sealed: chosen in the settings for every start\n')
        program(s.INTERNAL_DISKS, f'[ "$*" = "option dma" ] || exit 9\necho {dma}\n' if dma else 'exit 14\n')
        shutil.rmtree(R, ignore_errors=True)
        s.load_seal()

    def did(what, *args, answers=()):
        Dialog.calls.clear()
        NOTIFY.clear()
        RPC.clear()
        Dialog.answers[:] = answers
        what(*args)
        Dialog.answers[:] = []
        return list(Dialog.calls) + [('notify', n) for n in NOTIFY]

    # ---- one choice for all of it
    ON = 'level=none seal=off notices=off ask=off'
    PARTS = 'protect_notices', 'protect_ask', 'protect_dma', 'protect_entry'
    start()
    check(st['protect_level']['name'] == f'{text(34623)}: {text(34625)}' and not any('hidden' in st[n] for n in PARTS) and
          [st[n]['value'] for n in ('seal_never', *PARTS)] == ['0', '1', '0', '0', '1'], 'levels: as it comes, said in its name, and each part below')
    orders = [v['order'] for v in st.values()]
    check(len(set(orders)) == len(orders) and sorted(st, key=lambda n: st[n]['order'])[:2] == ['protection', 'protect_level'],
          'levels: the second of the page, and each has a place of its own')
    got = did(s.choose_protection)
    check(got == [('select', [f'{text(a)} | {text(b)}' for a, b in ((34625, 34626), (34627, 34628), (34629, 34630))], -1)] and
          not os.path.exists(R), f'levels: the three, each with what it changes, none chosen beforehand; closed: nothing ({got})')
    got = did(s.choose_protection, answers=[0])
    check(len(got) == 1 and not os.path.exists(R), 'levels: the one that there is: nothing asked for')
    got = did(s.choose_protection, answers=[1])
    check(req('protect') == 'seal=on notices=on ask=on entry=on dma=on\n' and [c[0] for c in got] == ['select', 'notification'],
          f'levels: everything on: asked for, with no word of a yes at the computer ({req("protect")!r})')
    check(st['protect_level']['name'].endswith(text(34627)) and [st[n]['value'] for n in PARTS] == ['1', '1', '1', '1'],
          'levels: ... shown as it will be')
    got = did(s.choose_protection, answers=[0])
    check(req('protect') is None and got[1:] == [('notify', text(31634))], f'levels: back to what there is: taken back ({got})')
    got = did(s.choose_protection, answers=[2, False])
    check([c[0] for c in got] == ['select', 'yesno'] and got[1][2] == 10 and got[1][1] == text(34630) and req('protect') is None,
          'levels: everything off: what it means, with no preselected; no: nothing')
    got = did(s.choose_protection, answers=[2, True])
    check(req('protect') == 'none\n' and got[2:] == [('ok', text(31625))] and st['seal_never']['value'] == '1' and
          [st[n]['value'] for n in PARTS] == ['0', '0', '0', '0'], f'levels: ... yes: one request, and the yes at the computer is said ({got[2:]})')
    start('none', 'off', 'off', 'off', entry='off')
    check(st['protect_level']['name'].endswith(text(34629)) and s.protection_lines()[-1] == f'{text(34623)}: {text(34629)}' and
          s.seal_never() and u.hades_any(), 'levels: every protection off is said as it is, also in the page and for updates by hand')
    got = did(s.choose_protection, answers=[0])
    check(req('protect') == 'seal=on notices=on ask=off entry=on dma=off\n' and got[1][0] == 'notification', 'levels: ... and all back, each part named')
    start('none', 'off', 'off', 'off', dma='on', entry='off')
    did(s.choose_protection, answers=[2, True])
    check(req('protect') == 'none\n', 'levels: every protection off, and the memory option still on: asked for again')
    check(P.request_for(P.in_force(s.PROTECTION, False), {'seal': False}) == 'seal=off notices=off ask=off entry=off dma=off',
          'levels: each part off is not every protection off: from there it is a request too')
    start(notices='off')
    check(st['protect_level']['name'] == 34623 and s.protection_lines()[-4:] == [
              f'{text(34639)}: k1223', f'{text(34641)}: k1223', f'{text(35242)}: k305', f'{text(34643)}: k1223'],
          'levels: parts that are none of the three: each said by itself')
    drop(s.PROTECTION)
    s.load_seal()
    check(all(st[n].get('hidden') == 'true' for n in ('protect_level', *PARTS)) and s.protection_parts() == [] and not s.seal_never(),
          'levels: an init that says nothing of it: not shown')
    put(s.PROTECTION, 'level=all seal=on\n')
    check(s.protect_state() is None, 'levels: ... nor what is not a level')

    # ---- each part
    def switch(name, value, *answers):
        item = Item(entry=name, value=value)
        got = did(s.set_seal_never if name == 'seal_never' else s.set_protect, item, answers=answers)
        return got, item.getProperty('value')

    start()
    got, value = switch('protect_notices', '0')
    check(req('protect') == 'seal=on notices=off ask=off entry=on dma=off\n' and got == [('ok', text(31625))] and value == '0', f'parts: the notices off: a yes at the computer ({got})')
    got, value = switch('protect_ask', '1')
    check(req('protect') == 'seal=on notices=off ask=on entry=on dma=off\n' and got == [('ok', text(31625))],
          'parts: ... and the question on: both in one request, which still lowers one')
    got, value = switch('protect_notices', '1')
    check(req('protect') == 'seal=on notices=on ask=on entry=on dma=off\n' and got[0][0] == 'notification', 'parts: ... the notices as they were: nothing lowers')
    got, value = switch('protect_ask', '0')
    check(req('protect') is None and got == [('notify', text(31634))], 'parts: ... and nothing is left to ask for')
    got, value = switch('protect_dma', '1')
    check(req('protect') == 'seal=on notices=on ask=off entry=on dma=on\n' and st['protect_dma']['value'] == '1', 'parts: the memory protection')
    got, value = switch('seal_never', '1', False)
    check(value == '0' and req('protect').startswith('seal=on') and [c[0] for c in got] == ['textviewer', 'yesno'], 'parts: the seal off, no: nothing changes')
    got, value = switch('seal_never', '1', True)
    check(req('protect') == 'seal=off notices=on ask=off entry=on dma=on\n' and req('unseal') is None and st['seal_never']['value'] == '1',
          'parts: ... yes: one request for all, and none of the old ones')
    put(os.path.join(R, 'unseal'), 'always\n')
    drop(os.path.join(R, 'protect'))
    check(s.protect_state()['seal'] is False, 'parts: what an earlier page asked for counts')
    switch('protect_ask', '1')
    check(req('unseal') is None and req('protect') == 'seal=off notices=on ask=on entry=on dma=off\n', 'parts: ... and goes into the one request')
    start(dma='')
    check(st['protect_dma'].get('hidden') == st['protect_entry'].get('hidden') == 'true',
          'parts: no boot menu that can say it: neither the memory protection nor the question of that entry is shown')
    switch('protect_ask', '1')
    check(req('protect') == 'seal=on notices=on ask=on entry=on\n', 'parts: ... nor asked for')
    # (3.1) the entry that shows the internal disks, chosen by hand
    start()
    got, value = switch('protect_entry', '0')
    check(req('protect') == 'seal=on notices=on ask=off entry=off dma=off\n' and got == [('ok', text(31625))] and st['protect_level']['name'] == 34623,
          f'parts: that entry no longer asks: a yes at the computer ({got})')
    start(entry='off')
    check(st['protect_entry']['value'] == '0' and st['protect_level']['name'] == 34623 and f'{text(35242)}: k1223' in s.protection_lines(),
          'parts: ... ticked in its own question: shown so')
    got, value = switch('protect_entry', '1')
    check(req('protect') == 'seal=on notices=on ask=off entry=on dma=off\n' and got[0][0] == 'notification', 'parts: ... turned on again: nothing to allow')
    start(entry='off')
    got = did(s.choose_protection, answers=[0])
    check(req('protect') == 'seal=on notices=on ask=off entry=on dma=off\n', 'parts: ... and so does "Default"')
    start()
    os.mkdir(R, 0o755)
    os.rename(R, R + '.d')
    put(R, 'a file')
    got, value = switch('protect_ask', '1')
    check(got == [('ok', text(31626))] and value == '0', 'parts: a request that cannot be written: said, and the switch as it was')
    drop(R)
    for line, want in (('protect: not allowed (nobody allowed it at the computer)', [text(34675)]), ('protect: failed (x)', [text(31649)]),
                       ('protect: not a request (taken as nothing)', [text(31649)]), ('protect: done', [f'{text(34623)}: {text(34625)}'])):
        put(os.path.join(R, 'result'), line + '\n')
        check(did(s.tell_seal) == [('notify', w) for w in want], f'parts: the result "{line[:24]}" is told')

    # ---- what starts by itself
    # (the storage of this computer is the folder of the test)
    program(s.AUTORUN, f'[ "$2" != /storage ] || {{ shift 2; set -- --root {storage} "$@"; }}\nexec {sys.executable} -I -B {prog}/hades-autorun "$@"\n')
    s.AUTORUN_ROOT = '/storage'
    at = lambda n: os.path.join(storage, n)
    put(at('.config/autostart.sh'), '#!/bin/sh\n')
    put(at('.config/system.d/lamp.service'), '[Service]\nExecStart=/storage/lamp\n')
    ADDON_XML = '<addon id="{0}" name="{1}" version="1"><extension point="xbmc.service" library="s.py"/></addon>'
    put(at('.kodi/addons/service.lamp/addon.xml'), ADDON_XML.format('service.lamp', 'Lamp [B]'))
    os.makedirs(at('.kodi/userdata/Database'))
    PLACES['special://database/'] = at('.kodi/userdata/Database/')

    def database(*on):
        path = at('.kodi/userdata/Database/Addons33.db')
        drop(path)
        con = sqlite3.connect(path)
        con.execute('CREATE TABLE installed (id INTEGER, addonID TEXT, enabled BOOLEAN, disabledReason INTEGER)')
        con.executemany('INSERT INTO installed VALUES (1, ?, ?, 0)', [(n, int(n in on)) for n in ('service.lamp', 'service.new')])
        con.commit()
        con.close()

    def seen():
        '''what the init keeps after a start: all of it, seen'''
        folder = os.path.join(work, 'check')
        shutil.rmtree(folder, ignore_errors=True)
        os.mkdir(folder)
        subprocess.run([s.AUTORUN, '--root', storage, 'check', folder, 'x' * 64, 'first'], check=True)
        keep(s.AUTORUN_SEEN, open(os.path.join(folder, 'list')).read())

    def things():
        got = did(s.autorun_menu)
        return got[0][1] if got and got[0][0] == 'select' else got

    # (what the image itself puts in every storage, which a computer without the system has not: as the program says it)
    whole, ours = P.listed, [{'key': k, 'kind': kind, 'name': k, 'told': False, 'on': True, 'switch': kind == 'rule', 'image': True, 'day': '', 'new': False}
                             for k, kind in (('.config/modprobe.d/disable-spdif-for-hd-audio.conf', 'rule'), ('.cache/shadow', 'key'))]
    P.listed = lambda *a, **k: [dict(t) for t in ours]
    check(did(s.autorun_menu) == [('ok', 'k66011')], 'autorun: with nothing of the person\'s, it says so, in the words of Kodi')
    P.listed = lambda *a, **k: [dict(t) for t in ours + [dict(ours[1], image=False)]]
    check(things() == ['.cache/shadow | '], 'autorun: ... and a password of the person\'s own is listed')
    P.listed = whole
    database('service.lamp')
    check(things() == ['Lamp (B) (service.lamp) | k24000', '.config/autostart.sh | ', '.config/system.d/lamp.service | '],
          f'autorun: without a list, all of it, with nothing taken for new ({things()})')
    seen()
    start()
    check('hidden' not in st['autorun'] and st['autorun']['action'] == 'autorun_menu', 'autorun: shown')
    put(at('.config/system.d/night.service'), '[Service]\nExecStart=/storage/night\n')
    got = things()
    check(got[0].startswith('.config/system.d/night.service [B](k842)[/B]') and [g.partition(' ')[0] for g in got[1:]] ==
          ['Lamp', '.config/autostart.sh', '.config/system.d/lamp.service'] and re.search(r'\| k24000 - k570: 20\d\d-\d\d-\d\d$', got[1]),
          f'autorun: what is new first, marked, then the add-ons and the rest, with their day ({got})')
    got = did(s.autorun_menu, answers=[0, False])
    check(got[1][0] == 'yesno' and text(34657) in got[1][1] and got[1][2] == 10 and os.path.exists(at('.config/system.d/night.service')),
          'autorun: one chosen: the question says that its files stay, with no preselected; no: as it was')
    got = did(s.autorun_menu, answers=[0, True])
    check(os.listdir(at('.config/system.d')).count('night.service.off') == 1 and not os.path.exists(at('.config/system.d/night.service')) and
          got[2][1][-1] == '.config/system.d/night.service.off | k1223', f'autorun: yes: turned off, its file kept, and shown so ({got[2][1]})')
    got = did(s.autorun_menu, answers=[3, True])
    check(os.path.exists(at('.config/system.d/night.service')) and text(34657) not in got[1][1], 'autorun: ... and on again')
    got = did(s.autorun_menu, answers=[1, True])
    check(RPC == [('Addons.SetAddonEnabled', {'addonid': 'service.lamp', 'enabled': False})], f'autorun: an add-on is turned off by Kodi ({RPC})')
    database('service.lamp')
    KODI['Addons.SetAddonEnabled'] = {'error': {'code': -32602}}
    got = did(s.autorun_menu, answers=[1, True])
    check(('ok', text(31649)) in got, 'autorun: ... which said no: said')
    KODI.clear()
    s.AUTORUN_ROOT = storage
    did(s.autorun_menu, answers=[1, True])
    con = sqlite3.connect(at('.kodi/userdata/Database/Addons33.db'))
    check(RPC == [] and con.execute("SELECT enabled, disabledReason FROM installed WHERE addonID='service.lamp'").fetchone() == (0, 1),
          'autorun: ... in a start with nothing of the person\'s, whose Kodi does not have it, in the settings of their Kodi')
    con.close()
    database('service.lamp')
    s.AUTORUN_ROOT = '/storage'
    # (the settings of Kodi, which it writes itself while it runs; and those of another profile, which it does not)
    WAKE = ('<settings version="2"><setting id="pvrpowermanagement.enabled">true</setting>'
            '<setting id="pvrpowermanagement.setwakeupcmd">/storage/wake</setting></settings>')
    theirs = '.kodi/userdata/profiles/child/guisettings.xml'
    put(at('.kodi/userdata/profiles.xml'), '<profiles><profile><directory>special://masterprofile/</directory></profile>'
        '<profile><directory>special://masterprofile/profiles/child/</directory></profile></profiles>')
    for name in '.kodi/userdata/guisettings.xml', theirs:
        put(at(name), WAKE)
        index = next(i for i, g in enumerate(things()) if f'({name})' in g)
        RPC.clear()
        got = did(s.autorun_menu, answers=[index, True])
        asked = [('Settings.SetSettingValue', {'setting': 'pvrpowermanagement.enabled', 'value': False})]
        check((RPC, open(at(name)).read()) == ((asked, WAKE) if name != theirs else ([], WAKE.replace('true', 'false'))),
              f'autorun: the command of the settings of Kodi, off: {"by Kodi" if name != theirs else "in the file of a profile that is not open"} ({RPC})')
    index = next(i for i, g in enumerate(things()) if '(.kodi/userdata/guisettings.xml)' in g)
    KODI['Settings.SetSettingValue'] = {'result': False}
    check(('ok', text(31649)) in did(s.autorun_menu, answers=[index, True]), 'autorun: ... which did not take it: said')
    KODI.clear()
    # (an add-on that Kodi turned off goes off in the other profiles too)
    shutil.copy(at('.kodi/userdata/Database/Addons33.db'), at('.kodi/userdata/profiles/child/Addons33.db'))
    os.mkdir(at('.kodi/userdata/profiles/child/Database'))
    shutil.move(at('.kodi/userdata/profiles/child/Addons33.db'), at('.kodi/userdata/profiles/child/Database/Addons33.db'))
    index = next(i for i, g in enumerate(things()) if g.startswith('Lamp'))
    did(s.autorun_menu, answers=[index, True])
    are = []
    for folder in '.kodi/userdata/Database', '.kodi/userdata/profiles/child/Database':
        con = sqlite3.connect(at(folder + '/Addons33.db'))
        are += con.execute("SELECT enabled FROM installed WHERE addonID='service.lamp'").fetchone()
        con.close()
    check(are == [1, 0] and RPC[-1:] == [('Addons.SetAddonEnabled', {'addonid': 'service.lamp', 'enabled': False})],
          f'autorun: an add-on that Kodi turns off goes off in the other profiles too, and in its own only by Kodi ({are})')
    # (a name that is no text)
    LOG.clear()
    odd = os.fsencode(at('.config/system.d/')) + b'x\xff.service'
    put(odd, '[Service]\nExecStart=/bin/true\n')
    index = next(i for i, g in enumerate(things()) if g.startswith('.config/system.d/x'))
    did(s.autorun_menu, answers=[index, True])
    check(os.path.exists(odd + b'.off') and LOG and all(m.isascii() for _, m in LOG),
          f'autorun: a name that is no text is turned off, and written in the log ({LOG})')
    drop(at('.kodi/userdata/guisettings.xml'), odd + b'.off')
    shutil.rmtree(at('.kodi/userdata/profiles'))
    drop(at('.kodi/userdata/profiles.xml'))
    put(at('.config/autostart.sh.off'), 'x')
    put(at('.cache/shadow'), 'root:$6$x:1:0:99999:7:::\n')
    got = things()
    index = next(i for i, g in enumerate(got) if g.startswith('root (.cache/shadow)'))
    got = did(s.autorun_menu, answers=[index])
    check(got[1] == ('ok', text(34659)), 'autorun: one that is changed somewhere else: only said')
    drop(at('.config/autostart.sh.off'))
    keepers = s.AUTORUN
    program(os.path.join(prog, 'broken'), 'echo no >&2; exit 1\n')
    s.AUTORUN = os.path.join(prog, 'broken')
    check(did(s.autorun_menu) == [('ok', text(31649))], 'autorun: a list that cannot be made: said')
    s.AUTORUN = os.path.join(prog, 'none')
    s.load_seal()
    check(st['autorun'].get('hidden') == 'true', 'autorun: a system without the program: not shown')
    s.AUTORUN = keepers

    # ---- told once
    NEW = [{'key': f'.config/n{i}', 'kind': 'script', 'name': f'n{i}', 'is': 'new'} for i in range(5)]

    def told(how, things):
        put(s.AUTORUN_NEW, how + '\n' + json.dumps(things) + '\n')
        return did(s.tell_autorun)

    where = f'{text(32002)} > {text(31600)}'
    check(told('told', NEW[:1]) == [('notification', text(34663) % ('n0', where))], 'notice: what is new, by its name, and where it is turned off')
    check(told('told', NEW) == [('notification', text(34663) % ('n0, n1, n2 (+2)', where))], 'notice: many: the first three, and how many more')
    check(told('refused', NEW[:1]) == [('notification', text(34665) % ('n0', where))], 'notice: what nobody allowed: that it stays off')
    check(told('allowed', NEW[:1]) == [], 'notice: what was allowed at the computer: nothing more to say')
    PASSWORD = {'key': '.cache/shadow', 'kind': 'key', 'name': 'root (.cache/shadow)', 'is': 'changed'}
    check(len(told('told', [PASSWORD])) == 1, 'notice: the password of root, changed by something else: told')
    SETTINGS['hades', 'password'] = 'changed'
    check(told('told', [PASSWORD]) == [] and len(told('told', [PASSWORD])) == 1, 'notice: ... changed in these settings: not told, that once')
    for bad in '', 'told\n', 'told\n{}\n', 'other\n' + json.dumps(NEW), 'told\n[1, {"key": 2}]\n':
        put(s.AUTORUN_NEW, bad)
        check(P.new_things(s.AUTORUN_NEW) is None and did(s.tell_autorun) == [], f'notice: what the init would not say ({bad[:14]!r}): nothing')
    check(told('failed', []) == [('notification', text(34690))], 'notice: it is to ask, and what is new could not be looked at: said')
    check(told('unseen', []) == [('notification', text(34691))], 'notice: ... and the same where it is only to tell, with no word of a question')
    drop(s.AUTORUN_NEW)
    check(did(s.tell_autorun) == [], 'notice: nothing new: nothing said')

    # ---- an add-on turned on while Kodi runs
    drop(at('.cache/shadow'))
    put(at('.kodi/addons/service.new/addon.xml'), ADDON_XML.format('service.new', 'New'))
    database('service.lamp')
    seen()

    def on(*names):
        KODI['Addons.GetAddons'] = {'result': {'addons': [{'addonid': n} for n in names]}}

    start()
    on('service.lamp')
    s.look_autorun()
    check(req('autorun') is None, 'look: nothing turned on: nothing asked for')
    database('service.lamp', 'service.new')
    on('service.lamp', 'service.new')
    s.look_autorun()
    check(req('autorun') == 'look\n', 'look: an add-on that starts by itself was turned on: the next start looks')
    start(notices='off')
    s.autorun_on = None
    s.look_autorun()
    check(req('autorun') is None and not did(s.look_autorun) and RPC == [], 'look: with the notices and the question off: nothing is looked at')
    start('none', 'off', 'off', 'off', entry='off')
    s.look_autorun()
    check(req('autorun') is None and RPC == [], 'look: with every protection off: nothing is looked at')
    # ---- the check of the system file, which is not one of the parts
    real = s.system_file
    s.system_file = lambda: 'damaged'
    put(s.SYSTEM_FILE, 'x' * 9000)
    check(did(s.tell_system_file) == [], 'system file: with every protection off: read damaged, nothing is said, as in LibreELEC')
    start()
    check(len(did(s.tell_system_file)) == 1, 'system file: ... and with it on, it is')
    s.system_file = real
    drop(s.SYSTEM_FILE)

    # ---- a start with nothing of the person's
    start()
    check('hidden' not in st['clean_once'] and st['clean_once']['value'] == '0', 'clean: shown')
    item = Item(entry='clean_once', value='1')
    got = did(s.clean_once, item)
    check(got == [('yesno', text(34667), 10)] and req('clean') is None and item.getProperty('value') == '0', 'clean: what it does, no preselected; no: nothing')
    item = Item(entry='clean_once', value='1')
    got = did(s.clean_once, item, answers=[True, 0])
    check(req('clean') == 'once\n' and st['clean_once']['value'] == '1' and not RAN, 'clean: yes: asked for; the restart is refused: it waits')
    did(s.clean_once, item, answers=[True, 1])
    check(RAN == [('/usr/bin/systemctl --no-block reboot',)], 'clean: ... and the restart now')
    got = did(s.clean_once, Item(entry='clean_once', value='0'))
    check(req('clean') is None and got == [('notify', text(31634))], 'clean: taken back')
    check(not s.is_clean() and not service.is_clean(), 'clean: a start as always is none')
    WAITED.clear()
    Kodi.aborts = 0
    did(s.tell_clean)
    check(WAITED == [30] and open(s.STARTS).read() == '0\n', 'clean: a start as always: after half a minute, the count of starts is 0')
    stamp = os.stat(s.STARTS).st_ino
    did(s.tell_clean)
    check(os.stat(s.STARTS).st_ino == stamp, 'clean: ... and is not written again')
    put(s.STARTS, '2\n')
    Kodi.aborts = 1
    did(s.tell_clean)
    # (3.1: a start where the interface was there and somebody turned the computer off soon is not one that failed)
    check(open(s.STARTS).read() == '1\n', 'clean: ... where Kodi is closed in good order before, this start is not counted')
    got = []
    for n in '3', '1', 'new', '0', 'x':
        put(s.STARTS, n + '\n')
        Kodi.aborts = 1
        did(s.tell_clean)
        got.append(open(s.STARTS).read().strip())
    check(got == ['2', '0', 'new', '0', 'x'], f'clean: ... whatever the count was ({got})')
    put(s.TRIAL, '3.0\n')
    put(s.STARTS, '1\n')
    Kodi.aborts = 1
    did(s.tell_clean)
    check(open(s.STARTS).read() == 'new\n', 'clean: ... and a new version is still to show that it lives')
    put(s.STARTS, '2\n')
    Kodi.aborts = 1
    did(s.tell_clean)
    check(open(s.STARTS).read() == '1\n', 'clean: ... however many starts it took')
    drop(s.TRIAL)
    drop(s.STARTS)
    os.symlink(os.path.join(work, 'elsewhere'), s.STARTS)
    put(os.path.join(work, 'elsewhere'), '2\n')
    Kodi.aborts = 1
    did(s.tell_clean)
    check(open(os.path.join(work, 'elsewhere')).read() == '2\n', 'clean: ... nor is anything taken back through a link')
    drop(os.path.join(work, 'elsewhere'))
    drop(s.STARTS)
    os.symlink(os.path.join(work, 'elsewhere'), s.STARTS)
    Kodi.aborts = 0
    did(s.tell_clean)
    check(not os.path.exists(os.path.join(work, 'elsewhere')) and os.path.islink(s.STARTS), 'clean: ... nor through a link, which stays')
    drop(s.STARTS)
    put(s.CLEAN, 'offered\nen_gb\n')
    s.load_seal()
    check(st['clean_once'].get('hidden') == 'true' and service.is_clean(), 'clean: in such a start: not offered again')
    Kodi.aborts = 2
    got = did(s.tell_clean)
    path = f'{text(32002)} > {text(31600)} > {text(34645)}'
    check(got == [('corner', text(34670)), ('ok', text(34671) % (path, f'{text(32002)} > {text(32371)} > {text(32373)}')), ('corner closed',)] and
          not os.path.exists(s.STARTS) and RPC == [], f'clean: said, what can be done from it, and kept said until Kodi ends ({got})')
    # (3.1.1: the language of the person, which the image brings or the init brought from the storage of the drive)
    import hades_language
    hades_language.IMAGE = os.path.join(work, 'languages')
    put(os.path.join(hades_language.IMAGE, 'resource.language.de_de', 'addon.xml'), 'x')
    spoken = []
    for lang in 'de_de', 'fr_fr':
        put(s.CLEAN, f'offered\n{lang}\n')
        Kodi.aborts = 2
        did(s.tell_clean)
        spoken.append(list(RPC))
    check(spoken == [[('Addons.SetAddonEnabled', {'addonid': 'resource.language.de_de', 'enabled': True}),
                      ('Settings.SetSettingValue', {'setting': 'locale.language', 'value': 'resource.language.de_de'})], []],
          f'clean: in the language of the person, where the image brings it; one that is nowhere is not asked of Kodi ({spoken})')
    put(s.CLEAN, 'offered\nen_gb\n')
    got = did(s.do_backup)
    check(got == [('ok', text(34670))], 'clean: no backup of a storage that is not the person\'s')
    Kodi.aborts = 0
    threads = []
    service.threading = types.SimpleNamespace(Thread=lambda target, **k: types.SimpleNamespace(start=lambda: threads.append(target)))
    asked = []
    service.propose_skin = service.propose_sleep = service.propose_passthrough = service.propose_clock_zone = lambda: asked.append(1)
    service.proposals()
    check(not asked, 'clean: nothing else is proposed in such a start')
    drop(s.CLEAN)
    service.proposals()
    check(len(asked) == 4, 'clean: ... and in a start as always, it is')
    for bad in 'x\nen_gb\n', '':
        put(s.CLEAN, bad)
        check(not s.is_clean(), f'clean: {bad!r} is none')
    drop(s.CLEAN)

    # ---- a copy of the settings
    copies = os.path.join(work, 'copies')
    a, b = (os.path.join(copies, f'20260101000{i}-2.0.1.tar') for i in range(2))
    put(a, 'a copy')
    put(b, 'another')
    check(u.hades_copy_said(a) == '', 'copies: the init kept no sum: nothing said')
    keep(u.HADES_COPIES, ''.join(f'{hashlib.sha256(t.encode()).hexdigest()} {os.path.basename(p)}\n' for p, t in ((a, 'a copy'), (b, 'one'))))
    check(did(lambda: LOG.append((0, u.hades_copy_said(a)))) and LOG[-1][1] == f'[CR][CR]{text(34686)}', 'copies: the one that was made: said')
    check(u.hades_copy_said(b) == f'[CR][CR]{text(34687)}', 'copies: one that changed since: said')
    check(u.hades_copy_said(os.path.join(copies, 'other.tar')) == '', 'copies: one that the init did not make: nothing said')
    got = did(u.hades_restore_menu, [(b, '2.0.1', 1)], answers=[0, False])
    check(got[1][0] != 'yesno' or text(34687) in got[1][1], 'copies: said in the question')
    check(any(c[0] == 'yesno' and c[1] == text(32380) + f'[CR][CR]{text(34687)}' and c[2] == 10 for c in got),
          f'copies: ... with no preselected ({got})')

    # ---- another build, and updates by hand
    prepared = os.path.join(work, 'prepared')
    for f in hades_update.SECURE_BOOT_FILES:
        put(os.path.join(prepared, f), 'x')
    state = os.path.join(dev, 'state')
    for words, want in (('sealed\nsecureboot=yes\n', True), ('sealed\nsecureboot=no\n', False), ('sealed\n', True), (None, True)):
        put(state, words) if words else drop(state)
        check(hades_update.secure_boot(prepared, state) is want, f'build: a prepared drive, the kernel says {words!r}: {want}')
    put(state, 'sealed\nsecureboot=yes\n')
    check(hades_update.secure_boot(flash, state) is False, 'build: a drive that is not prepared: no')
    really = hades_update.secure_boot
    for sb in True, False:
        hades_update.secure_boot = lambda *a, sb=sb: sb
        os.makedirs(os.path.join(work, '.update'), exist_ok=True)
        got = did(u.install_another_build, Item())
        check(got == ([('textviewer', text(34689))] if sb else []) + [('browse',)],
              f'build: Secure Boot {"on: what follows is said, and it can be chosen" if sb else "off: as on any other drive"} ({got})')
    hades_update.secure_boot = really
finally:
    shutil.rmtree(work, ignore_errors=True)

# ---- the mutations: each must fail a check
SYSTEM, UPDATES, PROTECT = 'modules/system.py', 'modules/updates.py', 'hades_protect.py'
MUTANTS = [
    ('P1', PROTECT, "'ask': False, 'entry': True, 'dma': False}", "'ask': True, 'entry': True, 'dma': False}"),
    ('P9', PROTECT, "'ask': False, 'entry': True,", "'ask': False, 'entry': False,"),
    ('S27', SYSTEM, "or part == 'entry' and state['dma'] is None:", "or False:"),
    ('P2', PROTECT, "        return '' if state['level'] == 'none' and state['dma'] is not True else 'none'\n", "        return '' if state['level'] == 'none' else 'none'\n"),
    ('P3', PROTECT, "    if state['level'] != 'none' and all(", "    if all("),
    ('P4', PROTECT, "or any(state[p] and after[p] is False for p in PARTS)", "or False"),
    ('P5', PROTECT, "    if how not in ('told', 'allowed', 'refused') or not isinstance(things, list):\n        return None\n", ""),
    ('P6', PROTECT, "        if os.path.islink(path):\n            return\n        try:\n", "        try:\n"),
    ('P7', PROTECT, "                if f.read(16) == '0\\n':\n                    return\n", "                f.read(16)\n"),
    ('P8', PROTECT, " if why in ('asked', 'file', 'offered') else None", " if why else None"),
    ('S1', SYSTEM, "        if want is None and not xbmcDialog.yesno(oe._(34629), oe._(34630), defaultbutton=xbmcgui.DLG_YESNO_NO_BTN):\n            return\n", ""),
    ('S2', SYSTEM, "        if name == now:\n            return\n", ""),
    ('S3', SYSTEM, "        elif asked:\n            xbmcDialog.ok(title, oe._(31625))\n", "        elif asked:\n            pass\n"),
    ('S4', SYSTEM, "            if self.seal_pending(name) == 'always' and not self.seal_request(name, None):\n                return None\n", "            pass\n"),
    ('S5', SYSTEM, "None if want is None else {**then, **want}", "None if want is None else {**now, **want}"),
    ('S6', SYSTEM, "            listItem.setProperty('value', '0' if on else '1')\n        self.load_seal()\n", "            pass\n        self.load_seal()\n"),
    ('S7', SYSTEM, "or bool(kept) and t['new'])", "or t['new'])"),
    ('S8', SYSTEM, "            if not thing['switch']:\n                xbmcDialog.ok(thing['name'], oe._(34659))\n                continue\n", ""),
    ('S19', SYSTEM, "        if addon and self.AUTORUN_ROOT == '/storage':\n", "        if addon:\n"),
    ('S9', SYSTEM, "        if 'error' in said or said.get('result') is False:\n            raise OSError(f'Kodi: {said.get(\"error\")}')\n", ""),
    ('S21', SYSTEM, "oe._(34690 if how == 'failed' else 34691)", "oe._(34690)"),
    ('S22', SYSTEM, "            self.autorun_kodi('Settings.SetSettingValue', setting='pvrpowermanagement.enabled', value=on)\n            return\n", "            pass\n"),
    ('S23', SYSTEM, "key, False, self.AUTORUN_ROOT, [xbmcvfs.translatePath('special://database/')])", "key, False, self.AUTORUN_ROOT)"),
    ('S24', SYSTEM, "{thing[\"key\"]!a} turned", "{thing[\"key\"]} turned"),
    ('S10', SYSTEM, "            if things and how in ('told', 'refused'):\n", "            if things:\n"),
    ('S11', SYSTEM, "                oe.write_setting('hades', 'password', 'told')\n", ""),
    ('S12', SYSTEM, "        if state is None or not (state['notices'] or state['ask']) or self.seal_pending('autorun'):\n", "        if state is None or self.seal_pending('autorun'):\n"),
    ('S13', SYSTEM, "            if not oe.xbmcm.waitForAbort(30):\n                hades_protect.interface_up(self.STARTS)\n            else:", "            oe.xbmcm.waitForAbort(30)\n            hades_protect.interface_up(self.STARTS)\n            if False:"),
    ('S25', SYSTEM, "                hades_protect.interface_left(self.STARTS, bool(self.TRIAL) and os.path.exists(self.TRIAL))\n", "                pass\n"),
    ('S26', SYSTEM, "bool(self.TRIAL) and os.path.exists(self.TRIAL)", "False"),
    ('P20', 'hades_protect.py', "        before = {'1': 'new' if trial else '0', '2': '1', '3': '2'}.get(n)\n", "        before = 'new' if trial else '0'\n"),
    ('P21', 'hades_protect.py', "        if before is None:\n            return\n", ""),
    ('S14', SYSTEM, "        if self.is_clean():\n            # (what there is", "        if False:\n            # (what there is"),
    ('S15', SYSTEM, "        if hades_protect.in_force(self.PROTECTION) is None or self.is_clean():\n", "        if hades_protect.in_force(self.PROTECTION) is None:\n"),
    ('S16', SYSTEM, "        ('protect: not allowed', 34675),\n", ""),
    ('S17', SYSTEM, "        if wanted and not xbmcDialog.yesno(title, oe._(34667), defaultbutton=xbmcgui.DLG_YESNO_NO_BTN):\n", "        if wanted and not xbmcDialog.yesno(title, oe._(34667)):\n"),
    ('S20', SYSTEM, "            if hades_protect.everything_off(self.PROTECTION):\n                return\n            state = self.system_file()\n", "            state = self.system_file()\n"),
    ('S18', SYSTEM, "or hades_protect.everything_off(self.PROTECTION)\n", "\n"),
    ('S28', SYSTEM, "xbmcDialog.ok(title, word(66011))", "xbmcDialog.ok(title, oe._(31622))"),
    ('S29', SYSTEM, " if not t['image']]", "]"),
    ('U1', UPDATES, "oe._(34686 if same else 34687)", "oe._(34686)"),
    ('U2', UPDATES, "        if hades_update.secure_boot():\n            dialog.textviewer(title, oe._(34689))\n", "        if hades_update.secure_boot():\n            dialog.textviewer(title, oe._(34689))\n            return\n"),
    ('U3', UPDATES, "oe._(32380) + self.hades_copy_said(saved[chosen][0])", "oe._(32380)"),
    ('H1', 'hades_update.py', "            return 'secureboot=no' not in f.read().split()\n", "            return True\n"),
    ('H2', 'hades_update.py', "            return 'secureboot=no' not in f.read().split()\n    except (OSError, UnicodeDecodeError):\n        return True\n",
     "            return 'secureboot=no' not in f.read().split()\n    except (OSError, UnicodeDecodeError):\n        return False\n"),
    ('S44', SYSTEM, " or hades_language.here(language)):", "):"),
    ('D1', 'defaults.py', "    'SEAL_REQUESTS': f'{DRIVE}/.hades-requests',\n", "    'SEAL_REQUESTS': '/storage/.hades-requests',\n"),
    ('V1', '../../service.py', "    if is_clean():\n        return\n    put_language()\n", "    put_language()\n"),
]
if os.environ.get('PROTECTION_LEVELS_MUTANT') != '1' and (not fails or os.environ.get('PROTECTION_LEVELS_DRAFT') == '1'):
    for name, where, old, new in MUTANTS:
        src = open(os.path.normpath(os.path.join(LIB, where)), encoding='utf-8').read()
        if src.count(old) != 1:
            check(False, f'mutation {name}: its text is {src.count(old)} times in {where} (must be once)')
            continue
        tmp = tempfile.mkdtemp(prefix='protection-levels-mut-')
        try:
            shutil.copytree(os.path.join(ADDON, 'resources'), os.path.join(tmp, 'resources'))
            shutil.copy2(os.path.join(ADDON, 'service.py'), tmp)
            with open(os.path.normpath(os.path.join(tmp, 'resources', 'lib', where)), 'w', encoding='utf-8') as f:
                f.write(src.replace(old, new))
            run = subprocess.run([sys.executable, '-I', '-B', os.path.abspath(__file__), tmp, INIT, VERITY, AUTORUN],
                                 env=dict(os.environ, PROTECTION_LEVELS_MUTANT='1'), stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            out = run.stdout.decode('utf-8', 'replace').splitlines()
            bad = [x for x in out if x.startswith('FAIL') and 'strings: in' not in x]
            check(run.returncode == 1 and bad and out[-1].endswith(' FAILED'), f'mutation {name} caught ({(bad or out[-1:] or [""])[0][6:110]})')
        finally:
            shutil.rmtree(tmp, ignore_errors=True)
finish()
