#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The installer of the image, whole, putting LibreELEC Hades beside another system and taking it away: its script and
hades-beside in the system tree of a build folder, in User-Mode Linux (no virtual machine, no right of root), with a medium
and a disk that are files, a kernel that has their partitions, and a firmware that is a folder. The file systems are made
and mounted by the programs of the image. Nothing can be drawn there (no display), so the installer asks with its windows,
which are answered by a list (whiptail is replaced), and each answer says what its window has to say. No disk of this PC is opened.

usage: beside_uml_test.py <tree> <build folder> <folder of the kernels> <folder with grub.cfg and syslinux.cfg> <work folder>
BESIDE_ONLY="way U4": only those cases (way, cut, damaged, secure) and mutations; REGRESS_JOBS: how many at a time (4).
"""
import os
import random
import re
import shutil
import signal
import stat
import struct
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
TREE, BUILD, UML, MENUS, WORK = (os.path.abspath(p) for p in sys.argv[1:6])
SCRIPTS = os.path.join(TREE, 'packages/tools/installer/scripts')
LIBRARY = os.path.join(TREE, 'tools/hades-installer-linux/LibreELEC-Hades-Installer.py')
SCREEN = os.path.join(TREE, 'projects/Generic/filesystem/usr/lib/libreelec/hades_screen.py')
sys.argv = [os.path.join(HERE, 'beside_test.py'), os.path.join(SCRIPTS, 'hades-beside'), LIBRARY, os.path.join(WORK, 'host')]
sys.path.insert(0, HERE)
import beside_test as B  # noqa: E402

MIB = 1 << 20
DISK = 14 * 10 ** 9
failed = 0

RUN = '''
mkdir -p /sys/firmware/efi 2>/dev/null
mount -t tmpfs tmpfs /sys/firmware && mkdir -p /sys/firmware/efi/efivars && echo 64 > /sys/firmware/efi/fw_platform_size
cp /storage/efivars/* /sys/firmware/efi/efivars/
cp -r /usr/lib/libreelec /tmp/libreelec
cp /storage/files/hades-beside /storage/files/installer-bootmenus /storage/files/hades-installer-linux.py /tmp/libreelec/
cp /storage/files/hades-installer-screen /storage/files/hades_screen.py /tmp/libreelec/
mount -o bind /tmp/libreelec /usr/lib/libreelec
mount -o bind /storage/files/installer /usr/bin/installer
mount -o bind /storage/files/whiptail /usr/bin/whiptail
mount -t vfat -o ro /dev/ubda1 /flash || echo "no medium"
installer < /dev/null > /storage/screen 2>&1 &
echo $! > /tmp/pid
wait
cp /tmp/installer/install.log /storage/install.log
rm -f /storage/efivars/*
cp /sys/firmware/efi/efivars/* /storage/efivars/
grep ' /flash ' /proc/mounts > /storage/flash-mount
grep -E 'ubdb' /proc/mounts > /storage/disk-mounts
sync
umount /flash
'''

WHIPTAIL = r'''#!/usr/bin/sh
case " $* " in
  *" --gauge "*) while read -r line; do echo "$line" >> /storage/gauge; done; exit 0;;
esac
n=$(($(cat /tmp/window 2>/dev/null || echo 0) + 1))
echo $n > /tmp/window
line=$(sed -n "${n}p" /storage/answers)
printf '=== window %s\n%s\n' $n "$*" >> /storage/windows
words=${line%%|*}
line=${line#*|}
answer=${line%%|*}
said=$(printf '%s' "$*" | tr '\n' ' ' | sed 's/\\n/ /g; s/  */ /g')
case "$said" in
  *"$words"*) ;;
  *) echo "WRONG WINDOW $n, not [$words]" >> /storage/windows; answer=END;;
esac
if [ "$answer" = END ]; then
  kill -9 "$(cat /tmp/pid)"
  exit 1
fi
if [ "$answer" = DEFAULT ]; then
  while [ "$1" != --default-item ]; do shift; done
  answer=$2
fi
printf '%s' "$answer" >&2
exit ${line##*|}
'''


def say(ok, what):
    global failed
    print(('ok: ' if ok else 'FAIL: ') + what, flush=True)
    failed += 0 if ok else 1


def initrd(path, program):
    """An initramfs with that program as its /init, and a console."""
    out = bytearray()

    def add(n, name, mode, data=b'', rdev=(0, 0)):
        head = [n, mode, 0, 0, 1, 0, len(data), 0, 0, *rdev, len(name) + 1, 0]
        out.extend(b'070701' + b''.join(b'%08X' % v for v in head) + name + b'\0')
        out.extend(bytes(-len(out) % 4) + data)
        out.extend(bytes(-len(out) % 4))
    add(1, b'dev', 0o40755)
    add(2, b'dev/console', stat.S_IFCHR | 0o600, rdev=(5, 1))
    with open(program, 'rb') as f:
        add(3, b'init', 0o100755, f.read())
    add(0, b'TRAILER!!!', 0)
    with open(path, 'wb') as f:
        f.write(out)


SYSTEM = random.Random(3).randbytes(24 * MIB)
FILES = {'KERNEL': b'MZ the kernel' * 9999, 'SYSTEM': SYSTEM, 'NOTICE': b'notice', 'DIAG-OFF.TXT': b'off',
         'EFI/BOOT/bootx64.efi': b'MZ the loader of the medium', 'secureboot/shimx64.efi': b'MZ shim', 'secureboot/mmx64.efi': b'MZ mm'}


class Pc:
    """A PC with Ubuntu, and a medium of LibreELEC Hades in it. key: the medium starts with Secure Boot (its certificate, and
    what its storage has as the key)."""

    def __init__(self, name, scripts=None, files=None, cert=None, slot=b''):
        self.dir = d = os.path.join(WORK, name)
        shutil.rmtree(d, ignore_errors=True)
        os.makedirs(d + '/files')
        self.m = B.load(os.path.join(SCRIPTS, 'hades-beside'))
        with open(os.path.join(SCRIPTS, 'installer'), encoding='utf-8') as f:
            text = f.read().replace('@DISTRONAME@', 'LibreELEC')
        for a, b in scripts or ():
            assert text.count(a) == 1, (text.count(a), a)
            text = text.replace(a, b)
        for n, b in (('installer', text), ('whiptail', WHIPTAIL)):
            with open(f'{d}/files/{n}', 'w', encoding='utf-8') as f:
                f.write(b)
            os.chmod(f'{d}/files/{n}', 0o755)
        for n, src in (('hades-beside', SCRIPTS + '/hades-beside'), ('installer-bootmenus', SCRIPTS + '/installer-bootmenus'),
                       ('hades-installer-screen', SCRIPTS + '/hades-installer-screen'), ('hades_screen.py', SCREEN), ('hades-installer-linux.py', LIBRARY)):
            shutil.copy(src, f'{d}/files/{n}')
            os.chmod(f'{d}/files/{n}', 0o755)
        with open(d + '/run.sh', 'w') as f:
            f.write(RUN)
        pc = B.Pc(self.m, 'unused-' + name, size=DISK).firmware()
        self.disk, self.efivars = d + '/disk', d + '/efivars'
        os.rename(pc.path, self.disk)
        os.rename(pc.vars, self.efivars)
        pc.drop()
        self.pc = pc
        pc.path = pc.disk.path = self.disk
        pc.vars = self.efivars
        self.point()
        self.before, self.nvram = B.data(self.disk), pc.nvram()
        gap = pc.look().table.gap()
        self.room = [(gap[0] * 512, (gap[0] + gap[1]) * 512)]
        with open(MENUS + '/grub.cfg', 'rb') as f:
            grub = f.read()
        with open(MENUS + '/syslinux.cfg', 'rb') as f:
            syslinux = f.read()
        self.files = {**FILES, 'EFI/BOOT/grub.cfg': grub, 'syslinux.cfg': syslinux, **(files or {})}
        if cert:
            self.files.update({'HADES-SB.CER': cert, 'EFI/BOOT/grubx64.efi': b'MZ GRUB, signed', 'EFI/BOOT/mmx64.efi': b'MZ MokManager'})
        u = re.search(rb'disk=UUID=([0-9a-f-]{36})', grub)[1].decode()
        os.makedirs(d + '/tree/.hades-secureboot')
        with open(d + '/tree/.hades-secureboot/key', 'wb') as f:
            f.write((b'hades-secureboot-slot 1\n' + slot).ljust(4096, b'\n'))
        subprocess.run(['mke2fs', '-q', '-F', '-t', 'ext4', '-U', u, '-d', d + '/tree', d + '/storage.img', '32m'], check=True, capture_output=True)
        self.medium = B.make(d + '/medium', 200 * MIB, [
            B.Other(1, B.ESP, 4, 128, 'system', 4, B.fat16(128 * MIB, self.files)), B.Other(2, B.LINUX, 132, 32, 'storage', 0, b'x')])
        for at, b in B.data(d + '/storage.img').items():
            B.patch(self.medium, 132 * MIB + at, b)

    def point(self):
        """hades-beside of the host looks at this PC."""
        self.m.FILE_SECTOR, self.m.H.EFIVARS = 512, self.efivars

    def start(self, answers, cut=None, timeout=600):
        """The installer with those answers; cut: the power goes once the bar says that. What the windows and the kernel said."""
        for n in ('windows', 'gauge', 'screen', 'install.log'):
            if os.path.exists(f'{self.dir}/{n}'):
                os.remove(f'{self.dir}/{n}')
        with open(self.dir + '/answers', 'w') as f:
            f.write('\n'.join(answers) + '\n')
        tmp = '/dev/shm' if os.path.isdir('/dev/shm') else self.dir
        with open(self.dir + '/console', 'wb') as f:
            p = subprocess.Popen([os.path.join(UML, 'linux-a'), 'mem=512M', f'initrd={WORK}/initrd', f'ubda={self.medium}', f'ubdb={self.disk}',
                                  'con=null', 'con0=null,fd:1', 'quiet', f'HADES_TREE={BUILD}/image/system', f'HADES_WORK={self.dir}'],
                                 env={'PATH': '/usr/bin:/bin', 'HOME': self.dir, 'TMPDIR': tmp}, stdin=subprocess.DEVNULL, stdout=f,
                                 stderr=subprocess.STDOUT, start_new_session=True, cwd=self.dir)
        end = time.monotonic() + timeout
        try:
            while p.poll() is None and time.monotonic() < end and not (cut and cut in self.read('gauge')):
                time.sleep(0.05)
        finally:
            try:
                os.killpg(p.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            p.wait()
        self.point()
        console = self.read('console').replace('\r', '')
        self.said = self.read('windows')
        if not cut and 'LAB END 0' not in console:
            self.said += 'WRONG END: ' + console[-600:]
        return self.said

    def read(self, name):
        try:
            with open(f'{self.dir}/{name}', encoding='utf-8', errors='replace') as f:
                return f.read()
        except FileNotFoundError:
            return ''

    def files_there(self):
        """{path: bytes} of the system partition of LibreELEC Hades on the disk."""
        out = {}
        with open(self.disk, 'rb') as f:
            fat = self.m.fat_of(lambda at, n: os.pread(f.fileno(), n, at), self.pc.pair()[0], 512)

            def walk(path):
                for name, first, size, folder in fat.list(path).values():
                    if folder:
                        walk(path + (name,))
                    else:
                        out['/'.join(path + (name,))] = fat.file(*path, name, most=1 << 30)
            walk(())
        return out

    def storage(self, command):
        at = f'{self.disk}?offset={self.pc.pair()[1].first * 512}'
        return subprocess.run(['debugfs', '-R', command, at], capture_output=True).stdout

    def installed(self, cert=None, slot=b''):
        """What is wrong with an installation: nothing, when there is nothing in the list."""
        wrong = []

        def want(ok, what):
            if not ok:
                wrong.append(what)
        state = self.pc.state()
        want(state[0] == 'installed', f'the disk is {state[0]}: {state[2][:200]}')
        if wrong:
            return wrong
        a, b = self.pc.pair()
        now = self.pc.nvram()
        want(struct.unpack('<4H', now[f'BootOrder-{B.G}'][4:]) == (3, 0, 0x80, 2), 'the boot order')
        want(B.without(B.data(self.disk), self.room + B.tables(DISK)) == B.without(self.before, self.room + B.tables(DISK)), 'the other system changed')
        got = self.files_there()
        low = {k.lower(): v for k, v in got.items()}
        want(low.get('kernel') == self.files['KERNEL'] and low.get('system') == SYSTEM, 'KERNEL and SYSTEM')
        loader = b'MZ the loader of the medium' if cert else open(BUILD + '/image/system/usr/share/grub/bootx64.efi', 'rb').read()
        want(low.get('efi/boot/bootx64.efi') == loader, 'the boot loader')
        want(low.get('secureboot/shimx64.efi') == b'MZ shim' and low.get('diag-off.txt') == b'off' and low.get('notice') == b'notice', 'the other files')
        for n in ('hades-sb.cer', 'efi/boot/grubx64.efi', 'efi/boot/mmx64.efi'):
            want((low.get(n) == {k.lower(): v for k, v in self.files.items()}.get(n)), n)
        menu = low.get('efi/boot/grub.cfg', b'').decode()
        serial = struct.unpack('<I', self.first(a, 512)[39:43])[0]
        sb = self.first(b, 2048)[1024:]
        u = str(self.m.uuid.UUID(bytes=sb[0x68:0x78]))
        want(menu.count(f'disk=UUID={u}') == 2 and menu.count(f'boot=UUID={serial >> 16:04X}-{serial & 0xFFFF:04X}') == 4, 'the menu does not name the two partitions')
        want('@UUID' not in menu and menu.count('hades.otherdisks=hide') == 2, 'the menu is not the one of an installed system')
        check = subprocess.run(['e2fsck', '-fn', f'{self.disk}?offset={b.first * 512}'], capture_output=True)
        want(check.returncode == 0, 'the storage: ' + check.stdout.decode()[-200:])
        size = struct.unpack_from('<I', sb, 4)[0] << (10 + struct.unpack_from('<I', sb, 24)[0])
        want(abs(size - (b.last - b.first + 1) * 512) < 65536, f'the storage does not fill its partition ({size})')
        ls = self.storage('ls -l /.hades-secureboot').decode()
        want(re.search(r'100600 \(1\) +0 +0 +4096 .* key', ls) and re.search(r'100600 \(1\) +0 +0 +69632 .* drive', ls), 'the places for Secure Boot: ' + ls)
        want(self.storage('cat /.hades-secureboot/key') == (b'hades-secureboot-slot 1\n' + slot).ljust(4096, b'\n'), 'the key slot')
        want('ls: ' not in self.storage('ls -l /').decode() and b'.please_resize_me' not in self.storage('ls /'), 'the storage waits to be made larger')
        want(' ro,' in self.read('flash-mount'), 'the medium can still be written')
        want(not self.read('disk-mounts'), 'something of the disk is still mounted')
        want('PRIVATE KEY' not in self.read('install.log') + self.said + self.read('screen'), 'the key is in the log')
        return wrong

    def first(self, e, n):
        with open(self.disk, 'rb') as f:
            return os.pread(f.fileno(), n, e.first * 512)

    def as_before(self):
        """What is not as it was before LibreELEC Hades."""
        wrong = []
        if B.without(B.data(self.disk), self.room) != B.without(self.before, self.room):
            wrong.append('the disk is not as it was')
        if self.pc.nvram() != self.nvram:
            wrong.append('the boot menu of the PC is not as it was')
        if self.pc.state()[0] != 'free':
            wrong.append('the disk is ' + self.pc.state()[0])
        return wrong

    def drop(self):
        shutil.rmtree(self.dir, ignore_errors=True)


MAIN, REMOVE, LEAVE = 'MAIN MENU|2|0', 'MAIN MENU|3|0', 'MAIN MENU|END|0'
INSTALL = [MAIN, 'Uses only free space|/dev/ubdb|0', 'How much should LibreELEC Hades use|DEFAULT|0',
           'Stays as it is: Ubuntu (3 partitions)||0', 'This is the last question||0']
TAKE_AWAY = [REMOVE, 'beside another system are shown|/dev/ubdb|0', 'Its settings and add-ons are deleted||0', 'it cannot be undone||0']


def way(scripts=None):
    """Installed, seen as installed, and removed."""
    pc = Pc('way' + mark(scripts), scripts)
    said = pc.start(INSTALL + ['LibreELEC Hades is installed||0', LEAVE])
    wrong = ['installed: ' + said[-500:]] * ('WRONG' in said) + pc.installed()
    if not wrong:
        folder = pc.m.Fat(*pc.m.within(lambda at, n: os.pread(f, n, at), pc.m.Entry(1, pc.m.Entry.make(
            B.ESP, B.GUID, 4 * 2048, 132 * 2048 - 1, 0, '', 128)), 512)) if (f := os.open(pc.medium, os.O_RDONLY)) else None
        note = next((n for n in folder.list(('hades-beside',)) or () if 'before' in n), None)
        text = folder.file('hades-beside', note) if note else b'{}'
        os.close(f)
        old = pc.m.json.loads(text).get('old', [])
        if len(old) != 3 or any(pc.before.get(at - at % 4096, b'')[at % 4096:at % 4096 + 64] != pc.m.base64.b64decode(b)[:64] for at, b in old):
            wrong.append('the partition table of before is not on the medium')
    said = pc.start([MAIN, 'Uses only free space|/dev/ubdb|0', 'To update it, start it||0', *TAKE_AWAY, 'was removed from this disk||0', LEAVE])
    wrong += ['removed: ' + said[-500:]] * ('WRONG' in said) + pc.as_before()
    pc.drop()
    return wrong


def cut(scripts=None):
    """The power goes while the system is copied; at the next start it is finished."""
    pc = Pc('cut' + mark(scripts), scripts)
    pc.start(INSTALL + ['LibreELEC Hades is installed||0', LEAVE], cut='Installing System')
    state, wrong = pc.pc.state()[0], []
    if state != 'unfinished':
        wrong.append(f'after the cut the disk is {state}')
    if pc.pc.nvram() != pc.nvram:
        wrong.append('the boot menu of the PC changed before the end')
    said = pc.start([MAIN, 'Uses only free space|/dev/ubdb|0', 'was not finished on this disk|finish|0', 'LibreELEC Hades is installed||0', LEAVE])
    wrong += ['finished: ' + said[-500:]] * ('WRONG' in said) + pc.installed()
    pc.drop()
    return wrong


def damaged(scripts=None):
    """The medium gives a damaged system: it is said, and what was begun is removed."""
    pc = Pc('damaged' + mark(scripts), scripts, {'SYSTEM.md5': b'0' * 32 + b'  target/SYSTEM\n'})
    said = pc.start(INSTALL + ['is damaged: write that drive again||1', 'Its settings and add-ons are deleted||0', 'it cannot be undone||0',
                               'was removed from this disk||0', LEAVE])
    wrong = ['said: ' + said[-500:]] * ('WRONG' in said) + pc.as_before()
    pc.drop()
    return wrong


def secure(scripts=None):
    """A medium that starts with Secure Boot: the disk gets its signed programs and its key; without the key, nothing."""
    H = B.load(os.path.join(SCRIPTS, 'hades-beside')).H
    pem = subprocess.run(['openssl', 'genpkey', '-algorithm', 'RSA', '-pkeyopt', 'rsa_keygen_bits:2048'], capture_output=True, check=True).stdout
    cert = H.sb_cert_make(H.SbKey.from_pem(pem.decode()), time.gmtime(1790000000))
    pc = Pc('secure' + mark(scripts), scripts, cert=cert, slot=pem)
    said = pc.start(INSTALL + ['LibreELEC Hades is installed||0', LEAVE])
    wrong = ['installed: ' + said[-500:]] * ('WRONG' in said) + pc.installed(cert, pem)
    listed = pc.pc.nvram().get(f'{H.DRIVES_NAME}-{H.HADES_GUID}', bytes(4))[4:]
    if not wrong and H.drives_find(listed, H.drives_count(listed), pc.pc.pair()[1].guid) != 0:
        wrong.append('the PC does not list the drive')
    pc.drop()
    pc = Pc('secure-no' + mark(scripts), scripts, cert=cert)
    said = pc.start([*INSTALL[:2], 'so nothing was written||0', LEAVE])
    wrong += ['without a key: ' + said[-500:]] * ('WRONG' in said) + pc.as_before()
    pc.drop()
    return wrong


def mark(scripts):
    return f'-{abs(hash(str(scripts))):x}' if scripts else ''


CASES = ((way, 'installed in the free space, known as installed, and removed: the disk and the boot menu are as they were'),
         (cut, 'the power goes while it is copied, and the next start of the installer finishes it'),
         (damaged, 'a medium with a damaged system: it says so, and what was begun is removed'),
         (secure, 'from a medium that starts with Secure Boot, the disk starts with it too; without the key nothing is written'))
MUTATIONS = (
    ('the medium is not made writable for the notes', way, 'WRONG WINDOW', [('  mount -o remount,rw /flash >> $LOGFILE 2>&1\n}', '  true\n}')]),
    ('the boot loader of the medium is not taken', secure, 'the boot loader', [('  [ -n "$BESIDE_SECURE" ] || return 0\n', '  return 0\n')]),
    ('the key is not taken', secure, 'the key slot', [('  if [ -n "$BESIDE_SECURE" ]; then\n    hades_beside secure /flash "$1/key"', '  if false; then\n    hades_beside secure /flash "$1/key"')]),
    ('the storage is not unmounted', way, 'is in use now', [('    umount $TMPDIR/part2 >> $LOGFILE 2>&1 || { hades_fail "The storage partition could not be written to the end." 35065; exit 1; }\n', '')]),
    ('a copy that failed is not a failure', damaged, 'WRONG WINDOW', [('  [ "$(cat "$TMPDIR/beside_status")" = 0 ]\n', '  true\n')]),
    ('an installation that was cut starts again from the beginning', cut, 'WRONG WINDOW', [('finish) hades_beside_ready && hades_beside_write resume;;', 'finish) hades_beside_ready && hades_beside_write begin;;')]),
)


BROKEN = 'the test itself: '


def main():
    shutil.rmtree(WORK, ignore_errors=True)
    os.makedirs(WORK + '/host')
    subprocess.run(['gcc', '-O1', '-Wall', '-Werror', '-static', '-o', WORK + '/init', os.path.join(HERE, 'beside_uml_init.c')], check=True)
    initrd(WORK + '/initrd', WORK + '/init')

    def run(job):
        case, scripts = job
        try:
            return case(scripts)
        except Exception as e:  # noqa: BLE001 (a fault of this test, or of the machine: it never counts as a mutation that is caught)
            return [f'{BROKEN}{type(e).__name__}: {e}']
    only = os.environ.get('BESIDE_ONLY', '').split()
    cases = [c for c in CASES if not only or c[0].__name__ in only]
    mutations = [(f'U{i}', *m) for i, m in enumerate(MUTATIONS, 1) if not only or f'U{i}' in only]
    jobs = [(c, None) for c, _ in cases] + [(c, s) for _, _, c, _, s in mutations]
    with ThreadPoolExecutor(int(os.environ.get('REGRESS_JOBS', '4'))) as pool:
        got = list(pool.map(run, jobs))
    for (_, what), wrong in zip(cases, got):
        say(not wrong, what + (f': {wrong}' if wrong else ''))
    for (name, what, _, sign, _), wrong in zip(mutations, got[len(cases):]):
        seen = next((w for w in wrong if sign in w and 'WRONG END' not in w), None)
        say(seen, f'mutation {name} ' + (f'caught: {what} -> {seen[-110:]!r}' if seen else f'NOT CAUGHT as {sign!r}: {what}: {wrong}'))
    if not failed:
        shutil.rmtree(WORK, ignore_errors=True)
    print('ALL PASSED' if not failed else f'{failed} FAILED')
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
