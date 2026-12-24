#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades

"""A deliberate change of build. Uses a private temporary storage and synthetic files.

Run with the patched settings add-on, init and the initramfs BusyBox. No disk
images are mounted, no hardware is used and no payload code is executed.
"""
import ast
import fcntl
import gzip
import hashlib
import importlib.util
import io
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch

ADDON, INIT, BUSYBOX = [Path(p).resolve(strict=True) for p in sys.argv[1:4]]
LIB = ADDON / 'resources/lib'
SCRIPT = INIT.read_text()


def load(name):
    spec = importlib.util.spec_from_file_location(name, LIB / (name + '.py'))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


other = load('hades_other')
client = load('hades_update')


def method(module, name, env):
    # Only the two handlers under test. Kodi's UI and VFS are stand-ins.
    path = LIB / 'modules' / (module + '.py')
    tree = ast.parse(path.read_text(), str(path))
    node, = [n for n in ast.walk(tree) if isinstance(n, ast.FunctionDef) and n.name == name]
    exec(compile(ast.Module(body=[node], type_ignores=[]), str(path), 'exec'), env)
    return env[name]


def archive(extra=(), omit='', link=''):
    buf = io.BytesIO()
    items = [('Generic/target/' + n, n.encode()) for n in ('KERNEL', 'SYSTEM', 'KERNEL.md5', 'SYSTEM.md5')
             if n != omit]
    with tarfile.open(fileobj=buf, mode='w:') as tar:
        for name, content in items + list(extra):
            info = tarfile.TarInfo(name)
            info.size = len(content)
            if link and name.endswith('/' + link):
                info.type, info.linkname, info.size = tarfile.SYMTYPE, '../fake', 0
            tar.addfile(info, io.BytesIO(content))
    return buf.getvalue()


class Switch(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.storage = self.root / 'storage'
        self.updates = self.storage / '.update'
        self.updates.mkdir(parents=True)
        self.stage = self.storage / '.hades-other'
        self.paths = dict(folder=str(self.stage), updates=str(self.updates))
        self.data = archive()
        self.name = 'LibreELEC Test-Generic.x86_64.tar'

    def put(self, ask=lambda text: True, progress=lambda percent: None, size=None):
        other.stage(self.name, len(self.data) if size is None else size,
                    io.BytesIO(self.data).read, progress, ask, **self.paths)

    def take(self):
        return other.take(**self.paths)

    def unpack(self, change=False):
        self.put()
        detail = self.take()
        self.assertEqual(detail, other.detail(self.name, len(self.data), hashlib.sha256(self.data).hexdigest()))
        (self.stage / '.tmp').mkdir()
        if change:
            (self.stage / other.payload(self.name)).write_bytes(self.data[:-1] + b'x')
        other.unpack(detail.split()[-1], **self.paths)

    def test_names(self):
        for uri in ('smb://server/share/File.tar', 'nfs://nas/media/File.tar',
                    'https://example.org/File.tar?download=1'):
            self.assertEqual(other.filename(uri), 'File.tar')
        for uri in ('plugin://example/file.tar', 'http://example.org/File.tar', 'smb://a/%2fFile.tar',
                    'smb://b/x%0a.tar', 'smb://a/file.img', 'smb://a/[B]file.tar', 'smb://a/.tar',
                    'smb://a/' + 'a' * 90 + '.tar', 'smb://a/one.tar%00two.tar'):
            with self.assertRaises(other.Refused, msg=uri):
                other.filename(uri)

    def test_local_names(self):
        # A drive or the storage of this computer, moved under the private folder.
        def under(path):
            return str(self.root) + path

        disk = self.root / 'var/media/USB'
        disk.mkdir(parents=True)
        (self.root / 'media').symlink_to('var/media')
        (self.root / 'etc').mkdir()
        for f in (disk / 'File.tar', self.storage / 'File.img.gz', self.root / 'etc/File.tar'):
            f.write_bytes(b'x')
        (disk / 'link.tar').symlink_to('File.tar')
        (disk / 'folder.tar').mkdir()
        (disk / 'away').symlink_to(self.root / 'etc')
        place = SimpleNamespace(
            realpath=lambda p: os.path.realpath(under(p)).removeprefix(os.path.realpath(self.root)),
            islink=lambda p: os.path.islink(under(p)), isfile=lambda p: os.path.isfile(under(p)),
            basename=os.path.basename)
        with patch.object(other, 'os', SimpleNamespace(path=place)):
            for path in ('/var/media/USB/File.tar', '/media/USB/File.tar', '/storage/File.img.gz'):
                self.assertEqual(other.filename(path), path.rsplit('/', 1)[1])
            for path in ('/etc/File.tar', '/var/media/USB/link.tar', '/var/media/USB/folder.tar',
                         '/var/media/USB/away/File.tar', '/var/media/USB/none.tar'):
                with self.assertRaises(other.Refused, msg=path):
                    other.filename(path)

    def test_cancel_and_short_copy(self):
        with self.assertRaises(other.Cancelled):
            self.put(ask=lambda _: False)
        self.assertEqual(list(self.stage.iterdir()), [])
        for size in (0, len(self.data) - 1, len(self.data) + 1, other.MAX_SIZE + 1, True):
            with self.assertRaises(other.Refused):
                self.put(size=size)
            self.assertEqual(list(self.stage.iterdir()), [])

    def test_pending_and_consumed(self):
        self.put()
        with self.assertRaises(other.Busy):
            self.put()
        self.assertEqual(self.stage.stat().st_mode & 0o777, 0o700)
        self.assertEqual((self.stage / 'ready').stat().st_mode & 0o777, 0o600)
        self.assertIn(self.name, self.take())
        with self.assertRaises(FileNotFoundError):
            self.take()

    def test_conflict(self):
        for n in ['file.tar', 'file.img.gz', 'KERNEL', '.nocheck', '.nocompat', '.tmp']:
            f = self.updates / n
            f.write_text(n)
            with self.assertRaises(other.Refused):
                self.put()
            self.assertEqual(f.read_text(), n)
            f.unlink()
        self.put()
        (self.updates / 'regular.tar').write_bytes(b'keep')
        with self.assertRaises(other.Refused):
            self.take()
        self.assertFalse((self.stage / 'ready').exists())
        self.assertEqual((self.updates / 'regular.tar').read_bytes(), b'keep')

    def test_update_during_the_copy(self):
        def ask(text):
            (self.updates / 'regular.tar').write_bytes(b'keep')
            return True

        with self.assertRaises(other.Busy):
            self.put(ask=ask)
        self.assertEqual(list(self.stage.iterdir()), [])
        self.assertEqual((self.updates / 'regular.tar').read_bytes(), b'keep')

    def test_private_folder(self):
        self.stage.mkdir(mode=0o700)
        self.stage.chmod(0o755)
        with self.assertRaises(other.Refused):
            self.put()
        self.stage.chmod(0o700)
        fd = os.open(self.stage, os.O_RDONLY)
        self.addCleanup(os.close, fd)
        fcntl.flock(fd, fcntl.LOCK_EX)
        with self.assertRaises(BlockingIOError):
            self.put()
        fcntl.flock(fd, fcntl.LOCK_UN)
        note = self.stage / 'notes.txt'
        note.write_text('keep')
        with self.assertRaises(other.Refused):
            self.put()
        self.assertEqual([p.name for p in self.stage.iterdir()], ['notes.txt'])
        note.unlink()
        (self.stage / 'selected.img.gz').write_bytes(b'left by an earlier start')
        self.put()
        self.assertEqual(sorted(p.name for p in self.stage.iterdir()), ['ready', 'selected.tar'])

    def test_links(self):
        self.stage.symlink_to(self.updates, target_is_directory=True)
        with self.assertRaises(OSError):
            self.put()
        self.stage.unlink()
        self.put()
        f = self.stage / 'selected.tar'
        os.link(f, self.storage / 'copy')
        with self.assertRaises(other.Refused):
            self.take()
        self.assertEqual((self.storage / 'copy').read_bytes(), self.data)

    def test_request_fields(self):
        for bad in ([], {}, [self.name, True, 'x'], ['../../x.tar', 1, 'x'], [self.name, 1, 'x', 'yes']):
            self.put()
            (self.stage / 'ready').write_text(json.dumps(bad))
            with self.assertRaises(other.Refused):
                self.take()

    def test_change_before_question(self):
        self.put()
        (self.stage / 'selected.tar').write_bytes(self.data[:-1] + b'x')
        with self.assertRaises(other.Refused):
            self.take()
        self.assertFalse((self.stage / 'ready').exists())

    def test_change_after_question(self):
        with self.assertRaises(other.Refused):
            self.unpack(change=True)
        self.assertEqual(list((self.stage / '.tmp').iterdir()), [])

    def test_only_target(self):
        self.data = archive([('Generic/README', b'ignored'), ('Generic/target/README', b'ignored')])
        self.unpack()
        dest = self.stage / '.tmp/build/target'
        self.assertEqual(sorted(p.name for p in dest.iterdir()), ['KERNEL', 'KERNEL.md5', 'SYSTEM', 'SYSTEM.md5'])
        self.assertEqual((dest / 'KERNEL').read_bytes(), b'KERNEL')
        self.assertFalse((dest.parent / 'README').exists())

    def test_bad_archives(self):
        for data in (archive(link='KERNEL'), archive(omit='SYSTEM.md5'),
                     archive([('Generic/target/SYSTEM', b'duplicate')]), archive([('Other/target/SYSTEM', b'x')], 'SYSTEM')):
            with tempfile.TemporaryDirectory(dir=self.root) as tmp, self.assertRaises(other.Refused):
                other.unpack_tar(io.BytesIO(data), tmp, other.MAX_SIZE)
        with tempfile.TemporaryDirectory(dir=self.root) as tmp, self.assertRaises(other.Refused):
            other.unpack_tar(io.BytesIO(self.data), tmp, 4)

    def test_image_and_limit(self):
        self.name = 'Test.img.gz'
        self.data = gzip.compress(b'test image')
        self.unpack()
        self.assertEqual((self.stage / '.tmp/update.img').read_bytes(), b'test image')
        with tempfile.TemporaryDirectory(dir=self.root) as tmp, self.assertRaises(other.Refused):
            other.unpack_image(io.BytesIO(self.data), tmp, 9)

    def test_real_backup(self):
        settings = self.storage / '.kodi/userdata'
        settings.mkdir(parents=True)
        example = settings / 'guisettings.xml'
        example.write_bytes(b'<settings/>')
        folder = self.storage / '.hades-update/backups'
        folder.parent.mkdir(mode=0o700)
        state = self.storage / '.cache/hades-update'
        state.mkdir(parents=True)
        def backup(reserve):
            return client.backup(reserve, str(folder), '2.0.1', dirs=(str(settings.parent),),
                                 state_dir=str(state), now=1700000000)
        result, path = backup(0)
        self.assertEqual(result, client.MADE, path)
        with tarfile.open(path, 'r:*') as tar:
            self.assertEqual(tar.extractfile(str(example).lstrip('/')).read(), example.read_bytes())
        self.assertEqual(backup(1 << 62)[0], client.SKIPPED)
        self.assertTrue(Path(path).is_file())
        self.assertEqual(example.read_bytes(), b'<settings/>')

    def dialog(self, *, confirm=True, cancel=False, secure=False, busy=False, ok=True):
        # Deliberately pass a network URI. Only the basename should be shown.
        screen = Mock()
        screen.browse.return_value = 'smb://server/share/Example.tar'
        screen.yesno.return_value = confirm
        bar = Mock()
        bar.iscanceled.return_value = cancel
        stream = Mock()
        stream.size.return_value = len(self.data)
        stream.readBytes.side_effect = io.BytesIO(self.data).read
        gui = SimpleNamespace(Dialog=lambda: screen, DialogProgress=lambda: bar, DLG_YESNO_NO_BTN=11)
        oe = SimpleNamespace(_=lambda n: '%s' if n in (31903, 31904, 31908) else str(n),
                             xbmcm=SimpleNamespace(abortRequested=lambda: False))
        vfs = SimpleNamespace(File=Mock(return_value=stream))
        power = Mock()
        env = dict(oe=oe, xbmcgui=gui, os=SimpleNamespace(path=SimpleNamespace(
            join=os.path.join)), os_tools=power, hades_update=client,
            shutil=SimpleNamespace(disk_usage=lambda d: SimpleNamespace(free=1 << 40 if ok else 1)))
        handler = method('updates', 'install_another_build', env)
        instance = SimpleNamespace(HADES_DRIVE=str(self.storage))
        if busy:
            instance.update_in_progress = True
        put = other.stage
        stage = Mock(side_effect=put)
        with (patch.dict(sys.modules, hades_other=other, xbmcvfs=vfs),
              patch.object(other, 'stage', stage),
              patch.object(client, 'room_needed', lambda size: size * 2),
              patch.object(client, 'secure_boot', lambda: secure)):
            handler(instance, object())
        self.assertEqual(hasattr(instance, 'update_in_progress'), busy)
        # (3.0: with Secure Boot, what follows from it is said first, and the rest is the same)
        if secure and not busy:
            screen.textviewer.assert_called_once_with('31900', '34689')
            names = [c[0] for c in screen.method_calls]
            self.assertLess(names.index('textviewer'), names.index('browse'))
        else:
            screen.textviewer.assert_not_called()
        if busy:
            screen.browse.assert_not_called()
            vfs.File.assert_not_called()
        else:
            stream.close.assert_called_once()
            if ok:
                bar.close.assert_called_once()
        if ok and not (cancel or busy):
            screen.yesno.assert_called_once()
            call = screen.yesno.call_args
            self.assertEqual(call.kwargs['defaultbutton'], 11)
            self.assertNotIn('server', call.args[1])
            self.assertIn('Example.tar', call.args[1])
        if ok and confirm is True and not (cancel or busy):
            power.execute.assert_called_once_with('/usr/bin/systemctl --no-block reboot')
            self.assertTrue((self.stage / 'ready').is_file())
            self.assertFalse(list(self.updates.iterdir()))
        else:
            power.execute.assert_not_called()
            self.assertFalse((self.stage / 'ready').exists())

    def test_dialog(self):
        for opts in (dict(cancel=True), dict(secure=True), dict(busy=True), dict(confirm=False),
                     dict(confirm=None), dict(ok=False), dict(secure=True, confirm=False),
                     dict(secure=True, busy=True), {}):
            with self.subTest(opts=opts):
                self.dialog(**opts)
            shutil.rmtree(self.stage, ignore_errors=True)

    def test_prepare_changes_nothing(self):
        services = Mock(NET_LABELS={'test': 34144})
        services.net_state.return_value = 'test'
        def label(n):
            return {31913: '31913 %s / %s / %s', 31912: '31912 %s', 31915: '31915 %s'}.get(n, str(n))
        oe = SimpleNamespace(_=label, dictModules={'services': services})
        for present in (True, False):
            screen = Mock()
            env = dict(oe=oe, xbmcDialog=screen)
            with patch.dict(sys.modules, hades_update=client), patch.object(client, 'secure_boot', lambda: present):
                method('system', 'prepare_another_build', env)(SimpleNamespace(), object())
            screen.textviewer.assert_called_once()
            intro = '31912 32005 > 31900' + ('[CR][CR]34689' if present else '')
            screen.textviewer.assert_called_once_with(
                '31909', intro + '[CR][CR]31913 34144 / 34145 / 32001 > 34140')
            screen.reset_mock()
            with (patch.dict(sys.modules, hades_update=client), patch.dict(oe.dictModules, {}, clear=True),
                  patch.object(client, 'secure_boot', lambda: present)):
                method('system', 'prepare_another_build', env)(SimpleNamespace(), object())
            screen.textviewer.assert_called_once_with('31909', intro + '[CR][CR]31915 32001 > 34140')
        services.set_net_access.assert_not_called()
        services.choose_net_access.assert_not_called()

    def test_secure_boot_is_the_start(self):
        # (3.0) The files of the boot partition say that it is prepared; the kernel, whether this start is one of Secure Boot
        flash, state = self.root / 'esp', self.root / 'seal'
        flash.mkdir()
        self.assertFalse(client.secure_boot(str(flash), str(state)))
        for name in client.SECURE_BOOT_FILES:
            (flash / name).parent.mkdir(exist_ok=True, parents=True)
            (flash / name).touch()
        for text, want in ((None, True), ('unsealed secureboot=yes\n', True), ('unsealed secureboot=no\n', False),
                           ('sealed\n', True), ('xsecureboot=now\n', True)):
            if text is not None:
                state.write_text(text)
            self.assertIs(client.secure_boot(str(flash), str(state)), want, text)
        state.write_bytes(b'secureboot=no \xff')
        self.assertTrue(client.secure_boot(str(flash), str(state)))
        (flash / client.SECURE_BOOT_FILES[0]).unlink()
        self.assertFalse(client.secure_boot(str(flash), str(state)))

    def boot(self, action, *, answer=1, slot='empty', secure='no', missing='', failure=0, running='no',
             off='no', set=''):
        # Remap every real path in the selected functions. BusyBox has only
        # the applets needed by these functions on PATH. Chroot, console and
        # the boot partition are simulated. No external file is sourced.
        names = ('hades_other_prepare', 'hades_other_unpack', 'hades_other_reserve', 'hades_other_finish', 'hades_other_recover',
                 'hades_other_arch',
                 'check_is_compatible', 'hades_update_gate', 'hades_update_backup')
        functions = []
        for name in names:
            fn, = re.findall(r'^' + name + r'\(\) \{.*?^\}', SCRIPT, re.M | re.S)
            if name == 'check_is_compatible':
                fn = fn[:fn.index('  old_project_arch=')] + '  return 77\n}'
            if name == 'hades_update_gate':
                fn = fn[:fn.index('  if hades_off; then')] + '  return 77\n}'
            fn = re.sub(r'(?<![\w$])/(storage|sysroot|tmp|update|flash)(?=[/$";\s])', r'$R/\1', fn)
            fn = fn.replace('"/$IMAGE_KERNEL"', '"$R/$IMAGE_KERNEL"')
            self.assertNotRegex(fn, r'(?<![\w$R])/(storage|sysroot|tmp|update|flash)\b')
            functions.append(fn)
        bb = self.root / 'bin'
        bb.mkdir(exist_ok=True)
        for applet in ('rm', 'ls', 'mkdir', 'mv', 'stat', 'grep', 'cat', 'awk', 'tail', 'sed'):
            if not (bb / applet).exists():
                (bb / applet).symlink_to(BUSYBOX)
        for d in ('tmp', 'sysroot/usr/bin', 'sysroot/etc', 'update/etc', 'flash',
                  'storage/.cache/hades-update', 'storage/.hades-update'):
            (self.root / d).mkdir(exist_ok=True, parents=True)
        for name in ('usr/bin/python3', 'client', 'other'):
            (self.root / 'sysroot' / name).touch(mode=0o700)
        for choice, value in (('manual-updates', 'any'), ('backup-before-update', 'no')):
            (self.storage / '.cache/hades-update' / choice).write_text(value)
        pre = r'''
HADES_OTHER=no
HADES_OTHER_RESERVED=no
HADES_OTHER_CLIENT=/other
HADES_UPDATE_CLIENT=/client
HADES_UPDATE_TRUST=$R/storage/.hades-update
HADES_UPDATE_STATE=$R/storage/.cache/hades-update
HADES_FLASH_JOURNAL=$R/flash/journal
HADES_FLASH_OLD=$R/storage/.update/.tmp/old
UPDATE_DIR=$R/storage/.update
UPDATE_ROOT=$UPDATE_DIR
UPDATE_TAR=$R/storage/.hades-other/selected.tar
UPDATE_IMG_GZ=
IMAGE_KERNEL=KERNEL
OLD_KERNEL=123
OLD_SYSTEM=456
disk=LABEL=STORAGE
StartProgress() { :; }
StopProgress() { :; }
hades_screen_update() { :; }
hades_update_say() { :; }
hades_update_fail() { echo failure; }
hades_sb_installed() { [ "$SECURE" = yes ]; }
hades_sb_slot_state() { echo "$SLOT"; }
hades_sb_key() { [ "$SLOT" = key ]; }
hades_sb_missing() { echo "$MISSING"; }
hades_off() { [ "$OFF" = yes ]; }
hades_drive_setup() { HADES_DRIVE_SB=$RUNNING; }
hades_copies_keep() { echo "copy noted: $1"; }
hades_confirm() { echo "ask $1 $2${3:+ [$3]}"; return "$ANSWER"; }
hades_in_sysroot() {
    echo "call $5"
    case "$5" in
      recover) return 0;;
      take) [ -z "$REFUSED" ] || return 1; echo "Example.tar (100 bytes) SHA-256 demo" > "$1";;
      unpack) echo "unpack $6 in $UPDATE_DIR"; return "$FAILURE";;
      backup-other) echo 'hades_update: a copy of the settings is kept in test' > "$1"; return "$FAILURE";;
      *) return 1;;
    esac
}
'''
        env = dict(R=str(self.root), PATH=str(bb), ANSWER=str(answer), SLOT=slot, SECURE=secure,
                   MISSING=missing, FAILURE=str(failure), RUNNING=running, OFF=off)
        script = pre + set + '\n' + '\n'.join(functions) + '\n' + action + '\necho "rc=$? other=$HADES_OTHER root=$UPDATE_ROOT${HADES_OTHER_WHY:+ why=$HADES_OTHER_WHY}"\n'
        p = subprocess.run([BUSYBOX, 'sh'], input=script, cwd=self.root, env=env,
                           text=True, capture_output=True, timeout=10, check=True)
        self.assertEqual(p.stderr, '')
        return p.stdout

    def test_physical_choice(self):
        self.put()
        output = self.boot('hades_other_prepare')
        self.assertIn('ask other Example.tar', output)
        self.assertIn('rc=1 other=no root=' + str(self.updates), output)
        self.assertFalse((self.stage / 'selected.tar').exists())
        self.assertNotIn('call backup-other', output)
        # The stand-in above does not consume the ready marker.
        (self.stage / 'ready').unlink()
        self.put()
        output = self.boot('hades_other_prepare && hades_update_gate && hades_update_backup', answer=0)
        self.assertEqual(output.count('ask other '), 1)
        self.assertIn('call backup-other', output)
        self.assertIn('copy noted: test\n', output)
        self.assertIn('rc=0 other=yes root=' + str(self.stage), output)
        output = self.boot('hades_other_prepare && hades_update_backup', answer=0, failure=1)
        self.assertIn('rc=1 other=yes', output)
        for failure in (0, 1):
            output = self.boot('hades_other_prepare && hades_other_unpack', answer=0, failure=failure)
            self.assertIn('unpack demo in ' + str(self.stage) + '\n', output)
            self.assertIn(f'rc={failure} other=yes', output)

    def test_prepared_for_secure_boot(self):
        # (3.0) Secure Boot off: as on any other drive, and what follows is said where the drive is prepared for it. On:
        # only where the key of this computer can sign it; the init asks again before that (hades_sb_update).
        gate = 'hades_other_prepare && hades_update_gate'
        for opts, asked in ((dict(slot='key'), 'ask other Example.tar'), (dict(slot=''), 'ask other Example.tar'),
                            (dict(secure='yes', slot='key'), '[34677]\n'), (dict(secure='yes'), '[34677]\n'),
                            (dict(secure='yes', slot='key', running='yes'), 'SHA-256 demo\n')):
            self.put()
            output = self.boot(gate, answer=0, **opts)
            self.assertIn(asked, output)
            self.assertIn('rc=0 other=yes root=' + str(self.stage), output)
            (self.stage / 'ready').unlink(missing_ok=True)
        for opts in (dict(running='yes'), dict(running='yes', slot='key'), dict(running='yes', secure='yes'),
                     dict(running='yes', secure='yes', slot='')):
            self.put()
            output = self.boot(gate, answer=0, **opts)
            self.assertNotIn('ask other', output)
            self.assertIn('rc=1 other=no', output)
            self.assertIn('why=Secure Boot is on, and this drive has no key', output)
            self.assertFalse((self.stage / 'selected.tar').exists())
            (self.stage / 'ready').unlink(missing_ok=True)

    def test_every_protection_off(self):
        self.put()
        self.assertIn('rc=0 other=yes', self.boot('hades_other_prepare && hades_update_gate', answer=0, off='yes',
                                                  set='HADES_UPDATE_UNSURE=1'))

    def test_refused(self):
        self.put()
        (self.root / 'link').symlink_to('nothing')
        for opts in (dict(missing='certificate'), dict(set='LIVE=yes'),
                     dict(set='UPDATE_DISABLED=yes'), dict(set='disk='), dict(set='HADES_UPDATE_UNSURE=1'),
                     dict(set='REFUSED=yes'), dict(set=': > $R/flash/journal'),
                     dict(set='rm $R/flash/journal; HADES_UPDATE_TRUST=$R/link')):
            output = self.boot('hades_other_prepare', answer=0, **opts)
            self.assertNotIn('ask other', output)
            self.assertIn('rc=1 other=no', output)

    def test_architecture(self):
        self.boot(':')
        arch = 'DISTRO_ARCH="Generic.x86_64"\n'
        (self.root / 'sysroot/etc/os-release').write_text(arch + 'VARIANT_ID="hades"\n')
        target = self.root / 'update/etc/os-release'
        for text, rc in ((arch, 0), (arch + 'VARIANT_ID=another\n', 0), ('', 1),
                         (arch + arch, 1), ('DISTRO_ARCH=Generic.aarch64\n', 1)):
            target.write_text(text)
            out = self.boot('HADES_OTHER=yes\ncheck_is_compatible test')
            self.assertIn('rc=' + str(rc), out)
        self.assertIn('rc=77 other=no', self.boot('check_is_compatible test'))
        target.write_text(arch + '#' * 16384)
        self.assertIn('rc=1', self.boot('HADES_OTHER=yes\ncheck_is_compatible test'))
        target.unlink()
        target.symlink_to('../../sysroot/etc/os-release')
        self.assertIn('rc=1', self.boot('HADES_OTHER=yes\ncheck_is_compatible test'))

    def test_interrupted_recovery(self):
        self.put()
        (self.stage / '.tmp').mkdir()
        finish = 'HADES_OTHER_RESERVED=yes\nUPDATE_ROOT=$R/storage/.hades-other\nhades_other_finish'
        reserve = 'UPDATE_ROOT=$R/storage/.hades-other\nhades_other_reserve'
        self.assertIn('rc=0', self.boot(reserve + ' && [ $HADES_OTHER_RESERVED = yes ]'))
        self.assertTrue((self.updates / '.tmp/.selected-build').is_file())
        self.assertIn('rc=1', self.boot(reserve))
        old = self.updates / '.tmp/old'
        old.mkdir()
        for name in ('KERNEL', 'SYSTEM'):
            (old / name).write_text(name)
        note = self.updates / 'notes.txt'
        note.write_text('keep')
        journal = self.root / 'flash/journal'
        journal.touch()
        self.boot(finish)
        self.assertEqual((old / 'SYSTEM').read_text(), 'SYSTEM')
        self.assertEqual((old / 'KERNEL').read_text(), 'KERNEL')
        journal.unlink()
        self.boot('hades_other_finish')
        self.assertEqual((old / 'SYSTEM').read_text(), 'SYSTEM')
        self.boot(finish)
        self.assertFalse(old.exists())
        self.assertFalse((self.updates / '.tmp').exists())
        self.assertEqual(note.read_text(), 'keep')

    def test_power_loss(self):
        self.unpack()
        work = self.stage / '.tmp'
        (work / 'taken').write_text('notes.txt\n')
        (self.stage / 'KERNEL.check.md5').write_text('partial')
        action = 'UPDATE_ROOT=$R/storage/.hades-other\nhades_other_reserve'
        self.assertIn('rc=0', self.boot(action))
        old = self.updates / '.tmp/old'
        old.mkdir()
        (old / 'SYSTEM').write_text('old')
        journal = self.root / 'flash/journal'
        journal.touch()
        self.assertNotIn('call recover', self.boot('hades_other_recover'))
        self.assertEqual((old / 'SYSTEM').read_text(), 'old')
        journal.unlink()
        note = self.updates / 'notes.txt'
        note.write_text('keep')
        self.assertIn('call recover', self.boot('hades_other_recover'))
        self.assertFalse((self.updates / '.tmp').exists())
        other.recover(str(self.stage))
        self.assertEqual(list(self.stage.iterdir()), [])
        self.assertEqual(note.read_text(), 'keep')
        self.assertNotIn('call recover', self.boot('hades_other_recover'))
        self.put()
        self.take()

    def test_unrelated_recovery(self):
        self.unpack()
        tmp = self.updates / '.tmp'
        (tmp / 'old').mkdir(parents=True)
        keep = tmp / 'old/KERNEL'
        keep.write_text('ordinary')
        self.boot('hades_other_recover')
        self.assertEqual(keep.read_text(), 'ordinary')
        self.assertFalse((self.stage / '.tmp/previous-system').exists())
        (tmp / '.selected-build').touch()
        (tmp / 'old/.note').write_text('keep')
        self.assertNotIn('call recover', self.boot('hades_other_recover'))
        self.assertEqual((tmp / 'old/.note').read_text(), 'keep')
        self.assertEqual(keep.read_text(), 'ordinary')
        (tmp / 'old/.note').unlink()
        (tmp / 'old/SYSTEM').symlink_to(keep)
        self.assertNotIn('call recover', self.boot('hades_other_recover'))
        self.assertTrue((tmp / 'old/SYSTEM').is_symlink())
        self.assertEqual(keep.read_text(), 'ordinary')
        work = self.stage / '.tmp'
        (work / 'notes.txt').write_text('keep')
        with self.assertRaises(other.Refused):
            other.recover(str(self.stage))
        self.assertEqual((work / 'notes.txt').read_text(), 'keep')
        (work / 'notes.txt').unlink()
        (work / 'mnt').symlink_to(tmp)
        with self.assertRaises(other.Refused):
            other.recover(str(self.stage))
        self.assertEqual(keep.read_text(), 'ordinary')
        (work / 'mnt').unlink()
        (self.stage / 'ready').write_text('keep')
        self.assertNotIn('call recover', self.boot('hades_other_recover'))
        with self.assertRaises(other.Refused):
            other.recover(str(self.stage))
        self.assertEqual((self.stage / 'ready').read_text(), 'keep')

    def test_abandoned_image(self):
        self.put()
        self.take()
        work = self.stage / '.tmp'
        (work / 'mnt').mkdir(parents=True)
        (work / 'update.img').write_bytes(b'partial')
        (work / 'reservation').mkdir()
        (work / 'reservation/.selected-build').touch()
        other.recover(str(self.stage))
        self.assertEqual(list(self.stage.iterdir()), [])
        self.put()

    def test_order(self):
        body, = re.findall(r'^check_update\(\) \{.*?^\}', SCRIPT, re.M | re.S)
        steps = ('if ! hades_other_prepare;', 'if ! hades_update_gate;', 'hades_other_unpack || TARRESULT',
                 'hades_other_unpack || GZRESULT', 'if ! check_is_compatible', 'if ! hades_update_incoming;',
                 'if ! hades_update_backup;', '&& ! hades_other_reserve;', '\n    hades_update_flash\n')
        self.assertLess(body.index('  hades_other_recover\n'), body.index(steps[0]))
        positions = [body.index(step) for step in steps]
        self.assertEqual(positions, sorted(positions))
        self.assertIn('[ "$HADES_OTHER" = yes ] || [ "$HADES_BOOTLOADER" = no ] || update_bootloader', body)
        self.assertEqual(len(re.findall(r'^\s*HADES_OTHER=yes$', SCRIPT, re.M)), 1)
        self.assertIn('if ! hades_confirm other "$detail" "$facts"; then', SCRIPT)
        for flag in ('.nocheck', '.nocompat'):
            self.assertIn('if [ "$HADES_OTHER" = yes ] || [ ! -f "$UPDATE_ROOT/' + flag + '" ]; then', body)


if __name__ == '__main__':
    unittest.main(argv=sys.argv[:1], verbosity=2)
