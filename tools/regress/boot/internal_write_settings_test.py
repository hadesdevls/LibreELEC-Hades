# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Exercise write access to internal partitions in the LibreELEC settings add-on (LibreELEC-settings-9540).
# Check the English strings and three Spanish translations, the length of each notice and the name of
# the switch (it says "read-only" while no partition has write access), the second list of System > Internal disks >
# Partitions (offered only for a partition that the first list shows and that the script says can have it, never for
# "others"; preselected as it is; a partition that did not have it asks first, with no as the answer of a question that
# something else closes; one that is not connected can only keep it or lose it; a cancel changes nothing), the reason
# beside a partition that was mounted read-only in this start, and the notice at the start of Kodi (one partition by its
# label, several by their number). Also the contract with /usr/lib/udevil/internal-mount: the folder of its marks, their
# reasons and their two lines. modules/system.py of the add-on is imported with stand-ins for Kodi (xbmc, xbmcgui, oe,
# log, hostname, timezone, os_tools); internal-partitions is a stand-in method that prints a list and keeps what is saved.
# usage: internal_write_settings_test.py <the add-on: its folder with resources/> <internal-mount of the tree>
import inspect
import os
import re
import runpy
import shutil
import struct
import sys
import tempfile
import types

ADDON = sys.argv[1]
HELPER = sys.argv[2]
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
IDS = list(range(31750, 31760))
REASONS = (31756, 31757, 31758, 31759)
CHANGED = (32923, 33131)


def po_entries(path):
    text = open(path, encoding='utf-8').read()
    out = {}
    for m in re.finditer(r'^msgctxt "#(\d+)"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"$', text, re.M):
        out.setdefault(int(m.group(1)), []).append((m.group(2), m.group(3)))
    return out


def unescape(s):
    return s.replace('\\"', '"').replace('\\\\', '\\')


def placeholders(s):
    return sorted(re.findall(r'%[sd]', s))


english = {}
for lang in ('en_gb', 'es_es', 'es_ar', 'es_mx'):
    p = os.path.join(ADDON, 'resources', 'language', f'resource.language.{lang}', 'strings.po')
    entries = po_entries(p) if os.path.exists(p) else {}
    ok = all(len(entries.get(n, [])) == 1 for n in IDS + list(CHANGED))
    check(ok, f'{lang}: the strings 31750 to 31759, 32923 and 33131, once each')
    if not ok:
        continue
    if lang == 'en_gb':
        english = {n: unescape(v[0][0]) for n, v in entries.items() if len(v) == 1}
        check(all(entries[n][0][1] == '' for n in IDS + list(CHANGED)), 'en_gb: English in msgid, msgstr empty')
        shown = english
    else:
        check(all(unescape(entries[n][0][0]) == english.get(n) for n in IDS + list(CHANGED)),
              f'{lang}: the msgids are the English ones')
        check(all(entries[n][0][1] for n in IDS + list(CHANGED)), f'{lang}: every one translated')
        shown = {n: unescape(entries[n][0][1]) for n in IDS + list(CHANGED)}
    check(all(placeholders(shown[n]) == placeholders(english.get(n, '')) for n in IDS + list(CHANGED)),
          f'{lang}: the same %s and %d as in English')
    long = [n for n in REASONS if len(shown[n]) > 64]
    check(not long, f'{lang}: each reason fits a notice, 64 characters ({long or "all"})')
check(placeholders(english.get(31752, '')) == ['%s'] and placeholders(english.get(31753, '')) == ['%s', '%s'] and
      placeholders(english.get(31754, '')) == ['%s'] and placeholders(english.get(31755, '')) == ['%d'],
      'en_gb: the question names the partitions, the second list adds the reason, the notices their label or number')
check('write access' in english.get(32923, '') and 'password' in english.get(33131, '') and
      'read-only' in english.get(33131, ''), 'en_gb: the help says what write access is, and that sharing asks a password')
if fails:
    finish()


# ---- stand-ins for Kodi
class Dialog:
    calls = []
    answers = []

    def multiselect(self, heading, options, preselect=None):
        TRACE.append(('dialog', 'visibility list' if not Dialog.calls else 'write access list'))
        Dialog.calls.append(('multiselect', heading, list(options), sorted(preselect or [])))
        return Dialog.answers.pop(0)

    def yesno(self, heading, text, **kw):
        TRACE.append(('dialog', 'write confirmation'))
        Dialog.calls.append(('yesno', heading, text, kw))
        return Dialog.answers.pop(0)

    def ok(self, heading, text):
        Dialog.calls.append(('ok', heading, text))


LOG = []
TRACE = []
NOTIFY = []
ABORT = []


def text(n):
    return english.get(n, f's{n}')


def notify(title, message, icon='icon'):
    if NOTIFY_FAILS:
        raise OSError('no notice')
    NOTIFY.append((title, message))


NOTIFY_FAILS = []
log = types.SimpleNamespace(INFO=1, WARNING=2, ERROR=3, DEBUG=0, log=lambda m, l=1: LOG.append((l, m)),
                            log_function=lambda *a, **k: (lambda f: f))
xbmc = types.SimpleNamespace(getLocalizedString=lambda n: f'k{n}', executebuiltin=lambda s: None, Monitor=object)
xbmcgui = types.SimpleNamespace(Dialog=Dialog, Window=object, DialogProgress=object, DialogProgressBG=object,
                                DLG_YESNO_YES_BTN=11, DLG_YESNO_NO_BTN=10, ListItem=object)
oe = types.SimpleNamespace(_=text, notify=notify, read_setting=lambda *a: None, write_setting=lambda *a: None,
                           xbmcm=types.SimpleNamespace(abortRequested=lambda: ABORT.pop(0) if ABORT else False),
                           winOeMain=None)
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
missing = [m for m in ('choose_writable_partitions', 'internal_read_only_reasons', 'read_only_reason',
                       'tell_internal_read_only') if not hasattr(S, m)]
check(not missing, f'system.py has what 9540 adds ({missing or "all"})')
check(defaults.system.get('INTERNAL_READ_ONLY') == '/run/hades/internal-read-only',
      'defaults: INTERNAL_READ_ONLY is the folder of the marks')
if fails:
    finish()

# ---- the contract with internal-mount: where it leaves the marks, their reasons, their two lines
src = open(HELPER, encoding='utf-8').read()
m = re.search(r"^MARKS = '([^']*)'$", src, re.M)
check(m is not None and m.group(1) == defaults.system['INTERNAL_READ_ONLY'],
      f'internal-mount leaves its marks where the add-on reads them ({m.group(1) if m else "no MARKS"})')
said = set(re.findall(r"mark\(name, '([a-z]+)'", src)) | set(re.findall(r"return '([a-z]+)', ", src))
check(said == {'windows', 'errors', 'linux', 'other'}, f'internal-mount gives the four reasons that the add-on knows ({sorted(said)})')
check("f.write(f'{reason}\\n{label}\\n')" in src, 'internal-mount writes the reason, then the label')


# Turn the same bytes that internal-mount checks into a reason for the notice.
# The MFT and its two records are synthetic. Only an anonymous memory file is used.
def ntfs_reasons():
    read_volume = runpy.run_path(HELPER)['check_ntfs']
    image = bytearray(6144)
    image[3:11] = b'NTFS    '
    struct.pack_into('<HB', image, 11, 512, 2)
    struct.pack_into('<Q', image, 48, 1)
    image[64] = 1  # one 1024-byte cluster per MFT record

    def record(number, kind, length):
        offset = (1 + number) * 1024
        struct.pack_into('<4sHH', image, offset, b'FILE', 48, 3)
        struct.pack_into('<H', image, offset + 20, 56)
        struct.pack_into('<I', image, offset + 24, 56 + length + 8)
        attr = offset + 56
        struct.pack_into('<II', image, attr, kind, length)
        struct.pack_into('<I', image, attr + length, 0xffffffff)
        return attr

    # The unnamed data runs of $MFT and $LogFile start at clusters 1 and 5.
    for number, first, count in ((0, 1, 4), (2, 5, 1)):
        attr = record(number, 0x80, 72)
        image[attr + 8] = 1
        struct.pack_into('<H', image, attr + 32, 64)
        struct.pack_into('<Q', image, attr + 48, count * 1024)
        image[attr + 64:attr + 68] = bytes((0x11, count, first, 0))
    volume = record(3, 0x70, 40)
    struct.pack_into('<IH', image, volume + 16, 12, 24)
    image[5120:] = b'\xff' * 1024  # empty journal

    fd = os.memfd_create('ntfs-volume')
    try:
        if os.write(fd, image) != len(image):
            raise OSError("incomplete NTFS fixture")
        reasons = {}
        for flags in (0, 8, 16, 24, 1, 0x81, 0x8000, 2, 4, 32, 0x4000, 0x40, 0x80, 0x100, 0x2080):
            if os.pwrite(fd, struct.pack('<H', flags), volume + 24 + 10) != 2:
                raise OSError("incomplete NTFS flags")
            reasons[flags] = read_volume(fd)
        # Reset the flags and distinguish a readable journal left open from
        # one whose state cannot be determined.
        if os.pwrite(fd, b'\0\0', volume + 34) != 2:
            raise OSError("incomplete NTFS flags")
        journal = bytearray(1024)
        for state in ('invalid', 'unknown', 'windows 8', 'open', 'closed'):
            if state != 'invalid':
                struct.pack_into('<4sHH', journal, 0, b'RSTR', 48, 3)
                struct.pack_into('<IIHhh', journal, 16, 1024, 1024, 64,
                                 *{'unknown': (1, 2), 'windows 8': (0, 2)}.get(state, (1, 1)))
                struct.pack_into('<H', journal, 64 + 14, 2 if state == 'closed' else 0)
            if os.pwrite(fd, journal, 5120) != len(journal):
                raise OSError("incomplete NTFS journal")
            reasons[state] = read_volume(fd)
        return reasons
    finally:
        os.close(fd)


reasons = ntfs_reasons()
check(all(reasons[f] is None for f in (0, 8, 16, 24)), 'NTFS: an empty journal and no blocking flags')
check(all(reasons[f] == ('errors', 'the volume is marked dirty') for f in (1, 0x81)),
      'NTFS: report the dirty bit even alongside an unrecognized flag')
check(reasons[0x8000] == ('other', 'the volume was modified by chkdsk'), 'NTFS: chkdsk alone cannot prove a power loss')
for flags in (2, 4, 32, 0x4000, 0x40, 0x80, 0x100, 0x2080):
    check(reasons[flags] == ('other', f'the volume has flags 0x{flags:04x}'),
          f'NTFS: keep 0x{flags:04x} read-only without guessing how Windows shut down')
check(reasons['invalid'][0] == reasons['unknown'][0] == 'other', 'NTFS: journal status unavailable')
check(reasons['open'][0] == 'windows' and reasons['closed'] is None, 'NTFS: journal left open vs. closed')
check(reasons['windows 8'][0] == 'windows', 'NTFS: a journal of version 2.0 is one that Windows did not close '
      f'({reasons["windows 8"]})')

if fails:
    finish()

s = S(None)
st = s.struct['disks']['settings']
check(st['internal_disks'].get('name') == 32922 and st['internal_disks'].get('InfoText') == 32923 and
      st['internal_partitions'].get('InfoText') == 33131, 'the switch is "read-only" until the list says otherwise')
check('self.tell_internal_read_only()' in inspect.getsource(S.start_service), 'the start of the service tells')

work = tempfile.mkdtemp(prefix='internal-write-settings-')
try:
    there = os.path.join(work, 'there')
    open(there, 'w').close()
    marks = os.path.join(work, 'marks')
    os.makedirs(marks)

    # ---- the name of the switch
    asked = []
    WRITABLE = []

    def partitions_writable(command, data=None):
        asked.append(command)
        return WRITABLE[0]

    s.INTERNAL_DISKS = there
    s.INTERNAL_PARTITIONS = there
    s.INTERNAL_DISK_CHOICE = None
    s.internal_disks = lambda *a: (0, ['on'])
    s.internal_partitions = partitions_writable
    for shown, answer, want, name in ((True, (0, ['yes']), 31750, 'shown, a partition with write access'),
                                      (True, (0, ['no']), 32922, 'shown, none with write access'),
                                      (True, (3, []), 32922, 'shown, the script fails'),
                                      (False, (0, ['yes']), 32922, 'not shown')):
        asked.clear()
        WRITABLE[:] = [answer]
        s.internal_disks_drawn_on = lambda status, words, shown=shown: shown
        s.load_internal_disks()
        check(st['internal_disks']['name'] == want and asked == (['writable'] if shown else []),
              f'the switch, {name}: {text(st["internal_disks"]["name"])!r} (asked {asked})')
    s.INTERNAL_PARTITIONS = os.path.join(work, 'none')
    asked.clear()
    s.internal_disks_drawn_on = lambda status, words: True
    s.load_internal_disks()
    check(st['internal_disks']['name'] == 32922 and asked == [], 'the switch, a system without internal-partitions: read-only')
    s.INTERNAL_PARTITIONS = there

    # ---- the marks of internal-mount
    def put_mark(name, body):
        with open(os.path.join(marks, name), 'w', newline='') as f:
            f.write(body)

    s.INTERNAL_READ_ONLY = None
    check(s.internal_read_only_reasons() == {}, 'marks: none without INTERNAL_READ_ONLY')
    s.INTERNAL_READ_ONLY = os.path.join(work, 'no-folder')
    check(s.internal_read_only_reasons() == {}, 'marks: none without their folder')
    s.INTERNAL_READ_ONLY = marks
    put_mark('sdb2', 'windows\nGames\n')
    put_mark('sdc1', 'errors\nA "label" with \\ and \x07 bell, and much longer than forty characters\n')
    put_mark('sdd1', '')
    put_mark('.sde1.new', 'other\nhalf written\n')
    r = s.internal_read_only_reasons()
    check(r.get('sdb2') == ('windows', 'Games'), f'marks: reason and label ({r.get("sdb2")})')
    lab = r.get('sdc1', ('', ''))[1]
    check(len(lab) <= 40 and '"' not in lab and '\\' not in lab and all(c.isprintable() for c in lab) and
          lab.startswith('A label with  and  bell'), f'marks: a label without quotes, backslashes or control characters, at most 40 ({lab!r})')
    check(r.get('sdd1') == ('', 'sdd1') and '.sde1.new' not in r and len(r) == 3,
          'marks: an empty one goes by its device, a half-written one is not read')
    for reason, n in (('windows', 31756), ('errors', 31757), ('linux', 31758), ('other', 31759), ('', 31759),
                      ('new', 31759)):
        check(s.read_only_reason(reason) == text(n), f'the reason {reason!r} in words: {text(n)!r}')

    # ---- the notice at the start of Kodi
    for name in os.listdir(marks):
        os.remove(os.path.join(marks, name))
    NOTIFY.clear()
    s.tell_internal_read_only()
    check(NOTIFY == [], 'notice: none without a mark')
    put_mark('sdb2', 'windows\nGames\n')
    s.tell_internal_read_only()
    check(NOTIFY == [(text(31754) % 'Games', text(31756))], f'notice: one, by its label, with why ({NOTIFY})')
    put_mark('sdc1', 'linux\nData\n')
    NOTIFY.clear()
    s.tell_internal_read_only()
    check(NOTIFY == [(text(32921), text(31755) % 2)], f'notice: several, by their number ({NOTIFY})')
    NOTIFY.clear()
    NOTIFY_FAILS.append(1)
    LOG.clear()
    s.tell_internal_read_only()
    NOTIFY_FAILS.clear()
    check(any(l == log.ERROR for l, m in LOG), 'notice: a failure goes to the log of Kodi, and the service goes on')
    for name in os.listdir(marks):
        os.remove(os.path.join(marks, name))

    # ---- the lists of System > Internal disks > Internal partitions that are shown
    LIST = ['start shows', 'list ok', 'others hidden',
            'here shown id=yes wwn= serial=S1 part=P1 dev=sda1 size=1000000000000 type=ntfs label=Data model=M '
            'short=SER1 number=1 write=yes',
            'here writable id=yes wwn= serial=S1 part=P2 dev=sda2 size=500000000000 type=ntfs label=Games model=M '
            'short=SER1 number=2 write=yes',
            'here shown id=yes wwn= serial=S1 part=P3 dev=sda3 size=100000000000 type=xfs label=Lin model=M '
            'short=SER1 number=3 write=no',
            'here hidden id=yes wwn= serial=S1 part=P4 dev=sda4 size=100000000000 type=ext4 label=Hid model=M '
            'short=SER1 number=4 write=yes',
            'gone writable wwn= serial=S2 part=Q1 desc=Old%20one',
            'gone shown wwn= serial=S2 part=Q2 desc=Older']
    SAVED = []

    def partitions(command, data=None):
        if command == 'list':
            return 0, list(LIST)
        if command == 'save':
            SAVED.append(data)
            return 0, []
        return 1, []

    s.internal_partitions = partitions
    told_text = [s.partition_text(s.partition_fields(LIST[i])) for i in (3, 4, 5, 6)]
    gone_text = [text(33137) % 'Old one', text(33137) % 'Older']

    def run(answers, abort=()):
        Dialog.calls.clear()
        Dialog.answers[:] = list(answers)
        ABORT[:] = list(abort)
        SAVED.clear()
        NOTIFY.clear()
        # Include the actual call between the two messages. Accept no device
        # name, selection or other data in place of a fixed diagnostic.
        TRACE.clear()
        save_log = log.log
        log.log = lambda text, level: TRACE.append((level, text))
        try:
            s.choose_internal_partitions()
        finally:
            log.log = save_log
        expected = []
        for stage in ('visibility list', 'write access list', 'write confirmation')[:len(Dialog.calls)]:
            expected.extend(((log.INFO, 'internal-partitions: requesting ' + stage),
                             ('dialog', stage),
                             (log.INFO, 'internal-partitions: returned from ' + stage)))
        check(TRACE == expected, f'partition dialogs: fixed messages around {len(Dialog.calls)} calls')
        saved = [(line.split(' ')[0], (re.findall(r' part=(\S*)', line) or [''])[0]) for line in SAVED[0].splitlines()] \
            if SAVED else None
        return saved, list(Dialog.calls)

    def states(saved):
        return [st_ for st_, part in saved] if saved else saved

    # The reason seen by the user must agree in the notice and the second list.
    put_mark('sda2', reasons[0x80][0] + '\nGames\n')
    NOTIFY.clear()
    s.tell_internal_read_only()
    check(NOTIFY == [(text(31754) % 'Games', text(31759))], 'NTFS: no shutdown diagnosis for 0x0080 at startup')
    saved, calls = run([[2, 5], None])
    expected = [text(31753) % (told_text[1], text(31759)), gone_text[0]]
    check(saved is None and len(calls) == 2 and calls[1][2] == expected and calls[1][3] == [0, 1],
          'NTFS: the second list shows the same reason and keeps the selection')
    os.remove(os.path.join(marks, 'sda2'))

    # a: the first list as it is: the others line and every partition, with what each one has now
    saved, calls = run([None])
    check(calls[0][0] == 'multiselect' and calls[0][2] == [text(33132)] + told_text + gone_text and
          calls[0][3] == [1, 2, 3, 5, 6], f'a the first list: every partition, preselected as it is ({calls[0][3]})')
    check(saved is None and len(calls) == 1, 'a cancel the first list: nothing asked, nothing saved')

    # b: the second list: only what is shown and can have it (not sda3, XFS), and the one not connected that has it
    put_mark('sda2', 'windows\nGames\n')
    put_mark('sda1', 'errors\nData\n')
    saved, calls = run([[1, 2, 3, 4, 5, 6], None])
    second = calls[1] if len(calls) > 1 else ('', '', [], [])
    check(second[0] == 'multiselect' and second[1] == text(31751) and
          second[2] == [told_text[0], text(31753) % (told_text[1], text(31756)), told_text[3], gone_text[0]] and
          second[3] == [1, 3], f'b the second list: sda1, sda2 with why it is read-only, sda4 and the one not connected ({second[2:]})')
    check(saved is None, 'b cancel the second list: nothing saved')
    for name in os.listdir(marks):
        os.remove(os.path.join(marks, name))

    saved, calls = run([[1, 2, 3, 4, 5, 6], [1, 3]])
    check(states(saved) == ['others', 'shown', 'writable', 'shown', 'shown', 'writable', 'shown'] and
          [c[0] for c in calls] == ['multiselect', 'multiselect'] and NOTIFY == [(text(32921), text(33142))],
          f'b the same again: no question, saved as it was, with sda4 now shown ({states(saved)})')

    # c: write access for sda1, taken from the one not connected: asked first, no by default
    saved, calls = run([[1, 2, 3, 4, 5, 6], [0, 1], False])
    q = calls[2] if len(calls) > 2 else ('', '', '', {})
    check(q[0] == 'yesno' and q[1] == text(31751) and q[2] == text(31752) % 'Data' and
          q[3].get('defaultbutton') == xbmcgui.DLG_YESNO_NO_BTN, f'c a new one: asked, by its label, no by default ({q[2][:60]}...)')
    check(saved is None, 'c no (or the question closed by something else): nothing saved')
    saved, calls = run([[1, 2, 3, 4, 5, 6], [0, 1], True])
    check(states(saved) == ['others', 'writable', 'writable', 'shown', 'shown', 'shown', 'shown'],
          f'c yes: sda1 and sda2 with write access, the one not connected without ({states(saved)})')
    saved, calls = run([[1, 2, 3, 4, 5, 6], [0, 1], True], abort=[False, False, True])
    check(saved is None, 'c Kodi closing during the question: nothing saved')
    saved, calls = run([[1, 2, 3, 4, 5, 6], [1, 3]], abort=[False, True])
    check(saved is None, 'c Kodi closing during the second list: nothing saved')

    # d: a partition with write access that the first list no longer shows is hidden, and not offered
    saved, calls = run([[1, 3, 4, 5, 6], [2]])
    second = calls[1] if len(calls) > 1 else ('', '', [], [])
    check(second[2] == [told_text[0], told_text[3], gone_text[0]] and second[3] == [2] and
          states(saved) == ['others', 'shown', 'hidden', 'shown', 'shown', 'writable', 'shown'],
          f'd sda2 not chosen: hidden, not in the second list ({states(saved)})')

    # e: nothing that can have it is shown: no second list; the others never have it
    saved, calls = run([[0, 3]])
    check(len(calls) == 1 and SAVED and SAVED[0].splitlines()[0] == 'others shown' and
          states(saved) == ['others', 'hidden', 'hidden', 'shown', 'hidden', 'hidden', 'hidden'],
          f'e only the others and sda3 (XFS): no second list, the others shown, nothing with write access ({states(saved)})')
finally:
    shutil.rmtree(work)
finish()
