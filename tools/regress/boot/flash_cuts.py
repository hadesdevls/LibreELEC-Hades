#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""flash_cuts.py <kernel of an image> <tree> <toolchain folder> <work folder>: the power cut at every write of an update.

The functions of the init that write an update to the boot partition (hades_update_flash) and that put the system of
before back at the next start (hades_update_recover), and the one with which the scripts put a new GRUB or menu in its
place (replace), run in QEMU, on the kernel of the image, with a FAT boot partition laid out as the one of the image and
an ext4 storage on one disk. QEMU logs every write of the guest and every flush
(blklogwrites). From that log this program makes the disk as a power cut would leave it, after each write:
  - in order: all that was written until then is there;
  - reordered: all until the last flush that the disk answered is there, and of the writes since then any part, as a disk
    with a write cache may keep them (each one missing, each one alone, and some at random, always the same).
In every one of those disks, read here without the kernel and without fsck (as the boot loader reads it):
  - KERNEL can be read whole and is the one of before or the new one: without it nothing can put anything back;
  - KERNEL and SYSTEM are both of before, or both new, or the journal is there, whole, and then the copies of both are in
    the storage (e2fsck, debugfs: at the first of those disks of each flush);
  - GRUB is whole, the one of before or the new one;
and of the disk that is left at the end: the files and the FAT, with no lost cluster (fsck.fat -n).
Each of the MUTANTS (the functions with one of the rules taken out) must fail its check. The scripts have the same
replace, and hades-sb-sign does the same in the same order. The last line: ALL PASSED, or
N FAILED. No disk is mounted on this computer and no hardware is used."""
import hashlib
import importlib.util
import io
import os
import random
import re
import shutil
import struct
import subprocess
import sys
from importlib.machinery import SourceFileLoader

sys.dont_write_bytecode = True
KERNEL, TREE, TOOLS, WORK = (os.path.abspath(p) for p in sys.argv[1:5])
ENV = {'PATH': '/usr/sbin:/usr/bin:/sbin:/bin', 'LC_ALL': 'C', 'HOME': WORK, 'MTOOLS_SKIP_CHECK': '1'}
SECTOR = 512
FLASH_AT, FLASH_LEN = 2048, 65536        # (sectors: 32 MiB, FAT16)
STORAGE_AT, STORAGE_LEN = 69632, 131072  # (64 MiB)
DISK_LEN = STORAGE_AT + STORAGE_LEN + 2048
JOURNAL = '.hades-update-journal'
rnd = random.Random(21)
FILES = {'old': (rnd.randbytes(600000), rnd.randbytes(3000000)), 'new': (rnd.randbytes(700000), rnd.randbytes(3400000))}
md5 = lambda data: hashlib.md5(data).hexdigest()
GRUB = {'old': rnd.randbytes(300000), 'new': rnd.randbytes(320000)}
SUM = {k: tuple(md5(f) for f in v) for k, v in FILES.items()}

# The functions of the init, whole and as they are
FROM = '# Hades: KERNEL and SYSTEM of an update, written so that no failure leaves the system worse than before it.'
UNTIL = 'load_splash() {'
INIT = 'packages/sysutils/busybox/scripts/init'
SCRIPTS = ('projects/Generic/filesystem/usr/share/bootloader/update.sh', 'packages/sysutils/busybox/scripts/internal-disks',
           'projects/Generic/filesystem/usr/lib/libreelec/hades-menu-once')
SIGNER = 'packages/sysutils/hades-secureboot/scripts/hades-sb-sign'
GUEST = r'''#!/bin/sh
export PATH=/usr/bin:/usr/sbin:/bin:/sbin
/usr/bin/busybox mkdir -p /dev /proc /sys  # (the applets of its shell need /proc)
/usr/bin/busybox mount -t devtmpfs devtmpfs /dev; /usr/bin/busybox mount -t proc proc /proc; mount -t sysfs sysfs /sys
exec >/dev/ttyS0 2>&1 </dev/null  # (the kernel of an image has no console on the serial port)
echo 1 >/proc/sys/kernel/printk
UPDATE_ROOT=/storage/.update UPDATE_DIR=/storage/.update UPDATE_KERNEL=KERNEL UPDATE_SYSTEM=SYSTEM
IMAGE_KERNEL=KERNEL IMAGE_SYSTEM=SYSTEM HADES_SB_DIR="" HADES_UPDATE_STATE=/storage/.cache/hades-update
disk=/dev/vda2
StartProgress() { :; }
StopProgress() { :; }
hades_update_say() { echo "say: $1"; }
hades_sb_say() { echo "sb: $1"; }
hades_sb_installed() { return 1; }
# (the system that runs, checked by the kernel: here it is a folder; and what a start asks, with Secure Boot alone)
hades_system_umount() { :; }
hades_system_check() { return 1; }
hades_tpm_end() { :; }
hades_unsealed_always() { return 1; }
hades_ask_here() { return 1; }
do_reboot() { echo "GUEST reboot"; finish; }
finish() { sync; umount /flash; umount /storage 2>/dev/null; echo "GUEST END"; poweroff -f; sleep 60; }
. /functions.sh
mkdir -p /flash /storage /sysroot /tmp
mount -o ro,noatime /dev/vda1 /flash || finish
if [ "$(cat /what)" = recover ]; then
  hades_update_recover
  echo "GUEST rc $?"
  finish
fi
mount -o rw,noatime$(cat /options) /dev/vda2 /storage || finish
if [ "$(cat /what)" = grub ]; then
  mount -o remount,rw /flash
  to=/flash/EFI/BOOT/grubx64.efi
  cp /storage/.update/grub $to.new && sync $to.new && replace $to.new $to
  echo "GUEST rc $?"
  finish
fi
mount -t tmpfs tmpfs /sysroot; mkdir /sysroot/etc; echo 'PRETTY_NAME="LibreELEC Hades 2.0"' >/sysroot/etc/os-release
NEW_KERNEL=$(stat -t $UPDATE_DIR/KERNEL | awk '{print $2}') NEW_SYSTEM=$(stat -t $UPDATE_DIR/SYSTEM | awk '{print $2}')
OLD_SYSTEM=$(stat -t /flash/SYSTEM | awk '{print $2}')
FLASH_FREE=$(( $(df /flash | awk '/[0-9]%/{print $4}') * 1024 ))
hades_update_flash
echo "GUEST rc $?"
finish
'''


def run(*cmd, **kw):
    return subprocess.run([str(c) for c in cmd], env=ENV, check=True, capture_output=True, **kw)


def tool(name):
    return next(p for p in (os.path.join(TOOLS, d, name) for d in ('bin', 'sbin')) if os.path.exists(p))


def cpio(files):
    """An initramfs (newc) that the kernel unpacks over its own."""
    out = io.BytesIO()
    for n, (name, mode, data) in enumerate(files + [('TRAILER!!!', 0, b'')]):
        head = [n + 1, mode, 0, 0, 1, 0, len(data), 0, 0, 0, 0, len(name) + 1, 0]
        out.write(b'070701' + b''.join(b'%08X' % v for v in head) + name.encode() + b'\0')
        out.write(bytes(-out.tell() % 4) + data)
        out.write(bytes(-out.tell() % 4))
    return out.getvalue()


def text(path):
    with open(os.path.join(TREE, path), encoding='utf-8') as f:
        return f.read()


def replace_of(path):
    s = text(path)
    start = s.index('\nreplace() {\n') + 1
    return s[start:s.index('\n}\n', start) + 3]


def functions():
    init = text(INIT)
    start = init.index(FROM)
    return init[start:init.index(UNTIL, start)] + replace_of(SCRIPTS[0])


class Fat:
    """A FAT16 as a boot loader reads it, from bytes."""

    def __init__(self, data):
        self.data = data
        self.sector, self.spc, reserved, fats, self.roots = struct.unpack_from('<HBHBH', data, 11)
        size = struct.unpack_from('<H', data, 22)[0]
        self.fat = memoryview(bytes(data[reserved * self.sector:(reserved + size) * self.sector])).cast('H')
        self.root = (reserved + fats * size) * self.sector
        self.first = self.root + self.roots * 32
        self.cluster = self.spc * self.sector
        self.files, self.folders = {}, {}
        self.entries('', data[self.root:self.first])
        for name in list(self.folders):     # (as deep as EFI/BOOT)
            self.entries(name + '/', self.chain(self.folders[name]) or b'')
        for name in [n for n in self.folders if '/' in n]:
            self.entries(name + '/', self.chain(self.folders[name]) or b'')

    def entries(self, under, data):
        long = {}
        for at in range(0, len(data), 32):
            e = data[at:at + 32]
            if e[0] == 0:
                break
            if e[0] == 0xE5:
                long = {}
            elif e[11] == 15:
                long[e[0] & 31] = b''.join((e[1:11], e[14:26], e[28:32])).decode('utf-16-le', 'replace').split('\0')[0]
            else:
                base, end = (bytes(e[a:b]).decode('latin-1').rstrip() for a, b in ((0, 8), (8, 11)))
                base, end = base.lower() if e[12] & 8 else base, end.lower() if e[12] & 16 else end
                name = base + ('.' + end if end else '')
                name = ''.join(long[i] for i in sorted(long)) or name
                long = {}
                if e[11] & 0x10 and name[0] != '.':
                    self.folders[under + name] = struct.unpack_from('<H', e, 26)[0]
                elif not e[11] & 0x18:
                    self.files[under + name] = struct.unpack_from('<HI', e, 26)

    def chain(self, at):
        """The bytes of a folder; None when its chain is broken."""
        out = []
        while 2 <= at < 0xFFF0 and at < len(self.fat) and len(out) < 64:
            where = self.first + (at - 2) * self.cluster
            out.append(self.data[where:where + self.cluster])
            at = self.fat[at]
        return b''.join(out) if at >= 0xFFF8 else None

    def read(self, name):
        """The bytes of a file; None when it is not there or its chain does not hold them."""
        if name not in self.files:
            return None
        at, size = self.files[name]
        out = []
        for _ in range(-(-size // self.cluster)):
            if not 2 <= at < 0xFFF0 or at >= len(self.fat):
                return None
            where = self.first + (at - 2) * self.cluster
            out.append(self.data[where:where + self.cluster])
            at = self.fat[at]
        return b''.join(out)[:size] if at >= 0xFFF8 or not size else None


def judge(flash):
    """What is wrong with a boot partition: (rule, words), or None; and whether it goes back to the copies."""
    fat = Fat(flash)
    if md5(fat.read('EFI/BOOT/grubx64.efi') or b'') not in map(md5, GRUB.values()):
        return ('grub', 'GRUB is in pieces'), False
    kernel, system = (md5(fat.read(n) or b'') for n in ('KERNEL', 'SYSTEM'))
    which = [next((k for k in SUM if SUM[k][i] == v), None) for i, v in enumerate((kernel, system))]
    if which[0] is None:
        return ('kernel', 'KERNEL cannot be loaded'), False
    journal = fat.read(JOURNAL)
    whole = journal is not None and re.fullmatch(
        rb'hades-update-journal 2\nKERNEL %b\nSYSTEM %b\nKERNEL-COPY %b\nNEW-KERNEL %b\nNEW-SYSTEM %b\nRELEASE [ -~]+\n' %
        tuple(s.encode() for s in (*SUM['old'], SUM['old'][0], *SUM['new'])), journal) is not None
    if which[0] == which[1]:
        return None, whole
    if not whole:
        return ('journal', f'KERNEL {which[0]}, SYSTEM {which[1] or "in pieces"}, and no journal'), False
    return None, True


def copies(disk, work):
    """The copies of KERNEL and SYSTEM in the storage of that disk, once its journal is replayed."""
    part = os.path.join(work, 'storage.cut')
    with open(part, 'wb') as f:
        f.write(disk[STORAGE_AT * SECTOR:(STORAGE_AT + STORAGE_LEN) * SECTOR])
    subprocess.run(['e2fsck', '-fy', part], env=ENV, capture_output=True)
    got = [md5(run('debugfs', '-R', f'cat /.update/.tmp/old/{n}', part).stdout) for n in ('KERNEL', 'SYSTEM')]
    return tuple(got) == SUM['old']


def make_disk(path, work, state):
    """The disk before the guest starts: as an image leaves it, or as a cut in the middle of SYSTEM does."""
    flash, storage, files = (os.path.join(work, n) for n in ('flash.img', 'storage.img', 'files'))
    shutil.rmtree(files, ignore_errors=True)
    os.makedirs(files + '/.update/.tmp')
    kernel, system = FILES['old']
    for name, data in (('KERNEL', FILES['new'][0]), ('SYSTEM', FILES['new'][1])):
        with open(f'{files}/.update/{name}', 'wb') as f:
            f.write(data)
        with open(f'{files}/.update/{name}.md5', 'w') as f:
            f.write(f'{md5(data)}  target/{name}\n')
    with open(files + '/.update/grub', 'wb') as f:
        f.write(GRUB['new'])
    journal = None
    if state == 'recover':
        os.mkdir(files + '/.update/.tmp/old')
        for name, data in zip(('KERNEL', 'SYSTEM'), FILES['old']):
            with open(f'{files}/.update/.tmp/old/{name}', 'wb') as f:
                f.write(data)
        journal = ('hades-update-journal 2\nKERNEL {0}\nSYSTEM {1}\nKERNEL-COPY {0}\nNEW-KERNEL {2}\nNEW-SYSTEM {3}\n'
                   'RELEASE LibreELEC Hades 2.0\n').format(*SUM['old'], *SUM['new']).encode()
        kernel, system = FILES['new'][0], FILES['new'][1][:1000000]
    with open(flash, 'wb') as f:
        f.truncate(FLASH_LEN * SECTOR)
    run(tool('mformat'), '-i', flash, '-T', FLASH_LEN, '-h', 64, '-s', 63, '-c', 4, '-v', 'LIBREELEC', '::')
    for name, data in (('syslinux.cfg', b'x' * 2000), ('ldlinux.sys', b'x' * 60000), ('ldlinux.c32', b'x' * 90000), ('hades', None),
                       ('KERNEL', kernel), ('SYSTEM', system), ('KERNEL.md5', b'x' * 48), ('SYSTEM.md5', b'x' * 48),
                       ('EFI', None), ('EFI/BOOT', None), ('EFI/BOOT/bootx64.efi', b'x' * 90000),
                       ('EFI/BOOT/grub.cfg', b'x' * 3000), ('EFI/BOOT/hades', None), ('EFI/BOOT/mmx64.efi', b'x' * 80000),
                       ('EFI/BOOT/grubx64.efi', GRUB['old']), ('secureboot', None), ('licenses', None), ('NOTICE.md', b'x' * 20000),
                       ('DIAG-OFF.TXT', b'x' * 2000), (JOURNAL, journal)):
        if data is not None:
            run(tool('mcopy'), '-i', flash, '-', '::' + name, input=data)
        elif name != JOURNAL:
            run(tool('mmd'), '-i', flash, '::' + name)
    with open(storage, 'wb') as f:
        f.truncate(STORAGE_LEN * SECTOR)
    run('mke2fs', '-q', '-t', 'ext4', '-d', files, storage)
    with open(path, 'wb') as f:
        f.truncate(DISK_LEN * SECTOR)
    run('sfdisk', '-q', path, input=f'label: dos\nstart={FLASH_AT}, size={FLASH_LEN}, type=c\n'
                                    f'start={STORAGE_AT}, size={STORAGE_LEN}, type=83\n'.encode())
    with open(path, 'r+b') as f:
        for part, at in ((flash, FLASH_AT), (storage, STORAGE_AT)):
            f.seek(at * SECTOR)
            with open(part, 'rb') as src:
                shutil.copyfileobj(src, f)


def guest(work, script, state, options=''):
    """One run of the functions: the disk before it, and the writes that it made (sector, bytes) with None for a flush.
    options: more of the mount of the storage, for a mutant."""
    disk, log = os.path.join(work, 'disk.img'), os.path.join(work, 'writes.log')
    make_disk(disk, work, state)
    with open(disk, 'rb') as f:
        before = bytearray(f.read())
    with open(log, 'wb'):
        pass
    with open(os.path.join(work, 'initrd'), 'wb') as f:
        f.write(cpio([('init', 0o100755, GUEST.encode()), ('functions.sh', 0o100644, script.encode()),
                      ('what', 0o100644, state.encode()), ('options', 0o100644, options.encode())]))
    out = subprocess.run(
        ['qemu-system-x86_64', '-enable-kvm', '-cpu', 'host', '-machine', 'q35', '-m', '1024', '-smp', '2', '-nodefaults',
         '-display', 'none', '-serial', 'stdio', '-no-reboot', '-kernel', KERNEL, '-initrd', os.path.join(work, 'initrd'),
         '-append', 'quiet panic=-1',
         '-blockdev', f'driver=blklogwrites,node-name=d,log-sector-size=512,file.driver=file,file.filename={disk},'
                      f'log.driver=file,log.filename={log}',
         '-device', 'virtio-blk-pci,drive=d,write-cache=on'],
        env=ENV, stdin=subprocess.DEVNULL, capture_output=True, text=True, errors='replace', timeout=300)
    with open(os.path.join(work, 'guest.log'), 'w') as f:
        f.write(out.stdout + out.stderr)
    if 'GUEST END' not in out.stdout:
        raise RuntimeError('the guest did not end: ' + (out.stdout + out.stderr)[-600:])
    with open(log, 'rb') as f:
        data = f.read()
    magic, _, count, size = struct.unpack_from('<QQQI', data)
    if magic != 0x6a736677736872 or size != 512:
        raise RuntimeError('no log of the writes')
    writes, at = [], 512
    for _ in range(count):
        sector, sectors, flags, _ = struct.unpack_from('<QQQQ', data, at)
        at += 512
        if flags & 1:
            writes.append(None)
        if flags & 4:
            writes.append((sector, bytes(sectors * 512)))
        elif sectors:
            writes.append((sector, data[at:at + sectors * 512]))
            at += sectors * 512
        if flags & 2:
            writes.append(None)
    said = [s for s in out.stdout.replace('\r', '').split('\n') if s.startswith('GUEST rc')]
    return before, writes, said


def put(disk, write):
    """The bytes that the write replaces, as a write that undoes it."""
    at = write[0] * SECTOR
    old = write[0], bytes(disk[at:at + len(write[1])])
    disk[at:at + len(write[1])] = write[1]
    return old


def cuts(before, writes, work):
    """Every disk that a cut can leave, judged: {(order, rule): [(write, words), ...]}, and how many were looked at."""
    lo, hi = FLASH_AT * SECTOR, (FLASH_AT + FLASH_LEN) * SECTOR
    bad, seen, since = {}, 0, []
    solid = bytearray(before)  # (what the disk has kept for sure)
    choose = random.Random(9)

    def look(disk, order, n, both):
        nonlocal seen
        seen += 1
        with memoryview(disk) as whole, whole[lo:hi] as flash:
            wrong, back = judge(flash)
        if not wrong and back and both and not copies(disk, work):
            wrong = 'copies', 'a journal, and no copies to go back to'
        if wrong:
            bad.setdefault((order, wrong[0]), []).append((n, wrong[1]))

    def reordered(n):
        flash = [w for w in since if lo <= w[0] * SECTOR < hi]
        if not flash:
            return
        # (the storage as it was at the last flush: what the disk may not have kept yet)
        parts = [[w for w in flash if w is not x] for x in flash] + [[x] for x in flash]
        parts += [[w for w in flash if choose.random() < 0.5] for _ in range(40)]
        for i, part in enumerate(parts):
            undo = [put(solid, w) for w in part]
            look(solid, 'reordered', n, i % 25 == 0)
            for w in reversed(undo):
                put(solid, w)

    now = bytearray(before)
    for n, w in enumerate(writes):
        if w is None:
            reordered(n)
            for x in since:
                put(solid, x)
            since = []
            look(now, 'in order', n, True)
            continue
        put(now, w)
        since.append(w)
        if lo <= w[0] * SECTOR < hi:
            look(now, 'in order', n, False)
    reordered(len(writes))
    return bad, seen, now


CHECKS = FAILS = 0


def check(name, ok, words=''):
    global CHECKS, FAILS
    CHECKS += 1
    FAILS += not ok
    print(('ok   ' if ok else 'FAIL ') + name + (f': {words}' if words and not ok else ''), flush=True)


def one(script, state, options=''):
    before, writes, said = guest(WORK, script, state, options)
    bad, seen, last = cuts(before, writes, WORK)
    return bad, seen, last, said, len(writes)


ORDERS = ('in order', 'reordered')
RULES = {'kernel': 'KERNEL can always be loaded', 'journal': 'both of the same system, or a whole journal',
         'copies': 'a journal always has its copies', 'grub': 'GRUB is whole'}
HELD = '; } 9<"$2"'
NO_FLUSH = ',barrier=0'
# (its name, the state, the rule that has to fail, what is taken out and what is in its place, how many times)
MUTANTS = {
    'C1': ('the file of before is not held', 'update', 'kernel', '&& sync "$2" /flash' + HELD, '&& sync "$2" /flash; }', 1),
    'C2': ('the journal is only given to the disk', 'update', 'journal', '! sync "$HADES_FLASH_JOURNAL.new" || ! hades_flash_replace '
                                              '"$HADES_FLASH_JOURNAL.new" "$HADES_FLASH_JOURNAL";',
                                              '! sync || ! mv -f "$HADES_FLASH_JOURNAL.new" "$HADES_FLASH_JOURNAL" || ! sync;', 1),
    'C3': ('the system of before goes with no journal', 'update', 'journal', '  if hades_flash_write "$ssrc"',
                                                  '  rm -f "$HADES_FLASH_JOURNAL"; sync /flash\n  if hades_flash_write "$ssrc"', 1),
    'C4': ('recovery does not hold the kernel', 'recover', 'kernel', '&& sync "$2" /flash' + HELD, '&& sync "$2" /flash; }', 1),
    'C5': ('GRUB of before is not held', 'grub', 'grub', '&& sync "$2" "${2%/*}"' + HELD, '&& sync "$2" "${2%/*}"; }', 1),
}


def signer():
    """The order in which hades-sb-sign puts a file in its place, with the calls of os written down."""
    loader = SourceFileLoader('hades_sb_sign', os.path.join(TREE, SIGNER))
    mod = importlib.util.module_from_spec(importlib.util.spec_from_loader('hades_sb_sign', loader))
    loader.exec_module(mod)
    path, calls, names = os.path.join(WORK, 'signed'), [], {}
    with open(path, 'wb') as f:
        f.write(b'before')

    class Os:
        def __getattr__(self, name):
            return getattr(os, name)

        def open(self, p, flags, *more):
            fd = os.open(p, flags, *more)
            names[fd] = os.path.basename(p)
            calls.append('open ' + names[fd])
            return fd

        def fsync(self, fd):
            calls.append('sync ' + names.get(fd, 'new'))
            os.fsync(fd)

        def close(self, fd):
            calls.append('close ' + names[fd])
            os.close(fd)

        def replace(self, a, b):
            calls.append('replace')
            os.replace(a, b)
    mod.os = Os()
    mod.write_checked(path, b'after')
    with open(path, 'rb') as f:
        data = f.read()
    folder = os.path.basename(WORK)
    return data == b'after' and calls == ['sync new', 'open signed', 'replace', 'open signed', 'sync signed', 'close signed',
                                          'open ' + folder, 'sync ' + folder, 'close ' + folder, 'close signed'], calls


def main():
    script = functions()
    shutil.rmtree(WORK, ignore_errors=True)
    os.makedirs(WORK)
    same = {replace_of(p) for p in SCRIPTS}
    check('the scripts have the same replace', len(same) == 1, f'{len(same)} of them')
    check('hades-sb-sign holds the file of before until its place is on the disk', *signer())
    for state, left in (('update', 'new'), ('recover', 'old'), ('grub', 'old')):
        bad, seen, last, said, count = one(script, state)
        print(f'{state}: {count} writes and flushes, {seen} disks ({", ".join(said)})')
        check(f'{state}: there is something to cut', count > 15 and seen > 100, f'{count}, {seen}')
        for order in ORDERS:
            for rule, words in RULES.items():
                found = bad.get((order, rule), [])
                check(f'{state}, {order}: {words}', not found,
                      f'{len(found)} disks, the first after write {found[0][0]}: {found[0][1]}' if found else '')
        fat = Fat(bytes(last[FLASH_AT * SECTOR:(FLASH_AT + FLASH_LEN) * SECTOR]))
        check(f'{state}: at the end the {left} system, and no journal',
              (md5(fat.read('KERNEL') or b''), md5(fat.read('SYSTEM') or b'')) == SUM[left] and JOURNAL not in fat.files)
        with open(os.path.join(WORK, 'end.img'), 'wb') as f:
            f.write(last[FLASH_AT * SECTOR:(FLASH_AT + FLASH_LEN) * SECTOR])
        if state == 'grub':
            check('grub: at the end the new one', fat.read('EFI/BOOT/grubx64.efi') == GRUB['new'])
        fsck = subprocess.run([tool('fsck.fat'), '-n', f.name], env=ENV, capture_output=True, text=True)
        check(f'{state}: at the end nothing for fsck.fat to repair', fsck.returncode == 0, fsck.stdout[-300:])
    # C2 waits with a "sync" of the whole computer, which flushes the disk through the ext4 of the storage alone. What the
    # kernel had already written of the boot partition by then is kept, and C2 shows nothing wrong: a matter of luck (with a
    # second "sync" it is so every time). For C2 alone the storage never flushes; the functions as they are do not need it.
    bad = one(script, 'update', NO_FLUSH)[0]
    check('update, with no flush from the storage: the same rules hold', not bad, f'failed: {sorted(bad)}')
    for name, (words, state, rule, what, put_in, times) in MUTANTS.items():
        options = NO_FLUSH if name == 'C2' else ''
        if script.count(what) != times:
            check(f'mutation {name} caught ({words})', False, f'its text is {script.count(what)} times in the scripts')
            continue
        bad = one(script.replace(what, put_in), state, options)[0]
        check(f'mutation {name} caught ({words})', any(r == rule for _, r in bad), f'failed: {sorted(bad)}')


if __name__ == '__main__':
    main()
    print(f'{FAILS} FAILED of {CHECKS}' if FAILS else f'ALL PASSED: {CHECKS} checks')
    sys.exit(1 if FAILS else 0)
