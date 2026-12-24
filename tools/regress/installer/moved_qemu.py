# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
"""moved_qemu.py <build> <work folder> [--over <folder>]: a drive with a space for films, and drives that were moved, started whole.

<build>: the path of the files of a build without their extension (.img.gz and .kernel). --over: a folder with an init and
files of /usr that go over those of the image, for a change that no image has yet. The drives are files of the work folder,
made by the installer for Linux of the tree, with the same code that writes a real one; each start is the kernel and the
system of the build in QEMU with KVM, one at a time, with a line of the menus of the drive.
  1  the image written to a USB drive with a space for films: its first start makes the storage as large as its partition
     and no more, and the films are not touched
  2  its second start, sealed: the films are mounted as a USB drive is, with write access, and nothing else of the drive
     can be written past the file systems; a film and a file of the settings are left in it
  3  moved to an NVMe disk of the PC, the films too, and started with the first drive and with another disk of the PC that
     has an exFAT: it starts as itself, sealed, with the settings and the film; its films can be written there too, and
     the other disk is hidden
  4  moved without a space for films to a larger USB drive: it starts sealed, and its storage grows to the whole drive
     while it is used, in that same start; the next one has nothing to do
  and after each start the file systems are whole, seen from outside.
The last line: ALL PASSED, or FAILED: <n>."""
import hashlib
import importlib.util
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
TREE = os.path.abspath(f'{HERE}/../../..')
sys.dont_write_bytecode = True
MIB, GIB = 1 << 20, 1 << 30


def module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


installer = module('installer', f'{TREE}/tools/hades-installer-linux/LibreELEC-Hades-Installer.py')
grow = module('grow', f'{TREE}/tools/regress/boot/grow_storage_test.py')
run, check = grow.run, grow.check

# the commands of a start, one by one in the system: "$ <name>", what it prints and "== <status>" (autostart.sh). $P is the drive that
# it started from up to the number of a partition (/dev/sda, /dev/nvme1n1p: the kernel numbers the disks as they come), $D the drive
RUN = r'''n=$(sed -n 's/.* hadestest=\([a-z]*\).*/\1/p' /proc/cmdline)
P=$(sed -n 's/^\(.*\)1 \/flash .*/\1/p' /proc/mounts); D=${P%p}; export P D
[ -n "$n" ] && ( while IFS= read -r l; do echo "\$ ${l%%:*}"; x=$(sh -c "${l#*: }" </dev/null 2>&1); r=$?; echo "$x"; echo "== $r"; done </storage/.config/hadestest.$n >/dev/ttyS0 2>&1; sync; poweroff ) &
'''
COMMON = r'''seal: cat /sys/kernel/security/hades/seal
settled: udevadm settle -t 60; for i in $(seq 60); do systemctl is-active -q kodi && break; sleep 1; done; sleep 5
grown: while systemctl list-units --no-legend --state=activating | grep -q hades-grow; do sleep 1; done; journalctl -b -o cat -t hades-grow-storage
storage: df -m /storage | awk 'END { print $2 }'; grep -c . /storage/.config/hadestest.kept
films: grep "^${P}3 " /proc/mounts | cut -d' ' -f2-4 | cut -c1-60; [ "/dev/$(cat /dev/.hades_films)" = "${P}3" ] && echo named
writes: for d in $D ${P}1 ${P}2; do dd if=/dev/zero of=$d bs=512 count=1 conv=notrunc 2>/dev/null && echo written $d || echo refused; done
mounts: sed -n "s#^$P\([0-9]*\) \([^ ]*\) .*#own\1 \2#p; s#^\(/dev/[sn][dv][^ ]*\) \([^ ]*\) .*#\1 \2#p" /proc/mounts
failed: systemctl --failed --no-legend --plain | cut -d' ' -f1
'''
FILM = r'''film: d=$(grep "^${P}3 " /proc/mounts | cut -d' ' -f2); '''


class Drive:
    def __init__(self, path):
        self.path = path
        with open(path, 'rb') as f:
            self.table = installer.read_gpt(lambda at, n: os.pread(f.fileno(), n, at))

    def part(self, n, out):
        """Partition n (from 0) in a file of its own, with its holes."""
        _, at, size = self.table[n][:3]
        with open(self.path, 'rb') as a, open(out, 'wb') as b:
            b.truncate(size)
            o = at
            while o < at + size:
                try:
                    o = os.lseek(a.fileno(), o, os.SEEK_DATA)
                except OSError:
                    break
                end = min(os.lseek(a.fileno(), o, os.SEEK_HOLE), at + size)
                while o < end:
                    x = os.pread(a.fileno(), min(4 * MIB, end - o), o)
                    os.pwrite(b.fileno(), x, o - at)
                    o += len(x)
        return out

    def put(self, n, source):
        with open(source, 'rb') as a, open(self.path, 'r+b') as b:
            at, o = self.table[n][1], 0
            while x := a.read(4 * MIB):
                if any(x) or os.pread(b.fileno(), len(x), at + o) != x:
                    os.pwrite(b.fileno(), x, at + o)
                o += len(x)


class Lab:
    def __init__(self, build, work, over):
        self.build, self.work, self.over = build, work, over
        shutil.rmtree(work, ignore_errors=True)
        os.makedirs(work)
        if over:
            self.initrd()

    def path(self, name):
        return os.path.join(self.work, name)

    def initrd(self):
        files = {}
        with open(f'{self.over}/init', encoding='utf-8') as f:
            init = f.read()
        lines = 'O=/sysroot/run/over; B=/usr/bin/busybox; $B mkdir -p $O\n'
        folders = {}
        for folder, _, names in os.walk(f'{self.over}/usr'):
            for name in names:
                folders.setdefault(os.path.relpath(folder, self.over), []).append(name)
        for i, (folder, names) in enumerate(sorted(folders.items())):
            # (a program of the image, in its place; a file that the image has not, in a copy of its folder)
            alone = folder == 'usr/bin'
            lines += f'$B mkdir $O/{i}' + ('' if alone else f'; $B cp -a /sysroot/{folder}/. $O/{i}/') + '\n'
            for j, name in enumerate(names):
                with open(f'{self.over}/{folder}/{name}', 'rb') as f:
                    files[f'over-{i}-{j}'] = (0o100755 if alone or 'libreelec' in folder else 0o100644, f.read())
                lines += f'$B cp -p /over-{i}-{j} $O/{i}/{name}\n' + (f'$B mount --bind $O/{i}/{name} /sysroot/{folder}/{name}\n' if alone else '')
            lines += '' if alone else f'$B mount --bind $O/{i} /sysroot/{folder}\n'
        mark = '# Hades: the seal, at the last moment'
        assert init.count(mark) == 1
        files['init'] = (0o100755, init.replace(mark, lines + mark).encode())
        with open(self.path('over.cpio'), 'wb') as f:
            f.write(grow.cpio(files))

    def write(self, name, size, films):
        """The image written as the installer writes it to a USB drive of this size (films: how much Hades keeps)."""
        path = self.path(name)
        with open(path, 'wb') as f:
            f.truncate(size)
        image = installer.Image(self.build + '.img.gz')
        plan = installer.scan_image(image, None)
        patches, extra = installer.id_patches(plan.ids, installer.DriveIds(plan.ids)), ()
        if films:
            patches, extra = installer.Films(plan.ids, size, films).put(plan.ids, patches)
        fd = os.open(path, os.O_RDWR)
        try:
            one, two, _ = installer.write_image(image, fd, size, None, patches=patches, extra=extra)
        finally:
            os.close(fd)
        assert one == two
        return Drive(path)

    def move(self, source, name, size, in_pc):
        to = self.path(name)
        with open(to, 'wb') as f:
            f.truncate(size)
        a, b = os.open(source.path, os.O_RDONLY), os.open(to, os.O_RDWR)
        try:
            read = lambda at, n: os.pread(a, n, at)
            installer.write_move(installer.MovePlan(read, installer.find_hades(read), size, in_pc), b)
        finally:
            os.close(a)
            os.close(b)
        return Drive(to)

    def commands(self, drive, **starts):
        """The commands of the starts of this drive, in its storage."""
        part = drive.part(1, self.path('storage'))
        run('debugfs', '-w', '-R', 'mkdir /.config', part)
        for name, text in {'autostart.sh': RUN, **{f'hadestest.{k}': v for k, v in starts.items()}}.items():
            with open(self.path('text'), 'w') as f:
                f.write(text)
            run('debugfs', '-w', '-R', f'write {self.path("text")} /.config/{name}', part)
        assert run('e2fsck', '-fn', part).returncode == 0
        drive.put(1, part)

    def start(self, name, drive, how, others=()):
        """One start: what each command said, {name: lines}; without a name, until it restarts."""
        tag = name or 'first'
        # (a line of its menus, or the seal would stop the start; the last hadestest= of it counts. No console= of a serial port:
        # the kernel of the image has none on it, and /dev/console, which the first start writes to, would be nothing)
        r = run(sys.executable, '-I', f'{HERE}/../lib/menu_line.py', drive.path, 'add', f'hadestest={tag}')
        assert r.returncode == 0, r.stdout
        line = r.stdout.decode().strip().splitlines()[-1]
        args = ['qemu-system-x86_64', '-enable-kvm', '-machine', 'q35', '-m', '3072', '-smp', '2', '-cpu', 'host', '-display', 'none', '-nic', 'none',
                '-no-reboot', '-monitor', f'unix:{self.path(tag)},server,nowait', '-serial', f'file:{self.path(tag + ".said")}', '-vga', 'none', '-device',
                'virtio-vga', '-device', 'qemu-xhci', '-kernel', self.build + '.kernel', '-append', line]
        if self.over:
            args += ['-initrd', self.path('over.cpio')]
        for i, (path, on, more) in enumerate([(drive.path, how, ''), *others]):
            args += ['-drive', f'if=none,id=d{i},file={path},format=raw{more}', '-device', f'{on},drive=d{i},serial=HADES{i}']
        r = run('timeout', '-k', '5', '600', *args)
        with open(self.path(tag + '.said'), errors='replace') as f:
            text = f.read().replace('\r', '')
        said, now = {}, None
        for x in text.splitlines():
            if x.startswith('$ '):
                now = said.setdefault(x[2:], [])
            elif x and now is not None and not x.startswith('== '):
                now.append(x)
        if r.returncode or name and 'failed' not in said:
            print(f'  {tag}: the start did not end ({r.returncode}) {r.stdout[-300:]} {text[-1000:]}')
        return said

    def look(self, drive, n):
        """Whether the file system of the partition n is whole, and what it says of its size (ext4: MiB)."""
        part = drive.part(n, self.path('look'))
        if n == 2:
            with open(part, 'rb') as f:
                clean = installer.ExFat(lambda at, k: os.pread(f.fileno(), k, at), drive.table[2][2]) is not None
            fsck = shutil.which('fsck.exfat') or os.environ.get('FSCK_EXFAT')
            return (run(fsck, '-n', part).returncode == 0 if fsck else clean), drive.table[2][2] >> 20
        r = run('e2fsck', '-fn', part)
        with open(part, 'rb') as f:
            f.seek(1024)
            sb = f.read(1024)
        return r.returncode == 0 or r.stdout.decode()[-300:], int.from_bytes(sb[4:8], 'little') * 4096 >> 20


def digest(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        while x := f.read(4 * MIB):
            h.update(x)
    return h.hexdigest()


def sealed(said):
    return said.get('seal', ['nothing'])[0] == 'sealed'


def main(build, work, over):
    lab = Lab(build, work, over)
    usb = 'usb-storage,removable=on'
    kept = ''.join(f'{i}\n' for i in range(4000))
    drive = lab.write('usb.img', 14 * GIB, 11 * GIB)
    films = digest(drive.part(2, lab.path('films')))
    room = drive.table[1][2] >> 20
    check(f'1 the image with a space for films: {[p[2] >> 20 for p in drive.table]} MiB', len(drive.table) == 3)
    lab.start('', drive, usb)
    after = Drive(drive.path)
    good, size = lab.look(after, 1)
    check(f'1 its first start: the storage whole ({good}), of {size} of the {room} MiB of its partition, the table and the films as they were',
          good is True and room - 1 <= size <= room and after.table == drive.table and digest(after.part(2, lab.path('films'))) == films)

    lab.commands(drive, kept=kept, grows=COMMON, again=COMMON,
                 second=COMMON + FILM + 'head -c 50000000 /dev/urandom >"$d/film.mkv" && sync && sha256sum <"$d/film.mkv"\n',
                 moved=COMMON + FILM + 'sha256sum <"$d/film.mkv"; echo x >"$d/new" && echo written\n')
    said = lab.start('second', drive, usb)
    print('  ', said)
    check('2 sealed', sealed(said))
    mount = (said.get('films') or [''])[0].split()
    check(f'2 the films are mounted with write access: {said.get("films")}', mount[1:2] == ['exfat'] and mount[2].startswith('rw') and
          said['films'][-1] == 'named')
    check(f'2 nothing writes past the file systems: {said.get("writes")}', said.get('writes') == ['refused'] * 3)
    check('2 the storage is used, and no service failed', said.get('storage', [])[1:] == ['4000'] and said.get('failed') == [] == said.get('grown'))
    film = (said.get('film') or ['none'])[-1]
    good = [lab.look(drive, n)[0] for n in (1, 2)]
    check(f'2 whole after it: {good}, and it has a film', good == [True, True] and len(film) == 67)

    before = digest(drive.path)
    inside = lab.move(drive, 'nvme.img', 18 * GIB, True)
    other = lab.path('other.img')
    run('cp', '--sparse=always', lab.path('films'), other)
    check(f'3 moved: {[p[2] >> 20 for p in inside.table]} MiB, and the first drive as it was', len(inside.table) == 3 and digest(drive.path) == before)
    said = lab.start('moved', inside, 'nvme', [(drive.path, usb, ',readonly=on'), (other, 'nvme', ',readonly=on')])
    print('  ', said)
    mount = (said.get('films') or [''])[0].split()
    check('3 sealed, from its own disk, with the settings', sealed(said) and said.get('storage', [])[1:] == ['4000'] and
          {'own1 /flash', 'own2 /storage'} <= set(said.get('mounts', [])))
    check(f'3 its films, with write access: {said.get("films")}', mount[1:2] == ['exfat'] and mount[2].startswith('rw') and
          said.get('film') == [film, 'written'])
    check(f'3 nothing writes past the file systems: {said.get("writes")}', said.get('writes') == ['refused'] * 3)
    others = [x.split() for x in said.get('mounts', ['/dev/nvme'])]
    check(f'3 the other disk of the PC is not there: {others}', not any(x[0].startswith('/dev/nvme') for x in others))
    check('3 the first drive, still connected, has places of its own, and its films another name', len(set(x[1] for x in others)) == len(others) == 6)
    good = [lab.look(inside, n)[0] for n in (1, 2)]
    check(f'3 whole after it: {good}', good == [True, True])
    for x in (inside.path, other, lab.path('films')):
        os.unlink(x)

    run('sfdisk', '--delete', drive.path, '3')
    drive = Drive(drive.path)
    large = lab.move(drive, 'large.img', 40 * GIB, False)
    room = large.table[1][2] >> 20
    good, size = lab.look(large, 1)
    check(f'4 moved without films: a storage of {size} MiB in a partition of {room}', good is True and size < 11 * 1024 < room)
    for name in ('grows', 'again'):
        said = lab.start(name, large, usb)
        print('  ', said)
        good, size = lab.look(large, 1)
        grown = said.get('grown', ['nothing'])
        check(f'4 {name}: sealed, its storage whole ({good}), of {size} of {room} MiB: {grown}', sealed(said) and good is True and
              room - 1 <= size <= room and said.get('storage', [])[1:] == ['4000'] and said.get('failed') == [] and
              (len(grown) == 1 and 'grew from' in grown[0] if name == 'grows' else grown == []))
        check(f'4 {name}: nothing writes past the file systems', said.get('writes') == ['refused'] * 3)
    n = grow.failed
    if not n:
        shutil.rmtree(work)
    print('ALL PASSED' if not n else f'FAILED: {n}')
    return 1 if n else 0


if __name__ == '__main__':
    a = sys.argv[1:]
    sys.exit(main(os.path.abspath(a[0]), os.path.abspath(a[1]), os.path.abspath(a[3]) if a[2:3] == ['--over'] else None))
