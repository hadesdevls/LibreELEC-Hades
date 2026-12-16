#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""restore_filter_test.py <backup-restore> <work folder>: the restore of a backup reads it through before anything is
changed (usr/lib/libreelec/backup-restore of LibreELEC-settings, 2.0).

A backup of every kind of entry that LibreELEC's backup writes (tar_add_folder: files of any mode and owner, symbolic
links that point anywhere, hard links to files of the backup, FIFOs, devices, empty folders, every name below
storage/, also as ./storage/ and /storage/) is let through whole. A backup that has entries that it never writes (a name
with "..", a path out of /storage, an entry below a symbolic link of the backup, a hard link out of /storage or through
such a link, an entry in the place of /storage) is not restored: nothing is changed (no copy of the settings of now, no
folder removed, nothing unpacked), the entries and why are said and kept in the folder of the backups (each name as
Python writes it, so that no character of it acts on the screen), the backup is removed and the restart comes after
30 s. A backup that cannot be read through is not restored either, and nothing is changed. No backup is unpacked here:
the steps of the restore that change the storage are stand-ins that note that they were called.
Each of the 8 mutations of the script (MUTANTS) must fail a check. The last line: ALL PASSED, or N FAILED."""
import importlib.util
import io
import os
import shutil
import sys
import tarfile
from contextlib import redirect_stdout
from importlib.machinery import SourceFileLoader

SCRIPT, WORK = sys.argv[1], sys.argv[2]
SOURCE = open(SCRIPT).read()
# (each version of the script under a name of its own, and no bytecode kept: two mutations of one size written in the
# same second would otherwise share a cached compile)
sys.dont_write_bytecode = True


def load(source, name):
    path = os.path.join(WORK, f'{name}.py')
    with open(path, 'w') as f:
        f.write(source)
    loader = SourceFileLoader(name, path)
    spec = importlib.util.spec_from_loader(name, loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod


def ti(name, kind=tarfile.REGTYPE, data=b'', linkname='', mode=0o644, uid=0, gid=0, dev=(0, 0)):
    t = tarfile.TarInfo(name)
    t.type, t.linkname, t.size, t.mode, t.uid, t.gid = kind, linkname, len(data), mode, uid, gid
    t.devmajor, t.devminor = dev
    return t, data


def make(path, entries, mode='w:zst'):
    kw = {'level': 3} if mode.endswith('zst') else {}
    with tarfile.open(path, mode=mode, format=tarfile.GNU_FORMAT, **kw) as t:
        for info, data in entries:
            t.addfile(info, io.BytesIO(data) if data else None)
    return path


# every kind of entry that LibreELEC's backup writes, and the forms of names that the restore always wrote into /storage
GOOD = [
    ti('storage/.kodi/userdata/guisettings.xml', data=b'<settings/>\n'),
    ti('storage/.kodi/userdata/secret', data=b'x\n', mode=0o600),
    ti('storage/.kodi/addons/tool/bin/run', data=b'#!/bin/sh\n', mode=0o4755),
    ti('storage/.kodi/userdata/owned', data=b'x\n', mode=0o640, uid=65534, gid=65534),
    ti('storage/.kodi/userdata/name with spaces and ünïcode', data=b'x\n'),
    ti('storage/.kodi/userdata/rel-link', tarfile.SYMTYPE, linkname='guisettings.xml'),
    ti('storage/.kodi/userdata/abs-link-out', tarfile.SYMTYPE, linkname='/var/media/USB/Thumbnails'),
    ti('storage/.kodi/userdata/link-up', tarfile.SYMTYPE, linkname='../../../etc/passwd'),
    ti('storage/.kodi/userdata/dir-link', tarfile.SYMTYPE, linkname='/storage/.config'),
    ti('storage/.kodi/userdata/hard-a', data=b'one file\n'),
    ti('storage/.kodi/userdata/hard-b', tarfile.LNKTYPE, linkname='storage/.kodi/userdata/hard-a'),
    ti('storage/.kodi/userdata/fifo', tarfile.FIFOTYPE, mode=0o600),
    ti('storage/.kodi/userdata/addon_data/docker/whiteout', tarfile.CHRTYPE, mode=0o600, dev=(0, 0)),
    ti('storage/.kodi/userdata/blockdev', tarfile.BLKTYPE, mode=0o600, dev=(7, 0)),
    ti('storage/.kodi/userdata/empty-dir', tarfile.DIRTYPE, mode=0o2775),
    ti('storage/.config/autostart.sh', data=b'true\n', mode=0o755),
    ti('storage/.cache/connman/settings', data=b'[global]\n'),
    ti('storage/.ssh/authorized_keys', data=b'ssh-ed25519 AAAA test\n', mode=0o600),
    ti('./storage/.config/dot-slash', data=b'x\n'),
    ti('/storage/.config/absolute-name', data=b'x\n'),
    ti('storage//.config/./double-slash', data=b'x\n'),
    ti('storage', tarfile.DIRTYPE, mode=0o755),
]

# what no backup of LibreELEC or of Hades writes, and why the restore says
BAD = {
    'storage/../etc/crafted': ('outside /storage', ti('storage/../etc/crafted', data=b'x\n')),
    '/etc/crafted-abs': ('outside /storage', ti('/etc/crafted-abs', data=b'x\n')),
    'storage/.kodi/../../etc/crafted-up': ('outside /storage', ti('storage/.kodi/../../etc/crafted-up', data=b'x\n')),
    'storagex/crafted': ('outside /storage', ti('storagex/crafted', data=b'x\n')),
    '': ('outside /storage', ti('', tarfile.DIRTYPE)),
    'storage/.config/crafted-link/config.txt': ('below a symbolic link of the backup',
                                                ti('storage/.config/crafted-link/config.txt', data=b'x\n')),
    'storage/.config/crafted-link/deeper/file': ('below a symbolic link of the backup',
                                                 ti('storage/.config/crafted-link/deeper/file', data=b'x\n')),
    'storage/.config/crafted-hard': ("a hard link to 'etc/passwd', outside /storage",
                                     ti('storage/.config/crafted-hard', tarfile.LNKTYPE, linkname='etc/passwd')),
    'storage/.config/crafted-hard-up': ("a hard link to 'storage/../etc/shadow', outside /storage",
                                        ti('storage/.config/crafted-hard-up', tarfile.LNKTYPE,
                                           linkname='storage/../etc/shadow')),
    'storage/.config/crafted-hard-through': ("a hard link to 'storage/.config/crafted-link/x', through a symbolic link "
                                             'of the backup', ti('storage/.config/crafted-hard-through', tarfile.LNKTYPE,
                                                                 linkname='storage/.config/crafted-link/x')),
    'storage/../\x1b[2Jcrafted-escape': ('outside /storage', ti('storage/../\x1b[2Jcrafted-escape', data=b'x\n')),
}
CRAFTED = [ti('storage/.config/crafted-link', tarfile.SYMTYPE, linkname='/flash'),
           ti('storage/.kodi/userdata/crafted-ok', data=b'inside\n')] + [e for _, e in BAD.values()]
# (a symbolic link named storage, and an entry below it: both refused; a file in the place of /storage)
STORAGE_LINK = [ti('storage', tarfile.SYMTYPE, linkname='/flash'), ti('storage/.config/x', data=b'x\n')]
STORAGE_FILE = [ti('storage', data=b'x\n')]

# the mutations of the script: each must fail a check
MUTANTS = {
    'M1 the result of the check not used': ('        if refused is None or refused:\n', '        if False:\n'),
    'M2 ".." let through': ('    if ".." in parts:\n        return None\n', '    if False:\n        return None\n'),
    'M3 anything below /storage': ('    return path is not None and (path == STORAGE or path.startswith(STORAGE + "/"))\n',
                                   '    return path is not None\n'),
    'M4 entries below a link of the backup': ('        if parent in links:\n            return True\n',
                                              '        if False:\n            return True\n'),
    'M5 hard links out of /storage': ('        elif member.islnk() and not below_storage(target):\n',
                                      '        elif False:\n'),
    'M6 names as they are on the screen': ('        print(f"  {name!r}: {why}")\n', '        print(f"  {name}: {why}")\n'),
    'M7 a backup that cannot be read through': ('        print(f"Error: Unable to read the backup: {err}")\n        return None\n',
                                                '        print(f"Error: Unable to read the backup: {err}")\n        return {}\n'),
    'M8 a file in the place of /storage': ('        elif path == STORAGE and not member.isdir():\n', '        elif False:\n'),
}


class Flow:
    """the restore of one backup with the steps that change the storage as stand-ins: what it called and said"""

    def __init__(self, mod, entries, name='backup.tar.zst', raw=None):
        self.root = os.path.join(WORK, 'flow')
        shutil.rmtree(self.root, ignore_errors=True)
        restore, refused_dir = os.path.join(self.root, '.restore'), os.path.join(self.root, 'backup')
        os.makedirs(restore)
        self.file = os.path.join(restore, name)
        if raw is not None:
            open(self.file, 'wb').write(raw)
        else:
            make(self.file, entries)
        self.calls = []
        mod.BACKUP_DIR, mod.REFUSED_DIR = restore, refused_dir
        mod.keep_settings_of_now = lambda p: self.calls.append('copy')
        mod.remove_dir = lambda p: self.calls.append('purge') or True
        mod.extract_backup = lambda p: self.calls.append('extract') or True
        mod.countdown_and_reboot = lambda s: self.calls.append(f'reboot {s}')
        out = io.StringIO()
        with redirect_stdout(out):
            mod.restore_backup()
        self.said = out.getvalue()
        self.report = os.path.join(refused_dir, f'{name}.not-restored.txt')
        self.kept = open(self.report).read() if os.path.exists(self.report) else None
        self.removed = not os.path.exists(self.file)


def checks(mod, say):
    """every check on one version of the script; say(ok, what) for each"""
    # (the check alone)
    good = make(os.path.join(WORK, 'good.tar.zst'), GOOD)
    say(mod.refused_entries(good) == {}, f'a backup of every kind of entry of LibreELEC: nothing refused '
                                         f'({len(GOOD)} entries)')
    for mode in ('w', 'w:gz', 'w:bz2', 'w:xz'):
        p = make(os.path.join(WORK, f'good.{mode.replace(":", "-")}.tar'), GOOD, mode)
        say(mod.refused_entries(p) == {}, f'the same backup, {mode}: nothing refused')
    crafted = make(os.path.join(WORK, 'crafted.tar.zst'), CRAFTED)
    got = mod.refused_entries(crafted) or {}
    want = {name: why for name, (why, _) in BAD.items()}
    say(got == want, f'a crafted backup: {len(got)} entries refused, each with its reason (must be {len(want)})')
    for name in sorted(set(want) ^ set(got)) + [n for n in want if n in got and got[n] != want[n]]:
        print(f'  {name!r}: {got.get(name)!r} (must be {want.get(name)!r})')
    for what, entries, n in (('a symbolic link named storage', STORAGE_LINK, 2),
                             ('a file in the place of /storage', STORAGE_FILE, 1)):
        p = make(os.path.join(WORK, 'storage.tar.zst'), entries)
        got = mod.refused_entries(p) or {}
        say(len(got) == n, f'{what}: {len(got)} refused (must be {n}): {got}')
    # (the restore: a backup of LibreELEC)
    f = Flow(mod, GOOD)
    say(f.calls == ['copy', 'purge', 'purge', 'purge', 'extract', 'reboot 5'] and f.removed and f.kept is None and
        'RESTORE COMPLETE' in f.said, f'a backup of LibreELEC is restored as always: {f.calls}')
    # (the restore: a crafted backup)
    f = Flow(mod, CRAFTED, name='crafted.tar.zst')
    say(f.calls == ['reboot 30'], f'a crafted backup: nothing changed, the restart after 30 s: {f.calls}')
    say(f.removed, 'a crafted backup: removed, for a normal start next')
    say('RESTORE ABORTED: nothing was changed.' in f.said and 'RESTORE COMPLETE' not in f.said,
        'a crafted backup: "RESTORE ABORTED: nothing was changed." on the screen')
    shown = [line for line in f.said.splitlines() if line.startswith("  '")]
    say(len(shown) == len(BAD), f'a crafted backup: each refused entry on the screen ({len(shown)} of {len(BAD)})')
    say('\x1b' not in f.said and "'storage/../\\x1b[2Jcrafted-escape': outside /storage" in f.said,
        'a crafted backup: a name with an escape is shown as Python writes it, nothing of it acts on the screen')
    kept = (f.kept or '').splitlines()
    say(f.kept is not None and len(kept) == len(BAD) + 1 and
        all(f'{name!r}: {why}' in kept for name, (why, _) in BAD.items()),
        f'a crafted backup: the list kept in the folder of the backups ({len(kept)} lines)')
    # (more refused entries than the screen shows)
    many = [ti(f'storage/../etc/crafted-{i:02d}', data=b'x\n') for i in range(25)]
    f = Flow(mod, many, name='many.tar.zst')
    shown = [line for line in f.said.splitlines() if line.startswith("  '")]
    say(len(shown) == 20 and '  and 5 more' in f.said and len((f.kept or '').splitlines()) == 26,
        f'25 refused entries: 20 on the screen and "and 5 more", all 25 in the list')
    # (a backup that cannot be read through: its first blocks are a tar, the rest is cut away)
    whole = open(make(os.path.join(WORK, 'cut.tar'), [ti(f'storage/.kodi/f{i}', data=os.urandom(4096))
                                                       for i in range(20)], 'w'), 'rb').read()
    f = Flow(mod, None, name='cut.tar', raw=whole[:20 * 1024 + 300])
    say(f.calls == ['reboot 30'] and f.removed and 'RESTORE ABORTED: nothing was changed.' in f.said,
        f'a backup cut short: nothing changed, the restart after 30 s: {f.calls}')


failed = 0
os.makedirs(WORK, exist_ok=True)


def say(ok, what):
    global failed
    print(f'{"ok" if ok else "FAIL"}: {what}', flush=True)
    failed += 0 if ok else 1


checks(load(SOURCE, 'backup_restore'), say)
for name, (old, new) in MUTANTS.items():
    if SOURCE.count(old) != 1:
        say(False, f'mutation {name}: its text is {SOURCE.count(old)} times in the script (must be once)')
        continue
    caught = []
    try:
        with redirect_stdout(io.StringIO()):
            checks(load(SOURCE.replace(old, new), 'mutant_' + name.split()[0]),
                   lambda ok, what: caught.append(what) if not ok else None)
    except Exception as e:  # a mutant that breaks the script is caught as well
        caught.append(f'{type(e).__name__}: {e}')
    say(bool(caught), f'mutation {name} caught: {caught[0] if caught else "by no check"}')
print('ALL PASSED' if not failed else f'{failed} FAILED')
sys.exit(1 if failed else 0)
