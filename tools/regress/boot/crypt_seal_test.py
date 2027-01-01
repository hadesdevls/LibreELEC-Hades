# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
"""crypt_seal_test.py <kernel> <system> <work folder> <folder>...: a storage that a person encrypted, in a sealed start
(linux-9989), on the kernel of an image (its .kernel and .system files) in QEMU with KVM. <folder>: those with the usr of cryptsetup, of
dmsetup and of their libraries, and one with .ko files that the system does not have, where the image is of before.

The disk is a file, with a boot partition and a storage of 64 MiB, which the guest makes: "crypt", LUKS2 as hades-crypt makes it;
"clear" and "coded", half encrypted, with the files in the part that is still in the clear and in the other one; and "plain", as
it is without encryption. In each of them, with the kernel's own secret of the drive and the seal, as the init of LibreELEC Hades does:
  1  the secret of the drive is made: it is written in the sectors of its file as they are on the partition, and nowhere else
  2  sealed: the key of the PC and the secret of the drive are not read, by their files, by the device of the storage, by the partition
     nor by the disk; what is beside them is read
  3  the device of the storage, its partition and the disk are not opened for writing, and the table, the name and the state of
     that device stay as they are, however it is named
  4  the storage works as before; and the encrypted USB drive of a person, and another device of the device mapper, are
     opened, changed and closed as without the seal
  5  the next start proves the drive before anything is opened, and finds the same files
The last line: ALL PASSED, or FAILED: <n>. One virtual machine at a time."""
import hashlib
import importlib.util
import os
import shutil
import subprocess
import sys
import time
import uuid

HERE = os.path.dirname(os.path.abspath(__file__))
sys.dont_write_bytecode = True
spec = importlib.util.spec_from_file_location('grow', os.path.join(HERE, 'grow_storage_test.py'))
grow = importlib.util.module_from_spec(spec)
spec.loader.exec_module(grow)
check, run, MIB = grow.check, grow.run, grow.MIB
IDS = [str(uuid.UUID(int=0xCAFE0000 + i)) for i in range(2)]
KINDS = 'crypt', 'clear', 'coded', 'plain'

INIT = r'''#!/usr/bin/busybox sh
export PATH=/usr/bin:/usr/sbin
busybox mkdir -p /proc /sys /dev /sysroot
busybox mount -t proc proc /proc; busybox mount -t sysfs sys /sys; busybox mount -t devtmpfs dev /dev
exec >/dev/ttyS0 2>&1 </dev/null
busybox mount -t squashfs -o ro /dev/vdb /sysroot || echo "TEST no system"
busybox mount -t securityfs securityfs /sys/kernel/security
for d in proc sys dev; do busybox mount --rbind /$d /sysroot/$d; done
busybox mount -t tmpfs tmpfs /sysroot/run; busybox mount -t tmpfs tmpfs /sysroot/tmp
busybox mount -t vfat -o ro /dev/vda1 /sysroot/flash || echo "TEST no flash"
busybox tar -x -f /tools.tar -C /sysroot/run
busybox cp /guest.py /sysroot/run/
M=/usr/lib/kernel-overlays/base/lib/modules/$(busybox uname -r)
busybox chroot /sysroot /usr/bin/env -i PATH=/run/usr/bin:/run/usr/sbin:/usr/bin:/usr/sbin LD_LIBRARY_PATH=/run/usr/lib LC_ALL=C DM_DISABLE_UDEV=1 \
  /usr/bin/python3 -IS /run/guest.py $KIND $START $M $CONTROLS
echo "TEST end"
echo o >/proc/sysrq-trigger
busybox sleep 60
'''

GUEST = r'''import fcntl, glob, hashlib, mmap, os, struct, subprocess, sys, time

KIND, START, MODULES = sys.argv[1:4]
SEC = '/sys/kernel/security/hades/'
PART, NAME, UUID = '/dev/vda2', 'hades-storage', 'CRYPT-LUKS2-hades-storage-test'
OUTER = 16 << 11            # sectors before the data
FIRST = 4 << 11             # sectors of the first part of a table of two
KEY = '/storage/.hades-secureboot/key'
DRIVE = '/storage/.hades-secureboot/drive'
MAP_FILE = 17 * 4096        # (hades_seal_rules.h has it)


def say(*words):
    print('TEST', *words, flush=True)


def ok(what, good, more=''):
    print('TEST', 'ok' if good else 'bad', what, '' if good else str(more).replace('\n', ' ')[:400], flush=True)


def sh(*args, inp=None):
    try:
        r = subprocess.run(args, input=inp, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=20)
    except subprocess.TimeoutExpired:
        return 124, 'it does not end'
    return r.returncode, r.stdout.decode(errors='replace')


def must(*args, inp=None):
    rc, out = sh(*args, inp=inp)
    if rc:
        ok('the guest is made: ' + ' '.join(args), False, out)
        raise SystemExit
    return out


def order(name, line):
    try:
        with open(SEC + name, 'w') as f:
            f.write(line)
    except OSError as e:
        return e.strerror
    with open(SEC + name) as f:
        return f.read().strip()


def size(dev):
    fd = os.open(dev, os.O_RDONLY)
    try:
        return os.lseek(fd, 0, os.SEEK_END)
    finally:
        os.close(fd)


def raw(dev, at, n):
    """The bytes of a device, past every cache; None where the kernel does not give them"""
    fd = os.open(dev, os.O_RDONLY | os.O_DIRECT)
    try:
        m = mmap.mmap(-1, n)
        done = 0
        while done < n:
            k = min(n - done, 1 << 20)
            got = os.preadv(fd, [memoryview(m)[done:done + k]], at + done)
            if got <= 0:
                return None
            done += got
        return bytes(m)
    except OSError:
        return None
    finally:
        os.close(fd)


TOTAL = size(PART) >> 9
SECRET = hashlib.sha512(b'test').hexdigest()
CODED = lambda a, n, at: f'{a} {n} crypt aes-xts-plain64 {SECRET} {a} {PART} {at} 1 allow_discards\n'
CLEAR = lambda a, n, at: f'{a} {n} linear {PART} {at}\n'
DEV = PART if KIND == 'plain' else '/dev/mapper/' + NAME
# where a sector of the device is in the partition, as this table says it: not asked to the kernel
if KIND == 'plain':
    below = lambda s: s
elif KIND == 'crypt':
    below = lambda s: s + OUTER
elif KIND == 'clear':
    TABLE = CODED(0, FIRST, OUTER) + CLEAR(FIRST, TOTAL - 2 * OUTER - FIRST, FIRST + 2 * OUTER)
    below = lambda s: s + (OUTER if s < FIRST else 2 * OUTER)
else:
    TABLE = CLEAR(0, FIRST, 0) + CODED(FIRST, TOTAL - OUTER - FIRST, FIRST + OUTER)
    below = lambda s: s + (0 if s < FIRST else OUTER)


def bring():
    """The storage, made in the first start, and mounted"""
    with open('/run/k', 'wb') as f:
        f.write(b'a key of the test')
    if KIND == 'crypt':
        if START == '1':
            must('cryptsetup', 'luksFormat', '-q', '--type', 'luks2', '--cipher', 'aes-xts-plain64', '--key-size', '512', '--sector-size', '4096',
                 '--pbkdf', 'pbkdf2', '--pbkdf-force-iterations', '1000', '--key-file', '/run/k', PART)
        must('cryptsetup', 'open', '--allow-discards', '--key-file', '/run/k', PART, NAME)
    elif KIND != 'plain':
        must('dmsetup', 'create', NAME, '-u', UUID, inp=TABLE.encode())
    if START == '1':
        # (nothing of it left for the kernel to write later, by itself: what changes on the disk is looked at)
        must('mke2fs', '-q', '-F', '-t', 'ext4', '-b', '4096', '-m', '0', '-E', 'lazy_itable_init=0,lazy_journal_init=0', '-L', 'STORAGE', DEV)
    must('mount', '-t', 'ext4', '-o', 'noatime', DEV, '/storage')


def fill():
    os.makedirs('/storage/.kodi')
    with open('/storage/.kodi/filler', 'wb') as f:          # (what comes after it is beyond the first part)
        f.write(os.urandom(6 << 20))
    os.sync()
    for i in range(20):
        with open(f'/storage/.kodi/{i}', 'wb') as f:
            f.write(hashlib.shake_128(b'%d' % i).digest(3000 * i + 1))
    os.makedirs(os.path.dirname(KEY))
    with open(KEY, 'wb') as f:
        f.write(os.urandom(8192))
    with open(DRIVE, 'wb') as f:
        f.write(bytes(MAP_FILE))
    os.sync()


def digest():
    h = hashlib.sha256()
    for top, _, names in sorted(os.walk('/storage/.kodi')):
        for name in sorted(names):
            with open(os.path.join(top, name), 'rb') as f:
                h.update(name.encode() + f.read())
    return h.hexdigest()


def sectors(path):
    """The sectors of a file in its device, eight by eight"""
    fd = os.open(path, os.O_RDONLY)
    try:
        return [struct.unpack('i', fcntl.ioctl(fd, 1, struct.pack('i', b)))[0] * 8 for b in range((os.fstat(fd).st_size + 4095) // 4096)]
    finally:
        os.close(fd)


def refused(call):
    try:
        got = call()
    except OSError as e:
        return e.errno in (13, 1)
    if isinstance(got, int):
        os.close(got)
    return False


for m in 'dm-mod', 'dm-crypt', 'dm-snapshot':
    for at in glob.glob(f'{MODULES}/**/{m}.ko*', recursive=True) + glob.glob(f'/run/{m}.ko'):
        sh('insmod', at)
        break
who = '%d:%d' % (os.major(os.stat(PART).st_rdev), os.minor(os.stat(PART).st_rdev))
if START == '2':
    ok('5 the drive is proven before anything is opened', order('drive', 'check ' + who) == 'proven', order('drive', 'check ' + who))
bring()
if START == '1':
    fill()
say('files', digest())
key, drive = sectors(KEY), sectors(DRIVE)
if KIND in ('clear', 'coded'):
    ok('1 the files are in the second part', min(key + drive) >= FIRST, (key, drive))
if START == '1':
    os.sync()
    before = raw(PART, 0, TOTAL << 9)
    ok('1 the kernel can keep that file', order('drive', 'usable ' + DRIVE) == 'usable', order('drive', 'usable ' + DRIVE))
    said = order('drive', 'make ' + DRIVE)
    after = raw(PART, 0, TOTAL << 9)
    ok('1 the secret of the drive is made', said.startswith('made '), said)
    changed = {s for s in range(0, TOTAL, 8) if before[s << 9:(s + 8) << 9] != after[s << 9:(s + 8) << 9]}
    ok('1 it is in the sectors of its file on the partition, and nothing else changed', len(changed) == 2 and changed <= {below(s) for s in drive},
       (sorted(changed), [below(s) for s in drive]))
    ok('1 the partition proves the drive', order('drive', 'check ' + who) == 'proven', order('drive', 'check ' + who))
with open('/sys/kernel/security/lockdown', 'w') as f:
    f.write('confidentiality')
LINE = 'flash=/sysroot/flash firmware=/sysroot/usr/lib/kernel-overlays/base/lib/firmware storage=/sysroot/storage slot=/sysroot' + KEY + ' drive=/sysroot' + DRIVE
LINE = LINE.replace('/sysroot', '')
# (what is of the person: a USB drive with an encryption of its own, and another device)
for _ in range(300):
    if os.path.exists('/dev/sda'):
        break
    time.sleep(0.2)
must('cryptsetup', 'luksFormat', '-q', '--type', 'luks2', '--pbkdf', 'pbkdf2', '--pbkdf-force-iterations', '1000', '--key-file', '/run/k', '/dev/sda')
must('cryptsetup', 'open', '--key-file', '/run/k', '/dev/sda', 'person')
uuid = os.path.basename(os.path.realpath(DEV))
held = open('/sys/block/' + uuid + '/dm/uuid').read().strip() if KIND != 'plain' else ''
table = sh('dmsetup', 'table', NAME)[1] if KIND != 'plain' else ''
said = order('seal', LINE)
ok('2 sealed, with both slots closed', said.startswith('sealed\n') and 'slot=closed' in said and 'drive=closed' in said, said)
say('storage', [x[8:] for x in said.split('\n') if x.startswith('storage=')])

ok('2 their files are not opened', refused(lambda: os.open(KEY, os.O_RDONLY)) and refused(lambda: os.open(DRIVE, os.O_RDONLY)))
with open('/sys/class/block/vda2/start') as f:
    BEGIN = int(f.read())
for what, dev, at in (('the device of the storage', DEV, lambda s: s), ('the partition', PART, below), ('the disk', '/dev/vda', lambda s: BEGIN + below(s))):
    got = [s for s in key + drive if raw(dev, at(s) << 9, 4096) is not None]
    ok('2 their sectors are not read by ' + what, not got, got)
    near = {s + d for s in (min(key), max(key), min(drive), max(drive)) for d in (-8, 8)} - set(key + drive)
    got = [s for s in near if raw(dev, at(s) << 9, 4096) is None]
    ok('2 what is beside them is read by ' + what, near and not got, got)

ok('3 none of them is opened for writing', all(refused(lambda: os.open(d, os.O_WRONLY)) for d in (DEV, PART, '/dev/vda')))
if KIND != 'plain':
    number = os.stat(DEV).st_rdev
    names = {'its name': [NAME], 'its uuid': ['-u', held], 'its number': ['-j', str(os.major(number)), '-m', str(os.minor(number))]}
    for how, n in names.items():
        for what, words, inp in (('table', ['load', *n], b'0 8 zero\n'), ('suspend', ['suspend', *n], None), ('clear', ['clear', *n], None),
                                 ('message', ['message', *n, '0', 'key', 'wipe'], None), ('remove', ['remove', '--deferred', *n], None),
                                 *((('rename', ['rename', NAME, 'another'], None), ('uuid', ['rename', NAME, '--setuuid', 'another'], None))
                                   if how == 'its name' else ())):
            rc, out = sh('dmsetup', *words, inp=inp)
            ok(f'3 {what} of it, by {how}: refused', rc and 'ermission denied' in out, (rc, out))
    ok('3 its table, its name and its state are as they were', sh('dmsetup', 'table', NAME)[1] == table and
       'State:             ACTIVE' in sh('dmsetup', 'info', NAME)[1], sh('dmsetup', 'info', NAME)[1])

# Check the denial detector on an ordinary file and on the separate
# virtual USB volume. An unexpected error (even ENOENT) must not count
# as access. Opening the volume never writes to it.
if sys.argv[4:] == ['paired']:
    def witness(label, path, flags):
        opened = False

        def probe():
            nonlocal opened
            fd = os.open(path, flags)
            opened = True
            return fd

        denied = refused(probe)
        if opened and not denied:
            say('control', label)
        else:
            ok('invalid access control ' + label, False)

    witness('read allowed', '/storage/.kodi/0', os.O_RDONLY)
    witness('write open allowed', '/dev/mapper/person', os.O_WRONLY)

with open('/storage/.kodi/new', 'wb') as f:
    f.write(b'written after the seal' * 5000)
    os.fsync(f.fileno())
os.sync()
with open('/proc/sys/vm/drop_caches', 'w') as f:
    f.write('3')
with open('/storage/.kodi/new', 'rb') as f:
    ok('4 the storage is written and read', f.read() == b'written after the seal' * 5000)
os.unlink('/storage/.kodi/new')
say('files', digest())


def person(what, *args, inp=None):
    rc, out = sh(*args, inp=inp)
    ok('4 of the person: ' + what, not rc, (rc, out))


person('the encrypted USB drive is closed', 'cryptsetup', 'close', 'person')
person('and opened again', 'cryptsetup', 'open', '--key-file', '/run/k', '/dev/sda', 'person')
person('and written', 'mke2fs', '-q', '-F', '/dev/mapper/person')
person('and closed', 'cryptsetup', 'close', 'person')
person('another device is made', 'dmsetup', 'create', 'other', '-u', 'OTHER-1', inp=b'0 2048 linear /dev/sda 0\n')
person('with another table', 'dmsetup', 'load', '-u', 'OTHER-1', inp=b'0 4096 linear /dev/sda 0\n')
person('stopped', 'dmsetup', 'suspend', '-u', 'OTHER-1')
person('and on again', 'dmsetup', 'resume', '-u', 'OTHER-1')
person('renamed', 'dmsetup', 'rename', 'other', 'other2')
person('and taken away', 'dmsetup', 'remove', '-u', 'OTHER-1')
say('stays', sh('dmsetup', 'ls')[1].split()[:1])
sh('mount', '-o', 'remount,ro', '/storage')
sh('umount', '/storage')
say('whole')
'''


class Lab:
    def __init__(self, kernel, system, work, folders, paired=False):
        self.paired = paired
        self.kernel, self.system, self.work = kernel, system, work
        shutil.rmtree(work, ignore_errors=True)
        os.makedirs(work)
        tools = self.path('tools')
        os.makedirs(tools)
        for d in folders:
            if os.path.isdir(os.path.join(d, 'usr')):
                run('cp', '-a', os.path.join(d, 'usr'), tools)
            for name in os.listdir(d):
                if name.endswith('.ko'):
                    shutil.copy(os.path.join(d, name), tools)
        r = run('tar', '-C', tools, '-cf', self.path('tools.tar'), '.')
        assert r.returncode == 0, r.stdout

    def path(self, name):
        return os.path.join(self.work, name)

    def disk(self):
        d, part = self.path('disk.img'), self.path('p1')
        with open(d, 'wb') as f:
            f.truncate(120 * MIB)
        r = run('sfdisk', '-q', d, input=(f'label: gpt\nstart={4 * 2048}, size={40 * 2048}, type={grow.DATA}, name=system, uuid={IDS[0]}\n'
                                         f'start={48 * 2048}, size={64 * 2048}, type={grow.LINUX}, name=storage, uuid={IDS[1]}\n').encode())
        assert r.returncode == 0, r.stdout
        with open(part, 'wb') as f:
            f.truncate(40 * MIB)
        r = run('mformat', '-i', part, '-v', 'LIBREELEC', '-T', 40 * 2048, '::')
        assert r.returncode == 0, r.stdout
        with open(part, 'rb') as a, open(d, 'r+b') as b:
            b.seek(4 * MIB)
            shutil.copyfileobj(a, b, MIB)
        with open(self.path('usb.img'), 'wb') as f:
            f.truncate(64 * MIB)
        shutil.copy('/usr/share/OVMF/OVMF_VARS_4M.fd', self.path('vars'))

    def start(self, kind, n):
        said = next((x for x in (self.once(kind, n) for _ in range(8)) if x), [])
        if 'whole' not in said:
            with open(self.path(f'serial-{kind}-{n}'), errors='replace') as f:
                check(f'{kind}: the start {n} goes to its end {f.read()[-1500:]}', False)
        return said

    def once(self, kind, n):
        init = INIT.replace('$KIND', kind).replace('$START', str(n))
        init = init.replace(' $CONTROLS', ' paired' if self.paired else '')
        with open(self.path('extra.cpio'), 'wb') as f, open(self.path('tools.tar'), 'rb') as t:
            f.write(grow.cpio({'init': (0o100755, init.encode()),
                               'guest.py': (0o100644, GUEST.encode()), 'tools.tar': (0o100644, t.read())}))
        serial = self.path(f'serial-{kind}-{n}')
        self.machine(serial, 'qemu-system-x86_64', '-enable-kvm', '-machine', 'q35', '-cpu', 'host', '-m', '2G', '-smp', '2',
                '-nodefaults', '-no-reboot', '-display', 'none', '-net', 'none', '-serial', 'file:' + serial,
                '-drive', 'if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd', '-drive', 'if=pflash,format=raw,file=' + self.path('vars'),
                '-kernel', self.kernel, '-initrd', self.path('extra.cpio'), '-append', 'console=ttyS0 loglevel=5 panic=5',
                '-drive', f'file={self.path("disk.img")},format=raw,if=none,id=d,cache=unsafe', '-device', 'virtio-blk-pci,drive=d',
                '-drive', f'file={self.system},format=raw,if=none,id=s,readonly=on', '-device', 'virtio-blk-pci,drive=s',
                '-device', 'qemu-xhci', '-drive', f'file={self.path("usb.img")},format=raw,if=none,id=u,cache=unsafe', '-device', 'usb-storage,drive=u')
        with open(serial, errors='replace') as f:
            text = f.read()
        return [x.split('TEST ', 1)[1].strip() for x in text.splitlines() if 'TEST ' in x]

    @staticmethod
    def machine(serial, *args):
        """QEMU to its end. (Its firmware stops now and then, half of the times on a busy computer, before it starts anything: that
        is seen early, and it is another try)"""
        with open(serial, 'wb'):
            pass
        with subprocess.Popen(args, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) as p:
            began = time.monotonic()
            while p.poll() is None:
                time.sleep(0.5)
                late = time.monotonic() - began
                if late > 180 or late > 30 and os.path.getsize(serial) < 200:
                    p.kill()


def image_id(kernel, system):
    parts = []
    for path in kernel, system:
        with open(path, 'rb') as f:
            parts.append(hashlib.file_digest(f, 'sha256').hexdigest())
    return ' '.join(parts)


def main(kernel, system, work, *folders, controls=None):
    if controls:
        before = image_id(kernel, system)
        witnesses = []
    lab = Lab(kernel, system, work, folders, controls is not None)
    for kind in KINDS:
        lab.disk()
        files = set()
        for n in 1, 2:
            for line in lab.start(kind, n):
                word, _, rest = line.partition(' ')
                if word in ('ok', 'bad'):
                    check(f'{kind}, start {n}: {rest}', word == 'ok')
                elif controls and word == 'control':
                    witnesses.append(f'{kind}, start {n}: {rest}')
                elif word == 'files':
                    files.add(rest)
                elif word == 'storage':
                    check(f'{kind}, start {n}: the storage of the seal is the partition', IDS[1] in rest)
                elif word == 'stays':
                    check(f'{kind}, start {n}: the device of the storage is there at the end {rest}', kind == 'plain' or 'hades-storage' in rest)
        check(f'{kind}: 5 the files are the same all along', len(files) == 1)
    shutil.rmtree(work)
    if controls:
        expected = [f'{kind}, start {n}: {probe}' for kind in KINDS for n in (1, 2)
                    for probe in ('read allowed', 'write open allowed')]
        if grow.failed or expected != witnesses or before != image_id(kernel, system):
            check('invalid control run', False)
        else:
            with open(controls, 'x', encoding='ascii') as proof:
                print(before, *witnesses, sep='\n', file=proof)
    print('ALL PASSED' if not grow.failed else f'FAILED: {grow.failed}')
    return 1 if grow.failed else 0


if __name__ == '__main__':
    args = sys.argv[1:]
    controls = None
    if args[:1] == ['--controls']:
        controls, args = os.path.abspath(args[1]), args[2:]
    sys.exit(main(*(os.path.abspath(x) for x in args), controls=controls))
