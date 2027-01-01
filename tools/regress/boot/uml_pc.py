# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
"""uml_pc.py: a computer that starts LibreELEC Hades, for the tests of the start, without a virtual machine or any right of root: the init
of the tree, whole, in User-Mode Linux (the kernels of uml_kernels.sh), on a FAT boot partition and an ext4 storage in
two files, and a system of real programs of the build folder (busybox, Python, OpenSSL, hades-confirm, hades-sb-sign).

A Release is what one build makes: a kernel, with the key of its build in it, a SYSTEM (with the hash tree that
scripts/system-verity adds), a KERNEL for the boot partition (an EFI program, so that it is really signed) and an init.
A Pc has the disk. start() is one start as the firmware does it: KERNEL is read from the boot partition without the
kernel, with Secure Boot it must have the signature of this computer, and the init and the kernel of the release that it
is run on the disk. It returns what happened:
  started <release>   the init handed over to the system of that release (its first program says so)
  stopped             the init stopped and turned the computer off
  cut <n>             the power went at the command n (lab_init.sh)
  no kernel           the firmware finds nothing that it can start
What was asked is in .asked. No disk of this computer is mounted and nothing here needs root."""
import ast
import base64
import hashlib
import io
import json
import os
import re
import shutil
import signal
import struct
import subprocess
import tarfile
import threading
import time
import uuid

HERE = os.path.dirname(os.path.abspath(__file__))
INIT = 'packages/sysutils/busybox/scripts/init'
FUNCTIONS = 'packages/sysutils/busybox/scripts/functions'
MARK = '# Do init tasks to bring up system\n'
ENV = {'PATH': '/usr/sbin:/usr/bin:/sbin:/bin', 'LC_ALL': 'C', 'HOME': '/', 'MTOOLS_SKIP_CHECK': '1'}
MOK = 'MokListRT-605dab50-e046-4300-abb6-3dd810dd8b23'
MENUS = (('EFI/BOOT/grub.cfg', 'set default="LibreELEC Hades"\nset timeout=3\nmenuentry "LibreELEC Hades" {\n\tlinux /KERNEL %s\n}\n'),
         ('syslinux.cfg', 'DEFAULT linux\nLABEL linux\n  KERNEL /KERNEL\n  APPEND %s\n'))
X509 = 'a5c059a1-94e4-4aa7-87b5-ab155c2bf072'


def run(*cmd, **kw):
    out = subprocess.run([str(c) for c in cmd], env=ENV, capture_output=True, **kw)
    if out.returncode:
        raise RuntimeError(f'{" ".join(map(str, cmd))}: {(out.stderr or out.stdout)[-600:]!r}')
    return out.stdout


def sha(data):
    return hashlib.sha256(data).hexdigest()


def put(path, data, mode=0o644):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb' if isinstance(data, bytes) else 'w') as f:
        f.write(data)
    os.chmod(path, mode)


def get(path):
    with open(path, 'rb') as f:
        return f.read()


class Cpio:
    """An initramfs (newc), as bytes."""

    def __init__(self):
        self.out, self.n = io.BytesIO(), 0

    def add(self, name, mode, data=b'', rdev=(0, 0)):
        self.n += 1
        head = [self.n, mode, 0, 0, 1, 0, len(data), 0, 0, *rdev, len(name) + 1, 0]
        self.out.write(b'070701' + b''.join(b'%08X' % v for v in head) + name.encode() + b'\0')
        self.out.write(bytes(-self.out.tell() % 4) + data)
        self.out.write(bytes(-self.out.tell() % 4))

    def tree(self, top, under=''):
        for name in sorted(os.listdir(top)):
            path, here = os.path.join(top, name), under + name
            if os.path.islink(path):
                self.add(here, 0o120777, os.readlink(path).encode())
            elif os.path.isdir(path):
                self.add(here, 0o040755)
                self.tree(path, here + '/')
            else:
                self.add(here, 0o100000 | os.stat(path).st_mode & 0o777, get(path))

    def bytes(self):
        self.add('TRAILER!!!', 0)
        return self.out.getvalue()


class Lab:
    """What the releases and the computers of a test share. tree: the tree under test; build: a build folder; uml: the
    folder of uml_kernels.sh; work: a folder of the test."""

    def __init__(self, tree, build, uml, work):
        self.tree, self.build, self.uml, self.work = (os.path.abspath(p) for p in (tree, build, uml, work))
        self.system = os.path.join(self.build, 'image/system')
        self.signer = os.path.join(self.tree, 'packages/sysutils/hades-secureboot/scripts/hades-sb-sign')
        # what the screen says, by its number, as hades-confirm has it in English: a computer here has no other catalogue
        self.texts = ast.literal_eval(re.search(r'^TEXTS = ({\n.*?^})', get(os.path.join(
            self.tree, 'projects/Generic/filesystem/usr/lib/libreelec/hades-confirm')).decode(), re.M | re.S)[1])
        self.toolchain = os.path.join(self.build, 'toolchain')
        shutil.rmtree(self.work, ignore_errors=True)
        os.makedirs(self.work)
        for name in ('hades-verity', 'hades-ask'):
            self.compile(f'packages/sysutils/hades-verity/src/{name}.c', name)
        self.compile('packages/sysutils/hades-autorun/src/hades-autorun-sum.c', 'hades-autorun-sum')
        run('gcc', '-O1', '-Wall', '-static', '-o', self.path('lab_press'), os.path.join(HERE, 'lab_press.c'))
        for who in ('pc', 'other'):
            run('openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-keyout', self.path(who + '.key'), '-out',
                self.path(who + '.pem'), '-subj', f'/CN=LibreELEC Hades test {who}', '-days', '3650')
            run('openssl', 'x509', '-in', self.path(who + '.pem'), '-outform', 'DER', '-out', self.path(who + '.cer'))
            slot = b'hades-secureboot-slot 1\n' + run('openssl', 'pkcs8', '-topk8', '-nocrypt', '-in', self.path(who + '.key'))
            put(self.path(who + '.slot'), slot + b'\n' * (4096 - len(slot)), 0o600)
        empty = b'hades-secureboot-slot 1\n'
        put(self.path('empty.slot'), empty + b'\n' * (4096 - len(empty)), 0o600)
        self.signed = {}
        self.pe = next(p for p in (os.path.join(d, 'usr/share/grub/bootx64.efi') for d in (self.system,)) if os.path.exists(p))

    def path(self, *p):
        return os.path.join(self.work, *p)

    def compile(self, source, name, *flags, text=None):
        if text is None:
            src = os.path.join(self.tree, source)
        else:
            src = self.path(name + '.c')
            put(src, text)
        run('gcc', '-O2', '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-static', '-I' + os.path.join(self.tree, 'packages/sysutils/hades-verity/src'),
            *flags, '-o', self.path(name), src)
        return self.path(name)

    def recorder(self):
        """lab_record.c, compiled once"""
        path = self.path('lab_record.so')
        if not os.path.exists(path):
            run('gcc', '-O1', '-Wall', '-shared', '-fPIC', '-o', path + '.new', os.path.join(HERE, 'lab_record.c'), '-ldl')
            os.replace(path + '.new', path)
        return path

    def tool(self, name):
        return next(p for p in (os.path.join(self.toolchain, d, name) for d in ('bin', 'sbin')) if os.path.exists(p))

    def closure(self, paths):
        """The libraries of the system that these programs need."""
        lib, todo, seen = os.path.join(self.system, 'usr/lib'), list(paths), set()
        while todo:
            out = subprocess.run(['readelf', '-dl', todo.pop()], env=ENV, capture_output=True, text=True).stdout
            for name in re.findall(r'\(NEEDED\).*\[(.*)\]', out) + [os.path.basename(p) for p in re.findall(r'interpreter: (.*)\]', out)]:
                if name not in seen and os.path.exists(os.path.join(lib, name)):
                    seen.add(name)
                    todo.append(os.path.join(lib, name))
        return seen

    def crypt_programs(self):
        """What hades-crypt runs: [(path in the system, file)], from the system of the build folder; or, where that one is older
        than they are, from the folders of REGRESS_CRYPT_FROM, each like a system (or a file). None where one is missing"""
        out = []
        for name in ('usr/sbin/cryptsetup', 'usr/sbin/dmsetup', 'usr/sbin/dumpe2fs', 'usr/sbin/resize2fs', 'usr/sbin/e2fsck', 'usr/sbin/mke2fs',
                     'usr/lib/libcryptsetup.so.12', 'usr/lib/libdevmapper.so.1.02', 'usr/lib/libjson-c.so.5'):
            for top in (self.system, *filter(None, os.environ.get('REGRESS_CRYPT_FROM', '').split(':'))):
                path = top if os.path.basename(top) == os.path.basename(name) else os.path.join(top, name)
                if os.path.exists(path):
                    out.append((name, os.path.realpath(path)))
                    break
            else:
                return None
        return out

    def make_system(self, name, words, files=(), python=False, crypt=()):
        """A folder with a small system: the programs of the build folder that the init runs, and a first program that says
        which release started and what the init left. crypt: crypt_programs, for a storage that is encrypted."""
        top = self.path(name)
        usr, src = os.path.join(top, 'usr'), os.path.join(self.system, 'usr')
        for d in ('dev', 'proc', 'sys', 'run', 'tmp', 'storage', 'flash', 'etc', 'var', 'usr/bin', 'usr/sbin', 'usr/lib/systemd'):
            os.makedirs(os.path.join(top, d))
        version = get(os.path.join(self.uml, 'version')).decode().strip()
        os.makedirs(os.path.join(usr, 'lib/kernel-overlays/base/lib/modules', version))
        for link in ('bin', 'sbin', 'lib', 'lib64'):
            os.symlink('usr/' + ('lib' if link.startswith('lib') else link), os.path.join(top, link))
        programs = ['bin/busybox'] + (['bin/python3.14', 'bin/openssl'] if python else [])
        for p in programs:
            shutil.copy2(os.path.join(src, p), os.path.join(usr, p))
        for d in 'bin', 'sbin':
            for a in os.listdir(os.path.join(src, d)):
                if os.path.islink(os.path.join(src, d, a)) and os.path.basename(os.readlink(os.path.join(src, d, a))) == 'busybox':
                    os.symlink(os.readlink(os.path.join(src, d, a)), os.path.join(usr, d, a))
        for a in ('mount', 'umount', 'blkid'):   # (programs of their own in the image)
            if not os.path.lexists(os.path.join(usr, 'bin', a)):
                os.symlink('busybox', os.path.join(usr, 'bin', a))
        need = [os.path.join(src, p) for p in programs] + [os.path.join(self.build, 'initramfs/usr/bin/busybox')]
        if python:
            os.symlink('python3.14', os.path.join(usr, 'bin/python3'))
            shutil.copytree(os.path.join(src, 'lib/python3.14'), os.path.join(usr, 'lib/python3.14'), symlinks=True,
                            ignore=shutil.ignore_patterns('site-packages', 'idlelib', 'ensurepip', 'test', 'lib2to3', 'pydoc*'))
            dyn = os.path.join(usr, 'lib/python3.14/lib-dynload')
            need += [os.path.join(dyn, f) for f in os.listdir(dyn)]
            for f in ('packages/sysutils/hades-secureboot/scripts/hades-sb-sign', 'packages/sysutils/hades-secureboot/scripts/hades-sb-renew'):
                put(os.path.join(usr, 'lib/hades-secureboot', os.path.basename(f)), get(os.path.join(self.tree, f)), 0o755)
            put(os.path.join(usr, 'lib/libreelec/hades-confirm'),
                get(os.path.join(self.tree, 'projects/Generic/filesystem/usr/lib/libreelec/hades-confirm')), 0o755)
            for f in ('hades-autorun', 'hades-autorun.table'):
                put(os.path.join(usr, 'lib/libreelec', f), get(os.path.join(self.tree, 'packages/sysutils/hades-autorun/scripts', f)), 0o755)
            shutil.copy2(self.path('hades-autorun-sum'), os.path.join(usr, 'lib/libreelec/hades-autorun-sum'))
            client = 'share/kodi/addons/service.libreelec.settings/resources/lib/hades_other.pyc'
            put(os.path.join(usr, client), get(os.path.join(src, client)))
            put(os.path.join(usr, 'lib/libreelec/internal-disks'),
                get(os.path.join(self.tree, 'packages/sysutils/busybox/scripts/internal-disks')), 0o755)
            put(os.path.join(usr, 'share/grub/bootx64.efi'), get(self.pe))
            for f in ('shimx64.efi', 'mmx64.efi'):
                put(os.path.join(usr, 'share/hades-secureboot', f), get(self.pe))
            font = os.path.join(src, 'share/hades/confirm')
            if os.path.isdir(font):
                shutil.copytree(font, os.path.join(usr, 'share/hades/confirm'))
        for path, source in crypt:
            os.makedirs(os.path.dirname(os.path.join(top, path)), exist_ok=True)
            shutil.copy2(source, os.path.join(top, path))
            need.append(source)
        if crypt:
            for a in 'mount', 'umount':   # (the busybox of the system has none: util-linux has them in the image)
                os.unlink(os.path.join(usr, 'bin', a))
                os.symlink('busybox.lab', os.path.join(usr, 'bin', a))
            for f in ('packages/sysutils/hades-crypt/scripts/hades-crypt', 'projects/Generic/filesystem/usr/lib/libreelec/hades_screen.py'):
                put(os.path.join(usr, 'lib/libreelec', os.path.basename(f)), get(os.path.join(self.tree, f)), 0o755)
        for lib in self.closure(need):
            shutil.copy2(os.path.join(src, 'lib', lib), os.path.join(usr, 'lib', lib))
        put(os.path.join(top, 'etc/os-release'), 'NAME="LibreELEC"\nPRETTY_NAME="%s"\nLIBREELEC_ARCH="Generic.x86_64"\nDISTRO_ARCH="Generic.x86_64"\n' % words)
        put(os.path.join(top, 'etc/passwd'), 'root:x:0:0:root:/storage:/bin/sh\n')
        # (the busybox of the initramfs has mount, poweroff and more, which are other programs in the system)
        shutil.copy2(os.path.join(self.build, 'initramfs/usr/bin/busybox'), os.path.join(usr, 'bin/busybox.lab'))
        shutil.copy2(self.path('hades-verity'), os.path.join(usr, 'bin/hades-verity'))
        put(os.path.join(usr, 'lib/systemd/systemd'),
            '#!/usr/bin/busybox.lab sh\nexport PATH=/usr/bin:/usr/sbin\n'
            'busybox.lab mount -t tmpfs tmpfs /tmp\n'
            'echo "LAB STATE $(cat /dev/.hades_system 2>/dev/null)" >/dev/console\n'
            '. /etc/os-release\n'
            '[ -f /lab-late.sh ] && . /lab-late.sh >/dev/console 2>&1\n'
            'busybox.lab sync\n'
            'echo "LAB STARTED $PRETTY_NAME" >/dev/console\n'
            'busybox.lab sleep 60\n', 0o755)
        for path, data, *mode in files:
            put(os.path.join(top, path), data, *mode)
        return top

    def squash(self, top, out):
        run('mksquashfs', top, out, '-noappend', '-comp', 'zstd', '-Xcompression-level', '1', '-b', '131072', '-all-root',
            '-quiet', '-no-progress')
        shutil.rmtree(top)

    def seal_build(self, system, key, script=None):
        """What scripts/image does with SYSTEM: the tree of its blocks, with the root signed by the key of the build."""
        kernel = self.path('kernel-build-' + key)
        if not os.path.isdir(kernel):
            for ext in ('pem', 'x509'):
                put(os.path.join(kernel, 'certs/signing_key.' + ext), get(os.path.join(self.uml, f'{key}.{ext}')))
            os.makedirs(os.path.join(kernel, 'scripts'))
            shutil.copy2(os.path.join(self.uml, 'sign-file'), os.path.join(kernel, 'scripts/sign-file'))
        run('python3', '-I', script or os.path.join(self.tree, 'scripts/system-verity'), system, kernel,
            get(os.path.join(self.uml, 'sig-hash')).decode().strip())

    def initramfs(self, init, verity=True, programs=None):
        """The initramfs of the build folder with this init, as bytes without its end (more is added at each start).
        programs: hades-verity or hades-ask of another file (a mutation)."""
        base = os.path.join(self.build, 'initramfs')
        text = init.replace('@KERNEL_NAME@', 'KERNEL').replace('@DISTRONAME@', 'LibreELEC').replace('@SYSTEM_SIZE@', '512')
        if text.count(MARK) != 1 or '/usr/bin/busybox reboot' not in text:
            raise RuntimeError('the init is not as the test knows it')
        text = text.replace('/usr/bin/busybox reboot', 'lab_reboot').replace('read -t 600 ', ': ').replace('read -r s <$f/hades/seal', 's=sealed; : ').replace(MARK, '. /lab_init.sh\n' + MARK)
        # (the line of the kernel as a boot loader gives it, not the one of User-Mode Linux with its disks)
        text = text.replace('/proc/cmdline', '/lab.cmdline')
        self.kernel_line = re.search(r'^HADES_KERNEL_LINE="(.*)"$', text, re.M)
        c = Cpio()
        c.add('dev', 0o040755)
        c.add('dev/console', 0o020600, rdev=(5, 1))
        c.add('dev/null', 0o020666, rdev=(1, 3))
        for top in ('usr', 'splash', 'etc'):
            c.add(top, 0o040755)
            c.tree(os.path.join(base, top), top + '/')
        for link, to in (('bin', 'usr/bin'), ('sbin', 'usr/sbin'), ('lib', 'usr/lib'), ('lib64', 'usr/lib')):
            c.add(link, 0o120777, to.encode())
        # (the functions of the tree for its init; those of the build folder, 2.0.1, for the init of then)
        functions = get(os.path.join(self.tree, FUNCTIONS) if verity else os.path.join(base, 'functions')).replace(b'@DISTRONAME@', b'LibreELEC')
        if functions.count(b'read -r -s -t1 &&') != 1:
            raise RuntimeError('the functions are not as the test knows them')
        c.add('functions', 0o100755, functions.replace(b'read -r -s -t1 &&', b'false &&'))
        c.add('init', 0o100755, text.encode())
        c.add('lab_init.sh', 0o100644, get(os.path.join(HERE, 'lab_init.sh')))
        c.add('usr/bin/lab_press', 0o100755, get(self.path('lab_press')))
        if verity:
            for p in ('hades-verity', 'hades-ask'):
                c.add('usr/bin/' + p, 0o100755, get((programs or {}).get(p) or self.path(p)))
        return c

    def signer_on(self, how, data, who='pc'):
        """hades-sb-sign on these bytes, once for each (more than one computer may run at a time)."""
        key = how, sha(data), who
        if key not in self.signed:
            a = self.path(f'signer-{threading.get_ident()}')
            put(a, data)
            cert = ['--cert', self.path(who + '.cer')] if how != 'hash' else []
            more = ['--key', self.path(who + '.slot'), '--out', a + '.out', '--signing-time', '261222000000Z'] if how == 'sign' else []
            out = subprocess.run(['python3', '-I', self.signer, how, '--in', a, *cert, *more], env=ENV, capture_output=True, text=True)
            self.signed[key] = None if out.returncode else get(a + '.out') if how == 'sign' else out.stdout.strip()
        return self.signed[key]

    def sign(self, data, who='pc'):
        return self.signer_on('sign', data, who)

    def signed_by(self, data, who='pc'):
        return self.signer_on('verify', data, who) is not None

    def hash(self, data):
        return self.signer_on('hash', data)


class Release:
    def __init__(self, lab, name, uml, init, system, verity=True, sealed=None):
        """uml: a or b, the kernel of the build; init: its text; system: a folder of make_system."""
        self.lab, self.name, self.uml = lab, name, uml
        self.initramfs = lab.initramfs(init, verity)
        path = lab.path('SYSTEM-' + name)
        lab.squash(system, path)
        self.plain = get(path)
        if verity:
            lab.seal_build(path, sealed or uml)
        self.system = get(path)
        self.kernel = get(lab.pe) + sha(name.encode()).encode() * 4096   # (an EFI program of its own)
        self.hash = lab.hash(self.kernel)

    def changed(self, init, programs):
        """The same release with another init or other programs (a mutation)."""
        r = object.__new__(Release)
        r.__dict__ = dict(self.__dict__, initramfs=self.lab.initramfs(init, programs=programs))
        return r


class Pc:
    def __init__(self, lab, name, release, sb=False, releases=(), flash=(), storage=(), size=96, fsck=False, room=192, tree=None):
        # (fsck: the disks are checked at each start, as in an image; without it a start takes three seconds less. size: MiB of
        # the boot partition; the storage has room more, and what is in the folder tree)
        self.line = 'boot=/dev/ubda disk=/dev/ubdb quiet' + ('' if fsck else ' nofsck')
        self.lab, self.sb, self.dir = lab, sb, lab.path('pc-' + name)
        self.mem = 640
        self.releases = {r.hash: r for r in (release, *releases)}
        shutil.rmtree(self.dir, ignore_errors=True)
        os.makedirs(self.dir)
        self.flash, self.disk = os.path.join(self.dir, 'flash.img'), os.path.join(self.dir, 'storage.img')
        with open(self.flash, 'wb') as f:
            f.truncate(size << 20)
        run(lab.tool('mformat'), '-i', self.flash, '-T', size << 11, '-h', 64, '-s', 63, '-c', 8, '-v', 'LIBREELEC', '::')
        for d in ('EFI', 'EFI/BOOT'):
            run(lab.tool('mmd'), '-i', self.flash, '::' + d)
        kernel = lab.sign(release.kernel) if sb else release.kernel
        files = {'KERNEL': kernel, 'SYSTEM': release.system, 'KERNEL.md5': b'x' * 48, 'SYSTEM.md5': b'x' * 48,
                 'EFI/BOOT/bootx64.efi': get(lab.pe), **{n: (text % self.line).encode() for n, text in MENUS}}
        if sb:
            files.update({'HADES-SB.CER': get(lab.path('pc.cer')), 'EFI/BOOT/mmx64.efi': b'x' * 1000, 'EFI/BOOT/grubx64.efi': b'x' * 1000})
        files.update(dict(flash))
        for n, data in files.items():
            self.write(n, data)
        top = os.path.join(self.dir, 'storage')
        for d in ('.update', '.kodi/userdata', '.config', '.cache', '.hades-secureboot'):
            os.makedirs(os.path.join(top, d))
        if sb:
            put(os.path.join(top, '.hades-secureboot/key'), get(lab.path('pc.slot')), 0o600)
        if tree:
            shutil.copytree(tree, top, symlinks=True, dirs_exist_ok=True)
        for n, data in dict(storage).items():
            put(os.path.join(top, n), data)
        with open(self.disk, 'wb') as f:
            f.truncate(size + room << 20)
        run('mke2fs', '-q', '-t', 'ext4', '-O', '^metadata_csum_seed,^orphan_file', '-E', 'root_owner=0:0', '-d', top, self.disk)
        # (all of it is root's, whoever runs the test)
        names = [os.path.relpath(os.path.join(d, n), top) for d, ds, fs in os.walk(top) for n in ds + fs]
        run('debugfs', '-w', '-f', '-', self.disk, input=''.join(f'sif /{n} {k} 0\n' for n in names for k in ('uid', 'gid')).encode())
        shutil.rmtree(top)
        self.asked, self.log, self.state, self.conf = [], '', '', ''   # (conf: more of /lab.conf, at every start)

    def copy(self, name, of=None):
        """The same computer, with a copy of its disks as they are now (or of those of another one)."""
        c = object.__new__(Pc)
        c.__dict__ = dict(self.__dict__, dir=self.lab.path('pc-' + name), releases=dict(self.releases))
        shutil.rmtree(c.dir, ignore_errors=True)
        os.makedirs(c.dir)
        c.flash, c.disk = os.path.join(c.dir, 'flash.img'), os.path.join(c.dir, 'storage.img')
        of = of or self
        for a, b in ((of.flash, c.flash), (of.disk, c.disk)):
            run('cp', '--sparse=always', a, b)
        return c

    def gone(self):
        shutil.rmtree(self.dir, ignore_errors=True)

    def read(self, name):
        out = subprocess.run([self.lab.tool('mcopy'), '-i', self.flash, '-n', '::' + name, '-'], env=ENV, capture_output=True)
        return out.stdout if out.returncode == 0 else None

    def write(self, name, data):
        if data is None:
            subprocess.run([self.lab.tool('mdel'), '-i', self.flash, '::' + name], env=ENV, capture_output=True)
        else:
            run(self.lab.tool('mcopy'), '-o', '-i', self.flash, '-', '::' + name, input=data)

    def folder(self, name):
        run(self.lab.tool('mmd'), '-i', self.flash, '::' + name)

    def runs(self, name):
        """A file of the storage that can be run."""
        run('debugfs', '-w', '-R', f'sif /{name} mode 0100755', self.disk)

    def names(self):
        out = run(self.lab.tool('mdir'), '-b', '-a', '-i', self.flash, '::').decode()
        return sorted(line[3:].rstrip('/') for line in out.split('\n') if line.startswith('::/'))

    def room(self):
        """How many bytes the boot partition has free."""
        out = run(self.lab.tool('mdir'), '-i', self.flash, '::')
        return int(re.sub(rb'[^0-9]', b'', out.split(b'bytes free')[0].split(b'\n')[-1]))

    def stored(self, name):
        out = subprocess.run(['debugfs', '-R', f'cat /{name}', self.disk], env=ENV, capture_output=True)
        return None if b'File not found' in out.stderr else out.stdout

    def store(self, name, data):
        """A file written into the storage, in a folder of its root."""
        a = os.path.join(self.dir, 'store')
        # (what the last start left in the journal goes first: played back later, it would undo what is written now)
        subprocess.run(['e2fsck', '-y', '-E', 'journal_only', self.disk], env=ENV, capture_output=True)
        for order in ([f'mkdir /{os.path.dirname(name)}'] if '/' in name else []) + [f'rm /{name}']:
            subprocess.run(['debugfs', '-w', '-R', order, self.disk], env=ENV, capture_output=True)
        if data is not None:
            put(a, data)
            run('debugfs', '-w', '-R', f'write {a} {name}', self.disk)

    def update(self, release):
        """An update in its folder, as the files of a release that was already proven."""
        md5 = lambda d, n: f'{hashlib.md5(d).hexdigest()}  target/{n}\n'.encode()
        for n, data in (('KERNEL', release.kernel), ('SYSTEM', release.system)):
            self.store('.update/' + n, data)
            self.store(f'.update/{n}.md5', md5(data, n))
        self.releases[release.hash] = release

    def another(self, release):
        """Another build, chosen in the settings for the next start (hades_other.py, stage)."""
        out = io.BytesIO()
        with tarfile.open(fileobj=out, mode='w') as tar:
            for n, data in (('KERNEL', release.kernel), ('SYSTEM', release.system)):
                for name, d in ((n, data), (n + '.md5', f'{hashlib.md5(data).hexdigest()}  target/{n}\n'.encode())):
                    item = tarfile.TarInfo('build/target/' + name)
                    item.size = len(d)
                    tar.addfile(item, io.BytesIO(d))
        data = out.getvalue()
        self.store('.hades-other/selected.tar', data)
        self.store('.hades-other/ready', json.dumps(['another-build.tar', len(data), sha(data)]).encode())
        for order in 'mode 040700', 'uid 0', 'gid 0':
            run('debugfs', '-w', '-R', 'sif /.hades-other ' + order, self.disk)
        self.releases[release.hash] = release

    def on_flash(self):
        """The releases of KERNEL and SYSTEM on the boot partition."""
        by_system = {sha(r.system): r.name for r in self.releases.values()}
        k, s = self.read('KERNEL'), self.read('SYSTEM')
        r = self.releases.get(self.lab.hash(k)) if k else None
        return (r.name if r else None), by_system.get(sha(s or b''))

    def start(self, press='', cut=0, how='before', words='', timeout=180, steps=False, secureboot=None, efi='good', ask=3, extra=(), who='pc',
              types=(), record=None, hold=None, kernel='KERNEL'):
        """types: what a person types, [(an expression of what the console shows, the keys of lab_press.c)], each time that it
        is shown (or a list of them, one for each time, and the last one from then on), with press='typist'. hold: what is called with
        the words of each command that changes the disks (LAB_HOLD in self.conf) while the computer waits before it. kernel: the file that
        GRUB started, where it is another one. record: a file for all that is written to the two disks, in order (lab_record.c)"""
        self.asked, self.state, self.log = [], '', ''
        sb = self.sb if secureboot is None else secureboot
        started = kernel
        kernel = self.read(kernel)
        release = self.releases.get(self.lab.hash(kernel)) if kernel else None
        if not release or sb and not self.lab.signed_by(kernel, who):
            return 'no kernel'
        c = Cpio()
        c.out.write(release.initramfs.out.getvalue())
        c.n = release.initramfs.n
        c.add('lab.conf', 0o100644, (f'LAB_SB={"yes" if sb else "no"}\nLAB_PRESS={press}\nLAB_ASK={ask}\n' +
              (f'LAB_CUT={cut}\nLAB_CUT_HOW={how}\n' if cut else '') + ('LAB_STEPS=yes\n' if steps else '') + self.conf).encode())
        own = self.lab.kernel_line
        c.add('lab.cmdline', 0o100644, f'{own[1] + " " if own else ""}BOOT_IMAGE=/{started} {self.line} {words}'.strip().encode() + b'\n')
        if sb and efi:
            c.add('lab-efivars', 0o040755)
            for n, data in efivars(self.lab, efi):
                c.add('lab-efivars/' + n, 0o100644, data)
        for n, mode, data in extra:
            c.add(n, mode, data)
        initrd = os.path.join(self.dir, 'initrd')
        put(initrd, c.bytes())
        out = os.path.join(self.dir, 'console')
        with open(out, 'wb') as f:
            p = subprocess.Popen(
                [os.path.join(self.lab.uml, 'linux-' + release.uml), 'mem=%dM' % self.mem, f'initrd={initrd}', f'ubda={self.flash}', f'ubdb={self.disk}',
                 'con=null', 'con0=null,fd:1', *(['con1=fd:0,null'] if types else ['con2=fd:0,null'] if hold else []), 'quiet'],
                env=dict(ENV, HOME=self.dir, TMPDIR='/dev/shm' if os.path.isdir('/dev/shm') else self.dir, **(
                    {'LD_PRELOAD': self.lab.recorder(), 'LAB_TARGETS': f'{self.flash}:{self.disk}', 'LAB_LOG': record} if record else {})),
                stdin=subprocess.PIPE if types or hold else subprocess.DEVNULL, stdout=f, stderr=subprocess.STDOUT, start_new_session=True, cwd=self.dir)
        seen, held, self.typed = 0, 0, []
        try:
            for _ in range(timeout * 20):
                try:
                    p.wait(0.05)
                    break
                except subprocess.TimeoutExpired:
                    if hold:
                        said = re.findall(rb'LAB HOLD (\d+ [^\r\n]*)[\r\n]', get(out))
                        if len(said) > held:
                            held += 1
                            hold(said[held - 1].decode())
                            p.stdin.write(b'%d\n' % held)
                            p.stdin.flush()
                    if types:
                        text = re.sub(rb'\x1b\[[0-9;?]*[A-Za-z]', lambda m: b' ' * len(m[0]), get(out))
                        found = [(m.start(), m.end(), i) for i, (w, _) in enumerate(types) for m in [re.compile(w.encode()).search(text, seen)] if m]
                        if found:
                            _, seen, i = min(found)
                            self.typed.append(i)
                            keys = types[i][1] if isinstance(types[i][1], list) else [types[i][1]]
                            # (nobody answers in the instant that it shows: a key that is down as the program opens the keyboards
                            # is one held from before, and no answer)
                            time.sleep(0.3)
                            p.stdin.write(keys[min(self.typed.count(i), len(keys)) - 1].encode() + b'\n')
                            p.stdin.flush()
                    if re.search(rb'LAB (CUT|STARTED) [^\r\n]*[\r\n]', get(out)):
                        break
            else:
                self.log = 'LAB TIMEOUT\n'
        finally:
            try:
                os.killpg(p.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            p.wait()
        os.unlink(initrd)
        self.log += re.sub(r'\x1b\[[0-9;?]*[A-Za-z]', '', get(out).decode('utf-8', 'replace')).replace('\r', '\n')
        # (the words of lab_init.sh, wherever they are in a line: the init may be in the middle of its progress, whose
        # percentage has no end of line)
        self.asked = re.findall(r'LAB ANSWER (\d+)$', self.log, re.M)
        m = re.search(r'LAB STATE (.*)$', self.log, re.M)
        self.said = self.log.split('LAB STATE')[0]
        self.state = m[1].strip() if m else ''
        m = re.search(r'LAB CUT (\d+): ', self.log)
        if m:
            return 'cut ' + m[1]
        m = re.search(r'LAB STARTED (.*)$', self.log, re.M)
        if m:
            return 'started ' + m[1].replace('LibreELEC Hades ', '')
        if 'LAB REBOOT' in self.log:
            return 'restarts'
        if 'LibreELEC Hades stops here' in self.log:
            return 'stopped'
        return ('no end in time: ' if self.log.startswith('LAB TIMEOUT') else 'ended with none of its words: ') + \
            re.sub(r'(?:[\x08 ]*\d+%)+', ' ...%', self.log)[-300:]


def efivars(lab, what):
    """The variables that shim leaves: the certificates of the computer, in one part or in two."""
    def esl(name):
        c = get(lab.path(name + '.cer'))
        return uuid.UUID(X509).bytes_le + struct.pack('<III', 28 + 16 + len(c), 0, 16 + len(c)) + bytes(16) + c
    one = {'good': (6, 'other', 'pc'), 'other': (6, 'other'), 'attr': (7, 'pc'), 'none': ()}.get(what)
    if what == 'two':
        return [(MOK, struct.pack('<I', 6) + esl('other')), (MOK.replace('RT-', 'RT1-'), struct.pack('<I', 6) + esl('pc'))]
    return [(MOK, struct.pack('<I', one[0]) + b''.join(map(esl, one[1:])))] if one else []


def b64(data):
    return base64.b64encode(data).decode()
