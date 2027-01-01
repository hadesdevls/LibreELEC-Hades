# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
'''same_test.py: the commands of the installer for Linux that people and scripts already use say, do and give back what
they did in the release given as the other program (2.0.1), byte for byte.

  same_test.py <installer> <installer of before> <folder> [<language>...]    every scene with the two, in English,
                                                               Spanish and German, or in the languages that are named
  same_test.py --play <installer> <folder> <language>          (one of them alone, its scenes as JSON: what the first uses)

A scene is a command line, what the person types, and a PC made of files: disks that are files, a folder of EFI
variables, a channel signed with keys of the test. The program runs its own main() with them; only what needs a real
disk, root or the network is put in its place, the same for the two. Compared: every byte printed, what is asked and in
which order, what main() gives back, every file left (each disk, each EFI variable, each file downloaded or copied, with
its SHA-256), and the lines of the log. The number of the program's own version is written VERSION in both, and in the
log of the program of before the folder of the person as [user], that 3.0 does not say.
What 3.1 says otherwise is written in as_now(), and is held to letter by letter too.
Of the help (--help, or a command that is not one) every line of before has to be there, in its order: new commands may
be added to it.'''

import concurrent.futures
import contextlib
import hashlib
import importlib.util
import io
import json
import os
import re
import shutil
import stat
import struct
import subprocess
import sys
import types

MIB = 1024 * 1024
NAME = 'LibreELEC-Hades-Installer.py'
ROOT, RELEASE = bytes([7] * 32), bytes([8] * 32)
FULL = ('ebd0a0a2-b9e5-4433-87c0-68b99b26c7c7', 4 * MIB, 1024 * MIB)


class Numbers:
    '''Numbers that are the same in each scene of each program, where the program takes them at random.'''

    def __init__(self):
        self.again()

    def again(self):
        self.count = 0

    def urandom(self, n):
        out = b''
        while len(out) < n:
            self.count += 1
            out += hashlib.sha256(b'same %d' % self.count).digest()
        return out[:n]


def load(path, numbers):
    real_urandom, os.urandom = os.urandom, numbers.urandom
    try:
        spec = importlib.util.spec_from_file_location('hades_installer', path)
        m = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(m)
    finally:
        os.urandom = real_urandom
    return m


class Stage:
    '''The PC of a scene: what the program reads and writes, in a folder.'''

    def __init__(self, m, folder, numbers):
        self.m, self.folder, self.numbers = m, folder, numbers
        self.disks, self.root, self.channel, self.efi, self.restarted = [], True, {}, True, 0
        self.version = ('2.0', 2000099, 300 * MIB)
        self.vars = os.path.join(folder, 'vars')
        os.makedirs(self.vars)
        self.storage = os.path.join(folder, 'storage')
        os.makedirs(self.storage)

    def path(self, name):
        return os.path.join(self.folder, name)

    def write(self, name, data):
        with open(self.path(name), 'wb') as f:
            f.write(data)
        return self.path(name)

    def disk(self, name, size=24 * MIB, transport='usb', model='Test Stick', serial='AB12CD34', hades=False, **more):
        d = self.m.Disk(name)
        d.path, d.size, d.dev, d.model, d.serial = self.path(name), size, '8:%d' % (16 * (len(self.disks) + 1)), model, serial
        d.transport, d.sector, d.known = transport, 512, True
        if not os.path.exists(d.path):
            if hades:
                self.m._gpt_disk(d.path, size, [FULL, (self.m.LINUX_TYPE, 1032 * MIB, 32 * MIB)])
            else:
                with open(d.path, 'wb') as f:
                    f.truncate(size)
        if hades:
            fd, read = self.m.disk_reader(d.path)
            parts = self.m.read_gpt(read)
            os.close(fd)
            for i, (kind, at, length, number) in enumerate(parts):
                p = self.m.Part(f'{name}{number}', number, at, length, d.dev + '.%d' % number)
                p.path = d.path + str(number)
                p.fstype, p.label = (('vfat', 'LIBREELEC'), ('ext4', 'STORAGE'))[i]
                d.partitions.append(p)
        for k, v in more.items():
            setattr(d, k, v)
        self.disks.append(d)
        return d

    # ---- what takes the place of the real PC

    def ready(self):
        m, stage = self.m, self

        def fake_ioctl(fd, what, data=b''):
            if what == m.BLKGETSIZE64:
                return struct.pack('<Q', os.fstat(fd).st_size)
            if what == m.BLKSSZGET:
                return struct.pack('i', 512)
            if what in (m.BLKFLSBUF, m.BLKRRPART):
                return b''
            raise OSError(25, 'Inappropriate ioctl for device')

        class Efi(m._TestEfi):
            pass

        class FakeMounted:
            def __init__(self, device, dev, fstype, readonly, check=None):
                self.point = stage.storage

            def __enter__(self):
                return self

            def __exit__(self, *exc):
                return False

        def pair(url, limit):
            data = stage.channel.get(url.rsplit('/', 1)[1])
            if data is None:
                raise m.Missing(url)
            return data

        def ranges(url, start):
            data = stage.channel[url.rsplit('/', 1)[1]]
            return 206 if start else 200, io.BytesIO(data[start:]), len(data) - start

        def restart():
            stage.restarted += 1

        m.fcntl = types.SimpleNamespace(ioctl=fake_ioctl)
        m.list_disks = lambda keep=(), *a, **k: list(stage.disks)
        m.opened_is = lambda *a, **k: True
        m.part_is = lambda *a, **k: True
        m.Mounted = FakeMounted
        m.installed_release = lambda *a: stage.version
        m.efi_of_this_pc = lambda: Efi(stage.vars) if stage.efi else None
        m.pc_key = lambda dmi=None: 'F11'
        m.restart_pc = restart
        m.fetch = pair
        m.http_range = ranges
        m.subprocess = types.SimpleNamespace(PIPE=-1, STDOUT=-2, DEVNULL=-3, run=stage.run, Popen=stage.popen)
        m.openssl_path = lambda: None
        m._LOG_WORDS.clear()
        m._LOG_KEY = b'k' * 32
        m.RELEASE_KEYS = (m._b64(m.test_public_key(RELEASE)),)
        m.ROOT_KEYS = (m._b64(m.test_public_key(ROOT)),)

    def run(self, command, **how):
        with open(self.path('programs'), 'a') as f:
            f.write(json.dumps(command) + '\n')
        return types.SimpleNamespace(returncode=0, stdout='')

    def popen(self, command, **how):
        '''What goes with the writing and changes nothing: that the PC does not go to sleep (awake).'''
        assert os.path.basename(command[0]) == 'systemd-inhibit', command
        return types.SimpleNamespace(stdin=io.BytesIO(), wait=lambda: 0)

    # ---- the files of a release

    def sign_sums(self, name, data):
        m = self.m
        listing = (hashlib.sha256(data).hexdigest() + '  ' + name + '\n').encode()
        self.write('SHA256SUMS', listing)
        self.write('SHA256SUMS.sig', m._sig_file(RELEASE, m.SUMS_LABEL, listing).encode())

    def publish(self, *releases, policy=True, **how):
        m = self.m
        listing = m._catalog(list(releases))
        self.channel[m.RELEASES_NAME] = listing
        self.channel[m.RELEASES_NAME + '.sig'] = m._one_sig(how.get('seed', RELEASE), m.RELEASES_PREFIX, listing, m.RELEASES_SIGNATURE_FORMAT)
        if policy:
            p = m._policy(1, (ROOT,), (RELEASE,), how.get('floor', 0), how.get('revoked', ()))
            self.channel[m.POLICY_NAME], self.channel[m.POLICY_NAME + '.sig'] = p, m._policy_sig(p, [ROOT])

    def next_to(self, *releases, **how):
        self.publish(*releases, **how)
        for name, data in self.channel.items():
            self.write(name, data)


# ---- the scenes: scene_<name>(stage) prepares the PC and gives (the arguments, the answers), or a list of them

IMAGES = {}  # (each made once by each program)


def image(s, signed=True, name='LibreELEC-Hades-9.9-Generic.x86_64.img', **how):
    kind = tuple(sorted(how.items()))
    if kind not in IMAGES:
        IMAGES[kind] = s.m._id_image(**how)[0]
    raw = IMAGES[kind]
    path = s.write(name, raw)
    if signed:
        s.sign_sums(name, raw)
    return path


def scene_write_usb(s):
    s.disk('sdz')
    return ['write', image(s), '--to', '/dev/sdz'], ['sdz']


def scene_write_choose(s):
    s.disk('sdy', running=['/'], system=['/ on sdy1'], transport='nvme', model='System disk', serial='SYS00001')
    s.disk('sdz')
    s.disk('sdx', size=8 * MIB, serial='', model='')
    return ['write', image(s)], ['1', 'sdz']


def scene_write_no_number(s):
    s.disk('sdz')
    return ['write', image(s)], ['']


def scene_write_nothing_to_use(s):
    s.disk('sdy', running=['/'], transport='sata')
    return ['write', image(s)], ['1']


def scene_write_not_confirmed(s):
    s.disk('sdz')
    return ['write', image(s), '--to', 'sdz'], ['sda']


def scene_write_system_disk(s):
    s.disk('sdy', running=['/'], transport='sata')
    return ['write', image(s), '--to', '/dev/sdy'], ['sdy']


def scene_write_no_such_drive(s):
    return ['write', image(s), '--to', '/dev/sdq'], []


def scene_write_inside(s):
    s.disk('sdw', transport='sata', model='Disk inside', serial='QM0000042')
    return ['write', image(s, hides=4, others=True), '--to', '/dev/sdw'], ['ERASE 0042']


def scene_write_inside_wrong_serial(s):
    s.disk('sdw', transport='sata', model='Disk inside', serial='QM0000042')
    return ['write', image(s, hides=4, others=True), '--to', '/dev/sdw'], ['ERASE 0043']


def scene_write_inside_mounted(s):
    s.disk('sdw', transport='sata', serial='QM0000042', mounts=[('/media/me/DATA', '/dev/sdw1')])
    return ['write', image(s, hides=4, others=True), '--to', '/dev/sdw'], ['ERASE 0042']


def scene_write_mounted_usb(s):
    s.disk('sdz', mounts=[('/media/me/STICK', '/dev/sdz1')])
    return ['write', image(s), '--to', '/dev/sdz'], ['sdz']


def scene_write_unsigned(s):
    s.disk('sdz')
    return ['write', image(s, signed=False), '--to', '/dev/sdz'], ['continue', 'sdz']


def scene_write_unsigned_no(s):
    s.disk('sdz')
    return ['write', image(s, signed=False), '--to', '/dev/sdz'], ['']


def scene_write_changed(s):
    s.disk('sdz')
    path = image(s)
    with open(path, 'r+b') as f:
        f.seek(9 * MIB)
        f.write(b'another')
    return ['write', path, '--to', '/dev/sdz'], ['CONTINUE', 'sdz']


def scene_write_not_an_image(s):
    return ['write', s.write('x.img', b'nothing' * 100)], []


def scene_write_no_file(s):
    return ['write', s.path('none.img')], []


def scene_write_nothing_found(s):
    return ['write'], []


def scene_write_not_root(s):
    s.root = False
    return ['write', image(s), '--to', '/dev/sdz'], ['sdz']


def scene_write_diagnostics_old_image(s):
    s.disk('sdz')
    return ['write', image(s), '--to', '/dev/sdz', '--diagnostics'], ['sdz']


def scene_write_no_openssl(s):
    s.disk('sdz')
    return ['write', image(s), '--to', '/dev/sdz', '--secure-boot'], ['sdz']


def scene_write_small_drive(s):
    s.disk('sdz', size=12 * MIB)
    return ['write', image(s), '--to', '/dev/sdz'], ['sdz']


def scene_write_4kn(s):
    s.disk('sdz', sector=4096)
    return ['write', image(s), '--to', '/dev/sdz'], ['sdz']


def scene_write_to_file(s):
    s.write('drive.img', b'\xaa' * (24 * MIB))
    return ['write', image(s), '--to-file', s.path('drive.img')], []


def update_file(s, version='2.1', serial=2010099, signed='releases', min_serial=1):
    data = b'the update file of a test ' * 4096
    r = s.m._release(version, serial, min_serial, tar=data)
    path = s.write(r['file']['name'], data)
    if signed == 'releases':
        s.next_to(r)
    elif signed == 'sums':
        s.sign_sums(r['file']['name'], data)
    return path


def hades_drive(s, **more):
    return s.disk('sdh', size=1100 * MIB, hades=True, model='Hades drive', serial='HD000001', **more)


def scene_update(s):
    hades_drive(s)
    return ['update', update_file(s), '--to', '/dev/sdh'], ['UPDATE']


def scene_update_choose(s):
    s.disk('sdz')
    hades_drive(s)
    return ['update', update_file(s)], ['1', 'update']


def scene_update_not_confirmed(s):
    hades_drive(s)
    return ['update', update_file(s), '--to', '/dev/sdh'], ['no']


def scene_update_sums_only(s):
    hades_drive(s)
    return ['update', update_file(s, signed='sums'), '--to', '/dev/sdh'], ['UPDATE']


def scene_update_unsigned(s):
    hades_drive(s)
    return ['update', update_file(s, signed=None), '--to', '/dev/sdh'], ['UPDATE']


def scene_update_older(s):
    hades_drive(s)
    return ['update', update_file(s, '1.4', 1040099), '--to', '/dev/sdh'], ['UPDATE']


def scene_update_too_old(s):
    hades_drive(s)
    return ['update', update_file(s, min_serial=2005000), '--to', '/dev/sdh'], ['UPDATE']


def scene_update_same_release(s):
    hades_drive(s)
    return ['update', update_file(s, '2.0', 2000099), '--to', '/dev/sdh'], ['UPDATE']


def scene_update_other_updates(s):
    hades_drive(s)
    os.makedirs(os.path.join(s.storage, '.update'))
    s.write('storage/.update/LibreELEC-Hades-1.9.tar', b'old')
    return ['update', update_file(s), '--to', '/dev/sdh'], ['UPDATE', 'REMOVE']


def scene_update_other_updates_kept(s):
    hades_drive(s)
    os.makedirs(os.path.join(s.storage, '.update'))
    s.write('storage/.update/LibreELEC-Hades-1.9.tar', b'old')
    return ['update', update_file(s), '--to', '/dev/sdh'], ['UPDATE', '']


def scene_update_no_version(s):
    hades_drive(s)
    s.version = (None, None, None)
    return ['update', update_file(s), '--to', '/dev/sdh'], ['UPDATE']


def scene_update_no_hades(s):
    s.disk('sdz')
    return ['update', update_file(s), '--to', '/dev/sdz'], ['UPDATE']


def scene_update_not_a_tar(s):
    return ['update', image(s)], []


def scene_update_secure_boot_no_proof(s):
    hades_drive(s)
    return ['update', update_file(s, signed='sums'), '--to', '/dev/sdh', '--secure-boot'], ['UPDATE']


def scene_update_not_root(s):
    s.root = False
    return ['update', update_file(s)], []


def listed_drives(s, *serials):
    '''HadesDrives with the storage of the drive sdh and other two.'''
    m = s.m
    h = m.hades_on(hades_drive(s).path)
    data, n = b'', 0
    for k, u in enumerate(('0a0a0a0a-0000-4000-8000-00000000000a', h.storage_uuid, '0c0c0c0c-0000-4000-8000-00000000000c')):
        at, data = m.drives_with(data, n, u, bytes([k + 1]) * 32, 100 + k)
        n = m.drives_count(data)
    m._vars(s.vars, {m.DRIVES_NAME: (m.HADES_GUID, data), 'MokList': (m.SHIM_GUID, b'\x01' * 40)})
    return h


def scene_forget_drive(s):
    listed_drives(s)
    return ['forget', '--to', '/dev/sdh'], ['yes']


def scene_forget_drive_no(s):
    listed_drives(s)
    return ['forget', '--to', '/dev/sdh'], ['']


def scene_forget_nothing_named(s):
    listed_drives(s)
    return ['forget'], []


def scene_forget_both_named(s):
    listed_drives(s)
    return ['forget', '--to', '/dev/sdh', '--all'], ['yes']


def scene_forget_all(s):
    listed_drives(s)
    return ['forget', '--all'], ['y']


def scene_forget_none(s):
    return ['forget', '--all'], ['y']


def scene_forget_no_such_drive(s):
    listed_drives(s)
    return ['forget', '--to', '/dev/sdq'], ['yes']


def scene_forget_no_hades(s):
    listed_drives(s)
    s.disk('sdz')
    return ['forget', '--to', '/dev/sdz'], ['yes']


def scene_forget_not_listed(s):
    listed_drives(s)
    s.m._gpt_disk(s.path('sdk'), 1100 * MIB, [FULL, (s.m.LINUX_TYPE, 1032 * MIB, 32 * MIB)])
    s.disk('sdk', size=1100 * MIB, hades=True)
    return ['forget', '--to', '/dev/sdk'], ['yes']


def scene_forget_damaged(s):
    s.m._vars(s.vars, {s.m.DRIVES_NAME: (s.m.HADES_GUID, b'HadesDrv\x02\x01' + bytes(6))})
    return ['forget', '--all'], ['yes']


def scene_forget_no_uefi(s):
    s.efi = False
    return ['forget', '--all'], ['yes']


def scene_forget_not_root(s):
    s.root = False
    return ['forget', '--all'], ['yes']


def firmware(s, numbers, active=True, only_device=False):
    m = s.m
    h = m.hades_on(hades_drive(s).path)
    me = m._node(1, 1, bytes((0, 6))) if only_device else m._hd(1, h.system_uuid)
    entries = {1: m._load_option(1, 'Windows Boot Manager', m._hd(1, '0d0d0d0d-0000-4000-8000-00000000000d')),
               5: m._load_option(1 if active else 0, 'UEFI: HADES, Partition 1', me)}
    m._vars(s.vars, dict([('BootOrder', (m.GLOBAL_GUID, struct.pack('<%dH' % len(numbers), *numbers))),
                          ('BootCurrent', (m.GLOBAL_GUID, b'\x01\x00'))] +
                         [(f'Boot{n:04X}', (m.GLOBAL_GUID, b)) for n, b in entries.items()]))


def scene_boot_next(s):
    firmware(s, (1, 5))
    return ['boot-next'], ['yes']


def scene_boot_next_no(s):
    firmware(s, (1, 5))
    return ['boot-next'], ['no']


def scene_boot_next_off(s):
    firmware(s, (1, 5), active=False)
    return ['boot-next'], ['yes']


def scene_boot_next_no_entry(s):
    firmware(s, (1, 5), only_device=True)
    return ['boot-next'], ['yes']


def scene_boot_next_no_hades(s):
    firmware(s, (1, 5))
    s.disks[:] = []
    return ['boot-next'], ['yes']


def scene_boot_next_two(s):
    firmware(s, (5, 1))
    s.disk('sdh', size=1100 * MIB, hades=True)
    return ['boot-next'], ['yes']


def scene_boot_next_no_uefi(s):
    s.efi = False
    return ['boot-next'], ['yes']


def scene_boot_next_no_order(s):
    return ['boot-next'], ['yes']


def scene_boot_next_not_root(s):
    s.root = False
    return ['boot-next'], ['yes']


def releases(s):
    out = []
    for version, serial in (('2.1', 2010099), ('2.0', 2000099), ('1.4', 1040099)):
        tar, img = f'tar {version} '.encode() * 5000, f'img {version} '.encode() * 9000
        r = s.m._release(version, serial, tar=tar, img=img)
        s.channel[r['file']['name']], s.channel[r['image']['name']] = tar, img
        out.append(r)
    return out


def into(s, *more):
    os.makedirs(s.path('downloads'), exist_ok=True)
    return ['download', '--folder', s.path('downloads')] + list(more)


def scene_download_list(s):
    s.publish(*releases(s))
    return into(s, '--list'), []


def scene_download_newest(s):
    s.publish(*releases(s))
    return into(s), ['']


def scene_download_number(s):
    s.publish(*releases(s))
    return into(s), ['3']


def scene_download_wrong_number(s):
    s.publish(*releases(s))
    return into(s), ['9']


def scene_download_version(s):
    s.publish(*releases(s))
    return into(s, '--version', '2.0', '--update-file'), []


def scene_download_no_version(s):
    s.publish(*releases(s))
    return into(s, '--version', '7.0'), []


def scene_download_withdrawn(s):
    s.publish(*releases(s), revoked=[2000099])
    return into(s, '--list'), []


def scene_download_there(s):
    rs = releases(s)
    s.publish(*rs)
    os.makedirs(s.path('downloads'))
    s.write('downloads/' + rs[0]['image']['name'], s.channel[rs[0]['image']['name']])
    return into(s, '--version', '2.1'), []


def scene_download_other_there(s):
    rs = releases(s)
    s.publish(*rs)
    os.makedirs(s.path('downloads'))
    s.write('downloads/' + rs[0]['image']['name'], b'another file')
    return into(s, '--version', '2.1'), []


def scene_download_no_policy(s):
    s.publish(*releases(s), policy=False)
    return into(s, '--version', '2.1'), []


def scene_download_wrong_signature(s):
    s.publish(*releases(s), seed=ROOT)
    return into(s, '--version', '2.1'), []


def scene_download_nothing_there(s):
    return into(s), []


def scene_download_no_folder(s):
    return ['download', '--folder', s.path('none')], []


def scene_download_wrong_bytes(s):
    rs = releases(s)
    s.publish(*rs)
    s.channel[rs[0]['image']['name']] = bytes(len(s.channel[rs[0]['image']['name']]))
    return into(s, '--version', '2.1'), []


def scene_verify_signed(s):
    return ['verify', image(s)], []


def scene_verify_unsigned(s):
    return ['verify', image(s, signed=False)], []


def scene_verify_changed(s):
    path = image(s)
    with open(path, 'r+b') as f:
        f.write(b'another')
    return ['verify', path], []


def scene_verify_catalog(s):
    return ['verify', update_file(s)], []


def scene_verify_withdrawn(s):
    data = b'withdrawn'
    r = s.m._release('1.4', 1040099, tar=data)
    path = s.write(r['file']['name'], data)
    s.next_to(r, revoked=[1040099])
    return ['verify', path], []


def scene_verify_no_file(s):
    return ['verify'], []


def scene_list(s):
    s.disk('sdy', running=['/', '/boot/efi'], system=['/ on sdy2'], transport='nvme', model='System disk', serial='SYS00001')
    s.disk('sdz', mounts=[('/media/me/STICK', '/dev/sdz1')])
    hades_drive(s)
    s.disk('sdr', transport='sata', members=[('/dev/sdr1', 'linux_raid_member')], serial='RAID0001')
    s.disk('sdk', transport='sata', sector=4096, serial='4KN00001')
    s.disk('mmcblk0boot0', transport='mmc', mmc_type='MMC')
    s.disk('sdo', transport='other', serial='', model='', readonly=True)
    s.root = False
    return ['list'], []


def scene_list_none(s):
    s.root = False
    return ['list'], []


def scene_language_unknown(s):
    return ['list', '--language', 'xx'], []


def scene_keys(s):
    return ['--keys'], []


# (the help: every line of before in it, in its order)
def scene_help_asked(s):
    return ['--help'], []


def scene_help_nothing_given(s):
    return [], []


def scene_help_not_a_command(s):
    return ['format'], []


def scene_help_too_many(s):
    return ['verify', 'a', 'b'], []


SCENES = {n[6:]: f for n, f in list(globals().items()) if n.startswith('scene_')}


ZEROS = bytes(4 * MIB)


def left(folder):
    '''{path: SHA-256} of every file left in the folder of a scene but the log and the program.'''
    out = {}
    for base, _, names in os.walk(folder):
        for n in names:
            p = os.path.join(base, n)
            if n in (NAME, 'LibreELEC-Hades-Installer.log'):
                continue
            h = hashlib.sha256()
            with open(p, 'rb') as f:
                for piece in iter(lambda: f.read(4 * MIB), b''):
                    h.update(b'zeros' if piece == ZEROS else piece)
            st = os.lstat(p)
            out[os.path.relpath(p, folder)] = [h.hexdigest(), st.st_size, stat.S_IMODE(st.st_mode)]
    return out


def play(program, folder, language):
    '''Every scene with the program, in the language: {scene: what came of it}.'''
    numbers, out = Numbers(), {}
    os.umask(0o022)
    for name, scene in SCENES.items():
        here = os.path.join(folder, name)
        os.makedirs(here)
        path = os.path.join(here, NAME)
        shutil.copyfile(program, path)
        numbers.again()
        m = load(path, numbers)
        real = os.urandom, os.geteuid, m.uuid.uuid4, m.time.time, sys.stdin, os.getcwd()
        os.urandom = numbers.urandom
        m.uuid.uuid4 = lambda: m.uuid.UUID(bytes=numbers.urandom(16), version=4)
        s = Stage(m, here, numbers)
        s.ready()
        argv, answers = scene(s)
        argv = [s.path(a[5:]) if a.startswith('/dev/') and os.path.exists(s.path(a[5:])) else a for a in argv]
        # (a disk of a scene is a file: named by its path, it is taken by its name, as a node of /dev is)
        argv = [os.path.basename(a) if i and argv[i - 1] == '--to' else a for i, a in enumerate(argv)]
        said = io.StringIO()
        os.geteuid = lambda root=s.root: 0 if root else 1000
        sys.stdin = io.StringIO(''.join(a + '\n' for a in answers))
        for n in ('DISPLAY', 'WAYLAND_DISPLAY', 'SUDO_USER', 'SUDO_UID', 'SUDO_GID', 'PKEXEC_UID'):
            os.environ.pop(n, None)
        os.environ['HOME'] = here
        os.chdir(here)
        try:
            with contextlib.redirect_stdout(said):
                rc = m.main(argv if '--language' in argv else argv + (['--language', language] if argv else []))
            rest = sys.stdin.read()
        except Exception as e:
            rc, rest = f'{type(e).__name__}: {e}', ''
        finally:
            os.urandom, os.geteuid, m.uuid.uuid4, m.time.time, sys.stdin = real[:5]
            os.chdir(real[5])
        version = re.compile(r'(?<![0-9.])' + re.escape(m.PROGRAM_VERSION) + r'(?![0-9.])')
        text = said.getvalue()
        if name.startswith('help'):
            text = version.sub('VERSION', text)
        logged = []
        if os.path.exists(os.path.join(here, 'LibreELEC-Hades-Installer.log')):
            with open(os.path.join(here, 'LibreELEC-Hades-Installer.log'), encoding='utf-8') as f:
                logged = [line[21:] for line in f.read().splitlines()]
            logged[0] = version.sub('VERSION', logged[0], count=1)
            if not hasattr(m, '_USER_FOLDER'):  # (2.0.1: 3.0 writes it so by itself, and its own self-test looks at every form)
                logged = [re.sub(r'(?<![\w.])(/home/|/media/)[^/\s\'"]+', r'\1[user]', line) for line in logged]
        out[name] = {'rc': rc, 'said': text, 'log': logged, 'left': left(here), 'restarted': s.restarted, 'not asked': rest}
        shutil.rmtree(here)
    return out


# What 3.1 says otherwise, and nothing else: how a write ends (the line of before, and now the steps one by one), the usual keys of
# the boot menu, and the languages that there are. (The line of before of each: a drive, a disk inside the PC, and the keys.)
BEFORE = {
    'en': ('Unplug the drive and start the PC from it (the boot menu of the PC: F8, F11, F12 or Esc, depending on the maker). The first start '
           'makes the storage as large as the drive.',
           'Start the PC from that disk (the boot menu of the PC: F8, F11, F12 or Esc, depending on the maker). The first start makes the '
           'storage as large as the disk.',
           'Common keys: ASUS F8 (laptops Esc), MSI F11, Gigabyte F12, ASRock F11, Dell F12, HP F9, Lenovo F12, Acer F12, Intel NUC F10. The '
           'manual of the PC says it for sure.'),
    'es': ('Desconecta la unidad y arranca el PC desde ella (el menú de arranque del PC: F8, F11, F12 o Esc, según el fabricante). El primer '
           'arranque hace el almacenamiento tan grande como la unidad.',
           'Arranca el PC desde ese disco (el menú de arranque del PC: F8, F11, F12 o Esc, según el fabricante). El primer arranque hace el '
           'almacenamiento tan grande como el disco.',
           'Teclas habituales: ASUS F8 (portátiles Esc), MSI F11, Gigabyte F12, ASRock F11, Dell F12, HP F9, Lenovo F12, Acer F12, Intel NUC '
           'F10. El manual del PC lo dice con seguridad.'),
    'de': ('Ziehen Sie das Laufwerk ab und starten Sie den PC davon (das Bootmenü des PCs: F8, F11, F12 oder Esc, je nach Hersteller). Beim '
           'ersten Start wird der Speicher so groß wie das Laufwerk.',
           'Starten Sie den PC von diesem Datenträger (das Bootmenü des PCs: F8, F11, F12 oder Esc, je nach Hersteller). Beim ersten Start wird '
           'der Speicher so groß wie der Datenträger.',
           'Gängige Tasten: ASUS F8 (Laptops Esc), MSI F11, Gigabyte F12, ASRock F11, Dell F12, HP F9, Lenovo F12, Acer F12, Intel NUC F10. Das '
           'Handbuch des PCs nennt sie verlässlich.')}


def as_now(said, m, language):
    '''What the program of before said, as 3.1 has to say it (m: the program of now, for its texts).'''
    m.LANGUAGE = language
    drive, disk, keys = BEFORE[language]
    for line, first, choose in ((drive, 'Restart the PC with the drive plugged in', m.T('Then choose the entry of the drive that says UEFI.')),
                                (disk, 'Restart the PC', m.F('Then choose {0}.', 'Disk inside'))):
        key = m.F('Restart, and as soon as the PC turns on press {0} several times: it is the usual key of this make of PC. If it does nothing, try '
                  'F7, F8, F9, F10, F11, F12 or Esc.', 'F11')
        said = said.replace(line + '\n', f'''
{m.T('Now, try it')}:
  1. {m.T(first)}
  2. {m.T('Does your other system start again?')}
     {key} {choose}
  3. {m.T('Hades guides you from there')}
     {m.T('The first time, Hades prepares its space and restarts by itself; if the other system starts, choose Hades again.')}
''')
    said = said.replace(keys, m.T('Common keys: ASUS F8 (laptops Esc); MSI and ASRock F11; Gigabyte, Dell, Lenovo and Acer F12; HP F9; Intel NUC F10; '
                                  'many mini PCs F7. It can change from one model to another: the manual of the PC says it for sure.'))
    return said.replace('zh_tw, ja, ko, not', 'zh_tw, ja, ko, ar, he, fa, not').replace('zh_tw|ja|ko\n', 'zh_tw|ja|ko|ar|he|fa\n')


def missing_lines(before, now):
    '''The first line of before that is not in now, in its order; None.'''
    at = 0
    now = now.splitlines()
    for line in before.splitlines():
        try:
            at = now.index(line, at) + 1
        except ValueError:
            return line
    return None


def compare(new, old, work, language):
    '''(what is said of each scene in a language, how many are not the same).'''
    lines, failed, got = [], 0, []
    # (the same folder for the two: its path is in what they say)
    folder = os.path.join(work, 'scenes-' + language)
    for program in (old, new):
        shutil.rmtree(folder, ignore_errors=True)
        os.makedirs(folder)
        r = subprocess.run([sys.executable, '-B', os.path.abspath(__file__), '--play', program, folder, language],
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE, universal_newlines=True)
        shutil.rmtree(folder, ignore_errors=True)
        if r.returncode != 0:
            return [f'FAIL: the scenes did not run ({program}): {r.stderr.strip().splitlines()[-1:]}'], 1
        got.append(json.loads(r.stdout))
    before, now = got
    m = load(new, Numbers())
    for name in SCENES:
        before[name]['said'] = as_now(before[name]['said'], m, language)
        b, n, why = before[name], now[name], None
        if str(b['rc']).partition(':')[0].endswith(('Error', 'Exception')):
            why = f'the scene is wrong: {b["rc"]}'
        elif name.startswith('help'):
            line = missing_lines(b['said'], n['said'])
            why = f'the help lost {line!r}' if line is not None else None
        elif b['said'] != n['said']:
            pairs = zip(b['said'].splitlines() + [None], n['said'].splitlines() + [None])
            why = 'it says %r and not %r' % next(((y, x) for x, y in pairs if x != y), ('...', '...'))
        for k in ('rc', 'left', 'log', 'restarted', 'not asked'):
            if why is None and b[k] != n[k]:
                why = f'{k}: {json.dumps(n[k])[:300]} and not {json.dumps(b[k])[:300]}'
        failed += why is not None
        lines.append(f'{"FAIL" if why else "ok"}: {language} {name}' + (f': {why}' if why else f' ({b["rc"]})'))
    return lines, failed


def main():
    if sys.argv[1] == '--play':
        json.dump(play(sys.argv[2], sys.argv[3], sys.argv[4]), sys.stdout)
        return 0
    languages = sys.argv[4:] or ['en', 'es', 'de']
    with concurrent.futures.ThreadPoolExecutor(len(languages)) as pool:
        done = list(pool.map(lambda language: compare(*sys.argv[1:4], language), languages))
    for lines, _ in done:
        print('\n'.join(lines))
    failed = sum(n for _, n in done)
    print(f'FAILED: {failed}' if failed else 'ALL PASSED')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
