#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""An update whose kernel never gets to its init, with the firmware and the GRUB of the image: GRUB counts the starts
(hades-trial/trial.cfg, which hades_trial_grub of the init writes, read by the theme.cfg of the tree), and at the fourth
it starts the kernel of before with the words of today and hades_before.

The disk is a file with one FAT partition, laid out as an image has it: bootx64.efi of the build folder, the menu that
mkimage makes, the theme of the tree. What the init writes is written by its own function, moved into a folder. Both
kernels are the image's: what tells them apart is their command line, which a kernel keeps in its log first of all;
the computer is then "switched off" (QEMU is killed), as a person does with one that shows nothing.

Usage: trial_grub_test.py <LE tree> <build folder> <grub.cfg of mkimage> <busybox of the initramfs> <work folder>
Exit 0 when every check passes and every mutation is caught."""
import mmap
import os
import re
import shutil
import subprocess
import sys
import time

MIB = 1 << 20
UUID = '0A1B-2C3D'
OLD_WORDS = f'boot=UUID={UUID} disk=UUID=0a1b2c3d-4e5f-4a6b-8c7d-9e0f1a2b3c4d grub_portable quiet lockdown=integrity ' \
            'initcall_blacklist=nvme_init,ahci_pci_driver_init'
ok = bad = 0


def check(what, good, more=''):
    global ok, bad
    ok, bad = ok + bool(good), bad + (not good)
    print(('ok   ' if good else 'FAIL ') + what + ('' if good or not more else ': ' + str(more)[:400]), flush=True)
    return good


def run(*args, **more):
    r = subprocess.run(args, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, **more)
    if r.returncode:
        raise SystemExit(f'{" ".join(args)[:200]}: exit {r.returncode}: {r.stdout.decode(errors="replace")[-600:]}')
    return r.stdout


class Computer:
    def __init__(self, tree, build, menu, busybox, work):
        self.tree, self.busybox, self.work = tree, busybox, work
        self.kernel = os.path.join(build, 'install_pkg')
        self.kernel = next(os.path.join(self.kernel, d, '.image', 'bzImage') for d in sorted(os.listdir(self.kernel))
                           if re.match(r'linux-\d', d) and os.path.exists(os.path.join(self.kernel, d, '.image', 'bzImage')))
        grub = sorted(d for d in os.listdir(os.path.join(build, 'install_pkg')) if d.startswith('grub-'))[-1]
        efi = os.path.join(build, 'install_pkg', grub, 'usr/share/grub/bootx64.efi')
        # (the mtools of the toolchain, as scripts/mkimage uses them)
        self.tools = os.path.join(build, 'toolchain/bin')
        shutil.rmtree(work, ignore_errors=True)
        os.makedirs(work)
        self.disk = self.path('disk')
        flash = self.path('flash')
        os.makedirs(os.path.join(flash, 'EFI/BOOT'))
        shutil.copy(efi, os.path.join(flash, 'EFI/BOOT/bootx64.efi'))
        shutil.copytree(os.path.join(tree, 'packages/tools/grub/theme/hades'), os.path.join(flash, 'EFI/BOOT/hades'))
        with open(menu, encoding='utf-8') as f:
            text = f.read()
        # (a word that says which kernel it is, and no wait: nothing else of the menu changes)
        text, n = re.subn(r'(?m)^(\tlinux /KERNEL .*)$', r'\1 hades_new', text)
        text, w = re.subn(r'(?m)^set timeout="\d+"$', 'set timeout="1"', text)
        if n != 4 or w != 1 or UUID not in text:
            raise SystemExit(f'the menu of mkimage is another: {n} lines of a kernel, {w} waits')
        with open(os.path.join(flash, 'EFI/BOOT/grub.cfg'), 'w', encoding='utf-8') as f:
            f.write(text)
        self.init(None)

    def path(self, *names):
        return os.path.join(self.work, *names)

    def mtool(self, name, *args):
        return run(os.path.join(self.tools, name), *args, env={**os.environ, 'MTOOLSRC': '/dev/null'})

    def init(self, edit):
        """What the init of the update writes: EFI/BOOT/hades-trial, by its own functions."""
        with open(os.path.join(self.tree, 'packages/sysutils/busybox/scripts/init'), encoding='utf-8') as f:
            source = f.read()
        code = ''.join(re.search(r'(?ms)^%s\(\) \{\n.*?^\}\n' % name, source)[0] for name in ('hades_trial_grub', 'hades_trial_env'))
        if edit:
            if code.count(edit[0]) != 1:
                raise SystemExit(f'a mutation no longer applies: {edit[0]!r}')
            code = code.replace(*edit)
        flash = self.path('flash')
        for place, there in (('/update/usr', self.path('update/usr')), ('/proc/cmdline', self.path('cmdline')), ('/flash', flash)):
            code = code.replace(place, there)
        os.makedirs(self.path('update/usr/share/grub/hades'), exist_ok=True)
        shutil.copy(os.path.join(self.tree, 'packages/tools/grub/theme/hades/theme.cfg'), self.path('update/usr/share/grub/hades/theme.cfg'))
        old = self.path('old')
        os.makedirs(old, exist_ok=True)
        if not os.path.exists(old + '/KERNEL'):
            os.symlink(self.kernel, old + '/KERNEL')
        with open(self.path('cmdline'), 'w', encoding='utf-8') as f:
            f.write(f'BOOT_IMAGE=/KERNEL {OLD_WORDS} hades_before\n')
        script = f'HADES_TRIAL_GRUB={flash}/EFI/BOOT/hades-trial; HADES_TRIAL_EFI={flash}/EFI; HADES_TRIAL_OLD={old}\n' \
                 'HADES_TRIAL=x; HADES_KERNEL_LINE="none of it"\nhades_sb_installed() { return 1; }\n' \
                 'hades_md5_of() { md5sum "$1" | cut -d" " -f1; }\n' \
                 f'hades_roll_journal() {{ [ "$1" = KERNEL-COPY ] && hades_md5_of {old}/KERNEL; }}\n{code}hades_trial_grub\n'
        run(self.busybox, 'sh', '-c', script)
        self.trial = flash + '/EFI/BOOT/hades-trial'
        if not check('the init writes what GRUB is to read', sorted(os.listdir(self.trial)) == ['KERNEL', 'starts', 'trial.cfg']):
            raise SystemExit(1)

    def format(self, trial=True, starts=None):
        """The disk as the update leaves it."""
        with open(self.disk, 'wb') as f:
            f.truncate(300 * MIB)
            # one partition of FAT32, active, from 1 MiB on
            f.seek(446)
            f.write(bytes([0x80, 0xfe, 0xff, 0xff, 0x0c, 0xfe, 0xff, 0xff]) + (2048).to_bytes(4, 'little') + (299 * 2048).to_bytes(4, 'little'))
            f.seek(510)
            f.write(b'\x55\xaa')
        self.fat = f'{self.disk}@@1M'
        self.mtool('mformat', '-i', self.fat, '-F', '-v', 'LIBREELEC', '-N', UUID.replace('-', ''), '-T', str(299 * 2048), '-h', '64', '-s', '32', '::')
        self.mtool('mcopy', '-s', '-i', self.fat, self.path('flash/EFI'), '::')
        self.mtool('mcopy', '-i', self.fat, self.kernel, '::/KERNEL')
        if not trial:
            self.mtool('mdeltree', '-i', self.fat, '::/EFI/BOOT/hades-trial')
        elif starts is not None:
            with open(self.path('starts'), 'wb') as f:
                f.write(starts)
            self.mtool('mcopy', '-D', 'o', '-i', self.fat, self.path('starts'), '::/EFI/BOOT/hades-trial/starts')

    def count(self):
        block = self.mtool('mtype', '-i', self.fat, '::/EFI/BOOT/hades-trial/starts')
        said = re.findall(rb'(?m)^hades_never=(.*)$', block)
        return (said[0].decode() if said else '') + ('' if len(block) == 1024 else f' in {len(block)} bytes')

    def start(self):
        """One start, to the first lines of a kernel: the command line that it got ('' where none started). The kernel of the image
        writes on no serial port, so what it says is read where it keeps it: in the memory of the machine, which is of this
        process too. The firmware stops now and then before it starts anything (about 1 time in 6, more on a busy computer): that is
        another try, as nothing was started."""
        for _ in range(6):
            shutil.copy('/usr/share/OVMF/OVMF_VARS_4M.fd', self.path('vars'))
            memory = os.memfd_create('memory')
            os.ftruncate(memory, 1024 * MIB)
            with mmap.mmap(memory, 1024 * MIB, prot=mmap.PROT_READ) as ram, subprocess.Popen(
                    ['qemu-system-x86_64', '-enable-kvm', '-machine', 'q35,memory-backend=ram', '-cpu', 'host', '-m', '1G', '-nodefaults', '-no-reboot', '-display', 'none',
                     '-vga', 'std', '-net', 'none', '-object', f'memory-backend-file,id=ram,size=1G,share=on,mem-path=/proc/self/fd/{memory}',
                     '-drive', 'if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd',
                     '-drive', 'if=pflash,format=raw,file=' + self.path('vars'),
                     '-drive', f'file={self.disk},format=raw,if=none,id=d', '-device', 'virtio-blk-pci,drive=d'],
                    stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, pass_fds=[memory]) as p:
                began = time.monotonic()
                line = None
                while p.poll() is None and not line and time.monotonic() - began < 60:
                    time.sleep(0.5)
                    line = re.search(rb'Command line: (BOOT_IMAGE=[ -~]*)', ram)
                    line = line and line[1]
                    if line:
                        # (whole: not one that was being written)
                        time.sleep(0.5)
                        line = re.search(rb'Command line: (BOOT_IMAGE=[ -~]*)', ram)[1]
                p.kill()
            os.close(memory)
            if line:
                # (the kernel takes the two bytes of the level away from before the text, in its place: its last two are there twice)
                if line[-2:] != line[-4:-2]:
                    raise SystemExit(f'the log of the kernel is another: {line!r}')
                return line[:-2].decode()
        return ''


def new(line):
    return line.startswith('BOOT_IMAGE=/KERNEL ') and line.endswith(' hades_new')


def old(line):
    return line == f'BOOT_IMAGE=(hd0,msdos1)/EFI/BOOT/hades-trial/KERNEL {OLD_WORDS} hades_before'


def main(tree, build, menu, busybox, work):
    pc = Computer(tree, build, menu, busybox, work)

    pc.format(trial=False)
    line = pc.start()
    check('without an update on trial, the start of ever', new(line), line)
    if not line:
        print('FAILED: no kernel starts in this machine')
        return 1

    pc.format()
    check('an update on trial: nothing counted yet', pc.count() == '', pc.count())
    for n in 1, 2, 3:
        line = pc.start()
        check(f'the start {n} is of the new version', new(line), line)
        check(f'... and it is counted, on the disk, before its kernel runs ({"x" * n})', pc.count() == 'x' * n, pc.count())
    for n in 4, 5:
        line = pc.start()
        check(f'the start {n} is of the version before, with its words and hades_before', old(line), line)
        check('... and nothing more is counted', pc.count() == 'xxx', pc.count())

    pc.format(starts=b'\0' * 1024)
    line = pc.start()
    check('a count that cannot be read: the new version starts', new(line), line)

    # the other way: what each piece is for
    caught = 0
    mutations = (
        ('G1', 'the starts are not written', ('  save_env -f "\\${prefix}/hades-trial/starts" hades_never\n', ''), None, lambda line: pc.count() != 'x'),
        ('G2', 'the version before starts too soon', ('= "xxx" ]', '= "xx" ]'), 'xx', lambda line: not new(line)),
        ('G3', 'the old kernel is not told', ('$words hades_before\n', '$words\n'), 'xxx', lambda line: not old(line)),
        ('G4', 'the old kernel gets no words', ('KERNEL"$words hades', 'KERNEL" hades'), 'xxx', lambda line: not old(line)),
        ('G5', 'the old kernel is not started', ('  boot\nelse', 'else'), 'xxx', lambda line: not old(line)),
    )
    for name, what, edit, count, seen in mutations:
        pc.init(edit)
        pc.format()
        if count:
            pc.format(starts=(f'# GRUB Environment Block\nhades_never={count}\n'.encode()).ljust(1024, b'#'))
        line = pc.start()
        if line and seen(line):
            caught += 1
            print(f'mutation {name} caught: {what}', flush=True)
        else:
            print(f'MUTATION {name} not caught: {what}: {line!r}, {pc.count()!r}', flush=True)
    shutil.rmtree(work, ignore_errors=True)
    if bad or caught != len(mutations):
        print(f'FAILED: {bad} checks, {len(mutations) - caught} mutations not caught')
        return 1
    print(f'ALL PASSED: {ok} checks')
    return 0


if __name__ == '__main__':
    if len(sys.argv) != 6:
        sys.exit(__doc__)
    sys.exit(main(*(os.path.abspath(a) for a in sys.argv[1:])))
