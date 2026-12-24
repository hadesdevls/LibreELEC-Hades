# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades (2.0): a new Secure Boot key in place of one made before 2.0, in the LibreELEC settings add-on
# (LibreELEC-settings-9795): its strings in English and the three Spanish languages; System > Seal > Secure Boot key,
# hidden where there is nothing to do and named after where the replacement is (hades-sb-renew status); the request
# it leaves for the init ("renew" or "retry" with a code of four digits that the question shows first, "cancel",
# "keep"), with no as the answer of a question that something else closes and nothing preselected in a list; none in
# a computer that starts without the seal every time; a request taken back; what the init made of it, told with the
# results of the seal by its last line (never as a change of the boot menus that failed); and, once for each
# certificate, at the start of Kodi, that a key made before 2.0 can be replaced, and where. Also the contract with
# the init and hades-sb-renew: the words of the request, the lines of the results, the keys of the status.
# And (3.0, LibreELEC-settings-9955) the key kept by the TPM of the computer: the option shown only where it can be used,
# what is asked before it ("no" preselected), the requests "tpm" and "plain" and how they are taken back, what is said where
# the TPM did not give the key in this start (once for each certificate, and only at the second start in a row where it
# just did not answer well), and that an update is then not downloaded, as the init could not sign it.
# modules/system.py of the add-on is imported with stand-ins for Kodi (xbmc, xbmcgui, oe, log, hostname, timezone,
# os_tools). Then each of its mutations (MUTANTS: a copy of the add-on with one rule of system.py changed) must fail.
# usage: sbkey_settings_test.py <the add-on: its folder with resources/> <the init of the tree> <hades-sb-renew>
#                               <hades-verity, which writes and reads what the init keeps on the boot partition>
import json
import os
import re
import shutil
import stat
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
IDS = list(range(31800, 31826)) + list(range(31830, 31839)) + list(range(34692, 34700))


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
    check(ok, f'{lang}: the strings of the Secure Boot key (31800 to 31825, 31830 to 31838, 34692 to 34699), once each')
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
        check(all(('Reset MOK' in unescape(entries[n][0][1])) == ('Reset MOK' in english[n]) and
                  ('Continue boot' in unescape(entries[n][0][1])) == ('Continue boot' in english[n]) for n in IDS),
              f'{lang}: the words of the blue screen as it shows them (Enroll MOK, Reset MOK, Continue boot)')
check(all(w in english.get(31808, '') for w in ('Enroll MOK', 'Delete MOK', 'Reset MOK', 'Continue boot', 'three starts'))
      and 'Reset MOK' in english.get(31824, '') and 'Continue boot' in english.get(31824, ''),
      'en_gb: what a replacement is says its starts, the questions of the blue screen, and "Reset MOK": "Continue boot"')
if fails:
    finish()


# ---- stand-ins for Kodi
class Dialog:
    calls = []
    answers = []

    # (with no answer given, the question is closed: no, nothing chosen)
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
                  ('xbmcvfs', types.SimpleNamespace(translatePath=lambda p: p)), ('syspath', types.SimpleNamespace()),
                  ('dbus_utils', types.SimpleNamespace()),
                  ('os_tools', types.SimpleNamespace(execute=lambda *a, **k: None))):
    sys.modules[name] = mod
os.environ.pop('CONFIG_CACHE', None)
sys.path.insert(0, LIB)
sys.path.insert(0, os.path.join(LIB, 'modules'))
import defaults  # noqa: E402
import system  # noqa: E402
import updates  # noqa: E402

S = system.system
missing = [m for m in ('sbkey_status', 'sbkey_menu', 'sbkey_result', 'tell_sbkey_offer', 'load_sbkey')
           if not hasattr(S, m)]
check(not missing, f'system.py has what 9795 adds ({missing or "all"})')
d = defaults.system
check(d.get('SB_CERT') == '/flash/HADES-SB.CER' and d.get('SB_RENEW') == '/usr/lib/hades-secureboot/hades-sb-renew',
      'defaults: the certificate of the key, and hades-sb-renew where the system has it')
missing = [m for m in ('load_tpm', 'set_seal_tpm') if not hasattr(S, m)] + [n for n in ('SB_KEPT', 'TPM_TABLE') if n not in d]
check(not missing, f'system.py has what 9955 adds ({missing or "all"})')
if fails:
    finish()

# ---- the contract with the init and hades-sb-renew
init = open(INIT, encoding='utf-8').read()
renew = open(RENEW, encoding='utf-8').read()
check('"renew "[0-9][0-9][0-9][0-9] | "retry "[0-9][0-9][0-9][0-9] | cancel | keep) ;;' in init and
      'if [ -e "$d/sbkey" ]' in init and 'HADES_REQ=/sysroot/storage/.hades-requests' in init,
      'the init takes the request "sbkey" where the add-on leaves it, in the words that it writes')
check('"tpm "[0-9][0-9][0-9][0-9] | "plain "[0-9][0-9][0-9][0-9]) ;;' in init and d['SB_KEPT'] == defaults.updates['SB_KEPT'] ==
      '/dev/.hades_key' and all(w in init for w in ('echo "tpm ${1:-given}"', '"not given "*) echo "tpm $said"', '>/dev/.hades_key')),
      'the init takes "tpm" and "plain" too, and says what the TPM gave where the add-on reads it')
check(re.search(r'"result: sbkey " \+ text', renew) is not None and 'hades_request_result "${line#result: }"' in init,
      'hades-sb-renew gives its results as "sbkey ...", and the init leaves them with the results of the seal')
for start, _ in S.SBKEY_RESULTS:
    words = start[len('sbkey '):]
    check(f'"{words}' in renew, f'hades-sb-renew has the result "{words}..."')
check('out["phase"]' in renew and 'out["offer"]' in renew and 'out = {"secureboot": False}' in renew,
      'hades-sb-renew status gives secureboot, phase and offer')

work = tempfile.mkdtemp(prefix='sbkey-settings-')
try:
    s = S(None)
    st = s.struct['seal']['settings']
    s.SEAL_STATE = os.path.join(work, 'seal')
    s.SEAL_START = os.path.join(work, 'hades_seal')
    s.SEAL_REQUESTS = os.path.join(work, 'requests')
    s.SEAL_UNSEALED = os.path.join(work, 'hades-unsealed')
    s.SB_CERT = os.path.join(work, 'HADES-SB.CER')
    s.SB_RENEW = os.path.join(work, 'hades-sb-renew')
    s.SB_KEPT, s.TPM_TABLE = os.path.join(work, 'hades_key'), os.path.join(work, 'TPM2')
    s.VERITY = VERITY
    R = s.SEAL_REQUESTS

    def put(path, data):
        with open(path, 'w') as f:
            f.write(data)

    def req(name='sbkey'):
        try:
            return open(os.path.join(R, name)).read()
        except OSError:
            return None

    def status(**kw):
        '''hades-sb-renew as a stand-in: it prints that status (run as the add-on runs it)'''
        put(s.SB_RENEW, 'import json, sys\nassert sys.argv[1:] == ["status"]\nprint(json.dumps(%r))\n' % (kw,))

    put(s.SEAL_STATE, 'sealed\n')
    put(s.SB_CERT, 'a certificate')
    # ---- what is shown
    s.load_seal()
    check(st['seal_sbkey'].get('hidden') == 'true', 'no hades-sb-renew: the entry hidden')
    status(secureboot=False)
    s.load_seal()
    check(st['seal_sbkey'].get('hidden') == 'true', 'a computer without Secure Boot: hidden')
    status(secureboot=True, mark=2, phase=None, offer=False, enrolled=True)
    s.load_seal()
    check(st['seal_sbkey'].get('hidden') == 'true', 'a key of 2.0, no replacement under way: hidden')
    put(s.SB_RENEW, 'import sys\nsys.exit(1)\n')
    s.load_seal()
    check(st['seal_sbkey'].get('hidden') == 'true' and any('sbkey' in m for _, m in LOG), 'hades-sb-renew fails: hidden, logged')
    for kw, name, what in ((dict(offer=True, phase=None), 31802, 'a key made before 2.0: a new one recommended'),
                           (dict(offer=False, phase='new'), 31804, 'phase new: the new one not enrolled'),
                           (dict(offer=False, phase='old'), 31805, 'phase old: the old one not deleted'),
                           (dict(offer=False, phase='kept'), 31806, 'phase kept: the old one still enrolled')):
        status(secureboot=True, mark=0, enrolled=True, **kw)
        s.load_seal()
        check('hidden' not in st['seal_sbkey'] and st['seal_sbkey']['name'] == name, 'shown, ' + what)

    # ---- a key made before 2.0: what it means, then the question with no preselected; its code shown in both
    status(secureboot=True, mark=0, enrolled=True, offer=True, phase=None)
    Dialog.calls.clear()
    Dialog.answers[:] = [False]
    s.sbkey_menu()
    check(req() is None and [c[0] for c in Dialog.calls] == ['textviewer', 'yesno'] and Dialog.calls[0][1] == text(31808)
          and Dialog.calls[1][2] == 10, 'offer: what it means, then the question with no preselected; no: nothing asked')
    Dialog.calls.clear()
    Dialog.answers[:] = [True]
    s.sbkey_menu()
    asked = req() or ''
    code = asked.split()[1] if len(asked.split()) == 2 else ''
    m = os.stat(os.path.join(R, 'sbkey')) if asked else None
    check(re.fullmatch(r'renew \d{4}\n', asked) is not None and stat.S_IMODE(m.st_mode) == 0o600,
          'offer: yes leaves "renew" and four digits for the init, owner only')
    check(code and Dialog.calls[1][1] == text(31809) % code and ('ok', text(31810) % code) in Dialog.calls,
          'offer: the same code in the question and in what is said after it')
    codes = set()
    for _ in range(40):
        codes.add(s.sbkey_code())
    check(len(codes) > 20 and all(re.fullmatch(r'\d{4}', c) for c in codes), 'the code: four digits, a new one each time')
    s.load_seal()
    check(st['seal_sbkey']['name'] == 31803, 'asked: shown as asked for')
    Dialog.calls.clear()
    Dialog.answers[:] = [True]
    NOTIFY.clear()
    s.sbkey_menu()
    check(req() is None and Dialog.calls[0][0] == 'yesno' and Dialog.calls[0][2] == 10 and NOTIFY == [text(31812)],
          'asked: the request can be taken back (no preselected)')
    # ---- every start without the seal: the init replaces nothing, and the settings say so
    subprocess.run([VERITY, 'put', *os.path.split(s.SEAL_UNSEALED)], input=b'x\n', check=True)
    Dialog.calls.clear()
    s.sbkey_menu()
    check(req() is None and Dialog.calls == [('ok', text(31807) % text(31605))],
          'every start without the seal: nothing asked, and said what to turn off first')
    subprocess.run([VERITY, 'drop', *os.path.split(s.SEAL_UNSEALED)], check=True)

    # ---- a replacement under way: a list with nothing preselected; closed, nothing
    for phase, items, pick, want, said in (
            ('new', [31814, 31815], 1, 'cancel\n', 31821), ('old', [31817, 31818], 1, 'keep\n', 31822),
            ('kept', [31817], -1, None, None), ('new', [31814, 31815], 0, 'retry', 31820),
            ('old', [31817, 31818], 0, 'retry', 31820)):
        status(secureboot=True, mark=0, enrolled=True, offer=False, phase=phase)
        Dialog.calls.clear()
        Dialog.answers[:] = [pick]
        s.sbkey_menu()
        got = req()
        sel = [c for c in Dialog.calls if c[0] == 'select']
        good = sel and sel[0][1] == [text(n) for n in items] and sel[0][2] == -1 and \
            Dialog.calls[0][0] == 'textviewer' and text(31824) in Dialog.calls[0][1]
        if want is None:
            good = good and got is None and len(Dialog.calls) == 2
        elif want == 'retry':
            c = got.split()[1] if got and len(got.split()) == 2 else ''
            good = good and re.fullmatch(r'retry \d{4}\n', got or '') is not None and \
                Dialog.calls[-1] == ('ok', text(said) % c)
        else:
            good = good and got == want and Dialog.calls[-1] == ('ok', text(said))
        check(bool(good), f'phase {phase}: its choices, nothing preselected, "Reset MOK" said; '
              f'{"closed: nothing" if want is None else "chosen: " + want.strip()}')
        s.seal_request('sbkey', None)
    status(secureboot=True, mark=0, enrolled=True, offer=False, phase='unreadable')
    Dialog.calls.clear()
    s.sbkey_menu()
    check(Dialog.calls == [('ok', text(31823))] and req() is None, 'a state that cannot be read: said, nothing asked')

    # ---- what the init made of it, told by its last line with the results of the seal
    os.makedirs(R, exist_ok=True)
    put(os.path.join(R, 'result'), 'sbkey renew: the firmware asks to enrol the new key at the next start\n'
        'sbkey renew: the new key is in use; the firmware asks to delete the old one at the next start\n'
        'sbkey renew: done (the Secure Boot key of this computer is new, and the old one is no longer enrolled)\n')
    NOTIFY.clear()
    Dialog.calls.clear()
    s.tell_seal()
    check(NOTIFY == [text(31830)] and not Dialog.calls and not os.path.exists(os.path.join(R, 'result')),
          'results of a whole replacement: its last one told, once, and never as a change of the boot menus that failed')
    for line, n in (('sbkey renew: the new key was not enrolled (at the blue screen, "Enroll MOK" was not chosen)', 31833),
                    ('sbkey renew: the old key is still enrolled (at the blue screen, "Delete MOK" was not chosen)', 31834),
                    ('sbkey cancel: done (the new key was given up; the key of this computer is as before)', 31831),
                    ('sbkey keep: done (the old key stays enrolled; its deletion can be asked for in the settings)', 31832),
                    ('sbkey renew: given up (the new key was not kept: the renewal is to be asked for again)', 31835),
                    ('sbkey retry: the firmware asks to enrol the new key at the next start', 31836)):
        put(os.path.join(R, 'result'), line + '\n')
        NOTIFY.clear()
        s.tell_seal()
        check(NOTIFY == [text(n)], f'result "{line[:40]}...": told as {n}')
    put(os.path.join(R, 'result'), 'sbkey not done: the key slot is not a key slot\nmenu wait 3: done\n')
    Dialog.calls.clear()
    NOTIFY.clear()
    s.tell_seal()
    check(Dialog.calls and text(31648) in Dialog.calls[0][1] and text(31838) % 'the key slot is not a key slot' in
          Dialog.calls[0][1] and text(31649) not in Dialog.calls[0][1], 'not done, with a change of the menus: both told, why said')
    put(os.path.join(R, 'result'), 'sbkey: not done (the EFI variables cannot be read)\n')
    NOTIFY.clear()
    s.tell_seal()
    check(NOTIFY == [text(31838) % 'the EFI variables cannot be read'], 'not done (why), from the init: why said')

    # ---- once for each certificate, at the start of Kodi
    system.threading = types.SimpleNamespace(Thread=lambda target, args=(), daemon=False: types.SimpleNamespace(
        start=lambda: target(*args)))

    def told():
        Dialog.calls.clear()
        s.tell_sbkey_offer()
        return list(Dialog.calls)

    status(secureboot=True, mark=0, enrolled=True, offer=True, phase=None)
    where = ' > '.join(text(n) for n in (32002, 31600, 31800))
    check(told() == [('ok', text(31825) % where)], 'start of Kodi: a key made before 2.0 is told, and where to replace it')
    check(told() == [], 'start of Kodi: not told again for the same certificate')
    put(s.SB_CERT, 'another certificate')
    check(len(told()) == 1, 'start of Kodi: told for another certificate')
    put(s.SB_CERT, 'a third certificate')
    status(secureboot=True, mark=2, enrolled=True, offer=False, phase=None)
    check(told() == [], 'start of Kodi: a key of 2.0: nothing')
    os.remove(s.SB_CERT)
    status(secureboot=True, mark=0, enrolled=True, offer=True, phase=None)
    check(told() == [], 'start of Kodi: no certificate (no Secure Boot): nothing')

    # ---- the key kept by the TPM
    def kept(line):
        put(s.SB_KEPT, line + '\n')

    def shown():
        s.load_seal()
        return None if st['seal_tpm'].get('hidden') else st['seal_tpm']['value']

    def do(f, *answers):
        Dialog.calls.clear()
        NOTIFY.clear()
        Dialog.answers[:] = answers
        f()
        return [c[0] for c in Dialog.calls]

    LOST = 'tpm not given start: this start is not of the kind of when the key was kept'
    put(s.SB_CERT, 'the key of now')
    put(s.SEAL_STATE, 'sealed\nsecureboot=yes\n')
    status(secureboot=True, mark=2, enrolled=True, offer=False, phase=None)
    kept('drive')
    check(st['seal_tpm']['name'] == 34692 and st['seal_tpm']['InfoText'] == 34693 and st['seal_tpm']['value'] == '0', 'tpm: off as it comes')
    check(shown() is None, 'tpm: a computer whose firmware has no TPM 2.0: not shown')
    put(s.TPM_TABLE, 'TPM2')
    check(shown() == '0', 'tpm: a key on the drive, and a TPM: shown, off')
    status(secureboot=True, mark=2, enrolled=False, offer=False, phase=None)
    check(shown() is None, 'tpm: no key of this computer enrolled: not shown')
    status(secureboot=False)
    check(shown() is None, 'tpm: a drive without Secure Boot: not shown')
    kept('tpm given')
    check(shown() == '1', 'tpm: a key that the TPM keeps: shown, on, also where nothing else is known')
    status(secureboot=True, mark=2, enrolled=True, offer=False, phase=None)
    # turned on
    kept('drive')
    put(s.SEAL_STATE, 'sealed\nsecureboot=no\n')
    check(do(s.set_seal_tpm, True) == ['ok'] and Dialog.calls[0][1] == text(34699) and req() is None, 'tpm, on: with Secure Boot off in this start: said, nothing asked')
    # (as above, a choice that is not signed: in force where the kernel does not say that Secure Boot is on)
    put(s.SEAL_STATE, 'sealed\n')
    subprocess.run([VERITY, 'put', *os.path.split(s.SEAL_UNSEALED)], input=b'x\n', check=True)
    check(do(s.set_seal_tpm, True) == ['ok'] and Dialog.calls[0][1] == text(31807) % text(31605) and req() is None, 'tpm, on: in every start without the seal: said, nothing asked')
    subprocess.run([VERITY, 'drop', *os.path.split(s.SEAL_UNSEALED)], check=True)
    put(s.SEAL_STATE, 'sealed\nsecureboot=yes\n')
    check(do(s.set_seal_tpm, False) == ['textviewer', 'yesno'] and Dialog.calls[1][2] == 10 and req() is None, 'tpm, on: what it means, then the question with no preselected; no: nothing asked')
    steps = Dialog.calls[0][1]
    check(steps.startswith(text(34694)) and all(w in steps for w in ('Enroll MOK', 'Delete MOK', 'Reset MOK', 'three starts')) and
          text(31808).split('[CR][CR]')[0] not in steps, 'tpm, on: and its steps, start by start, are those of a new key')
    do(s.set_seal_tpm, True)
    asked = (req() or '').split()
    check(len(asked) == 2 and asked[0] == 'tpm' and re.fullmatch(r'\d{4}', asked[1]) and Dialog.calls[1][1] == text(31809) % asked[1] and
          Dialog.calls[2] == ('ok', text(31810) % asked[1]) and shown() == '1' and st['seal_sbkey']['name'] == 31803,
          'tpm, on: yes leaves "tpm" and the code that the question showed; shown on, and as asked for')
    check(do(s.set_seal_tpm) == [] and req() is None and NOTIFY == [text(31812)] and shown() == '0', 'tpm, on: turned off before the next start: taken back')
    # a key that is being replaced goes first
    status(secureboot=True, mark=0, enrolled=True, offer=False, phase='old')
    check(do(s.set_seal_tpm, -1) == ['textviewer', 'select'] and req() is None, 'tpm, on: a replacement under way goes first')
    status(secureboot=True, mark=2, enrolled=True, offer=False, phase=None)
    # turned off
    kept('tpm given')
    check(shown() == '1' and st['seal_sbkey'].get('hidden') == 'true', 'tpm: on, and the TPM gave the key: nothing else is shown')
    check(do(s.set_seal_tpm, False) == ['yesno'] and Dialog.calls[0][1:] == (text(34695), 10) and req() is None and shown() == '1', 'tpm, off: asked, no preselected; no: nothing')
    do(s.set_seal_tpm, True)
    check(re.fullmatch(r'plain \d{4}\n', req() or '') is not None and Dialog.calls[1:] == [] and shown() == '0' and st['seal_sbkey'].get('hidden') == 'true',
          'tpm, off: "plain" for the next start, with nothing more to do at the computer')
    check(do(s.set_seal_tpm) == [] and req() is None and shown() == '1', 'tpm, off: turned on before the next start: taken back')
    # not given in this start
    kept(LOST)
    check(shown() == '1' and 'hidden' not in st['seal_sbkey'] and st['seal_sbkey']['name'] == 34696, 'tpm: not given: a new key is offered')
    check(do(s.sbkey_menu, True) == ['textviewer', 'yesno', 'ok'] and Dialog.calls[0][1].startswith(text(34697)) and
          re.fullmatch(r'renew \d{4}\n', req() or '') is not None, 'tpm: not given: why, its steps, and a new key asked for')
    s.seal_request('sbkey', None)
    check(do(s.set_seal_tpm, True) == ['textviewer', 'yesno', 'ok'] and re.fullmatch(r'plain \d{4}\n', req() or '') is not None, 'tpm, off: not given: a new key on the drive takes its place')
    s.seal_request('sbkey', None)
    where = ' > '.join(text(n) for n in (32002, 31600, 34696))
    check(told() == [('ok', text(34698) % where)] and told() == [], 'start of Kodi: not given: told, and where, once for the same certificate')
    put(s.SB_CERT, 'another key')
    put(s.SEAL_STATE, 'sealed\nsecureboot=no\n')
    check(told() == [], 'start of Kodi: Secure Boot off: nothing')
    put(s.SEAL_STATE, 'sealed\nsecureboot=yes\n')
    kept('tpm not given slow: the TPM did not answer in time')
    check(told() == [] and [c[1] for c in told()] == [text(34698) % where] and told() == [], 'start of Kodi: it did not answer in time: told at the second start in a row')
    put(s.SB_CERT, 'a fourth key')
    told()
    kept('tpm given')
    told()
    kept('tpm not given slow: the TPM did not answer in time')
    check(told() == [], 'start of Kodi: and a start in which it did is between them: not told')
    for line in ('tpm given', 'tpm system', 'tpm not given closed: x', 'drive'):
        kept(line)
        s.load_seal()
        check(told() == [] and st['seal_sbkey'].get('hidden') == 'true', f'"{line}": nothing to say')
    os.remove(s.SB_KEPT)
    check(told() == [] and shown() == '0', 'nothing said by the init: as a key on the drive')
    put(os.path.join(R, 'result'), 'sbkey plain: done (the Secure Boot key of this computer is on the drive again)\n')
    NOTIFY.clear()
    Dialog.calls.clear()
    s.tell_seal()
    check(not NOTIFY and not Dialog.calls, 'result of "plain": the option says it')
    # an update that the init could not sign
    U = updates.updates
    updates.hades_update = types.SimpleNamespace(secure_boot=lambda: SB[0], download=lambda *a, **k: GOT.append(a[0]), DOWNLOAD_TRIES=1,
                                                 ChannelError=ValueError, NoRoom=ValueError, NotYet=ValueError, Transient=ValueError, Cancelled=ValueError)
    oe.TEMP = work
    for line, on, comes in ((LOST, True, False), (LOST, False, True), ('tpm given', True, True), ('drive', True, True),
                            ('tpm not given slow: the TPM did not answer in time', True, True)):
        SB, GOT = [on], []
        kept(line)
        me = types.SimpleNamespace(SB_KEPT=s.SB_KEPT, LOCAL_UPDATE_DIR=work, update_in_progress=True, hades_removed=lambda n: None)
        Dialog.calls.clear()
        got = U.hades_fetch_file(me, {'version': '9', 'file': {'name': 'x.tar'}}, True)
        check(got == comes and len(GOT) == comes and not Dialog.calls and hasattr(me, 'update_in_progress') == comes,
              f'an update, Secure Boot {"on" if on else "off"}, "{line[:22]}": {"downloaded" if comes else "not downloaded, as the init could not sign it"}')
    SB, GOT = [True], []
    kept(LOST)
    U.hades_fetch_file(me, {'version': '9', 'file': {'name': 'x.tar'}}, False)
    check(Dialog.calls == [('ok', text(34698) % where)] and not GOT, 'an update asked for on its page: said, and where a new key is confirmed')
finally:
    shutil.rmtree(work, ignore_errors=True)

# ---- the mutations of system.py: each must fail a check
MUTANTS = [
    ('M1', "                if line.startswith('sbkey'):", "                if False:"),
    ('M2', "            if xbmcDialog.yesno(title, oe._(31809) % code, defaultbutton=xbmcgui.DLG_YESNO_NO_BTN):\n                self.sbkey_ask(title, f'renew {code}'",
     "            if xbmcDialog.yesno(title, oe._(31809) % code):\n                self.sbkey_ask(title, f'renew {code}'"),
    ('M3', "        elif state in ('offer', 'new', 'old', 'kept', 'lost') and self.seal_never():",
     "        elif False:"),
    ('M4', "                if before == told:\n                    return\n", ""),
    ('M5', "            index = xbmcDialog.select(title, [oe._(n) for _, n in choices])",
     "            index = xbmcDialog.select(title, [oe._(n) for _, n in choices], preselect=0)"),
    ('M6', "            return 'asked'\n", "            pass\n"),
    ('M7', "            self.sbkey_ask(title, f'renew {code}', oe._(31810) % code)",
     "            self.sbkey_ask(title, f'renew {self.sbkey_code()}', oe._(31810) % code)"),
    ('T1', "        if not kept and not (status.get('secureboot') and status.get('enrolled') and self.TPM_TABLE and",
     "        if not kept and not (status.get('secureboot') and self.TPM_TABLE and"),
    ('T2', "        item['value'] = '1' if asked == 'tpm' or kept and asked != 'plain' else '0'", "        item['value'] = '1' if kept else '0'"),
    ('T3', "        elif self.secure_boot() is not True:\n            xbmcDialog.ok(title, oe._(34699))\n", ""),
    ('T4', "            if xbmcDialog.yesno(title, oe._(34695), defaultbutton=xbmcgui.DLG_YESNO_NO_BTN) and \\\n",
     "            if xbmcDialog.yesno(title, oe._(34695)) and \\\n"),
    ('T5', "        if asked.startswith(('tpm ', 'plain ')):", "        if False:"),
    ('T6', "f'{\"plain\" if kept else \"tpm\"} {code}'", "f'tpm {code}'"),
    ('T7', "        if hades_protect.kept_key(self.SB_KEPT)[1]:\n            return 'lost'\n", ""),
    ('T8', "                if state == 'lost' and hades_protect.may_give(why) and before != f'{told}?':", "                if False:"),
    ('T9', "                    oe.write_setting('hades', 'sbkeylost', '')", "                    pass"),
    ('T10', "        ('sbkey plain: done', None),\n", ""),
    ('T11', " and not self.seal_pending('sbkey').startswith('plain '):", ":"),
    ('T12', " or state == 'lost' and self.secure_boot() is not True:", ":"),
    ('T13', "    return kept, '' if why.startswith('closed:') else why", "    return kept, why", 'hades_protect.py'),
    ('T14', "        if lost and not hades_protect.may_give(lost) and hades_update.secure_boot():", "        if False:", 'modules/updates.py'),
    ('T15', "        if lost and not hades_protect.may_give(lost) and hades_update.secure_boot():", "        if lost:", 'modules/updates.py'),
]
if os.environ.get('SBKEY_SETTINGS_MUTANT') != '1' and not fails:
    for name, old, new, *where in MUTANTS:
        where = where[0] if where else 'modules/system.py'
        src = open(os.path.join(LIB, where), encoding='utf-8').read()
        if src.count(old) != 1:
            check(False, f'mutation {name}: its text is not once in {where}')
            continue
        tmp = tempfile.mkdtemp(prefix='sbkey-mut-')
        try:
            shutil.copytree(os.path.join(ADDON, 'resources'), os.path.join(tmp, 'resources'))
            with open(os.path.join(tmp, 'resources', 'lib', where), 'w', encoding='utf-8') as f:
                f.write(src.replace(old, new))
            run = subprocess.run([sys.executable, '-I', '-B', os.path.abspath(__file__), tmp, INIT, RENEW, VERITY],
                                 env=dict(os.environ, SBKEY_SETTINGS_MUTANT='1'), stdout=subprocess.PIPE,
                                 stderr=subprocess.STDOUT)
            first = next((l for l in run.stdout.decode('utf-8', 'replace').splitlines() if l.startswith('FAIL')), '')
            check(run.returncode != 0, f'mutation {name} caught ({first[6:90]})')
        finally:
            shutil.rmtree(tmp, ignore_errors=True)
finish()
