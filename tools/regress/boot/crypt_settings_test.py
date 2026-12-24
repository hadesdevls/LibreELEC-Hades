# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades (3.0): the encryption of the storage in the LibreELEC settings add-on (LibreELEC-settings-9956): its strings in
# every language, those of the screens of the start among them, with the English of hades-crypt; what the page shows in each
# state; what is said and asked before anything is, with a way out at each step that leaves nothing asked for; a recovery
# key that is seen again until it is written down, and that neither the log nor a file has; the choices of a computer
# without a TPM 2.0 or with Secure Boot off; a request taken back; what came of each one told once; and a start without the
# storage told. Also the contract with hades-crypt and with the init of the tree: the requests as the program reads them, the
# recovery key as it checks it, every word of its results, and the files of the state.
# hades_crypt.py, hades_crypt_ui.py and modules/system.py of the add-on, with stand-ins for Kodi (xbmc, xbmcgui, oe, log,
# hostname, timezone, os_tools). Then each of the mutations (MUTANTS: a copy of the add-on with one rule changed) must fail.
# usage: crypt_settings_test.py <the add-on: its folder with resources/> <the init of the tree> <hades-crypt of the tree>
import contextlib
import glob
import importlib.machinery
import importlib.util
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import types

ADDON, INIT, PROGRAM = sys.argv[1:4]
MUTANT = os.environ.get('CRYPT_SETTINGS_MUTANT', '')
LIB = os.path.join(ADDON, 'resources', 'lib')
fails = 0


def check(ok, text):
    global fails
    fails += 0 if ok else 1
    print(('ok:   ' if ok else 'FAIL: ') + text)
    if MUTANT and not ok:
        sys.exit(1)


def load(name, path):
    loader = importlib.machinery.SourceFileLoader(name, path)
    m = importlib.util.module_from_spec(importlib.util.spec_from_loader(name, loader))
    loader.exec_module(m)
    return m


sys.dont_write_bytecode = True
program = load('hades_crypt_program', PROGRAM)
with open(PROGRAM, encoding='utf-8') as f:
    SOURCE = f.read()
with open(INIT, encoding='utf-8') as f:
    INIT_TEXT = f.read()

# ---- the strings
with open(os.path.join(LIB, 'hades_crypt_ui.py'), encoding='utf-8') as f:
    UI = f.read()
IDS = sorted(program.TEXTS) + sorted({int(n) for n in re.findall(r'\b(348[4-9]\d)\b', UI)} - set(program.TEXTS)) + [34845]


def po_entries(path):
    with open(path, encoding='utf-8') as f:
        text = f.read()
    out = {}
    for m in re.finditer(r'^msgctxt "#(\d+)"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"$', text, re.M):
        out.setdefault(int(m[1]), []).append(tuple(s.replace('\\"', '"').replace('\\\\', '\\') for s in (m[2], m[3])))
    return out


PO = os.path.join(ADDON, 'resources', 'language', 'resource.language.%s', 'strings.po')
english = {n: v[0][0] for n, v in po_entries(PO % 'en_gb').items()}
check(all(english.get(n) for n in IDS), f'en_gb: the {len(IDS)} texts of the encryption')
check(all(english.get(n) == t for n, t in program.TEXTS.items()), 'en_gb: those of the start are the ones of hades-crypt')
if not MUTANT:
    # (the three kinds of Spanish have them all; what another language lacks is said in English, and what it has is well made)
    parts = re.compile(r'%[sd]|\[CR\]')
    langs = sorted(p.split('resource.language.')[1].split('/')[0] for p in glob.glob(PO % '*'))
    lacks, wrong, whole = [], [], 0
    for lang in langs:
        if lang == 'en_gb':
            continue
        entries = po_entries(PO % lang)
        has = [n for n in IDS if any(t for _, t in entries.get(n, []))]
        whole += len(has) == len(IDS)
        if lang in ('es_es', 'es_ar', 'es_mx'):
            lacks += [f'{lang} {n}' for n in IDS if n not in has]
        wrong += [f'{lang} {n}' for n in has if len(entries[n]) != 1 or entries[n][0][0] != english[n] or
                  sorted(parts.findall(entries[n][0][1])) != sorted(parts.findall(english[n])) or re.search(r'\s$|^\s|  ', entries[n][0][1])]
    check(len(langs) > 70 and not lacks, f'the three kinds of Spanish have them all ({whole} languages do): {lacks[:5]}')
    check(not wrong, f'what a language has of them is well made, with the same places for a number: {wrong[:5]} {len(wrong) or ""}')


# ---- stand-ins for Kodi
class Dialog:
    calls, answers = [], []

    def answer(self, default):
        return Dialog.answers.pop(0) if Dialog.answers else default

    def yesno(self, heading, text, **kw):
        Dialog.calls.append(('yesno', text, kw.get('defaultbutton')))
        return self.answer(False)

    def yesnocustom(self, heading, text, custom, nolabel='', yeslabel='', autoclose=0, defaultbutton=0):
        Dialog.calls.append(('custom', text, defaultbutton))
        return self.answer(-1)

    def ok(self, heading, text):
        Dialog.calls.append(('ok', text))

    def textviewer(self, heading, text, usemono=False):
        Dialog.calls.append(('viewer', text))

    def select(self, heading, items, **kw):
        Dialog.calls.append(('select', [(i.a, i.b) for i in items], kw.get('preselect', -1)))
        return self.answer(-1)

    def notification(self, *a):
        Dialog.calls.append(('notice', a[1]))


class ListItem:
    def __init__(self, a='', b=''):
        self.a, self.b = a, b


LOG, NOTIFY, RAN = [], [], []


def text_of(n):
    return english.get(n, f's{n}')


log = types.SimpleNamespace(INFO=1, WARNING=2, ERROR=3, DEBUG=0, log=lambda m, level=1: LOG.append(str(m)),
                            log_function=lambda *a, **k: (lambda f: f))
xbmc = types.SimpleNamespace(getLocalizedString=lambda n: f'k{n}', executebuiltin=lambda s: None, Monitor=object)
xbmcgui = types.SimpleNamespace(Dialog=Dialog, Window=object, DialogProgress=object, DialogProgressBG=object, DLG_YESNO_YES_BTN=11,
                                DLG_YESNO_NO_BTN=10, DLG_YESNO_CUSTOM_BTN=12, ListItem=ListItem)
oe = types.SimpleNamespace(_=text_of, notify=lambda t, m, icon='icon': NOTIFY.append(m), read_setting=lambda *a: None, write_setting=lambda *a: None,
                           winOeMain=types.SimpleNamespace(close=lambda: None),
                           xbmcm=types.SimpleNamespace(abortRequested=lambda: False, waitForAbort=lambda s: False))
for name, mod in (('xbmc', xbmc), ('xbmcgui', xbmcgui), ('log', log), ('oe', oe), ('hostname', types.SimpleNamespace()), ('timezone', types.SimpleNamespace()),
                  ('os_tools', types.SimpleNamespace(execute=lambda *a, **k: RAN.append(a[0])))):
    sys.modules[name] = mod
os.environ.pop('CONFIG_CACHE', None)
sys.path[:0] = [LIB, os.path.join(LIB, 'modules')]
import defaults  # noqa: E402
import hades_crypt  # noqa: E402
import hades_crypt_ui as ui  # noqa: E402
import system  # noqa: E402

# ---- the recovery key and the requests, as the program reads them
keys = [hades_crypt.new_key() for _ in range(3000)]
check(all(program.recovery_right(k) for k in keys) and len(set(keys)) == 3000, 'a recovery key is one that the program takes, and another one each time')
check(len({program.recovery_bytes(k) for k in keys}) == 3000 and all(program.recovery_text(program.recovery_bytes(k)) == k for k in keys),
      '... and it comes back from what a TPM keeps of it')
check(hades_crypt.shown(keys[0]) == tuple('   '.join(re.findall('.{6}', half)) for half in (keys[0][:24], keys[0][24:])), 'it is shown as the screen of the start shows it')
top = tempfile.mkdtemp()
path = os.path.join(top, 'requests', 'crypt')
for do, key, door in (('encrypt', keys[0], 'tpm'), ('encrypt', keys[1], 'pin'), ('encrypt', keys[2], 'ask'), ('decrypt', None, None), ('recovery', keys[3], None),
                      ('door', None, 'tpm'), ('door', None, 'pin'), ('door', None, 'ask'), ('computers', None, None)):
    hades_crypt.ask(path, hades_crypt.request(do, key, door))
    with open(path, encoding='ascii') as f:
        text = f.read()
    r = program.request_of(path)
    ok = r and r['do'] == do and r.get('door') == door and hades_crypt.waiting(path) == do and os.stat(path).st_mode & 0o777 == 0o600
    if key:
        ok = ok and program.check_sum(r['salt'], key) == r['sum'] and not any(key[i:i + 6] in re.findall('[0-9]+', text) for i in range(0, 48, 6))
    check(ok, f'the request {do} {door or ""}: as the program reads it, for its owner alone' + (', with nothing of the key but its salted sum' if key else ''))
check(hades_crypt.request('encrypt', keys[0], 'ask') != hades_crypt.request('encrypt', keys[0], 'ask'), 'the salt is another one each time')
hades_crypt.ask(path, None)
check(hades_crypt.waiting(path) == '' and not os.path.exists(path), 'and none, once it is taken back')

# ---- the results: every one that the program prints
said = set(re.findall(r"print\('result crypt: ([^']+)'", SOURCE)) | set(re.findall(r"said = '([^']+)'", SOURCE)) | set(re.findall(r"return '((?:not|failed)[^']+)'", SOURCE))
said |= {f'encrypted {d}' for d in hades_crypt.DOORS} | {f'opens {d}' for d in hades_crypt.DOORS} | {'failed (the storage is in use)', 'not a request', 'not typed'}
said = {s for s in said if s not in ('opens ', 'failed (', 'encrypted ')}
known = {'off', 'not typed', 'new recovery key', 'the other computers forgotten'} | {f'encrypted {d}' for d in hades_crypt.DOORS} | {f'opens {d}' for d in hades_crypt.DOORS}
check(known <= said and all((hades_crypt.result('crypt: ' + s)[0] == 'failed') == (s not in known) for s in said),
      f'each of its {len(said)} results has its words: {sorted(s for s in said if (hades_crypt.result("crypt: " + s)[0] == "failed") != (s not in known))}')
rooms = re.findall(r'there have to be [^\']*', SOURCE)
check(len(rooms) == 3 and all(hades_crypt.result(f'crypt: failed ({r})') == ('no room', '') for r in rooms), 'what is said where there is no room')
check(hades_crypt.result('protect: done') is None and ui.told('menu on: done') is None, 'the results of others are not taken for one of these')
check(all(ui.told('crypt: ' + s) for s in said), 'and each one is told')

# ---- the init: the files of the state
check(defaults.system['CRYPT_STATE'] == '/dev/.hades_crypt' and '>/dev/.hades_crypt\n' in INIT_TEXT and defaults.system['CRYPT_ABOUT'] == '/dev/.hades_crypt_about' and
      '>/dev/.hades_crypt_about ;;' in INIT_TEXT and 'HADES_CRYPT_REQ=/storage/.hades-requests/crypt\n' in INIT_TEXT and
      defaults.system['CRYPT_REQUEST'].endswith('/.hades-requests/crypt'), 'the files are the ones of the init')
check('hades_update_result encrypted ' in INIT_TEXT and 'encrypted) n=34845' in INIT_TEXT, 'an update that could not open the storage is told by the init')


# ---- the page
class Page(system.system if hasattr(system, 'system') else object):
    def __init__(self):     # pylint: disable=super-init-not-called
        self.struct = {'crypt': ui.struct()}
        self.CRYPT_STATE, self.CRYPT_ABOUT, self.CRYPT_REQUEST = (os.path.join(top, n) for n in ('state', 'about', 'requests/crypt'))
        self.TPM_TABLE, self.clean, self.sb, self.copies = os.path.join(top, 'TPM2'), False, True, 0

    def is_clean(self):
        return self.clean

    def secure_boot(self):
        return self.sb

    def do_backup(self, listItem=None):
        self.copies += 1

    def looks(self):
        """what the page shows: {the entry: its name}"""
        ui.load(self)
        g = self.struct['crypt']
        return {} if g.get('hidden') else {k: v['name'] if isinstance(v['name'], str) else text_of(v['name']) for k, v in g['settings'].items() if not v.get('hidden')}


def put(name, text):
    path = os.path.join(top, name)
    if text is None:
        with contextlib.suppress(FileNotFoundError):
            os.remove(path)
        return
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w', encoding='ascii') as f:
        f.write(text)


def about(door, others=0, do=''):
    return json.dumps({'door': door, 'others': others, 'do': do}) + '\n'


can = [True]
hades_crypt.can_be, real_can_be = lambda *a: can[0], hades_crypt.can_be
hades_crypt.room, real_room = lambda *a: rooms_[0], hades_crypt.room
rooms_ = [True]
page, name = Page(), english[34850]
put('TPM2', '')
check(page.looks() == {'crypt_state': f'{name}: k1223', 'crypt_on': english[34810]}, 'not encrypted: that, and how to turn it on')
can[0] = False
check(page.looks() == {}, 'a storage that cannot be (of the network, or in the memory): nothing')
can[0], page.clean = True, True
check(page.looks() == {}, 'nor in a start with nothing of the person\'s')
page.clean = False
for door in hades_crypt.DOORS:
    put('state', f'open {"recovery" if door == "ask" else door}\n')
    put('about', about(door))
    check(page.looks() == {'crypt_state': f'{name}: {english[ui.NAMES[door]]}', 'crypt_door': english[34868], 'crypt_recovery': english[34836], 'crypt_off': english[34873]},
          f'encrypted, {door}: what opens it, and all that can be changed')
put('about', about('tpm', 2))
check('crypt_computers' in page.looks(), 'and the other computers, where there are')
put('about', about('ask', 0, 'encrypt'))
check(page.looks() == {'crypt_state': f'{name}: {english[34867]}'}, 'a conversion that has not ended: that, and nothing to change until it does')
for word in 'closed', 'failed':
    put('state', word + '\n')
    put('about', None)
    can[0] = False
    Dialog.calls = []
    ui.tell(page)
    check(page.looks() == {'crypt_state': f'{name}: {english[34842]}'} and Dialog.calls == [('ok', english[34881])], f'{word}: said at the start, and in the page')
put('state', None)
can[0] = True
Dialog.calls = []
ui.tell(page)
check(Dialog.calls == [], 'nothing is said at the start where it is not encrypted')
check('hades_crypt_ui.told(line)' in open(os.path.join(LIB, 'modules', 'system.py'), encoding='utf-8').read(), 'the results are told with those of the seal')


# ---- turned on
def flow(run, *answers):
    """the dialogs of one press, with these answers; the request that is left"""
    Dialog.calls, Dialog.answers = [], list(answers)
    LOG.clear()
    RAN.clear()
    put('requests/crypt', None)
    run()
    return program.request_of(path) if os.path.exists(path) else None


def written():
    """the recovery key of the last flow, as it was on the screen; each time that it was"""
    return [''.join(re.findall(r'\b\d{6}\b', c[1])) for c in Dialog.calls if c[0] == 'viewer' and english[34862] in c[1]]


def on():
    ui.turn_on(page)


r = flow(on, 1, 0, 0, 1, True)
kinds = [c[0] for c in Dialog.calls]
key = written()
check(kinds == ['viewer', 'custom', 'select', 'viewer', 'custom', 'viewer', 'custom', 'yesno'], 'what it means, the copy of the settings, what opens it, the key until it is written down, and the restart')
check(Dialog.calls[0][1] == english[34860] and page.copies == 1, 'what it means goes first, and the copy is made')
check(len(key) == 2 and key[0] == key[1] and len(key[0]) == 48, 'shown again, it is the same key')
check(r and r['do'] == 'encrypt' and r['door'] == 'tpm' and program.check_sum(r['salt'], key[0]) == r['sum'], 'the request is of that key')
check(RAN == ['/usr/bin/systemctl --no-block reboot'], 'and it restarts where the person says so')
files = [os.path.join(d, n) for d, _, fs in os.walk(top) for n in fs]
kept = '\n'.join(LOG) + ''.join(open(p, encoding='ascii').read() for p in files)
check(not any(key[0][i:i + 6] in re.findall(r'\d+', kept) for i in range(0, 48, 6)) and key[0] not in kept, 'no digit of the key is in the log nor in a file')
check(Dialog.calls[4][2] == xbmcgui.DLG_YESNO_NO_BTN and Dialog.calls[2][2] == -1, 'nothing is chosen beforehand but to see the key again')
check([a for a, _ in Dialog.calls[2][1]] == [english[n] for n in (34852, 34853, 34854)] and english[34858] not in str(Dialog.calls[2][1]), 'with a TPM and Secure Boot: the three ways')
for n, answers in enumerate(((2,), (-1,), (0, -1), (0, 0, 2), (0, 0, -1), (0, 0, 0, 2))):
    r = flow(on, *answers)
    asked = [c[0] for c in Dialog.calls if c[0] != 'viewer']
    check(r is None and not RAN and len(asked) == len(answers) and Dialog.calls[-1][0] != 'viewer', f'given up at the step {n + 1}: nothing is asked for, and nothing else is said')
check(flow(on, 0, 1, 1, False)['door'] == 'pin' and page.copies == 1 and not RAN, 'without a copy, with a PIN, and without a restart')
page.sb = False
flow(on, 0)
check(english[34858] in Dialog.calls[2][1][0][1], 'with Secure Boot off, what the TPM does not protect is said')
page.sb = True
put('TPM2', None)
r = flow(on, 0, 0, 1, False)
check(r['door'] == 'pin' and [a for a, _ in Dialog.calls[2][1]] == [english[34853], english[34854]] and english[34859] in Dialog.calls[2][1][0][1],
      'without a TPM: a PIN or the recovery key, and what a PIN alone is')
put('TPM2', '')
rooms_[0] = False
check(flow(on, 0, 0, 1, True) is None and Dialog.calls == [('ok', english[34879])], 'without room: that, before anything is asked')
rooms_[0] = True

# ---- changed, and taken off
put('state', 'open tpm\n')
put('about', about('tpm', 1))
check(flow(lambda: ui.door(page), 0) is None and len(Dialog.calls) == 1, 'what opens it already, chosen again: nothing')
check(flow(lambda: ui.door(page), 1, False) == {'do': 'door', 'door': 'pin'}, 'a PIN from now on')
r = flow(lambda: ui.recovery(page), True, 1, False)
check(r['do'] == 'recovery' and program.check_sum(r['salt'], written()[0]) == r['sum'] and Dialog.calls[0][2] == xbmcgui.DLG_YESNO_NO_BTN, 'a new recovery key')
check(flow(lambda: ui.recovery(page), False) is None, '... or not')
for what, run in (('computers', lambda: ui.simple(page, 'computers', 34872)), ('decrypt', lambda: ui.simple(page, 'decrypt', 34874))):
    check(flow(run, True, False) == {'do': what} and flow(run) is None and Dialog.calls[0][2] == xbmcgui.DLG_YESNO_NO_BTN, f'{what}: with a yes, and not without one')
flow(lambda: ui.simple(page, 'decrypt', 34874), True, False)
check(page.looks() == {'crypt_state': f'{name}: {english[34873]} ({text_of(32975)})'}, 'what is asked for already is what the page shows')
Dialog.calls, Dialog.answers = [], [False]
ui.show(page)
check(hades_crypt.waiting(path) == 'decrypt' and Dialog.calls[0][2] == xbmcgui.DLG_YESNO_NO_BTN, 'it is not taken back without a yes')
Dialog.answers = [True]
ui.show(page)
check(hades_crypt.waiting(path) == '' and 'crypt_off' in page.looks(), 'and it is with one')
os.rmdir(os.path.dirname(path))
os.symlink(top, os.path.dirname(path))
Dialog.calls = []
check(ui.put(page, hades_crypt.request('decrypt')) is False and Dialog.calls == [('ok', text_of(31626))] and not os.path.exists(os.path.join(top, 'crypt')),
      'a folder of the requests that is a link is not followed, and it is said')
os.unlink(os.path.dirname(path))

# ---- what it looks at in the system
put('mounts', 'none /storage tmpfs rw 0 0\n')
at = os.path.join(top, 'mounts')
for line, ok in (('/dev/nvme0n1p2 /storage ext4 rw 0 0', True), ('none /storage tmpfs rw 0 0', False), ('/dev/mapper/hades-storage /storage ext4 rw 0 0', False),
                 ('10.0.0.2:/x /storage nfs rw 0 0', False), ('/dev/sda2 /storage btrfs rw 0 0', False), ('/dev/sda2 /storage ext4 rw 0 0\nnone /storage tmpfs rw 0 0', False)):
    put('mounts', line + '\n')
    check(real_can_be(at) is ok, f'{line.split()[-6]} {line.split()[-4]}: {"it can be" if ok else "it cannot"}')
check(real_room(top, top) and not real_room(top, os.path.join(top, 'none')), 'the free space is looked at')
shutil.rmtree(top)

# ---- the mutations: each one a copy of the add-on with one rule changed, which must fail
MUTANTS = (
    ('C1', 'hades_crypt_ui.py', 'the key in the log', "    key = hades_crypt.new_key()\n", "    key = hades_crypt.new_key()\n    log.log(f'crypt: {key}')\n"),
    ('C2', 'hades_crypt.py', 'the key in the request', "'sum', hashlib", "'key', key), ('sum', hashlib"),
    ('C3', 'hades_crypt_ui.py', 'another key each time that it is shown', "    while True:\n        xbmcDialog.textviewer(title, text, usemono=True)\n",
     "    while True:\n        key = hades_crypt.new_key()\n        text = oe._(34862) + ' '.join(hades_crypt.shown(key))\n        xbmcDialog.textviewer(title, text, usemono=True)\n"),
    ('C4', 'hades_crypt_ui.py', 'a cancel is taken for a no', '    if copy not in (0, 1):\n        return\n', ''),
    ('C5', 'hades_crypt_ui.py', 'what it means is not said', '    xbmcDialog.textviewer(title, oe._(34860))\n', ''),
    ('C6', 'hades_crypt_ui.py', 'the TPM is offered where there is none', "if d != 'tpm' or has_tpm]", ']'),
    ('C7', 'hades_crypt_ui.py', 'Secure Boot off is not said', '    if has_tpm and page.secure_boot() is not True:\n', '    if False:\n'),
    ('C8', 'hades_crypt_ui.py', 'begun without room', '    if not hades_crypt.room():\n', '    if False:\n'),
    ('C9', 'hades_crypt.py', 'the sum of another key', "pbkdf2_hmac('sha256', key.encode()", "pbkdf2_hmac('sha256', key[1:].encode()"),
    ('C10', 'hades_crypt_ui.py', 'a closed storage is not told', "[0] in ('closed', 'failed'):", "[0] == '':"),
    ('C11', 'hades_crypt_ui.py', 'a conversion can be changed half way', "    elif about.get('do'):\n", '    elif False:\n'),
    ('C12', 'hades_crypt.py', 'a request that others can read', '0o600', '0o644'),
)
if not MUTANT and not fails:
    for name, file, words, a, b in MUTANTS:
        folder = tempfile.mkdtemp()
        copy = os.path.join(folder, 'addon')
        shutil.copytree(ADDON, copy, ignore=shutil.ignore_patterns('.git', 'resource.language.[a-df-z]*'))
        target = os.path.join(copy, 'resources/lib', file)
        with open(target, encoding='utf-8') as f:
            source = f.read()
        if source.count(a) != 1:
            check(False, f'mutation {name}: its text is {source.count(a)} times in {file}')
        else:
            with open(target, 'w', encoding='utf-8') as f:
                f.write(source.replace(a, b))
            got = subprocess.run([sys.executable, '-I', '-B', os.path.abspath(__file__), copy, INIT, PROGRAM], env={**os.environ, 'CRYPT_SETTINGS_MUTANT': name},
                                 capture_output=True, text=True)
            last = [line for line in got.stdout.split('\n') if line][-1:] or [got.stderr[-200:]]
            check(got.returncode == 1 and last[0].startswith('FAIL: '), f'mutation {name} caught ({words}): {last[0][:150]}')
        shutil.rmtree(folder)
print('ALL PASSED' if fails == 0 else f'{fails} FAILED')
sys.exit(0 if fails == 0 else 1)
