# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades (3.0): the page "Protection of this computer" of the LibreELEC settings add-on (LibreELEC-settings-9922, 9924 and
# 9925): its strings in every language that has those of the seal; what the init keeps on the boot partition, read as
# the init reads it (hades-verity: the two copies, a damaged one, one of a release before 3.0, and with Secure Boot only
# what is signed); a line for each protection, from what the kernel and the init left; what LibreELEC Hades keeps in the
# computer outside its drive, from the variables of the firmware; the scripts of the boot partition that nobody allowed,
# asked about again; a system file that is damaged, or that a start without the seal does not check, told once for the
# same file; and a Secure Boot key of LibreELEC Hades removed: asked for with a code, never the first one of a list by
# itself, and taken back. Also the contract with the init and with hades-sb-renew: the files, the words of the requests
# and the results. Then each of its mutations (MUTANTS: a copy of the add-on with one rule of system.py changed) must
# fail a check.
# modules/system.py of the add-on is imported with stand-ins for Kodi (xbmc, xbmcgui, oe, log, hostname, timezone,
# os_tools).
# usage: protection_settings_test.py <the add-on: its folder with resources/> <the init of the tree>
#                                    <hades-sb-renew of the tree> <hades-verity, compiled for this computer>
import glob
import inspect
import json
import os
import re
import shutil
import stat
import struct
import subprocess
import sys
import tempfile
import types

ADDON, INIT, RENEW, VERITY = sys.argv[1:5]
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
IDS = range(34601, 34623)
# (what has to be in the text of every language as it is: a file, what a screen of the firmware says)
KEEP = {34609: ('IOMMU', 'VT-d', 'AMD-Vi'), 34621: ('HADES-SB.CER',), 34622: ('Delete MOK', 'Continue', 'Yes', 'Reboot')}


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
check(all(n in english for n in IDS), 'strings: in English, 34601 to 34622, once each, msgstr empty')
langs = sorted(l for l, e in folders.items() if l != 'en_gb' and e.get(31641))
wrong = []
for lang in langs:
    for n in IDS:
        e = folders[lang].get(n, [])
        t = unescape(e[0][1]) if len(e) == 1 else ''
        if not t or unescape(e[0][0]) != english.get(n) or re.findall('%.', t) != re.findall('%.', english.get(n, '')) or \
                any(w not in t for w in KEEP.get(n, ())):
            wrong.append(f'{lang} {n}')
check(len(langs) >= 71 and not wrong, f'strings: in {len(langs)} languages, once each, translated, with the same %s and %d '
      f'and the words of the blue screen as they are ({", ".join(wrong[:4])})')
check(not re.search(r'danger|unsafe|insecure|not safe|warning|attack', ' '.join(english.get(n, '') for n in IDS), re.I),
      'strings: nothing alarms or accuses')
if fails:
    finish()


# ---- stand-ins for Kodi
class Dialog:
    calls = []
    answers = []

    def yesno(self, heading, text, **kw):
        Dialog.calls.append(('yesno', text, kw.get('defaultbutton')))
        return Dialog.answers.pop(0) if Dialog.answers else False

    def ok(self, heading, text):
        Dialog.calls.append(('ok', text))

    def textviewer(self, heading, text):
        Dialog.calls.append(('textviewer', text))

    def select(self, heading, items, **kw):
        Dialog.calls.append(('select', list(items), kw.get('preselect', -1)))
        return Dialog.answers.pop(0) if Dialog.answers else -1


NOTIFY = []
LOG = []
SETTINGS = {}


def text(n):
    return english.get(n, f's{n}')


log = types.SimpleNamespace(INFO=1, WARNING=2, ERROR=3, DEBUG=0, log=lambda m, l=1: LOG.append((l, m)),
                            log_function=lambda *a, **k: (lambda f: f))
xbmc = types.SimpleNamespace(getLocalizedString=lambda n: f'k{n}', executebuiltin=lambda s: None, Monitor=object)
xbmcgui = types.SimpleNamespace(Dialog=Dialog, Window=object, DialogProgress=object, DialogProgressBG=object,
                                DLG_YESNO_YES_BTN=11, DLG_YESNO_NO_BTN=10, ListItem=object)
oe = types.SimpleNamespace(_=text, notify=lambda t, m, icon='icon': NOTIFY.append(m),
                           read_setting=lambda module, name, default=None: SETTINGS.get((module, name), default),
                           write_setting=lambda module, name, value: SETTINGS.__setitem__((module, name), value),
                           winOeMain=None, xbmcm=types.SimpleNamespace(abortRequested=lambda: False))
for name, mod in (('xbmc', xbmc), ('xbmcgui', xbmcgui), ('log', log), ('oe', oe),
                  ('hostname', types.SimpleNamespace()), ('timezone', types.SimpleNamespace()),
                  ('os_tools', types.SimpleNamespace(execute=lambda *a, **k: None))):
    sys.modules[name] = mod
os.environ.pop('CONFIG_CACHE', None)
sys.path.insert(0, LIB)
sys.path.insert(0, os.path.join(LIB, 'modules'))
import defaults  # noqa: E402
import system  # noqa: E402

S = system.system
missing = [m for m in ('seal_kept', 'seal_never', 'secure_boot', 'show_protection', 'tell_system_file', 'ask_scripts',
                       'sbkey_forget', 'load_forget') if not hasattr(S, m)]
check(not missing, f'system.py has what 9922, 9924 and 9925 add ({missing or "all"})')
if fails:
    finish()
# (a dialog in a thread of its own: here at once)
system.threading = types.SimpleNamespace(Lock=lambda: None, Thread=lambda target, args=(), daemon=False:
                                         types.SimpleNamespace(start=lambda: target(*args)))

# ---- the contract with the init, with hades-sb-renew and with the installers
init = open(INIT, encoding='utf-8').read()
renew = open(RENEW, encoding='utf-8').read()
d = defaults.system
check('echo "$HADES_SYSTEM_IS" >/dev/.hades_system\n' in init and 'HADES_SYSTEM_IS="unsealed: $HADES_SYSTEM_WHY"\n' in init and
      d.get('SYSTEM_START') == '/dev/.hades_system', 'contract: what the init says of the system file, and "unsealed: "')
check(init.count('echo "no $1" >>/dev/.hades_scripts\n') == 1 and init.count('echo "no $name" >>/dev/.hades_scripts\n') == 1 and
      d.get('SCRIPTS_START') == '/dev/.hades_scripts', 'contract: a line "no NAME" for each script that did not run')
check('hades_request_file "$d/scripts" && what=$(head -n 1 "$d/scripts" 2>/dev/null)' in init and '[ "$what" = ask ]' in init and
      'HADES_REQ=/sysroot/storage/.hades-requests' in init and d.get('SEAL_REQUESTS') == '/storage/.hades-requests',
      'contract: the init takes the request "scripts" with the word ask')
check('"forget "[0-9][0-9][0-9][0-9]" "[0-9a-f]*)' in init and 'if len(words) == 3 and words[0] == "forget" and len(words[2]) == 16' in renew,
      'contract: the init and hades-sb-renew take the request "sbkey" with forget CODE ID')
check('"forget: the firmware asks' in renew and '"forget: not done (' in renew, 'contract: the results of hades-sb-renew')
check('\nHADES_DM=hades-system\n' in init and 'hades-verity open $HADES_DM ' in init and d.get('VERITY') == '/usr/bin/hades-verity',
      'contract: the name of the check of the system file')
check(d.get('SYSTEM_FILE') == '/flash/SYSTEM' and d.get('EFIVARS') == '/sys/firmware/efi/efivars' and
      d.get('IOMMU_GROUPS') == '/sys/kernel/iommu_groups', 'defaults: the system file, the firmware, the IOMMU')
check('self.tell_system_file()' in inspect.getsource(S.start_service), 'the service tells of the system file when Kodi starts')
if fails:
    finish()

work = tempfile.mkdtemp(prefix='protection-settings-')
try:
    s = S(None)
    st = s.struct['seal']['settings']
    flash, efi, dev = (os.path.join(work, n) for n in ('flash', 'efivars', 'dev'))
    for p in (flash, efi, dev):
        os.mkdir(p)
    s.SEAL_STATE, s.SEAL_START = os.path.join(dev, 'seal'), os.path.join(dev, 'hades_seal')
    s.SYSTEM_START, s.SCRIPTS_START = os.path.join(dev, 'hades_system'), os.path.join(dev, 'hades_scripts')
    s.SEAL_REQUESTS = os.path.join(work, 'requests')
    s.SEAL_UNSEALED, s.SEAL_OTHERS = os.path.join(flash, 'hades-unsealed'), os.path.join(flash, 'hades-boot-allowed')
    s.SYSTEM_FILE, s.EFIVARS, s.IOMMU_GROUPS = os.path.join(flash, 'SYSTEM'), efi, os.path.join(work, 'groups')
    s.VERITY = os.path.join(work, 'verity')
    s.SB_CERT, s.SB_RENEW = os.path.join(flash, 'HADES-SB.CER'), os.path.join(work, 'renew')
    R = s.SEAL_REQUESTS
    A = 'a' * 64

    def put(path, text, mode='w'):
        with open(path, mode) as f:
            f.write(text)

    def drop(*paths):
        for p in paths:
            if os.path.exists(p):
                os.remove(p)

    def req(name):
        try:
            return open(os.path.join(R, name)).read()
        except OSError:
            return None

    def verity(state='', rc=1, get=None):
        '''the program of the image: the real one for the files that the init keeps; "state" as this start is said to be,
        and "get" as said (its status and its text), each call in a line of calls'''
        put(s.VERITY, '#!/bin/sh\necho "$*" >> ' + os.path.join(work, 'calls') + '\n' +
            f'if [ "$1" = state ]; then echo "{state}"; exit {rc}; fi\n' +
            (f'printf %s "{get[1]}"; exit {get[0]}\n' if get else f'exec {VERITY} "$@"\n'))
        os.chmod(s.VERITY, 0o755)
        drop(os.path.join(work, 'calls'))

    def calls():
        try:
            return open(os.path.join(work, 'calls')).read().splitlines()
        except OSError:
            return []

    def keep(path, text):
        '''as the init keeps it: two copies with their checksum'''
        subprocess.run([VERITY, 'put', *os.path.split(path)], input=text.encode(), check=True)

    def sealed(yes=True, secure='no'):
        put(s.SEAL_STATE, ('sealed\n' if yes else 'unsealed\n') + (f'secureboot={secure}\n' if secure else ''))
        put(s.SEAL_START, 'sealed\n' if yes else 'not sealed: the entry Installer\n')

    # ---- what the init keeps on the boot partition
    verity()
    sealed()
    check(s.seal_kept(s.SEAL_OTHERS) == '' and not s.seal_never() and calls() == [], 'kept: no file: nothing, and nothing run')
    keep(s.SEAL_OTHERS, f'{A} SteamOS\n')
    check(s.seal_kept(s.SEAL_OTHERS) == f'{A} SteamOS\n' and calls() == [f'get {flash} hades-boot-allowed'],
          f'kept: its text, as hades-verity gives it ({calls()})')
    whole = open(s.SEAL_OTHERS, 'rb').read()
    put(s.SEAL_OTHERS, whole[:40] + b'\0' + whole[41:], 'wb')
    check(s.seal_kept(s.SEAL_OTHERS) == f'{A} SteamOS\n', 'kept: one copy damaged: the other says it')
    drop(s.SEAL_OTHERS)
    check(s.seal_kept(s.SEAL_OTHERS) == f'{A} SteamOS\n', 'kept: the first copy gone: the other says it')
    put(s.SEAL_OTHERS + '.2', whole[:40] + b'\0' + whole[41:], 'wb')
    LOG.clear()
    check(s.seal_kept(s.SEAL_OTHERS) == '' and s.seal_others() == {} and any(l == 2 for l, m in LOG),
          'kept: every copy damaged: nothing, and the log says it')
    drop(s.SEAL_OTHERS, s.SEAL_OTHERS + '.2')
    put(s.SEAL_OTHERS, f'{A} SteamOS\n')
    check(s.seal_kept(s.SEAL_OTHERS) == f'{A} SteamOS\n', 'kept: one of a release before 3.0, without Secure Boot: as it is')
    sealed(secure='yes')
    check(s.seal_kept(s.SEAL_OTHERS) == '' and calls()[-1] == f'get {flash} hades-boot-allowed {efi}',
          'kept: the same one with Secure Boot: nothing, and the key of the computer is asked for')
    keep(s.SEAL_OTHERS, f'{A} SteamOS\n')
    check(s.seal_kept(s.SEAL_OTHERS) == '', 'kept: a whole one that is not signed, with Secure Boot: nothing')
    verity(get=(0, f'{A} SteamOS'))
    check(s.seal_others() == {'SteamOS': [A]}, 'kept: one that is signed, with Secure Boot: its text')
    verity(get=(3, f'{A} SteamOS'))
    check(s.seal_others() == {}, 'kept: whole and not signed with the key of the computer: nothing')
    sealed()
    verity(get=(3, 'x'))
    check(not s.seal_never() and not os.path.exists(s.SEAL_UNSEALED), 'kept: no file of the choice: sealed starts')
    put(s.SEAL_UNSEALED, 'x')
    check(not s.seal_never(), 'kept: a file that hades-verity does not take is not a choice')
    s.VERITY = os.path.join(work, 'none')
    check(s.seal_kept(s.SEAL_UNSEALED) == '', 'kept: without the program: nothing')
    s.VERITY = os.path.join(work, 'verity')
    drop(s.SEAL_UNSEALED, s.SEAL_OTHERS, s.SEAL_OTHERS + '.2')

    # ---- what protects this start
    def page():
        Dialog.calls.clear()
        s.show_protection()
        got = Dialog.calls[0][1] if len(Dialog.calls) == 1 and Dialog.calls[0][0] == 'textviewer' else ''
        a, b, c = got.partition(f'[CR][CR][B]{text(34613)}[/B][CR]')
        return [[x[2:] for x in part.split('[CR]') if x.startswith('- ')] for part in (a, c)]

    def groups(*kinds):
        shutil.rmtree(s.IOMMU_GROUPS, ignore_errors=True)
        for n, k in enumerate(kinds):
            os.makedirs(os.path.join(s.IOMMU_GROUPS, str(n)))
            put(os.path.join(s.IOMMU_GROUPS, str(n), 'type'), k + '\n')

    put(s.SB_RENEW, 'print("{}")\n')
    verity('good', 0)
    sealed(secure='yes')
    groups('identity', 'DMA-FQ')
    got = page()
    check(got[0] == [text(31607), text(34603), text(34605), text(34608)],
          f'page: everything on: the seal, Secure Boot, the system file, the memory ({got[0]})')
    check(got[1] == [text(34618)], f'page: nothing kept outside the drive: said ({got[1]})')
    verity('damaged', 0)
    sealed(secure='no')
    groups('identity', 'identity')
    got = page()
    check(got[0] == [text(31607), text(34604), text(34607), text(34609)],
          f'page: without Secure Boot, a damaged file, an IOMMU that translates nothing: each said ({got[0]})')
    verity()
    shutil.rmtree(s.IOMMU_GROUPS)
    sealed(yes=False, secure=None)
    put(s.SCRIPTS_START, 'no post-flash.sh\nno mount-storage.sh\nno post-flash.sh\nx\n')
    got = page()
    check(got[0] == [f'{text(31609)}: {text(31615)}', text(34606), text(34610) % 'mount-storage.sh, post-flash.sh', text(34609)],
          f'page: a start without the seal and why, a file that is not checked, the scripts, each once ({got[0]})')
    keep(s.SEAL_UNSEALED, 'x\n')
    check(page()[0][0].startswith(text(31608)), 'page: every start without the seal, as it was chosen')
    subprocess.run([VERITY, 'drop', *os.path.split(s.SEAL_UNSEALED)], check=True)
    drop(s.SCRIPTS_START)

    # ---- what is kept outside the drive
    G = '8be4df61-93ca-11d2-aa0d-00e098032b8c'

    def var(name, data):
        put(os.path.join(efi, name), struct.pack('<I', 7) + data, 'wb')

    sealed()
    verity('good', 0)
    groups('DMA')
    var(f'BootNext-{G}', struct.pack('<H', 0x1A))
    check(page()[1] == [text(34614) % 'Boot001A'], 'outside: the next start, by its number where it has no name')
    var(f'Boot001A-{G}', struct.pack('<IH', 1, 4) + 'Windows [Boot]\0'.encode('utf-16-le') + b'\x7f\xff\x04\0')
    check(page()[1] == [text(34614) % 'Windows (Boot)'], 'outside: ... and by its name, never as markup')
    var('HadesDrives-950551e4-7795-4444-a31d-91365264cad8', b'HadesDrv' + bytes((1, 3)) + bytes(6) + bytes(3 * 88))
    put(s.SB_CERT, 'x')
    keys = [{'id': '0123456789abcdef', 'name': 'LibreELEC Hades Secure Boot 2026-01-01 1', 'own': False},
            {'id': 'fedcba9876543210', 'name': 'LibreELEC Hades Secure Boot 2026-02-02 2', 'own': True},
            {'id': 'x', 'name': 'not one'}, 'nor this']

    def status(**more):
        put(s.SB_RENEW, f'print({json.dumps(json.dumps(dict({"secureboot": True, "keys": keys}, **more)))})\n')

    status()
    got = page()[1]
    check(got == [text(34614) % 'Windows (Boot)', text(34615) % keys[0]['name'],
                  text(34615) % (text(34617) % keys[1]['name']), text(34616) % 3],
          f'outside: the next start, each Secure Boot key with the one of this drive, and how many drives ({got})')
    var('HadesDrives-950551e4-7795-4444-a31d-91365264cad8', b'HadesDrv' + bytes((2, 3)) + bytes(6))
    check(text(34616) % 3 not in page()[1], 'outside: a list of another version is not counted')
    drop(*glob.glob(os.path.join(efi, '*')))
    s.EFIVARS = os.path.join(work, 'none')
    check(len(page()[1]) == 2, 'outside: a computer without those variables: the page all the same')
    s.EFIVARS = efi

    # ---- the scripts of the boot partition
    s.load_seal()
    check(st['seal_scripts'].get('hidden') == 'true', 'scripts: each ran, or there is none: nothing to ask again')
    put(s.SCRIPTS_START, 'no post-flash.sh\n')
    s.load_seal()
    check('hidden' not in st['seal_scripts'] and st['seal_scripts']['action'] == 'ask_scripts', 'scripts: one did not run: shown')
    Dialog.calls.clear()
    s.ask_scripts()
    check(req('scripts') == 'ask\n' and stat.S_IMODE(os.stat(os.path.join(R, 'scripts')).st_mode) == 0o600 and
          Dialog.calls == [('ok', text(31625))], 'scripts: asked for at the next start, and said')
    Dialog.calls.clear()
    NOTIFY.clear()
    s.ask_scripts()
    check(req('scripts') is None and not Dialog.calls and NOTIFY == [text(31812)], 'scripts: again: taken back')
    drop(s.SCRIPTS_START)
    for line in ('script: failed (the boot partition could not keep it)', 'scripts: not a request (taken as nothing)'):
        put(os.path.join(R, 'result'), line + '\n')
        NOTIFY.clear()
        s.tell_seal()
        check(NOTIFY == [text(31649)], f'scripts: the result "{line[:24]}" is told')

    # ---- the system file, told at the start of Kodi
    put(s.SYSTEM_FILE, b'\1' * 9000, 'wb')

    def told():
        Dialog.calls.clear()
        NOTIFY.clear()
        s.tell_system_file()
        return [c for c in Dialog.calls] + [('notify', n) for n in NOTIFY]

    put(s.SYSTEM_START, 'build\n')
    verity('good', 0)
    check(told() == [] and not SETTINGS, 'system file: checked and whole: nothing said')
    verity('', 1)
    for said in ('once\n', 'always\n', 'unchecked: it was changed\n'):
        put(s.SYSTEM_START, said)
        check(told() == [] and not SETTINGS, f'system file: "{said.strip()}": nothing said here (the screen of the start did)')
    drop(s.SYSTEM_START)
    check(told() == [] and not SETTINGS, 'system file: an init that says nothing: nothing said')
    put(s.SYSTEM_START, 'unsealed: it was changed\n')
    check(told() == [('notify', text(34606))], 'system file: changed, and every start without the seal chosen: a notice')
    check(told() == [], 'system file: the same file at the next start: not said again')
    put(s.SYSTEM_FILE, b'\1' * 8999 + b'\2', 'wb')
    check(told() == [('notify', text(34606))] and told() == [], 'system file: changed again: once more, for that one')
    put(s.SYSTEM_START, 'build\n')
    verity('damaged', 0)
    LOG.clear()
    check(told() == [('ok', text(34607))] and any(l == 2 for l, m in LOG), 'system file: read damaged: a dialog, and the log')
    check(told() == [], 'system file: read damaged again at the next start: not said again')

    # ---- a Secure Boot key removed
    verity()
    names = [keys[0]['name'], text(34617) % keys[1]['name']]
    status(offer=False)
    s.load_seal()
    check('hidden' not in st['seal_forget'] and st['seal_forget']['name'] == 34619, 'key: shown where this computer has one')
    status(phase='new')
    s.load_seal()
    check(st['seal_forget'].get('hidden') == 'true', 'key: not while the key is being replaced')
    put(s.SB_RENEW, 'print("""{"secureboot": true, "keys": []}""")\n')
    s.load_seal()
    check(st['seal_forget'].get('hidden') == 'true', 'key: none on this computer: not shown')
    status(offer=False)

    def forget(*answers):
        Dialog.calls.clear()
        NOTIFY.clear()
        Dialog.answers[:] = answers
        s.sbkey_forget()
        Dialog.answers[:] = []
        return list(Dialog.calls)

    got = forget()
    check(got == [('select', names, -1)] and req('sbkey') is None,
          f'key: the list, with the one of this drive marked and nothing chosen beforehand; closed: nothing ({got})')
    got = forget(5)
    check(len(got) == 1 and req('sbkey') is None, 'key: an answer that is not in the list chooses nothing')
    got = forget(1, False)
    check([c[0] for c in got] == ['select', 'textviewer', 'yesno'] and text(34621) in got[1][1] and got[2][2] == 10 and
          req('sbkey') is None, 'key: what it means, then the question with no preselected; no: nothing asked for')
    got = forget(1, True)
    asked = re.fullmatch(r'forget (\d{4}) fedcba9876543210\n', req('sbkey') or '')
    check(asked is not None and got[2][1] == text(34622) % (names[1], asked.group(1)),
          f'key: yes: the request of that key, with the code that the question showed ({req("sbkey")!r})')
    check(st['seal_forget']['name'] == 34620 and 'hidden' not in st['seal_forget'] and st['seal_sbkey'].get('hidden') == 'true',
          'key: shown as asked for, and not as a replacement of the key')
    got = forget()
    check(req('sbkey') is None and not got and NOTIFY == [text(31812)] and st['seal_forget']['name'] == 34619,
          'key: again: taken back')
    keys[:] = keys[:1]
    status(offer=False)
    got = forget(True)
    check([c[0] for c in got] == ['textviewer', 'yesno'] and (req('sbkey') or '').endswith(' 0123456789abcdef\n'),
          'key: the only one: no list, the question for it')
    drop(os.path.join(R, 'sbkey'))
    keep(s.SEAL_UNSEALED, 'x\n')
    got = forget(True, True)
    check(got == [('ok', text(31807) % text(31605))] and req('sbkey') is None,
          'key: where every start without the seal is chosen, the init asks the firmware nothing: said')
    subprocess.run([VERITY, 'drop', *os.path.split(s.SEAL_UNSEALED)], check=True)
    for line, want in (('sbkey forget: the firmware asks to delete the key at the next start', []),
                       ('sbkey forget: not done (that key is not one of LibreELEC Hades that is enrolled)', [text(31649)])):
        put(os.path.join(R, 'result'), line + '\n')
        NOTIFY.clear()
        s.tell_seal()
        check(NOTIFY == want, f'key: the result "{line[:32]}" is told as it must ({NOTIFY})')
    orders = [v['order'] for v in st.values()]
    check(len(set(orders)) == len(orders) and min(st.values(), key=lambda v: v['order'])['action'] == 'show_protection',
          'the page is the first of System > Seal, and each has a place of its own')
finally:
    shutil.rmtree(work, ignore_errors=True)

# ---- the mutations of system.py: each must fail a check
MUTANTS = [
    ('W1', "([self.EFIVARS] if secure else [])", "[]"),
    ('W2', "run.returncode == 0 or run.returncode == 4 and not secure", "run.returncode in (0, 4)"),
    ('W3', "run.returncode == 0 or run.returncode == 4 and not secure", "run.stdout"),
    ('W4', "        return bool(self.seal_kept(self.SEAL_UNSEALED)) or ", "        return os.path.exists(self.SEAL_UNSEALED) or "),
    ('W5', "os.path.lexists(path) or os.path.lexists(f'{path}.2')", "os.path.lexists(path)"),
    ('W6', "                    if f.read().startswith('DMA'):\n", "                    if f.read():\n"),
    ('W7', "get(self.system_file(), 34606)", "get(self.system_file(), 34605)"),
    ('W8', "oe._(34603 if secure else 34604)", "oe._(34603)"),
    ('W9', "data[:9] == b'HadesDrv\\1' else 0", "data[:8] == b'HadesDrv' else 0"),
    ('W10', "return ' '.join(name.split()).replace('[', '(').replace(']', ')') or number", "return name or number"),
    ('W11', "        return lines or [oe._(34618)]\n", "        return lines\n"),
    ('W12', "            if oe.read_setting('hades', 'systemfile') == told:\n                return\n", ""),
    ('W13', "                    if not f.readline().startswith('unsealed: '):\n                        return\n", "                    pass\n"),
    ('W14', "[self.sbkey_name(k) for k in keys])\n", "[self.sbkey_name(k) for k in keys], preselect=0)\n"),
    ('W15', "        if not isinstance(index, int) or not 0 <= index < len(keys):\n            return\n",
     "        index = min(index, len(keys) - 1)\n"),
    ('W16', "        if xbmcDialog.yesno(title, text, defaultbutton=xbmcgui.DLG_YESNO_NO_BTN):\n            if not self.seal_request('sbkey', f'forget",
     "        if xbmcDialog.yesno(title, text):\n            if not self.seal_request('sbkey', f'forget"),
    ('W17', "f'forget {code} {keys[index][\"id\"]}'", "f'forget {self.sbkey_code()} {keys[index][\"id\"]}'"),
    ('W18', "self.sbkey_state(status) in (None, 'offer')", "True"),
    ('W19', "        if self.scripts_refused():\n            settings['seal_scripts'].pop('hidden', None)\n",
     "        if True:\n            settings['seal_scripts'].pop('hidden', None)\n"),
    ('W20', "self.seal_request('scripts', 'ask')", "self.seal_request('scripts', 'yes')"),
    ('W21', "        ('sbkey forget: the firmware asks', None),\n", ""),
    ('W22', "        if self.seal_pending('sbkey') and not self.sbkey_leaving() and not", "        if self.seal_pending('sbkey') and not"),
]
if os.environ.get('PROTECTION_SETTINGS_MUTANT') != '1' and not fails:
    src = open(os.path.join(LIB, 'modules', 'system.py'), encoding='utf-8').read()
    for name, old, new in MUTANTS:
        if src.count(old) != 1:
            check(False, f'mutation {name}: its text is {src.count(old)} times in system.py (must be once)')
            continue
        tmp = tempfile.mkdtemp(prefix='protection-mut-')
        try:
            shutil.copytree(os.path.join(ADDON, 'resources'), os.path.join(tmp, 'resources'))
            with open(os.path.join(tmp, 'resources', 'lib', 'modules', 'system.py'), 'w', encoding='utf-8') as f:
                f.write(src.replace(old, new))
            run = subprocess.run([sys.executable, '-I', '-B', os.path.abspath(__file__), tmp, INIT, RENEW, VERITY],
                                 env=dict(os.environ, PROTECTION_SETTINGS_MUTANT='1'), stdout=subprocess.PIPE,
                                 stderr=subprocess.STDOUT)
            out = run.stdout.decode('utf-8', 'replace').splitlines()
            bad = [x for x in out if x.startswith('FAIL')]
            check(run.returncode == 1 and bad and out[-1] == f'{len(bad)} FAILED',
                  f'mutation {name} caught ({(bad or out[-1:] or [""])[0][6:110]})')
        finally:
            shutil.rmtree(tmp, ignore_errors=True)
finish()
