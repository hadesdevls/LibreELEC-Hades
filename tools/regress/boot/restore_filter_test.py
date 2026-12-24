#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""restore_filter_test.py <backup-restore> <work folder> <system.py of LibreELEC> <add-on>: the restore of a backup reads it
through before anything is changed (usr/lib/libreelec/backup-restore of LibreELEC-settings, 2.0).

A backup of every kind of entry that LibreELEC's backup writes (tar_add_folder: files of any mode and owner, symbolic
links that point anywhere, hard links to files of the backup, FIFOs, devices, empty folders, every name below
storage/, also as ./storage/ and /storage/) is let through whole. A backup that has entries that it never writes (a name
with "..", a path out of /storage, an entry below a symbolic link of the backup, a hard link out of /storage or through
such a link, an entry in the place of /storage) is not restored: nothing is changed (no copy of the settings of now, no
folder removed, nothing unpacked), the entries and why are said and kept in the folder of the backups (each name as
Python writes it, so that no character of it acts on the screen), the backup is removed and the restart comes after
30 s. A backup that cannot be read through is not restored either, and nothing is changed. No backup is unpacked here:
the steps of the restore that change the storage are stand-ins that note that they were called.
Backups made by LibreELEC's own code are let through and restored as always: tar_add_folder of <system.py of LibreELEC>
(resources/lib/modules/system.py of the archive of the recipe, without the patches of Hades), the same function in
LibreELEC 11, 12 and 13, run here as it is over a storage of files (.kodi, .config, .cache and .ssh, as BACKUP_DIRS: files
of any mode, folders, an empty folder, symbolic links to files, to folders, out of the storage and to nowhere, hard links
within a folder and from one folder to another, a FIFO, a socket, the folders that BACKUP_FILTER leaves out, long names
and targets, names with spaces, a new line, characters of UTF-8 and a byte that is not, and .cache itself a symbolic
link to a folder elsewhere), in the form of each release: a .tar ('w', GNU format), as LibreELEC 11 and 12 write it, and
as do_backup of that system.py opens the archive (13: zstd). Those two backups are also unpacked for real, by the
script's own extraction, into a folder that stands for /, and every entry of each is there as the backup has it.
Nothing is written through a symbolic link: an entry other than a symbolic link at the name of a symbolic link of the
backup is refused, and so is an entry that a symbolic link of the storage of now would lead elsewhere (a folder above
it, its own name but for a symbolic link, the target of a hard link); links in the folders that the restore removes
first (.kodi, .cache, .config) do not count. Where such a link comes between the check and the extraction, the
extraction stops before it writes through it. Names such as ./storage/ and /storage/ are written below the root of the
restore. The script runs in the system's Python isolated (#!/usr/bin/python3 -I).
The backup of Hades (2.0): tar_add_folder and BACKUP_FILTER of <add-on> (the add-on of the recipe with its patches), over
the same storage with the two stores of what Blu-ray discs keep (usr/lib/hades-bdj/hades-bdj-store, in .cache), holds
the store of saved games and bookmarks, and neither the BD-Live store (a sparse file of 1 GiB) nor what is in the folders
the stores are mounted on; the copies before an update and before a restore (BACKUP_SKIP of its hades_update.py) leave
out all that BACKUP_FILTER leaves out; that backup, and one with the stores in it (LibreELEC's BACKUP_FILTER, as before
2.0), are restored as always. The stage runs it again without LibreELEC-settings-9720 and with BACKUP_SKIP short of the
BD-Live store: each must fail its check.
Each of the 16 mutations of the script (MUTANTS) must fail a check. The last line: ALL PASSED, or N FAILED."""
import ast
import importlib.util
import io
import os
import shutil
import socket
import sys
import tarfile
import textwrap
from contextlib import redirect_stdout
from importlib.machinery import SourceFileLoader

SCRIPT, WORK, LE_SYSTEM, ADDON = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4]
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
    'storage/.config/crafted-link': ('at the name of a symbolic link of the backup',
                                     ti('storage/.config/crafted-link', data=b'written through the link\n')),
}
CRAFTED = [ti('storage/.config/crafted-link', tarfile.SYMTYPE, linkname='/flash'),
           ti('storage/.kodi/userdata/crafted-ok', data=b'inside\n')] + [e for _, e in BAD.values()]
# (a symbolic link named storage, and an entry below it: both refused; a file in the place of /storage)
STORAGE_LINK = [ti('storage', tarfile.SYMTYPE, linkname='/flash'), ti('storage/.config/x', data=b'x\n')]
STORAGE_FILE = [ti('storage', data=b'x\n')]
# (what a copy of Hades says it left out, the data of the Docker add-on, and entries that would be written against it)
DOCKER = 'storage/.kodi/userdata/addon_data/service.system.docker'
MARK = 'needs-LibreELEC-Hades-2.1/' + DOCKER + '/docker'
KEPT = [ti(DOCKER + '/config/docker.conf', data=b'x\n'), ti(MARK, tarfile.DIRTYPE, mode=0o700)]
IN_KEPT = 'in the place of a folder that the backup says it left out'
AGAINST_KEPT = {
    DOCKER + '/docker': (IN_KEPT, ti(DOCKER + '/docker', tarfile.DIRTYPE)),
    DOCKER + '/docker/image': (IN_KEPT, ti(DOCKER + '/docker/image', data=b'x\n')),
    DOCKER: (IN_KEPT, ti(DOCKER, tarfile.SYMTYPE, linkname='/storage/elsewhere')),
}
NOT_A_MARK = {
    MARK + '/deeper': ti(MARK + '/deeper', tarfile.DIRTYPE),
    'needs-LibreELEC-Hades-2.1/storage/.kodi': ti('needs-LibreELEC-Hades-2.1/storage/.kodi', tarfile.DIRTYPE),
    MARK: ti(MARK, data=b'a file\n'),
}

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
    'M9 the links of the storage not looked at before': ('        elif storage_link(member, PURGE_DIRS) is not None:\n',
                                                          '        elif False:\n'),
    'M10 the extraction not checked again': ('    if found is not None:\n        raise StorageLink(',
                                             '    if False:\n        raise StorageLink('),
    'M11 a link of the storage at the name itself': ('    found = link_on_storage(path, not member.issym(), purged)\n',
                                                     '    found = link_on_storage(path, False, purged)\n'),
    'M12 the target of a hard link not looked at': ('    if found is None and member.islnk():\n', '    if False:\n'),
    'M13 an entry at the name of a link of the backup': ('        elif not member.issym() and path in links:\n',
                                                         '        elif False:\n'),
    'M14 the Python of the system not isolated': ('#!/usr/bin/python3 -I\n', '#!/usr/bin/env python3\n'),
    'M15 names written as they come': ('    changes = {"name": archive_path(member.name).lstrip("/")}\n',
                                       '    changes = {"name": member.name}\n'),
    'M16 links in the folders that the restore removes': (
        '    if any(path == folder or path.startswith(folder + "/") for folder in purged):\n        return None\n',
        '    if False:\n        return None\n'),
    'M17 an entry against what the backup left out': ('        elif against_kept(member, path, left_out):\n',
                                                      '        elif False:\n'),
    'M18 any folder taken for one that was left out': ('        if folder in KEPT_DATA:\n', '        if True:\n'),
    'M19 any entry taken for the one that says it': ('    if member.name.startswith(KEPT_MARK) and member.isdir():\n',
                                                     '    if member.name.startswith(KEPT_MARK):\n'),
    'M20 the entry that says it written': ('    if kept_folder(member) is not None:\n        return None\n',
                                           '    if False:\n        return None\n'),
    'M21 what was left out not set aside': ('        if not set_aside(kept):\n', '        if False:\n'),
    'M22 what was set aside not put back': ('        kept_whole = put_back(kept)\n', '        kept_whole = True\n'),
    'M23 what a restore without power set aside': ('        put_back(KEPT_DATA)\n', '        pass\n'),
}


class Flow:
    """the restore of one backup with the steps that change the storage as stand-ins: what it called and said"""

    def __init__(self, mod, entries, name='backup.tar.zst', raw=None, disk=None, purge=None, extract=None):
        self.root = os.path.join(WORK, 'flow')
        shutil.rmtree(self.root, ignore_errors=True)
        restore, refused_dir = os.path.join(self.root, '.restore'), os.path.join(self.root, 'backup')
        os.makedirs(restore)
        # (the storage of now, below a folder that stands for /, with the links that disk puts there)
        mod.ROOT = os.path.join(self.root, 'disk')
        os.makedirs(os.path.join(mod.ROOT, 'storage', '.ssh'))
        if disk:
            disk(mod.ROOT)
        self.file = os.path.join(restore, name)
        if raw is not None:
            open(self.file, 'wb').write(raw)
        else:
            make(self.file, entries)
        self.calls = []
        mod.BACKUP_DIR, mod.REFUSED_DIR = restore, refused_dir
        self.copied = {}

        def copy(path):
            self.calls.append('copy')
            for at, _, names in os.walk(mod.ROOT):
                self.copied.update({os.path.relpath(os.path.join(at, n), mod.ROOT): open(os.path.join(at, n)).read()
                                    for n in names if n == 'image'})

        mod.keep_settings_of_now = copy
        mod.remove_dir = purge or (lambda p: self.calls.append('purge') or True)
        mod.extract_backup = extract or (lambda p: self.calls.append('extract') or True)
        self.screen = None

        def reboot(seconds, said=None):
            self.calls.append(f'reboot {seconds}')
            self.screen = said

        mod.countdown_and_reboot = reboot
        out = io.StringIO()
        with redirect_stdout(out):
            mod.restore_backup()
        self.said = out.getvalue()
        self.report = os.path.join(refused_dir, f'{name}.not-restored.txt')
        self.kept = open(self.report).read() if os.path.exists(self.report) else None
        self.removed = not os.path.exists(self.file)


class LogStub:
    DEBUG = 0
    asciify = staticmethod(lambda s: s)
    log = staticmethod(lambda *a, **k: None)


class DialogStub:
    def iscanceled(self):
        return False

    def update(self, *a):
        pass


def le_code(system_py=LE_SYSTEM):
    """tar_add_folder of LibreELEC (a function of self, tar, folder) and the keywords with which its do_backup opens the
    archive (of <system_py>: that of the archive of the recipe, or of the add-on with its patches)"""
    src = open(system_py, encoding='utf-8').read()
    tree = ast.parse(src)
    fns = {n.name: n for n in ast.walk(tree) if isinstance(n, ast.FunctionDef)}
    ns = {'os': os, 'log': LogStub}
    exec(textwrap.dedent(ast.get_source_segment(src, fns['tar_add_folder'])), ns)
    opens = [n for n in ast.walk(fns['do_backup']) if isinstance(n, ast.Call) and isinstance(n.func, ast.Attribute) and
             n.func.attr == 'open' and isinstance(n.func.value, ast.Name) and n.func.value.id == 'tarfile']
    kw = {}
    if len(opens) == 1:
        call = opens[0]
        if len(call.args) > 1:
            kw['mode'] = ast.literal_eval(call.args[1])
        for k in call.keywords:
            v = k.value
            kw[k.arg] = getattr(tarfile, v.attr) if isinstance(v, ast.Attribute) else ast.literal_eval(v)
    return ns['tar_add_folder'], kw


LE_DIRS = ['storage/.kodi', 'storage/.config', 'storage/.cache', 'storage/.ssh']
LE_FILTER = ['storage/.kodi/addons/packages', 'storage/.kodi/addons/temp', 'storage/.kodi/temp']


def le_storage(root):
    """a storage of files with every kind of entry that tar_add_folder meets"""
    shutil.rmtree(root, ignore_errors=True)
    st = os.path.join(root, 'storage')

    def put(rel, data=b'x\n', mode=0o644):
        p = os.path.join(st, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        open(p, 'wb').write(data)
        os.chmod(p, mode)

    put('.kodi/userdata/guisettings.xml', b'<settings/>\n')
    put('.kodi/userdata/addon_data/plugin.video.x/settings.xml')
    put('.kodi/userdata/secret', mode=0o600)
    put('.kodi/addons/plugin.video.x/addon.xml')
    put('.kodi/addons/tool/bin/run', b'#!/bin/sh\n', 0o4755)
    put('.kodi/addons/packages/old.zip')
    put('.kodi/addons/temp/part')
    put('.kodi/temp/kodi.log')
    put('.kodi/userdata/name with spaces and \u00fcn\u00efcode')
    put('.kodi/userdata/name with a\nnew line')
    put('.kodi/userdata/' + '/'.join(['a-long-folder-name-%02d' % i for i in range(6)]) + '/deep.xml')
    open(os.path.join(os.fsencode(st), b'.kodi/userdata/bad\xffname'), 'wb').write(b'x\n')
    os.makedirs(os.path.join(st, '.kodi/userdata/empty-dir'))
    os.symlink('guisettings.xml', os.path.join(st, '.kodi/userdata/rel-link'))
    os.symlink('/var/media/USB/Thumbnails', os.path.join(st, '.kodi/userdata/Thumbnails'))
    os.symlink('../addons', os.path.join(st, '.kodi/userdata/dir-link'))
    os.symlink('/nowhere/' + 'x' * 150, os.path.join(st, '.kodi/userdata/long-target'))
    os.symlink('../../../etc/passwd', os.path.join(st, '.kodi/userdata/link-up'))
    put('.kodi/userdata/hard-a', b'one file\n')
    os.link(os.path.join(st, '.kodi/userdata/hard-a'), os.path.join(st, '.kodi/userdata/hard-b'))
    put('.config/autostart.sh', b'true\n', 0o755)
    os.link(os.path.join(st, '.kodi/userdata/hard-a'), os.path.join(st, '.config/hard-c'))
    os.mkfifo(os.path.join(st, '.kodi/userdata/fifo'), 0o600)
    here = os.getcwd()
    os.chdir(os.path.join(st, '.kodi/userdata'))
    try:
        s = socket.socket(socket.AF_UNIX)
        s.bind('sock')
        s.close()
    finally:
        os.chdir(here)
    put('.ssh/authorized_keys', b'ssh-ed25519 AAAA test\n', 0o600)
    os.makedirs(os.path.join(root, 'elsewhere/cache/connman'))
    open(os.path.join(root, 'elsewhere/cache/connman/settings'), 'w').write('[global]\n')
    os.symlink('../elsewhere/cache', os.path.join(st, '.cache'))


def le_backup(root, path, fn, kw, filt=LE_FILTER, dirs=LE_DIRS):
    """the backup that LibreELEC's do_backup makes of the storage in root, with tarfile.open(path, **kw)"""
    class Self:
        backup_file = 'not-in-the-storage.tar'
        backup_dlg = DialogStub()
        BACKUP_FILTER = filt
        done_backup_size = 0
        total_backup_size = 1 << 40

        def tar_add_folder(self, tar, folder):
            fn(self, tar, folder)

    here = os.getcwd()
    os.chdir(root)
    try:
        with tarfile.open(path, **kw) as tar:
            for d in dirs:
                Self().tar_add_folder(tar, d)
    finally:
        os.chdir(here)
    return path


def checks(mod, say):
    """every check on one version of the script; say(ok, what) for each"""
    # (the storage of now looked at below a folder that stands for /, never the /storage of this computer)
    mod.ROOT = os.path.join(WORK, 'empty-root')
    # (the script's own extraction, before Flow puts its stand-in in its place)
    extract = mod.extract_backup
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
    # (backups made by LibreELEC's own code, in the form of each release)
    fn, kw13 = le_code()
    say(kw13.get('mode') == 'w:zst' and kw13.get('format') == tarfile.GNU_FORMAT,
        f'do_backup of LibreELEC opens the archive so: {kw13}')
    root = os.path.join(WORK, 'le-root')
    le_storage(root)
    for label, name, kw in (('LibreELEC 11 and 12', 'le-11.tar', {'mode': 'w', 'format': tarfile.GNU_FORMAT}),
                            ('LibreELEC 13', 'le-13.tar.zst', kw13)):
        p = le_backup(root, os.path.join(WORK, name), fn, kw)
        members = tarfile.open(p, 'r:*').getmembers()
        kinds = {}
        for m in members:
            kinds[tarfile_kind(m)] = kinds.get(tarfile_kind(m), 0) + 1
        names = {m.name for m in members}
        whole = (all(k in kinds for k in ('file', 'folder', 'symbolic link', 'hard link', 'fifo')) and
                 'storage/.cache/connman/settings' in names and not any('/packages/' in n or '/temp/' in n for n in names))
        say(whole, f'{label}: the backup of LibreELEC\'s code has every kind of entry ({len(members)}: {kinds})')
        say(mod.refused_entries(p) == {}, f'{label}: a backup made by LibreELEC\'s code: nothing refused')
        f = Flow(mod, None, name=name, raw=open(p, 'rb').read())
        say(f.calls == ['copy', 'purge', 'purge', 'purge', 'extract', 'reboot 5'] and f.removed and f.kept is None,
            f'{label}: a backup made by LibreELEC\'s code is restored as always: {f.calls}')
    # (the restore: a backup of LibreELEC)
    f = Flow(mod, GOOD)
    say(f.calls == ['copy', 'purge', 'purge', 'purge', 'extract', 'reboot 5'] and f.removed and f.kept is None and
        'RESTORE COMPLETE' in f.said, f'a backup of LibreELEC is restored as always: {f.calls}')
    say(f.screen is None, f'a backup of LibreELEC: the screen of a restore that went well stays: {f.screen}')
    # (the restore: a crafted backup)
    f = Flow(mod, CRAFTED, name='crafted.tar.zst')
    say(f.calls == ['reboot 30'], f'a crafted backup: nothing changed, the restart after 30 s: {f.calls}')
    say(f.removed, 'a crafted backup: removed, for a normal start next')
    say('RESTORE ABORTED: nothing was changed.' in f.said and 'RESTORE COMPLETE' not in f.said,
        'a crafted backup: "RESTORE ABORTED: nothing was changed." on the screen')
    say(f.screen == (('title', 34792), ('line', 34793), ('line', 34794, f.report)),
        f'a crafted backup: the screen says that nothing was changed, and where the list is: {f.screen}')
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
    say(f.screen == (('title', 34792), ('line', 34793)), f'a backup cut short: the screen says so, with no list: {f.screen}')
    links_of_storage(mod, say)
    extraction(mod, extract, say, fn, kw13, root)
    kept_checks(mod, say, extract)
    say(open(mod.__file__, encoding='utf-8').readline() == '#!/usr/bin/python3 -I\n',
        'the script runs in the system\'s Python, isolated (#!/usr/bin/python3 -I)')


def link(target, path):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    os.symlink(target, path)


def links_of_storage(mod, say):
    """the restore of a backup over a storage that has symbolic links"""
    keys = [ti('storage/.ssh/authorized_keys', data=b'ssh-ed25519 AAAA test\n', mode=0o600),
            ti('storage/.kodi/userdata/guisettings.xml', data=b'<settings/>\n')]
    full = ['copy', 'purge', 'purge', 'purge', 'extract', 'reboot 5']
    for what, disk, entries, at in (
            ('a folder of the storage', lambda r: (shutil.rmtree(os.path.join(r, 'storage/.ssh')),
                                                    link('/elsewhere', os.path.join(r, 'storage/.ssh'))),
             keys, '/storage/.ssh'),
            ('the name of an entry', lambda r: link('/storage/.hades-update/policy',
                                                    os.path.join(r, 'storage/.ssh/authorized_keys')),
             keys, '/storage/.ssh/authorized_keys'),
            ('the target of a hard link', lambda r: (shutil.rmtree(os.path.join(r, 'storage/.ssh')),
                                                     link('/elsewhere', os.path.join(r, 'storage/.ssh'))),
             [ti('storage/.config/hard', tarfile.LNKTYPE, linkname='storage/.ssh/authorized_keys')],
             '/storage/.ssh')):
        f = Flow(mod, entries, name='links.tar.zst', disk=disk)
        say(f.calls == ['reboot 30'] and 'RESTORE ABORTED: nothing was changed.' in f.said and
            f"through the symbolic link {at!r} of the storage" in (f.kept or ''),
            f'a symbolic link of the storage at {what}: nothing changed, and said: {f.calls}')
    f = Flow(mod, keys + [ti('storage/.ssh/known', tarfile.SYMTYPE, linkname='authorized_keys')], name='links.tar.zst',
             disk=lambda r: link('/elsewhere', os.path.join(r, 'storage/.ssh/known')))
    say(f.calls == full, f'a symbolic link of the storage where the backup has a symbolic link: restored: {f.calls}')
    f = Flow(mod, keys, name='links.tar.zst',
             disk=lambda r: (link('/var/media/USB/userdata', os.path.join(r, 'storage/.kodi/userdata')),
                             link('/elsewhere', os.path.join(r, 'storage/.config'))))
    say(f.calls == full, f'symbolic links in the folders that the restore removes first: restored: {f.calls}')


def tree_of(base):
    """{name below base: (kind, the target of a link or the bytes of a file)}, links not followed"""
    got = {}
    for top, dirs, files in os.walk(base):
        for n in dirs + files:
            p = os.path.join(top, n)
            st = os.lstat(p)
            rel = os.path.relpath(p, base)
            if os.path.islink(p):
                got[rel] = ('link', os.readlink(p))
            elif os.path.isdir(p):
                got[rel] = ('folder', None)
            elif os.path.isfile(p):
                got[rel] = ('file', open(p, 'rb').read(), st.st_mode & 0o7777)
            else:
                got[rel] = ('other', None)
    return got


def extraction(mod, extract_backup, say, fn, kw13, le_root):
    """the script's own extraction, into a folder that stands for /"""
    dest = os.path.join(WORK, 'extract')
    for label, name, kw in (('LibreELEC 11 and 12', 'le-11.tar', {'mode': 'w', 'format': tarfile.GNU_FORMAT}),
                            ('LibreELEC 13', 'le-13.tar.zst', kw13)):
        p = le_backup(le_root, os.path.join(WORK, name), fn, kw)
        shutil.rmtree(dest, ignore_errors=True)
        os.makedirs(os.path.join(dest, 'storage'))
        mod.ROOT = dest
        with redirect_stdout(io.StringIO()):
            ok = extract_backup(p)
        bad = []
        with tarfile.open(p, 'r:*') as t:
            for m in t.getmembers():
                q = os.path.join(dest, m.name)
                if m.issym():
                    good = os.path.islink(q) and os.readlink(q) == m.linkname
                elif m.isdir():
                    good = os.path.isdir(q) and not os.path.islink(q)
                elif m.isfifo():
                    good = os.path.exists(q) and not os.path.isfile(q) and not os.path.islink(q)
                elif m.islnk():
                    good = os.path.isfile(q) and os.path.samefile(q, os.path.join(dest, m.linkname))
                else:
                    good = (os.path.isfile(q) and not os.path.islink(q) and
                            open(q, 'rb').read() == t.extractfile(m).read() and os.lstat(q).st_mode & 0o7777 == m.mode)
                if not good:
                    bad.append(m.name)
        say(ok and not bad, f'{label}: a backup made by LibreELEC\'s code, unpacked by the script: every entry as the '
                            f'backup has it: {ok} {bad[:3]}')
    # (a link that comes between the check and the extraction)
    shutil.rmtree(dest, ignore_errors=True)
    os.makedirs(os.path.join(dest, 'storage'))
    os.makedirs(os.path.join(dest, 'elsewhere'))
    os.symlink('../elsewhere', os.path.join(dest, 'storage', '.ssh'))
    p = make(os.path.join(WORK, 'race.tar'), [ti('storage/.ssh/authorized_keys', data=b'k\n')], 'w')
    mod.ROOT = dest
    with redirect_stdout(io.StringIO()) as out:
        ok = extract_backup(p)
    say(not ok and os.listdir(os.path.join(dest, 'elsewhere')) == [] and 'Unable to extract' in out.getvalue(),
        f'a symbolic link of the storage that comes after the check: the extraction stops before it writes through '
        f'it: {ok} {os.listdir(os.path.join(dest, "elsewhere"))}')
    # (an entry at the name of a symbolic link of the backup, should it get there: not written through the link)
    shutil.rmtree(dest, ignore_errors=True)
    os.makedirs(os.path.join(dest, 'storage', '.config'))
    p = make(os.path.join(WORK, 'twice.tar'), [ti('storage/.config/a', tarfile.SYMTYPE, linkname='../.ssh-key'),
                                                ti('storage/.config/a', data=b'through the link\n')], 'w')
    with redirect_stdout(io.StringIO()):
        ok = extract_backup(p)
    say(not ok and not os.path.lexists(os.path.join(dest, 'storage', '.ssh-key')),
        f'an entry at the name of a symbolic link of the backup: not written through it: {ok}')
    # (names as LibreELEC's restore always took them: below the root of the restore)
    shutil.rmtree(dest, ignore_errors=True)
    os.makedirs(os.path.join(dest, 'storage'))
    p = make(os.path.join(WORK, 'names.tar'), [ti('./storage/.config/dot-slash', data=b'1\n'),
                                               ti('/storage/.config/absolute-name', data=b'2\n'),
                                               ti('storage//.config/./double-slash', data=b'3\n'),
                                               ti('storage/.config/hard', tarfile.LNKTYPE,
                                                  linkname='/storage/.config/absolute-name')], 'w')
    with redirect_stdout(io.StringIO()):
        ok = extract_backup(p)
    got = tree_of(os.path.join(dest, 'storage', '.config'))
    say(ok and {k: v[1] for k, v in got.items()} == {'dot-slash': b'1\n', 'absolute-name': b'2\n',
                                                      'double-slash': b'3\n', 'hard': b'2\n'} and
        os.path.samefile(os.path.join(dest, 'storage/.config/hard'), os.path.join(dest, 'storage/.config/absolute-name')),
        f'./storage/, /storage/ and storage//: written below the root of the restore: {ok} {sorted(got)}')


def tarfile_kind(m):
    return {tarfile.REGTYPE: 'file', tarfile.AREGTYPE: 'file', tarfile.DIRTYPE: 'folder', tarfile.SYMTYPE: 'symbolic link',
            tarfile.LNKTYPE: 'hard link', tarfile.FIFOTYPE: 'fifo', tarfile.CHRTYPE: 'device', tarfile.BLKTYPE: 'device'}.get(
        m.type, repr(m.type))


# (2.0) the stores of what Blu-ray discs keep, in /storage/.cache (usr/lib/hades-bdj/hades-bdj-store): the store of saved
# games and bookmarks, and the BD-Live store (a sparse file of 1 GiB), each mounted on a folder of its own
BD_KEPT = 'storage/.cache/hades-bdj/persistent.img'
BD_LEFT_OUT = ('storage/.cache/hades-bdlive/buda.img', 'storage/.cache/hades-bdlive/buda', 'storage/.cache/hades-bdj/store')


def addon_lists():
    """BACKUP_DIRS and BACKUP_FILTER of defaults.py of <add-on> (with its own defaults, whatever the environment says),
    and BACKUP_SKIP of its hades_update.py"""
    for k in ('XBMC_USER_HOME', 'CONFIG_CACHE', 'USER_CONFIG'):
        os.environ.pop(k, None)
    ns, hu = {}, {}
    path = os.path.join(ADDON, 'resources/lib/defaults.py')
    exec(compile(open(path, encoding='utf-8').read(), path, 'exec'), ns)
    path = os.path.join(ADDON, 'resources/lib/hades_update.py')
    src = open(path, encoding='utf-8').read()
    for node in ast.parse(src).body:
        if isinstance(node, ast.Assign) and [getattr(t, 'id', None) for t in node.targets] in (['STATE_DIR'], ['BACKUP_SKIP']):
            exec(ast.get_source_segment(src, node), hu)
    return ns['system']['BACKUP_DIRS'], ns['system']['BACKUP_FILTER'], hu.get('BACKUP_SKIP', frozenset())


def kept_checks(mod, say, extract):
    """a copy that says it left out the data of the Docker add-on (2.1), over a storage that has them"""
    p = os.path.join(WORK, 'kept.tar.zst')
    make(p, KEPT)
    kept = []
    say(mod.refused_entries(p, kept) == {} and kept == ['/' + DOCKER + '/docker'],
        f'a copy that says what it left out: nothing refused, and what it left out told ({kept})')
    for name, (why, entry) in AGAINST_KEPT.items():
        make(p, KEPT + [entry])
        say((mod.refused_entries(p) or {}).get(name) == why, f'with an entry at {name!r}: refused, {why}')
    for name, entry in NOT_A_MARK.items():
        make(p, [entry])
        kept = []
        got = mod.refused_entries(p, kept)
        say(got == {name: 'outside /storage'} and kept == [], f'{name!r} ({"folder" if entry[0].isdir() else "file"}) '
                                                             f'does not say it: {got}')

    def disk(root, aside=False):
        base = os.path.join(root, 'storage/.hades-restore-aside/service.system.docker' if aside else DOCKER + '/docker')
        os.makedirs(base)
        open(os.path.join(base, 'image'), 'w').write('of now')

    def seen(root):
        out = {}
        for at, _, names in os.walk(root):
            for n in names:
                out[os.path.relpath(os.path.join(at, n), root)] = open(os.path.join(at, n)).read()
        return out

    image = DOCKER + '/docker/image'
    aside = 'storage/.hades-restore-aside/service.system.docker/image'
    at_purge = []

    def purge(path):
        at_purge.append(seen(mod.ROOT))
        shutil.rmtree(os.path.join(mod.ROOT, path.lstrip('/')), ignore_errors=True)
        return True

    for label, power in (('of now', False), ('that a restore without power set aside', True)):
        at_purge.clear()
        f = Flow(mod, KEPT, disk=lambda root: disk(root, power), purge=purge, extract=extract)
        left = seen(mod.ROOT)
        say(all(image not in s and s.get(aside) == 'of now' for s in at_purge) and at_purge and
            left == {image: 'of now', DOCKER + '/config/docker.conf': 'x\n'} and f.calls == ['copy', 'reboot 5'] and
            os.listdir(mod.ROOT) == ['storage'],
            f'the data {label}: aside while the folders are removed, then in place, nothing else left: {left} {f.calls} '
            f'{os.listdir(mod.ROOT)}')
        say(f.copied.get(image) == 'of now', f'the data {label}: in place when the copy of the settings of now is made')


def hades_checks(mod, say):
    """the backup of Hades with the stores of discs in the storage; say(ok, what) for each"""
    dirs, filt, skip = addon_lists()
    root = os.path.join(WORK, 'hades-root')
    le_storage(root)
    cache = os.path.join(root, 'elsewhere/cache')  # (storage/.cache is a symbolic link to it)
    for rel, size in (('hades-bdlive/buda.img', 16 << 20), ('hades-bdj/persistent.img', 1 << 20)):
        p = os.path.join(cache, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, 'wb') as f:
            f.write(b'ext4')
            f.truncate(size)  # (sparse, as the stores are)
    for rel in ('hades-bdlive/buda/BUDA/extra.m2ts', 'hades-bdj/store/disc/game.sav'):
        p = os.path.join(cache, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        open(p, 'wb').write(b'x\n')

    def has(names, p):
        return any(n == p or n.startswith(p + '/') for n in names)

    fn, kw = le_code(os.path.join(ADDON, 'resources/lib/modules/system.py'))
    hades = le_backup(root, os.path.join(WORK, 'hades.tar.zst'), fn, kw, [p.lstrip('/') for p in filt],
                      [d.lstrip('/') for d in dirs])
    names = {m.name for m in tarfile.open(hades, 'r:*').getmembers()}
    there = [p for p in BD_LEFT_OUT if has(names, p)]
    say(BD_KEPT in names and not there and 'storage/.cache/connman/settings' in names,
        f'the backup of Hades: the store of saved games in, the BD-Live store and the folders of the stores out '
        f'({len(names)} entries; of those left out, in it: {there})')
    missing = sorted(p for p in filt if p not in skip)
    say(bool(skip) and not missing, f'the copies before an update and a restore (BACKUP_SKIP) leave out all that '
                                    f'BACKUP_FILTER leaves out (not in BACKUP_SKIP: {missing})')
    fn13, kw13 = le_code()
    before = le_backup(root, os.path.join(WORK, 'before.tar.zst'), fn13, kw13)
    names = {m.name for m in tarfile.open(before, 'r:*').getmembers()}
    say(all(has(names, p) for p in BD_LEFT_OUT + (BD_KEPT,)),
        'a backup with LibreELEC\'s BACKUP_FILTER (as before 2.0) has both stores and what is in their folders')
    for label, p in (('the backup of Hades', hades), ('a backup with the stores in it', before)):
        say(mod.refused_entries(p) == {}, f'{label}: nothing refused')
        f = Flow(mod, None, name=os.path.basename(p), raw=open(p, 'rb').read())
        say(f.calls == ['copy', 'purge', 'purge', 'purge', 'extract', 'reboot 5'] and f.removed and f.kept is None,
            f'{label}: restored as always: {f.calls}')


failed = 0
os.makedirs(WORK, exist_ok=True)


def say(ok, what):
    global failed
    print(f'{"ok" if ok else "FAIL"}: {what}', flush=True)
    failed += 0 if ok else 1


checks(load(SOURCE, 'backup_restore'), say)
hades_checks(load(SOURCE, 'backup_restore_hades'), say)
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
