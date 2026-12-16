# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades (2.0): the seal in the LibreELEC settings add-on (LibreELEC-settings-9611): its strings in English and the three
# Spanish languages; System > Seal (what this start is, a start without the seal once, every start without it), which
# leaves its requests for the init in the storage, root only, and asks before what lowers the protection, with no as the
# answer of a question that something else closes; what the init made of them, told once at the start of Kodi; and a
# change of the boot menus that is asked for while the system is sealed ("requested", internal-disks). Also the contract
# with the init: the names and the words of the requests that hades_requests takes, and the lines of its results.
# Firmware that the seal refused in a start (LibreELEC-settings-9740): told once at the start of Kodi for the same files,
# with their names from the kernel log and the setting that loads them, and nothing where none was refused; the contract
# with the kernel (linux-9820 and linux-9825 of the tree): the count in /sys/kernel/security/hades/refused and the words
# of the line of the log, from which the log that the test reads is made. Every check of that part starts "firmware:".
# Copies of the drive that the seal guards in a start (LibreELEC-settings-9790): told once at the start of Kodi for the
# same disks, by their name from the kernel log and their maker, model and size, and in the log of Kodi at every start;
# nothing where there is none; the contract with the kernel (linux-9930 of the tree): copies= in
# /sys/kernel/security/hades/seal and the words of the line of the log. Every check of that part starts "copies:".
# A factory reset that could not be made (LibreELEC-settings-9791): the line "reset: failed (...)" that the init (its hard
# reset of an ext4 storage) and factory-reset leave in the results is told with a string of its own, once, and not as a
# request that could not be made. Every check of that part starts "reset:".
# modules/system.py of the add-on is imported with stand-ins for Kodi (xbmc, xbmcgui, oe, log, hostname, timezone,
# os_tools).
# usage: seal_settings_test.py <the add-on: its folder with resources/> <the init of the tree>
#                              <the folder of the patches of Linux of the tree (projects/Generic/patches/linux/x86)>
import glob
import inspect
import os
import re
import shutil
import stat
import sys
import tempfile
import types

ADDON, INIT, LINUX = sys.argv[1], sys.argv[2], sys.argv[3]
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

    # ---- firmware that the seal refused in this start (9740)
    FW_IDS = (31780, 31781)
    for lang in ('en_gb', 'es_es', 'es_ar', 'es_mx'):
        p = os.path.join(ADDON, 'resources', 'language', f'resource.language.{lang}', 'strings.po')
        e = po_entries(p)
        ok = all(len(e.get(n, [])) == 1 for n in FW_IDS)
        if ok and lang == 'en_gb':
            english.update({n: unescape(e[n][0][0]) for n in FW_IDS})
            ok = all(e[n][0][1] == '' for n in FW_IDS)
        elif ok:
            ok = all(unescape(e[n][0][0]) == english.get(n) and e[n][0][1] and
                     sorted(re.findall(r'%[sd]', unescape(e[n][0][1]))) == sorted(re.findall(r'%[sd]', english[n]))
                     for n in FW_IDS)
        check(ok, f'firmware: {lang}: its strings (31780, 31781), once each, translated with the same %s and %d')
    # the kernel's side: what /sys/kernel/security/hades/refused says, and the line of the log of each refusal
    k20 = glob.glob(os.path.join(LINUX, 'linux-9820-*.patch'))
    k25 = glob.glob(os.path.join(LINUX, 'linux-9825-*.patch'))
    k20 = open(k20[0], encoding='utf-8').read() if len(k20) == 1 else ''
    k25 = open(k25[0], encoding='utf-8').read() if len(k25) == 1 else ''
    words = (': another file of the system image under that name', ' from outside the system image',
             'the image has none of that name', "the image's own is used")
    kernel = ('#define pr_fmt(fmt) "hades-seal: " fmt' in k20 and 'pr_notice("refused (%s): %s (%s[%d])\\n"' in k20 and
              '"%s %ld\\n"' in k20 and '[HADES_SEAL_FIRMWARE] = "firmware",' in k25 and
              'refuse(HADES_SEAL_FIRMWARE, "firmware %s%s: %s", rel,' in k25 and all(f'"{w}"' in k25 for w in words))
    check(kernel, 'firmware: the kernel counts it as gate "firmware" and says it in its log in the words read here')

    def kernel_line(seq, rel, system, own):
        '''a record of the kernel log as /dev/kmsg gives it, in the words of linux-9820 and linux-9825'''
        what = 'firmware %s%s: %s' % (rel, words[0] if system else words[1], words[3] if own else words[2])
        return '5,%d,%d,-;hades-seal: ' % (seq, seq * 1000) + 'refused (%s): %s (%s[%d])' % (
            'firmware', what, 'kworker/u64:3', 187) + '\n'

    has = hasattr(S, 'tell_seal_firmware')
    check(has and 'self.tell_seal_firmware()' in inspect.getsource(S.start_service),
          'firmware: the service tells it when Kodi starts')
    check(d.get('SEAL_REFUSED') == '/sys/kernel/security/hades/refused' and d.get('KERNEL_LOG') == '/dev/kmsg',
          'firmware: defaults: the count of the seal and the kernel log')
    if has:
        SETTINGS = {}
        oe.read_setting = lambda module, name, default=None: SETTINGS.get((module, name), default)
        oe.write_setting = lambda module, name, value: SETTINGS.__setitem__((module, name), value)
        # (the dialog in a thread of its own: here at once)
        system.threading = types.SimpleNamespace(Thread=lambda target, args, daemon=False: types.SimpleNamespace(
            start=lambda: target(*args)))
        s.SEAL_REFUSED = os.path.join(work, 'refused')
        s.KERNEL_LOG = os.path.join(work, 'kmsg')
        refused = 'device 0\nflash 0\nslot 0\nfirmware %d\n'

        def told():
            Dialog.calls.clear()
            NOTIFY.clear()
            s.tell_seal_firmware()
            return [c for c in Dialog.calls] + [('notify', n) for n in NOTIFY]

        check(told() == [] and not SETTINGS, 'firmware: a kernel without the seal: nothing said')
        put(s.SEAL_REFUSED, refused % 0)
        put(s.KERNEL_LOG, kernel_line(1, 'iwlwifi-so-a0-gf-a0-89.ucode', False, True))
        check(told() == [] and not SETTINGS, 'firmware: none refused (count 0): nothing said, whatever the log says')
        put(s.SEAL_REFUSED, refused % 3)
        put(s.KERNEL_LOG, '6,1,1000,-;hades-seal: sealed: /flash ok\n' +
            kernel_line(2, 'iwlwifi-so-a0-gf-a0-89.ucode', False, True) + ' SUBSYSTEM=pci\n DEVICE=+pci:0000:04:00.0\n' +
            '4,3,3000,-;iwlwifi 0000:04:00.0: Direct firmware load for iwlwifi-so-a0-gf-a0-89.ucode failed\n' +
            kernel_line(4, 'rtl_bt/rtl8852bu_fw.bin', True, False) +
            kernel_line(5, 'iwlwifi-so-a0-gf-a0-89.ucode', False, True) +
            '5,6,6000,-;hades-seal: refused (efi): variable Boot0001 (efibootmgr[400])\n')
        said = told()
        want = english.get(31780, '') % ('iwlwifi-so-a0-gf-a0-89.ucode, rtl_bt/rtl8852bu_fw.bin', text(31605),
                                         f'{text(32002)} > {text(31600)}')
        check(said == [('ok', want)], 'firmware: refused: one dialog, with each file of the log once, the setting that '
              f'loads them and where it is ({said})')
        check(told() == [], 'firmware: the same files at the next start: not said again')
        put(s.KERNEL_LOG, kernel_line(7, 'amdgpu/psp_14_0_0_toc.bin', False, False))
        said = told()
        check(len(said) == 1 and said[0][0] == 'ok' and 'amdgpu/psp_14_0_0_toc.bin' in said[0][1] and
              'iwlwifi' not in said[0][1], 'firmware: other files refused: said, with those')
        put(s.SEAL_REFUSED, refused % 2)
        s.KERNEL_LOG = os.path.join(work, 'no-kmsg')
        said = told()
        check(said == [('ok', english.get(31781, '') % (2, text(31605), f'{text(32002)} > {text(31600)}'))],
              f'firmware: a log that cannot be read: said with the count ({said})')

    # ---- copies of the drive that the seal guards in this start (9790)
    CP_IDS = (31782, 31783, 31784)
    for lang in ('en_gb', 'es_es', 'es_ar', 'es_mx'):
        p = os.path.join(ADDON, 'resources', 'language', f'resource.language.{lang}', 'strings.po')
        e = po_entries(p)
        ok = all(len(e.get(n, [])) == 1 for n in CP_IDS)
        if ok and lang == 'en_gb':
            english.update({n: unescape(e[n][0][0]) for n in CP_IDS})
            ok = all(e[n][0][1] == '' for n in CP_IDS)
        elif ok:
            ok = all(unescape(e[n][0][0]) == english.get(n) and e[n][0][1] and
                     sorted(re.findall(r'%[sd]', unescape(e[n][0][1]))) == sorted(re.findall(r'%[sd]', english[n]))
                     for n in CP_IDS)
        check(ok, f'copies: {lang}: its strings (31782 to 31784), once each, translated with the same %s and %d')
    k30 = glob.glob(os.path.join(LINUX, 'linux-9930-*.patch'))
    k30 = open(k30[0], encoding='utf-8').read() if len(k30) == 1 else ''
    copy_words = 'carries the PARTUUID of /flash or /storage and is not the disk of the system: a copy of the drive'
    check('pr_warn("%s ' + copy_words + ', guarded as it is\\n",' in k30 and '\\ncopies=%d\\n' in k30 and
          'atomic_read(&seal_copies),' in k30 and '#define pr_fmt(fmt) "hades-seal: " fmt' in k20,
          'copies: the kernel counts them as copies= of its seal and names each in its log in the words read here')
    has = hasattr(S, 'tell_seal_copies')
    check(has and 'self.tell_seal_copies()' in inspect.getsource(S.start_service),
          'copies: the service tells them when Kodi starts')
    check(d.get('SYS_BLOCK') == '/sys/block', 'copies: defaults: the disks of the kernel')
    if has:
        SETTINGS = {}
        oe.read_setting = lambda module, name, default=None: SETTINGS.get((module, name), default)
        oe.write_setting = lambda module, name, value: SETTINGS.__setitem__((module, name), value)
        # (the dialog in a thread of its own: here at once)
        system.threading = types.SimpleNamespace(Thread=lambda target, args, daemon=False: types.SimpleNamespace(
            start=lambda: target(*args)))
        s.SYS_BLOCK = os.path.join(work, 'block')
        s.KERNEL_LOG = os.path.join(work, 'kmsg')
        seal = 'sealed\nflash=1a2b3c4d-0001-4000-8000-00000000aa01\nstorage=1a2b3c4d-0002-4000-8000-00000000aa02\n' + \
               'writable=\nbootnext=\nslot=none\ndrive=closed\ncopies=%d\nsecureboot=yes\nfirmware=/usr/lib/firmware\n'

        def disk(name, vendor, model, sectors):
            for item, value in (('device/vendor', vendor), ('device/model', model), ('size', sectors)):
                if value is not None:
                    os.makedirs(os.path.dirname(os.path.join(s.SYS_BLOCK, name, item)), exist_ok=True)
                    put(os.path.join(s.SYS_BLOCK, name, item), value + '\n')

        def copy_line(seq, name):
            return '4,%d,%d,-;hades-seal: %s %s, guarded as it is\n' % (seq, seq * 1000, name, copy_words)

        def told():
            Dialog.calls.clear()
            NOTIFY.clear()
            LOG.clear()
            s.tell_seal_copies()
            return [c for c in Dialog.calls] + [('notify', n) for n in NOTIFY]

        def warned():
            return [m for l, m in LOG if l == log.WARNING and m.startswith('seal: copies of the drive')]

        if os.path.exists(s.SEAL_STATE):
            os.remove(s.SEAL_STATE)
        check(told() == [] and not SETTINGS and not warned(), 'copies: a kernel without the seal: nothing said')
        put(s.SEAL_STATE, 'unsealed\nsecureboot=no\n')
        check(told() == [] and not SETTINGS, 'copies: a start without the seal: nothing said')
        put(s.SEAL_STATE, seal % 0)
        put(s.KERNEL_LOG, copy_line(1, 'sdb'))
        check(told() == [] and not SETTINGS and not warned(), 'copies: none (copies=0): nothing said, whatever the log says')
        disk('sdb', 'Kingston', 'DataTraveler 3.0   ', '60555264')
        disk('sdc', None, 'HIKSEMI', '228673536')
        put(s.SEAL_STATE, seal % 2)
        put(s.KERNEL_LOG, '6,1,1000,-;hades-seal: sdb holds /flash or /storage: sealed\n' + copy_line(2, 'sdb') +
            '6,3,3000,-;hades-seal: sda is a disk of the PC: written only where made writable\n' + copy_line(4, 'sdc') +
            copy_line(5, 'sdb') + '4,6,6000,-;hades-seal: ../x ' + copy_words + ', guarded as it is\n')
        said = told()
        want = english.get(31783, '') % 'sdb (Kingston DataTraveler 3.0, 31.0 GB), sdc (HIKSEMI, 117.1 GB)'
        check(said == [('ok', want)], f'copies: two: one dialog, each disk of the log once, with its maker, model and size ({said})')
        check(len(warned()) == 1 and '2 (' in warned()[0], f'copies: and a line in the log of Kodi ({warned()})')
        check(told() == [] and len(warned()) == 1, 'copies: the same disks at the next start: not said again, in the log again')
        put(s.SEAL_STATE, seal % 1)
        put(s.KERNEL_LOG, copy_line(7, 'nvme1n1'))
        said = told()
        check(said == [('ok', english.get(31782, '') % 'nvme1n1')], f'copies: another disk: said, with that one alone ({said})')
        put(s.SEAL_STATE, seal % 3)
        s.KERNEL_LOG = os.path.join(work, 'no-kmsg')
        said = told()
        check(said == [('ok', english.get(31784, '') % 3)], f'copies: a log that cannot be read: said with the count ({said})')

    # ---- a factory reset that could not be made (9791)
    RS = 31785
    for lang in ('en_gb', 'es_es', 'es_ar', 'es_mx'):
        p = os.path.join(ADDON, 'resources', 'language', f'resource.language.{lang}', 'strings.po')
        e = po_entries(p)
        ok = len(e.get(RS, [])) == 1
        if ok and lang == 'en_gb':
            english[RS] = unescape(e[RS][0][0])
            ok = e[RS][0][1] == ''
        elif ok:
            ok = unescape(e[RS][0][0]) == english.get(RS) and bool(e[RS][0][1])
        check(ok, f'reset: {lang}: its string (31785), once, translated')
    check('HADES_RESET_RESULT="reset: failed ($why)"' in init and
          '[ -n "$HADES_RESET_RESULT" ] && hades_request_result "$HADES_RESET_RESULT"' in init,
          'reset: the init leaves "reset: failed (...)" in the results where its hard reset could not be made')
    os.makedirs(R, exist_ok=True)
    put(s.SEAL_START, 'sealed\n')
    put(os.path.join(R, 'result'), 'reset: failed (mke2fs failed: mke2fs: the device is busy)\n')
    NOTIFY.clear()
    Dialog.calls.clear()
    s.tell_seal()
    check(NOTIFY == [text(RS)] and not Dialog.calls and not os.path.exists(os.path.join(R, 'result')),
          f'reset: alone: a notice of its own, then the line goes ({NOTIFY})')
    put(os.path.join(R, 'result'), 'unseal once: not allowed (no press)\nreset: failed (not all of the settings could be removed)\n')
    NOTIFY.clear()
    s.tell_seal()
    got = Dialog.calls[0][1] if Dialog.calls and Dialog.calls[0][0] == 'ok' else ''
    check(text(31641) in got and text(RS) in got and text(31649) not in got and not NOTIFY,
          f'reset: with another result: together, and not as a request that could not be made ({got!r})')
finally:
    shutil.rmtree(work, ignore_errors=True)
finish()
