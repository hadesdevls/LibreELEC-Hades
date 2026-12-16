# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Test of the copy of the settings that a restore keeps first, so that the restore can be undone (2.0,
# LibreELEC-settings-9612 and scripts/backup-restore): LibreELEC's restore, run as at the start that restores (as root,
# from /, on a /storage of its own), with the client of the add-on (hades_update.restore_copy): the settings of the copy
# put in place, and those of before kept, the owner only, outside the share of the network, with the state of the
# updates and without the thumbnails nor the key slot; a restore of that copy that puts them back and keeps the ones it
# replaces in turn; the RESTORE_KEEP newest kept; without room, the restore that goes on, without a copy, and says so;
# a copy that cannot be read, said. Then Settings > LibreELEC > System > Backup: Undo the last restore, the question
# before a restore that could not be undone (with no preselected), what the next start of Kodi says once
# (modules/system.py and modules/updates.py with stand-ins for Kodi), and the strings in the four languages.
# It runs with the Python of an image: run-update.sh runs it inside the system tree of a build folder, with this folder
# as /storage.
# usage: python3 -I restore_test.py <the add-on folder> <backup-restore>
# Each check prints "ok: ..." or "FAIL: ..."; the last line is "ALL PASSED" or "FAILED: <n> checks".
import importlib.machinery
import importlib.util
import os
import re
import shutil
import stat
import sys
import tarfile
import types

ADDON, SCRIPT = sys.argv[1], sys.argv[2]
LIB = os.path.join(ADDON, 'resources', 'lib')
S = '/storage'
FAILS = []


def check(name, cond, why=''):
    print(f'ok: {name}' if cond else f'FAIL: {name}: {why}')
    if not cond:
        FAILS.append(name)


def finish():
    print('ALL PASSED' if not FAILS else f'FAILED: {len(FAILS)} checks')
    sys.exit(0 if not FAILS else 1)


# ---- the strings
IDS = [31620, 31630, 31635, 31636, 31637, 31638, 31639]


def po_entries(path):
    text = open(path, encoding='utf-8').read()
    out = {}
    for m in re.finditer(r'^msgctxt "#(\d+)"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"$', text, re.M):
        out.setdefault(int(m.group(1)), []).append((m.group(2), m.group(3)))
    return out


english = {}
for lang in ('en_gb', 'es_es', 'es_ar', 'es_mx'):
    entries = po_entries(os.path.join(ADDON, 'resources', 'language', f'resource.language.{lang}', 'strings.po'))
    ok = all(len(entries.get(n, [])) == 1 for n in IDS)
    check(f'{lang}: the strings of undoing a restore, once each', ok)
    if not ok:
        continue
    if lang == 'en_gb':
        english = {n: entries[n][0][0] for n in IDS}
        check('en_gb: English in msgid, msgstr empty', all(entries[n][0][1] == '' for n in IDS))
        continue
    check(f'{lang}: the msgids are the English ones', all(entries[n][0][0] == english.get(n) for n in IDS))
    check(f'{lang}: every one translated', all(entries[n][0][1] for n in IDS))
    check(f'{lang}: the same placeholders as the English', all(
        sorted(re.findall(r'%[sd]', entries[n][0][1])) == sorted(re.findall(r'%[sd]', entries[n][0][0])) for n in IDS))
if english:
    check('en_gb: the way back is named where the screen has it', 'System > Backup > Undo the last restore' in
          english[31630] and english[31635] == 'Undo the last restore')

# ---- the client of the add-on: before the script's own path to the add-on of the image
sys.path.insert(0, LIB)
try:
    import hades_update
except Exception as e:  # noqa: BLE001 (said, and the test stops)
    check('the client of the add-on imports', False, repr(e))
    finish()
missing = [n for n in ('restore_copy', 'restore_copies', 'restore_copy_missing', 'RESTORE_NOTE_NAME', 'RESTORE_KEEP')
           if not hasattr(hades_update, n)]
check('the client has the copy before a restore', not missing, f'missing {missing}')
check('the copy before a restore keeps the state of the updates, not the thumbnails',
      not missing and hades_update.STATE_DIR not in hades_update.RESTORE_SKIP and
      '/storage/.kodi/userdata/Thumbnails' in hades_update.RESTORE_SKIP)

SLOT = 'hades-secureboot-slot 1\n-----BEGIN PRIVATE KEY-----\nTESTKEYTESTKEY\n-----END PRIVATE KEY-----\n'
TRUST = os.path.join(S, '.hades-update')
FOLDER = os.path.join(TRUST, 'backups')
NOTE = os.path.join(TRUST, 'last-restore-copy')


def put(rel, data, mode=None):
    path = os.path.join(S, rel)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w') as f:
        f.write(data)
    if mode is not None:
        os.chmod(path, mode)


def read(rel):
    try:
        with open(os.path.join(S, rel)) as f:
            return f.read()
    except OSError:
        return None


SETTINGS = ('.kodi', '.config', '.cache', '.ssh')


def settings(tag):
    '''The settings of a system, each file marked with tag.'''
    for d in SETTINGS:
        shutil.rmtree(os.path.join(S, d), ignore_errors=True)
    put('.kodi/userdata/guisettings.xml', f'<settings>{tag}</settings>')
    put('.kodi/userdata/Thumbnails/0/thumb.jpg', 'a thumbnail')
    put('.kodi/addons/plugin.video.test/addon.xml', f'<addon>{tag}</addon>')
    put('.config/autostart.sh', f'# {tag}\n')
    put('.cache/hades-update/manual-updates', f'signed {tag}\n')
    put('.cache/other', tag)
    put('.ssh/authorized_keys', f'key {tag}\n', 0o600)


def backup_of_now(path):
    '''A backup as System > Backup makes it (system.py do_backup: the folders, a tar.zst in GNU format).'''
    with tarfile.open(path, mode='w:zst', level=3, format=tarfile.GNU_FORMAT) as tar:
        for d in ('/storage/.kodi', '/storage/.config', '/storage/.cache', '/storage/.ssh'):
            tar.add(d)


def names_in(path):
    with tarfile.open(path, 'r:*') as tar:
        return {m.name: (tar.extractfile(m).read().decode() if m.isreg() else None) for m in tar}


def tag_now():
    return read('.kodi/userdata/guisettings.xml')


def restore_of(copy):
    '''Where LibreELEC's restore takes a copy at the next start (system.py do_restore: /storage/.restore, made anew).'''
    shutil.rmtree(os.path.join(S, '.restore'), ignore_errors=True)
    os.makedirs(os.path.join(S, '.restore'))
    shutil.copyfile(copy, os.path.join(S, '.restore', os.path.basename(copy)))


# the start that restores: backup-restore, with what restarts the system stood in for
br = types.ModuleType('backup_restore')
br.__file__ = SCRIPT
exec(compile(open(SCRIPT, encoding='utf-8').read(), SCRIPT, 'exec'), br.__dict__)
RESTARTS = []
br.countdown_and_reboot = lambda seconds: RESTARTS.append(seconds)
# (the time in the name of each copy: one restart apart, as at real starts)
CLOCK = iter(range(1765000000, 1765100000, 600))
if not missing:
    _restore_copy = hades_update.restore_copy
    hades_update.restore_copy = lambda f, **k: _restore_copy(f, now=next(CLOCK), **k)


def start_that_restores():
    os.chdir('/')
    br.restore_backup()


put('.hades-secureboot/key', SLOT, 0o600)
os.makedirs(os.path.join(S, 'backup'), exist_ok=True)
settings('B')
backup_of_now(os.path.join(S, 'backup', 'B.tar.zst'))
settings('A')

# ---- a restore: B in place, A kept
restore_of(os.path.join(S, 'backup', 'B.tar.zst'))
start_that_restores()
check('the restore puts the settings of the copy in place', tag_now() == '<settings>B</settings>', tag_now())
check('and restarts, its copy taken away', RESTARTS == [5] and not os.listdir(os.path.join(S, '.restore')),
      f'{RESTARTS} {os.listdir(os.path.join(S, ".restore"))}')
copies = hades_update.restore_copies(FOLDER) if not missing else []
check('a copy of the settings of before is kept', len(copies) == 1, f'{copies}')
if copies:
    first = copies[0][0]
    check('in the folder that no share serves, the owner only',
          os.path.dirname(first) == FOLDER and stat.S_IMODE(os.stat(FOLDER).st_mode) == 0o700 and
          stat.S_IMODE(os.stat(first).st_mode) == 0o600,
          f'{first} {oct(os.stat(FOLDER).st_mode)} {oct(os.stat(first).st_mode)}')
    held = names_in(first)
    check('it holds the settings of before',
          held.get('storage/.kodi/userdata/guisettings.xml') == '<settings>A</settings>' and
          held.get('storage/.config/autostart.sh') == '# A\n' and held.get('storage/.ssh/authorized_keys') == 'key A\n'
          and held.get('storage/.kodi/addons/plugin.video.test/addon.xml') == '<addon>A</addon>',
          f'{sorted(held)}')
    check('with the state of the updates', held.get('storage/.cache/hades-update/manual-updates') == 'signed A\n')
    check('without the thumbnails, the key slot, the restore or the copies',
          not any('Thumbnails' in n or '.hades-secureboot' in n or '.restore' in n or '.hades-update' in n
                  for n in held), f'{sorted(held)}')
note = hades_update.last_backup(NOTE)
check('what it came to is kept for Kodi, outside what the restore removes',
      note is not None and note[0] == hades_update.MADE and copies and note[1] == os.path.basename(copies[0][0]),
      f'{note}')
check('the key slot is as it was', read('.hades-secureboot/key') == SLOT)

# ---- the restore undone: the copy of before restored, as Undo the last restore puts it in place
if copies:
    restore_of(first)
    start_that_restores()
    check('undone: the settings of before are back', tag_now() == '<settings>A</settings>' and
          read('.config/autostart.sh') == '# A\n' and read('.cache/other') == 'A' and
          read('.cache/hades-update/manual-updates') == 'signed A\n' and read('.ssh/authorized_keys') == 'key A\n',
          f'{tag_now()} {read(".config/autostart.sh")!r}')
    copies = hades_update.restore_copies(FOLDER)
    check('and the settings that it replaced are kept in turn', len(copies) == 2 and names_in(copies[0][0]).get(
        'storage/.kodi/userdata/guisettings.xml') == '<settings>B</settings>' and copies[1][0] == first, f'{copies}')
    restore_of(os.path.join(S, 'backup', 'B.tar.zst'))
    start_that_restores()
    copies = hades_update.restore_copies(FOLDER)
    check(f'the {hades_update.RESTORE_KEEP} newest copies are kept', len(copies) == hades_update.RESTORE_KEEP and
          first not in [c[0] for c in copies], f'{copies}')
    others = [n for n in os.listdir(FOLDER) if not hades_update.RESTORE_COPY_NAME.fullmatch(n)]
    check('nothing else in the folder of the copies', others == [], f'{others}')

# ---- without room: the restore goes on, without a copy, and says so
real_statvfs = os.statvfs


def small(path):
    st = real_statvfs(path)
    return types.SimpleNamespace(f_bavail=10, f_frsize=1024 * 1024, f_bsize=st.f_bsize, f_blocks=st.f_blocks)


if not missing:
    before = hades_update.restore_copies(FOLDER)
    settings('C')
    restore_of(os.path.join(S, 'backup', 'B.tar.zst'))
    os.statvfs = small
    try:
        missing_mb = hades_update.restore_copy_missing(os.path.join(S, '.restore', 'B.tar.zst'), FOLDER)
        start_that_restores()
    finally:
        os.statvfs = real_statvfs
    check('without room, the add-on is told how many MB are missing',
          missing_mb >= hades_update.RESTORE_FLOOR // 1024 ** 2 - 10, f'{missing_mb}')
    check('without room, the restore goes on', tag_now() == '<settings>B</settings>', tag_now())
    check('without room, no copy is made', hades_update.restore_copies(FOLDER) == before)
    note = hades_update.last_backup(NOTE)
    check('without room, what it came to is kept for Kodi', note is not None and note[0] == hades_update.SKIPPED and
          note[1].isdigit(), f'{note}')
    check('with room, nothing is missing',
          hades_update.restore_copy_missing(os.path.join(S, 'backup', 'B.tar.zst'), FOLDER) == 0)
    put('backup/bad.tar.zst', 'not a tar')
    what, detail = _restore_copy(os.path.join(S, 'backup', 'bad.tar.zst'), folder=FOLDER)
    note = hades_update.last_backup(NOTE)
    check('a copy that cannot be read: no copy, and said', what == hades_update.FAILED and note is not None and
          note[0] == hades_update.FAILED and hades_update.restore_copies(FOLDER) == before, f'{what} {detail} {note}')


# ---- the settings add-on, with stand-ins for Kodi (its own modules first again: the script put the add-on of the image
# before them)
for p in [x for x in sys.path if x == getattr(br, 'HADES_LIB', None)]:
    sys.path.remove(p)
sys.path.insert(0, LIB)
SHOWN, ANSWERS, RAN = [], [], []


class Dialog:
    def yesno(self, h, t, defaultbutton=None, **kw):
        SHOWN.append(('yesno', t, defaultbutton))
        return ANSWERS.pop(0)

    def ok(self, h, t):
        SHOWN.append(('ok', t))

    def notification(self, h, t, icon=None, ms=None):
        SHOWN.append(('notification', t))

    def browse(self, *a):
        return ANSWERS.pop(0)


class Player:
    def isPlaying(self):
        return False


def text(n):
    return english.get(n, f'<{n}>')


log = types.SimpleNamespace(DEBUG=0, INFO=1, WARNING=2, ERROR=3, log=lambda m, l=1: None,
                            log_function=lambda *a, **k: (lambda f: f))
xbmc = types.SimpleNamespace(Player=Player, getLocalizedString=lambda n: f'k{n}', executebuiltin=lambda s: None,
                             Monitor=object)
xbmcgui = types.SimpleNamespace(Dialog=Dialog, Window=object, DialogProgress=object, DialogProgressBG=object,
                                DLG_YESNO_YES_BTN=11, DLG_YESNO_NO_BTN=10, ListItem=object)


def copy_file(src, dst, silent=False):
    shutil.copyfile(src, dst)
    return dst


oe = types.SimpleNamespace(_=text, notify=lambda *a: None, read_setting=lambda *a: None, write_setting=lambda *a: None,
                           winOeMain=types.SimpleNamespace(close=lambda: RAN.append('close')),
                           xbmcm=types.SimpleNamespace(abortRequested=lambda: False, waitForAbort=lambda s: None),
                           reboot_counter=lambda seconds=10, title=' ': RAN.append('counter') or 1,
                           copy_file=copy_file, split_dialog_text=lambda t: [t, '', ''], dictModules={},
                           BUILDER_VERSION='2.0', VERSION='devel', ARCHITECTURE='Generic.x86_64', TEMP='/storage/tmp/')
for name, mod in (('xbmc', xbmc), ('xbmcgui', xbmcgui), ('log', log), ('oe', oe),
                  ('modules', types.SimpleNamespace(Module=object)), ('hostname', types.SimpleNamespace()),
                  ('timezone', types.SimpleNamespace()),
                  ('os_tools', types.SimpleNamespace(execute=lambda cmd, **k: RAN.append(cmd) or ''))):
    sys.modules[name] = mod
sys.path.insert(0, os.path.join(LIB, 'modules'))
try:
    import system
    import updates
except Exception as e:  # noqa: BLE001 (said, and the test stops)
    check('the modules of the add-on import', False, repr(e))
    finish()
U = updates.updates(None)
U.HADES_TRUST, U.HADES_RESTORE_DIR = TRUST, '/storage/.restore/'
oe.dictModules['updates'] = U
Y = system.system(None)
Y.RESTORE_DIR, Y.BACKUP_DESTINATION = '/storage/.restore/', '/storage/backup/'
entry = Y.struct['backup']['settings'].get('undo_restore', {})
check('System > Backup: Undo the last restore, after Restore', entry.get('name') == 31635 and
      entry.get('action') == 'do_undo_restore' and entry.get('InfoText') == 31636 and entry.get('order') == 3 and
      hasattr(Y, 'do_undo_restore'), f'{entry}')
if not hasattr(Y, 'do_undo_restore') or not hasattr(U, 'hades_undo_room'):
    finish()


def restore_dir():
    p = os.path.join(S, '.restore')
    return sorted(os.listdir(p)) if os.path.isdir(p) else None


# undo, and no to its question: nothing
copies = hades_update.restore_copies(FOLDER)
SHOWN.clear()
RAN.clear()
shutil.rmtree(os.path.join(S, '.restore'), ignore_errors=True)
ANSWERS[:] = [False]
Y.do_undo_restore()
s = copies[0][1] if copies else ''
when = f'{s[0:4]}-{s[4:6]}-{s[6:8]} {s[9:11]}:{s[11:13]} UTC'
check('undo: the time of the copy asked about, with no preselected',
      SHOWN == [('yesno', english.get(31637, '') % when, 10)], f'{SHOWN}')
check('undo, no: nothing put in place, no restart', restore_dir() is None and RAN == [], f'{restore_dir()} {RAN}')
# yes: the newest copy where the restore takes it, and the restart
SHOWN.clear()
RAN.clear()
ANSWERS[:] = [True]
Y.do_undo_restore()
check('undo, yes: the newest copy put where the restore takes it', copies and
      restore_dir() == [os.path.basename(copies[0][0])], f'{restore_dir()}')
check('undo, yes: the system restarts', RAN[-1:] == ['/usr/bin/systemctl --no-block reboot'], f'{RAN}')
# none kept: said
shutil.rmtree(os.path.join(S, '.restore'), ignore_errors=True)
kept = os.path.join(S, 'kept')
shutil.move(FOLDER, kept)
SHOWN.clear()
RAN.clear()
Y.do_undo_restore()
check('undo without a copy: said, nothing else', SHOWN == [('ok', english.get(31620))] and RAN == [] and
      restore_dir() is None, f'{SHOWN} {RAN}')
shutil.move(kept, FOLDER)

# System > Backup > Restore without room for the copy of now: a question with no preselected; no keeps nothing
SHOWN.clear()
RAN.clear()
os.statvfs = small
try:
    ANSWERS[:] = [os.path.join(S, 'backup', 'B.tar.zst'), False]
    Y.do_restore()
    asked = [x for x in SHOWN if x[0] == 'yesno']
    check('restore without room: asked first, with no preselected', asked[:1] == [(
        'yesno', english.get(31638, '') % hades_update.restore_copy_missing(
            os.path.join(S, 'backup', 'B.tar.zst'), FOLDER), 10)], f'{SHOWN}')
    check('restore without room, no: nothing left for the next start, no restart',
          restore_dir() is None and RAN == [], f'{restore_dir()} {RAN}')
    SHOWN.clear()
    ANSWERS[:] = [os.path.join(S, 'backup', 'B.tar.zst'), True, False]
    Y.do_restore()
    asked = [x[1] for x in SHOWN if x[0] == 'yesno']
    check('restore without room, yes: then LibreELEC\'s own question', len(asked) == 2 and asked[1] == '<32380>\n\n',
          f'{asked}')
finally:
    os.statvfs = real_statvfs
# with room: no question of this kind
SHOWN.clear()
ANSWERS[:] = [os.path.join(S, 'backup', 'B.tar.zst'), False]
Y.do_restore()
check('restore with room: only LibreELEC\'s question', [x[1] for x in SHOWN if x[0] == 'yesno'] == ['<32380>\n\n'],
      f'{SHOWN}')
# the copies before updates offered from Available Versions go through the same place (hades_put_restore)
shutil.rmtree(os.path.join(S, '.restore'), ignore_errors=True)
os.statvfs = small
try:
    SHOWN.clear()
    ANSWERS[:] = [False]
    put_ok = U.hades_put_restore(os.path.join(S, 'backup', 'B.tar.zst'))
finally:
    os.statvfs = real_statvfs
check('a copy put in place from Updates, without room and no: not put', put_ok is False and restore_dir() is None and
      [x[0] for x in SHOWN] == ['yesno'], f'{put_ok} {restore_dir()} {SHOWN}')

# ---- what the next start of Kodi says, once
for what, detail, said in ((hades_update.MADE, 'x.tar.zst', 31630), (hades_update.SKIPPED, '300', 31639),
                           (hades_update.FAILED, 'it could not be written', 31639)):
    with open(NOTE, 'w') as f:
        f.write(f'{hades_update.BACKUP_NOTE_FORMAT} {what} {detail}\n')
    SHOWN.clear()
    U.hades_restore_note = None
    U.hades_take_restore_note()
    first_time = U.hades_tell_result()
    again = U.hades_tell_result()
    check(f'Kodi says once what the copy before the last restore came to ({what})',
          first_time is True and SHOWN == [('notification', english.get(said))] and not os.path.exists(NOTE) and
          again is False, f'{first_time} {again} {SHOWN}')

finish()
