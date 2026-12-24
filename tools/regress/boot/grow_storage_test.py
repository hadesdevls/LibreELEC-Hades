# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
"""grow_storage_test.py <tree> <kernel> <system> <work folder>: a storage that was moved to a larger disk (hades-grow-storage), and
the space for films, on the kernel of an image (its .kernel and .system files) in QEMU with KVM, sealed as a start seals it.

The disk is a file: a boot partition, a storage of 64 MiB in use in a partition of 9 GiB, with the mark of the partition table
that says that it is to grow, and an exFAT space for films. In the guest an init of the test mounts them as the init of LibreELEC
Hades does, seals the disk (with the space for films in writable=, or without it) and runs the program of the tree with the
Python of the image.
  1  it grows to its partition, its files are the same, and nothing else could be written: the partition cannot be opened for
     writing, the space for films only when the seal names it
  2  a second run does nothing; a partition that is not /storage is left alone
  3  the power cut at every write of the growth (QEMU writes them in a log, which is played back up to each one): e2fsck, as the
     init runs it, always finds a storage that it can take, whole, with the same files, and of some size from the old to the new
  4  from a cut in the middle, the next start ends the growth, once it has checked the disk as the init does
  5  one without that check (nofsck) leaves it as it is, whole
Then the mutations: a program that opens the partition to write does nothing in a sealed start, and one that makes it grow with
nofsck meets a fault of the kernel.
The last line: ALL PASSED, or FAILED: <n>. One virtual machine at a time."""
import hashlib
import importlib.util
import io
import os
import shutil
import struct
import subprocess
import sys
import uuid

MIB = 1 << 20
G = 60 << 30
DISK, SYSTEM, STORAGE, FILMS = G + 244 * MIB, (4 * MIB, 40 * MIB), (44 * MIB, G), (G + 48 * MIB, 180 * MIB)
SMALL = 64 * MIB
LINUX, DATA = '0fc63daf-8483-4772-8e79-3d69d8477de4', 'ebd0a0a2-b9e5-4433-87c0-68b6b72699c7'
IDS = [str(uuid.UUID(int=0xBEEF0000 + i)) for i in range(3)]
failed = 0


def check(what, ok):
    global failed
    print(('ok: ' if ok else 'FAIL: ') + what, flush=True)
    failed += not ok
    return ok


def run(*cmd, **kw):
    return subprocess.run([str(c) for c in cmd], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env={**os.environ, 'LC_ALL': 'C', 'PATH':
                          '/usr/sbin:/usr/bin:/sbin:/bin:' + os.path.join(os.environ.get('REGRESS_LE_BUILD', '/'), 'toolchain/bin')}, **kw)


def cpio(files):
    """An initramfs (newc) of {name: (mode, bytes)}, which goes over the one of the kernel."""
    out = io.BytesIO()
    for n, (name, (mode, data)) in enumerate([*files.items(), ('TRAILER!!!', (0, b''))]):
        out.write(b'070701' + b''.join(b'%08X' % v for v in (n + 1, mode, 0, 0, 1, 0, len(data), 0, 0, 0, 0, len(name) + 1, 0)))
        out.write(name.encode() + b'\0')
        out.write(bytes(-out.tell() % 4) + data)
        out.write(bytes(-out.tell() % 4))
    return out.getvalue()


INIT = r'''#!/usr/bin/busybox sh
export PATH=/usr/bin:/usr/sbin
busybox mkdir -p /proc /sys /dev /sysroot
busybox mount -t proc proc /proc; busybox mount -t sysfs sys /sys; busybox mount -t devtmpfs dev /dev
exec >/dev/ttyS0 2>&1 </dev/null
say() { echo "TEST $*"; }
busybox mount -t squashfs -o ro /dev/vdb /sysroot || say no system
for d in proc sys dev; do busybox mount --bind /$d /sysroot/$d; done
busybox mount -t tmpfs tmpfs /sysroot/run; busybox mount -t tmpfs tmpfs /sysroot/tmp
busybox grep -q nofsck /proc/cmdline || busybox chroot /sysroot /usr/sbin/e2fsck -p /dev/vda2 >/dev/null
busybox mount -t vfat -o ro /dev/vda1 /sysroot/flash && busybox mount -t ext4 -o noatime /dev/vda2 /sysroot/storage || say no storage
busybox cp /grow /look /sysroot/run/
inside() { busybox chroot /sysroot /usr/bin/env -i PATH=/usr/bin:/usr/sbin LC_ALL=C "$@"; }
busybox mount -t securityfs securityfs /sys/kernel/security
M=/usr/lib/kernel-overlays/base/lib/modules/$(busybox uname -r)
inside insmod $(inside find $M -name 'exfat.ko*')
say films-driver $(busybox grep -c exfat /proc/filesystems)
echo confidentiality >/sys/kernel/security/lockdown
echo "flash=/sysroot/flash firmware=/sysroot/usr/lib/kernel-overlays/base/lib/firmware storage=/sysroot/storage$WRITABLE" >/sys/kernel/security/hades/seal
read -r s </sys/kernel/security/hades/seal
say seal $s
look() { inside /usr/bin/python3 -IS /run/look; }
opens() { busybox dd if=/dev/zero of=$1 bs=512 count=1 seek=$2 conv=notrunc 2>/dev/null && say writes $1 || say refused $1; }
look
opens /dev/vda2 60000000; opens /dev/vda3 300000; opens /dev/vda 200
busybox mkdir -p /films
if busybox mount -t exfat -o rw /dev/vda3 /films 2>/dev/null && echo film >/films/new; then say films written; else say films only read; fi
busybox umount /films 2>/dev/null
busybox sync
inside /usr/bin/python3 -IS /run/grow vda3; say other $?
# (what other programs do in a real start: the journal is written while it grows, and not in one go at the end)
[ -n "$BUSY" ] && { while [ ! -e /quiet ]; do busybox sync; done & }
inside /usr/bin/python3 -IS /run/grow vda2; say grew $?; look
inside /usr/bin/python3 -IS /run/grow vda2; say again $?; look
echo >/quiet; wait; busybox sync
busybox mount -o remount,ro /sysroot/storage && busybox umount /sysroot/storage
say end
echo o >/proc/sysrq-trigger
busybox sleep 60
'''


# what a program sees of the storage: its size in MiB, and the digest of its files
LOOK = b'''import hashlib, os
s = os.statvfs('/storage')
h = hashlib.sha256()
for folder, _, names in sorted(os.walk('/storage/.kodi')):
    for name in sorted(names):
        h.update(name.encode() + open(os.path.join(folder, name), 'rb').read())
print('TEST size', s.f_blocks * s.f_frsize >> 20)
print('TEST files', h.hexdigest())
'''


class Lab:
    def __init__(self, tree, kernel, system, work):
        self.tree, self.kernel, self.system, self.work = tree, kernel, system, work
        shutil.rmtree(work, ignore_errors=True)
        os.makedirs(work)
        with open(os.path.join(tree, 'packages/sysutils/busybox/scripts/hades-grow-storage'), 'rb') as f:
            self.program = f.read()
        spec = importlib.util.spec_from_file_location('installer', os.path.join(tree, 'tools/hades-installer-linux/LibreELEC-Hades-Installer.py'))
        self.installer = importlib.util.module_from_spec(spec)
        sys.dont_write_bytecode = True
        spec.loader.exec_module(self.installer)

    def path(self, name):
        return os.path.join(self.work, name)

    def disk(self):
        """The disk of a Hades that was moved: its storage in use, clean, much smaller than its partition."""
        d = self.path('disk.img')
        with open(d, 'wb') as f:
            f.truncate(DISK)
        table = f'label: gpt\nfirst-lba: 34\n'
        for (at, size), kind, name, attrs, i in zip((SYSTEM, STORAGE, FILMS), (DATA, LINUX, DATA), ('system', 'storage', 'hades-films'),
                                                    ('LegacyBIOSBootable', 'GUID:59', ''), IDS):
            table += f'start={at // 512}, size={size // 512}, type={kind}, name={name}, uuid={i}' + (f', attrs="{attrs}"' if attrs else '') + '\n'
        r = run('sfdisk', '-q', d, input=table.encode())
        assert r.returncode == 0, r.stdout
        files = self.path('files')
        os.makedirs(files + '/.kodi/userdata')
        for i in range(120):
            with open(f'{files}/.kodi/userdata/{i}', 'wb') as f:
                f.write(hashlib.shake_128(b'%d' % i).digest(1000 * (i % 40 + 1) + i))
        part = self.path('p2')
        for cmd in (('mke2fs', '-q', '-F', '-t', 'ext4', '-m', '0', '-L', 'STORAGE', '-d', files, part, '64M'), ('e2fsck', '-fn', part)):
            r = run(*cmd)
            assert r.returncode == 0, r.stdout
        self.put(d, STORAGE[0], part)
        with open(part, 'wb') as f:
            f.truncate(SYSTEM[1])
        r = run('mformat', '-i', part, '-v', 'LIBREELEC', '-T', SYSTEM[1] // 512, '::')
        assert r.returncode == 0, r.stdout
        self.put(d, SYSTEM[0], part)
        # (the exFAT that the installer for Linux makes)
        with open(d, 'r+b') as f:
            for at, data in self.installer.exfat_new(*FILMS, 0x12345678)[1]:
                f.seek(FILMS[0] + at)
                f.write(data)
        return d

    def put(self, disk, at, part):
        with open(part, 'rb') as a, open(disk, 'r+b') as b:
            b.seek(at)
            shutil.copyfileobj(a, b, MIB)

    def start(self, disk, writable=True, log=None, program=None, line=''):
        """What the guest said, as a list of the words after TEST."""
        init = INIT.replace('$WRITABLE', f' writable={IDS[2]}' if writable else '').replace('$BUSY', 'yes' if log else '')
        extra = self.path('extra.cpio')
        with open(extra, 'wb') as f:
            f.write(cpio({'init': (0o100755, init.encode()), 'grow': (0o100755, program or self.program),
                          'look': (0o100755, LOOK)}))
        if log:
            with open(log, 'wb') as f:
                f.truncate(1 << 30)
        drive = f'file,node-name=raw,filename={disk},cache.direct=off'
        blocks = ['-blockdev', f'driver={drive}'] + (['-blockdev', f'driver=file,node-name=log,filename={log}', '-blockdev',
                  'driver=blklogwrites,node-name=d,file=raw,log=log'] if log else ['-blockdev', 'driver=raw,node-name=d,file=raw'])
        r = run('timeout', '-k', '5', '150', 'qemu-system-x86_64', '-enable-kvm', '-cpu', 'host', '-m', '2G', '-smp', '2', '-nodefaults', '-no-reboot',
                '-display', 'none', '-net', 'none', '-serial', f'file:{self.path("serial")}', '-kernel', self.kernel, '-initrd', extra, '-append',
                'console=ttyS0 quiet panic=5' + line, *blocks, '-device', 'virtio-blk-pci,drive=d', '-drive',
                f'file={self.system},format=raw,if=none,id=s,readonly=on', '-device', 'virtio-blk-pci,drive=s')
        with open(self.path('serial'), errors='replace') as f:
            text = f.read()
        said = [x.split('TEST ', 1)[1].split() for x in text.splitlines() if 'TEST ' in x]
        if not said or said[-1] != ['end']:
            print('  the guest did not end:', r.returncode, r.stdout[-300:], text[-1500:])
        return said

    def storage(self, disk):
        """What e2fsck -p, as the init runs it, and then e2fsck -fn say of the storage, its size in blocks and the digest of its files."""
        part = self.path('look')
        with open(disk, 'rb') as a, open(part, 'wb') as b:
            b.truncate(STORAGE[1])
            at = STORAGE[0]
            while at < STORAGE[0] + STORAGE[1]:
                at = os.lseek(a.fileno(), at, os.SEEK_DATA) if at < DISK - MIB else STORAGE[0] + STORAGE[1]
                n = min(MIB, STORAGE[0] + STORAGE[1] - at)
                if n > 0:
                    b.seek(at - STORAGE[0])
                    a.seek(at)
                    b.write(a.read(n))
                at += MIB
        first, second = run('e2fsck', '-p', part), run('e2fsck', '-fn', part)
        with open(part, 'rb') as f:
            f.seek(1024)
            blocks = struct.unpack_from('<I', f.read(1024), 4)[0]
        out = self.path('out')
        shutil.rmtree(out, ignore_errors=True)
        os.makedirs(out)
        run('debugfs', '-R', f'rdump /.kodi {out}', part)
        return first.returncode, second.returncode, blocks, digest(out), (first.stdout + second.stdout)[-600:]


def digest(top):
    h = hashlib.sha256()
    for folder, _, names in sorted(os.walk(top)):
        for name in sorted(names):
            with open(os.path.join(folder, name), 'rb') as f:
                h.update(name.encode() + b'\0' + f.read())
    return h.hexdigest()


def writes(log):
    """[(byte, data)] of the log of QEMU (the format of dm-log-writes), in the order in which the guest made them."""
    out = []
    with open(log, 'rb') as f:
        magic, version, count, sector = struct.unpack('<QQQI', f.read(28))
        assert (magic, version) == (0x6A736677736872, 1), hex(magic)
        at = sector
        for _ in range(count):
            f.seek(at)
            where, n, flags, _ = struct.unpack('<QQQQ', f.read(32))
            at += sector
            if flags & 4 or not n:  # (a discard has no data)
                continue
            f.seek(at)
            out.append((where * sector, f.read(n * sector)))
            at += n * sector
    return out


def main(tree, kernel, system, work):
    lab = Lab(tree, kernel, system, work)
    disk = lab.disk()
    old, before = lab.path('old.img'), digest(lab.path('files'))
    run('cp', '--sparse=always', disk, old)

    said = lab.start(disk, writable=False)
    word = lambda name: [' '.join(x[1:]) for x in said if x[0] == name]
    check('sealed, with the kernel of the image', word('seal') == ['sealed'] and word('films-driver') == ['1'])
    check(f'1 nothing opens the partitions for writing: {word("refused")}', word('refused') == ['/dev/vda2', '/dev/vda3', '/dev/vda'] and
          word('writes') == [])
    check('1 a space for films that the seal does not name is not written', word('films') == ['only read'])
    size = [int(x) for x in word('size')]
    check(f'1 the storage grows to its partition ({size} MiB)', len(size) == 3 and size[0] < 64 and size[1] > 58000 and size[1] == size[2])
    check('1 its files are the same', len(word('files')) == 3 and len(set(word('files'))) == 1)
    check('2 a second run does nothing, and a partition that is not the storage is left alone', word('grew') == word('again') == word('other') ==
          ['0'])
    look = lab.storage(disk)
    check(f'1 e2fsck finds it whole, with the size of its partition ({look[2]} blocks)', look[:2] == (0, 0) and look[2] == STORAGE[1] // 4096 and
          look[3] == before)

    run('cp', '--sparse=always', old, disk)
    log = lab.path('log')
    said = lab.start(disk, log=log)
    check('1 with the space for films named, that one is written, and the rest is not', word('films') == ['written'] and word('refused') ==
          ['/dev/vda2', '/dev/vda'] and word('writes') == ['/dev/vda3'])
    made = writes(log)
    inside = [i for i, (at, data) in enumerate(made) if STORAGE[0] <= at < STORAGE[0] + STORAGE[1]]
    others = [at for at, _ in made if not (STORAGE[0] <= at < STORAGE[0] + STORAGE[1] or FILMS[0] <= at < FILMS[0] + FILMS[1])]
    check(f'3 {len(made)} writes, {len(inside)} of them of the storage, and none outside of it and of the films', len(inside) > 20 and not others)
    bad, sizes, middle = [], [], None
    run('cp', '--sparse=always', old, disk)
    with open(disk, 'r+b') as f:
        for i, (at, data) in enumerate(made):
            f.seek(at)
            f.write(data)
            f.flush()
            # (each one of the first 60 and of the last 60, and one in some between them)
            if i not in inside or 60 <= inside.index(i) < len(inside) - 60 and inside.index(i) % (len(inside) // 120 + 1):
                continue
            look = lab.storage(disk)
            sizes.append(look[2])
            if look[0] > 1 or look[1] or look[3] != before or not SMALL // 4096 <= look[2] <= STORAGE[1] // 4096:
                bad.append((i, look))
            # (the first one with the new size in the journal alone, which e2fsck puts right: 1)
            if (middle is None or not middle[1] and look[0] == 1) and SMALL // 4096 < look[2] < STORAGE[1] // 4096:
                middle = lab.path('middle.img'), look[0] == 1, look[2]
                run('cp', '--sparse=always', disk, middle[0])
    check(f'3 the power cut at each one: a storage that e2fsck takes, with the same files, of {len(set(sizes))} sizes, seen at {len(sizes)} of them {bad[:2] or ""}', not bad and
          sizes[-1] == STORAGE[1] // 4096)
    if check('4 a cut that leaves it half grown', middle is not None):
        check('4 ... with its new size in the journal alone', middle[1])
        run('cp', '--sparse=always', middle[0], disk)
        said = lab.start(disk)
        look = lab.storage(disk)
        check(f'4 the next start ends the growth {word("grew"), look[:3]}', word('grew') == ['0'] and look[:2] == (0, 0) and
              look[2] == STORAGE[1] // 4096 and look[3] == before)
        run('cp', '--sparse=always', middle[0], disk)
        said = lab.start(disk, line=' nofsck')
        look = lab.storage(disk)
        check(f'5 with nofsck it stays as it is, and whole {word("grew"), look[:3]}', word('grew') == word('again') == ['0'] and
              len(set(word('size'))) == 1 and look[0] <= 1 and look[1:4] == (0, middle[2], before))
        run('cp', '--sparse=always', middle[0], disk)
        said = lab.start(disk, line=' nofsck', program=lab.program.replace(b"'nofsck' in ", b"'none-of-it' in "))
        check(f'mutation G2 caught: with nofsck it grows from there, and the kernel fails {word("grew")}', word('grew') != ['0'])

    run('cp', '--sparse=always', old, disk)
    said = lab.start(disk, program=lab.program.replace(b"os.open('/storage', os.O_RDONLY | os.O_DIRECTORY | os.O_CLOEXEC)",
                                                       b"os.open('/storage', os.O_RDONLY | os.O_DIRECTORY | os.O_CLOEXEC); "
                                                       b"os.open('/dev/vda2', os.O_RDWR)"))
    check('mutation G1 caught: a program that opens the partition to write leaves the storage as it was', word('grew') == ['1'] and
          len({x for x in word('size')}) == 1)
    shutil.rmtree(work)
    print('ALL PASSED' if not failed else f'FAILED: {failed}')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main(*(os.path.abspath(x) for x in sys.argv[1:5])))
