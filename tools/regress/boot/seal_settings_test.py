# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades (2.0): the seal in the LibreELEC settings add-on (LibreELEC-settings-9611): its strings in English and the three
# Spanish languages; System > Seal (what this start is, a start without the seal once, every start without it), which
# leaves its requests for the init in the storage, root only, and asks before what lowers the protection, with no as the
# answer of a question that something else closes; what the init made of them, told once at the start of Kodi; and a
# change of the boot menus that is asked for while the system is sealed ("requested", internal-disks). Also the contract
# with the init: the names and the words of the requests that hades_requests takes, and the lines of its results.
# modules/system.py of the add-on is imported with stand-ins for Kodi (xbmc, xbmcgui, oe, log, hostname, timezone,
# os_tools).
# usage: seal_settings_test.py <the add-on: its folder with resources/> <the init of the tree>
import os
import re
import shutil
import stat
import sys
import tempfile
import types

ADDON, INIT = sys.argv[1], sys.argv[2]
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
IDS = [n for n in range(31600, 31650) if n not in (31620, 31622, 31630, 31635, 31636, 31637, 31638, 31639)]


def po_entries(path):
    text = open(path, encoding='utf-8').read()
    out = {}
    for m in re.finditer(r'^msgctxt "#(\d+)"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"$', text, re.M):
        out.setdefault(int(m.group(1)), []).append((m.group(2), m.group(3)))
    return out


def unescape(s):
    return s.replace('\\"', '"').replace('\\\\', '\\')


english = {}
for lang in ('en_gb', 'es_es', 'es_ar', 'es_mx'):
    p = os.path.join(ADDON, 'resources', 'language', f'resource.language.{lang}', 'strings.po')
    entries = po_entries(p) if os.path.exists(p) else {}
    ok = all(len(entries.get(n, [])) == 1 for n in IDS)
    check(ok, f'{lang}: the strings of the seal (31600 to 31649), once each')
    if not ok:
        continue
    if lang == 'en_gb':
        english = {n: unescape(v[0][0]) for n, v in entries.items() if len(v) == 1}
        check(all(entries[n][0][1] == '' for n in IDS), 'en_gb: English in msgid, msgstr empty')
    else:
        check(all(unescape(entries[n][0][0]) == english.get(n) for n in IDS), f'{lang}: the msgids are the English ones')
        check(all(entries[n][0][1] for n in IDS), f'{lang}: every one translated')
        check(all(sorted(re.findall(r'%[sd]', unescape(entries[n][0][1]))) == sorted(re.findall(r'%[sd]', english[n]))
                  for n in IDS), f'{lang}: the same %s as in English')
        check(not any('{' in entries[n][0][1] for n in IDS), f'{lang}: no word of the template left')
check('power button' in english.get(31611, '') and 'daily use' in english.get(31611, ''),
      'en_gb: what the seal does says the press, and that daily use asks nothing')
if fails:
    finish()


# ---- stand-ins for Kodi
class Dialog:
    calls = []
    answers = []

    def yesno(self, heading, text, **kw):
        Dialog.calls.append(('yesno', text, kw.get('defaultbutton')))
        return Dialog.answers.pop(0)

    def ok(self, heading, text):
        Dialog.calls.append(('ok', text))

    def textviewer(self, heading, text):
        Dialog.calls.append(('textviewer', text))


NOTIFY = []
LOG = []


def text(n):
    return english.get(n, f's{n}')


log = types.SimpleNamespace(INFO=1, WARNING=2, ERROR=3, DEBUG=0, log=lambda m, l=1: LOG.append((l, m)),
                            log_function=lambda *a, **k: (lambda f: f))
xbmc = types.SimpleNamespace(getLocalizedString=lambda n: f'k{n}', executebuiltin=lambda s: None, Monitor=object)
xbmcgui = types.SimpleNamespace(Dialog=Dialog, Window=object, DialogProgress=object, DialogProgressBG=object,
                                DLG_YESNO_YES_BTN=11, DLG_YESNO_NO_BTN=10, ListItem=object)
oe = types.SimpleNamespace(_=text, notify=lambda t, m, icon='icon': NOTIFY.append(m), read_setting=lambda *a: None,
                           write_setting=lambda *a: None, winOeMain=None,
                           xbmcm=types.SimpleNamespace(abortRequested=lambda: False))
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
missing = [m for m in ('load_seal', 'show_seal', 'unseal_once', 'set_seal_never', 'tell_seal', 'seal_request')
           if not hasattr(S, m)]
check(not missing, f'system.py has what 9611 adds ({missing or "all"})')
d = defaults.system
check(d.get('SEAL_STATE') == '/sys/kernel/security/hades/seal' and d.get('SEAL_START') == '/dev/.hades_seal' and
      d.get('SEAL_REQUESTS') == '/storage/.hades-requests' and d.get('SEAL_UNSEALED') == '/flash/hades-unsealed',
      'defaults: where the kernel, the init and the requests are')
if fails:
    finish()

# ---- the contract with the init: the requests it takes, the results it leaves, what it says of a start
init = open(INIT, encoding='utf-8').read()
check('HADES_REQ=/sysroot/storage/.hades-requests' in init and 'HADES_UNSEALED=/sysroot/flash/hades-unsealed' in init,
      'the init reads the requests and the mark where the add-on leaves them')
check(re.search(r'"\$d/unseal".*\n(?:.*\n){0,8}\s+once\)', init) is not None and '      always)' in init and
      '[ "$what" = always ]' in init, 'the init takes unseal once|always and seal always')
for line in ('unseal once: done', 'unseal once: not allowed', 'unseal always: done', 'unseal always: not allowed',
             'unseal always: failed', 'seal always: done', 'seal always: failed', 'menu on: not allowed'):
    check(f'hades_request_result "{line}' in init, f'the init leaves the result "{line}"')
check('echo "not sealed: $HADES_SEAL_SKIP" >/dev/.hades_seal' in init and
      'echo "sealed" >/sysroot/dev/.hades_seal' in init and
      'not sealed: the kernel refused it' in init, 'the init says what a start is in /dev/.hades_seal')
for start, _ in S.SEAL_REASONS:
    check(start in init, f'the init gives the reason "{start}"')

work = tempfile.mkdtemp(prefix='seal-settings-')
try:
    s = S(None)
    st = s.struct['seal']['settings']
    s.SEAL_STATE = os.path.join(work, 'seal')
    s.SEAL_START = os.path.join(work, 'hades_seal')
    s.SEAL_REQUESTS = os.path.join(work, 'requests')
    s.SEAL_UNSEALED = os.path.join(work, 'hades-unsealed')
    R = s.SEAL_REQUESTS

    def put(path, text):
        with open(path, 'w') as f:
            f.write(text)

    def req(name):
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

    # ---- what this start is
    s.load_seal()
    check(s.struct['seal'].get('hidden') == 'true', 'a kernel without the seal: the group is hidden')
    put(s.SEAL_STATE, 'sealed\nflash=/flash\n')
    s.load_seal()
    check('hidden' not in s.struct['seal'] and st['seal_state']['name'] == 31607 and st['seal_never']['value'] == '0',
          'sealed: "on in this start", every start sealed')
    put(s.SEAL_STATE, 'unsealed\n')
    put(s.SEAL_UNSEALED, 'x\n')
    s.load_seal()
    check(st['seal_state']['name'] == 31608 and st['seal_never']['value'] == '1', 'the mark: "off at every start"')
    os.remove(s.SEAL_UNSEALED)
    s.load_seal()
    check(st['seal_state']['name'] == 31609, 'not sealed, without the mark: "off in this start"')
    put(s.SEAL_START, 'not sealed: the entry Installer\n')
    Dialog.calls.clear()
    s.show_seal()
    check(Dialog.calls and Dialog.calls[0][0] == 'textviewer' and text(31615) in Dialog.calls[0][1] and
          text(31611) in Dialog.calls[0][1], 'what this start is, with the reason of the init in words of the add-on')

    # ---- a start without the seal, once
    Dialog.calls.clear()
    Dialog.answers[:] = [False]
    s.unseal_once()
    check(req('unseal') is None and [c[0] for c in Dialog.calls] == ['textviewer', 'yesno'] and Dialog.calls[1][2] == 10,
          'once: what it means, then the question with no preselected; no: nothing asked for')
    Dialog.calls.clear()
    Dialog.answers[:] = [True]
    s.unseal_once()
    m = os.stat(os.path.join(R, 'unseal'))
    check(req('unseal') == 'once\n' and stat.S_IMODE(m.st_mode) == 0o600 and stat.S_IMODE(os.stat(R).st_mode) == 0o700
          and m.st_uid == os.getuid() and not [n for n in os.listdir(R) if n.startswith('.')],
          'once: yes leaves "once" for the init, owner only, nothing else')
    check(('ok', text(31625)) in Dialog.calls and st['seal_once']['name'] == 31610, 'once: said, and shown as asked for')
    Dialog.answers[:] = [True]
    s.unseal_once()
    check(req('unseal') is None and NOTIFY[-1:] == [text(31634)], 'once again: the request can be taken back')

    # ---- every start without the seal
    Dialog.calls.clear()
    Dialog.answers[:] = [False]
    item = Item('1')
    s.set_seal_never(item)
    check(req('unseal') is None and item.v == '0' and Dialog.calls[1][2] == 10, 'always: no leaves nothing, and the switch off')
    Dialog.answers[:] = [True]
    put(os.path.join(R, 'seal'), 'always\n')
    item = Item('1')
    s.set_seal_never(item)
    check(req('unseal') == 'always\n' and req('seal') is None and item.v == '1' and st['seal_never']['value'] == '1',
          'always: yes leaves "always" (and takes back a request to seal again)')
    Dialog.calls.clear()
    item = Item('0')
    s.set_seal_never(item)
    check(req('unseal') is None and req('seal') is None and not Dialog.calls and st['seal_never']['value'] == '0',
          'off again before the next start: the request goes, nothing asked')
    put(s.SEAL_UNSEALED, 'x\n')
    s.set_seal_never(Item('0'))
    check(req('seal') == 'always\n' and NOTIFY[-1:] == [text(31629)] and not Dialog.calls,
          'off with the mark: "seal always" left, no question (it raises the protection)')
    os.remove(s.SEAL_UNSEALED)
    shutil.rmtree(R)
    os.symlink(work, R)
    Dialog.calls.clear()
    Dialog.answers[:] = [True]
    s.unseal_once()
    check(not os.path.exists(os.path.join(work, 'unseal')) and ('ok', text(31626)) in Dialog.calls,
          'a folder of requests that is a link: nothing written through it, and said')
    os.remove(R)

    # ---- what the init made of them, told once
    os.makedirs(R)
    put(os.path.join(R, 'result'), 'unseal once: not allowed (no press)\n')
    NOTIFY.clear()
    s.tell_seal()
    check(NOTIFY == [text(31641)] and not os.path.exists(os.path.join(R, 'result')), 'result: one, a notice, then it goes')
    put(os.path.join(R, 'result'), 'menu on: not allowed (no press)\nmenu wait 3: done\nmenu off: failed (internal-disks: status 14, x)\n')
    Dialog.calls.clear()
    NOTIFY.clear()
    s.tell_seal()
    check(Dialog.calls and Dialog.calls[0][0] == 'ok' and all(text(n) in Dialog.calls[0][1] for n in (31647, 31648, 31649)),
          'results: several, together')
    put(s.SEAL_START, 'not sealed: the kernel refused it (its log says why)\n')
    NOTIFY.clear()
    s.tell_seal()
    check(NOTIFY == [text(31621)], 'a start that the kernel did not seal is told')

    # ---- a change of the boot menus asked for while sealed
    s.INTERNAL_DISKS = s.SEAL_STATE
    answers = {('status',): (0, ['off']), ('on',): (0, ['on', 'requested'])}
    s.internal_disks = lambda command, wait=None: answers[tuple(command if isinstance(command, list) else [command])]
    Dialog.calls.clear()
    Dialog.answers[:] = [True]
    s.set_internal_disks(Item('1'))
    check(Dialog.calls[-1] == ('ok', text(31631)), 'show the internal disks, sealed: asked for, with the press said')
    answers[('wait', '3')] = (0, ['3', 'requested'])
    Dialog.calls.clear()
    s.set_boot_menu_wait(Item('3'))
    check(Dialog.calls == [('ok', text(31632))], 'the wait of the boot menu, sealed: asked for')
finally:
    shutil.rmtree(work, ignore_errors=True)
finish()
