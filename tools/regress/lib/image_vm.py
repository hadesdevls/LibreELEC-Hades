# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# A program with a user and a unit of its own (hades-meter, hades-near, hades-tv), as it is in the image: the image's kernel, systemd
# and files, the package's units, rules and user, and the program built with the image's compiler, in a virtual machine
# without a network card or a disk of its own. guest.py does there what it is asked to.
import json
import os
import re
import shutil
import socket
import subprocess
import time

# the machine's files are the image's, without what is large and of no use here
HEAVY = re.compile(r'^(usr/lib/(kernel-overlays|kodi|hades-bdj|dri|firmware|gconv|pulseaudio|samba|libnvidia|libcuda|libnvcuvid|'
                   r'libnvoptix|libLLVM|libgallium|libav|libsw|libvulkan|gbm|nvidia|python3.14/test)|usr/share|usr/cache|usr/config)')
HERE = os.path.dirname(os.path.abspath(__file__))

# the kernel brings the image's own first step, which looks for the disk of the image: this one goes in its place
FIRST = b"""#!/bin/sh
/usr/bin/busybox mkdir -p /dev /proc /sys /sysroot
/usr/bin/busybox mount -t devtmpfs none /dev
/usr/bin/busybox mount -t squashfs -o ro /dev/vda /sysroot
/usr/bin/busybox umount /dev
exec /usr/bin/busybox switch_root /sysroot /usr/lib/systemd/systemd
"""


def cpio(name, data, mode):
    head = b'070701' + b''.join(b'%08X' % v for v in (1, mode, 0, 0, 1, 0, len(data), 0, 0, 0, 0, len(name) + 1, 0))
    out = head + name.encode() + b'\0'
    out += b'\0' * (-len(out) % 4) + data
    return out + b'\0' * (-len(out) % 4)


class Machine:
    """build: the folder of the build; package: the package's own; name: the program's, and its units'; helpers: files of the
    test for the guest, one of which, probe.py, can run in the program's place in its own unit (hades-probe.socket)"""

    def __init__(self, build, package, name, program, work, helpers):
        self.build, self.work, self.name = build, work, name
        self.count = 0
        self.disk(build + '/image/system', package, program, helpers)

    def disk(self, image, package, program, helpers):
        root = self.work + '/root'
        shutil.rmtree(root, ignore_errors=True)
        for folder, folders, files in os.walk(image):
            at = os.path.relpath(folder, image)
            at = '' if at == '.' else at + '/'
            folders[:] = [d for d in folders if not HEAVY.match(at + d) or os.path.islink(folder + '/' + d)]
            os.makedirs(root + '/' + at, exist_ok=True)
            for f in files + [d for d in folders if os.path.islink(folder + '/' + d)]:
                if not HEAVY.match(at + f):
                    shutil.copy2(folder + '/' + f, root + '/' + at + f, follow_symlinks=False)
        units = root + '/usr/lib/systemd/system'
        for wants in os.listdir(units):  # nothing of LibreELEC's own starts by itself, but what mounts and udev
            if wants.endswith('.target.wants') and wants not in ('local-fs.target.wants', 'sockets.target.wants'):
                shutil.rmtree(units + '/' + wants)
        for unit in os.listdir(units + '/sockets.target.wants'):
            if unit.startswith('hades-'):
                os.unlink(units + '/sockets.target.wants/' + unit)

        # what the build system does with the package
        recipe = open(package + '/package.mk').read()
        for f in os.listdir(package + '/system.d'):
            shutil.copy(package + '/system.d/' + f, units)
        for f in os.listdir(package + '/udev.d') if os.path.isdir(package + '/udev.d') else ():
            shutil.copy(package + '/udev.d/' + f, root + '/usr/lib/udev/rules.d')
        its = '/usr/lib/%s/' % self.name
        shutil.rmtree(root + its, ignore_errors=True)
        os.makedirs(root + its)
        shutil.copy(program, root + its + self.name)
        self.group = group = re.search(r'add_group (\w+) (\d+)', recipe).groups()
        self.user = user = re.search(r'add_user (\w+) x (\d+) (\d+) "([^"]*)" "([^"]*)" "([^"]*)"', recipe).groups()
        for path, line in ((root + '/etc/group', '%s:x:%s:\n' % group), (root + '/etc/passwd', '%s:x:%s:%s:%s:%s:%s\n' % user)):
            with open(path) as f:
                has = any(one.startswith(line.split(':')[0] + ':') for one in f)
            if not has:  # an image that has the package already has its user
                with open(path, 'a') as f:
                    f.write(line)
        enabled = re.findall(r'enable_service (\S+)', recipe)
        os.makedirs(units + '/sockets.target.wants', exist_ok=True)
        for one in enabled:
            os.symlink('../' + one, units + '/sockets.target.wants/' + one)

        # what the first step of the image leaves in the storage: without the machine's id, systemd knows no user and no group
        for folder in ('.cache/userdb', '.config', '.kodi'):
            os.makedirs(root + '/storage/' + folder, exist_ok=True)
        with open(root + '/storage/.cache/systemd-machine-id', 'w') as f:
            f.write('0123456789abcdef0123456789abcdef\n')
        with open(root + '/storage/.cache/shadow', 'w') as f:
            f.write('systemd-network:*:::::::\nroot:*:::::::\nnobody:*:::::::\n')

        # and what is only of this test
        own = root + '/usr/share/hades-test'
        os.makedirs(own)
        # The image belongs to root. Its unprivileged test process must still
        # be able to read the helper after a checkout with a private umask.
        for folder in (root, root + '/usr', root + '/usr/share', own):
            os.chmod(folder, 0o755)
        for path in [HERE + '/guest.py'] + list(helpers):
            os.chmod(shutil.copyfile(path, own + '/' + os.path.basename(path)), 0o644 if path.endswith('/probe.py') else 0o600)
        with open(units + '/hades-test.service', 'w') as f:
            f.write('[Unit]\nAfter=systemd-udev-trigger.service sockets.target\n[Service]\nStandardOutput=journal+console\n'
                    'ExecStart=/usr/bin/python3 -B /usr/share/hades-test/guest.py /dev/vport0p2\n')
        with open(units + '/hades-test.target', 'w') as f:
            f.write('[Unit]\nRequires=basic.target\nWants=hades-test.service systemd-udevd.service systemd-udev-trigger.service\nAfter=basic.target\n'
                    'AllowIsolate=yes\n')
        service = open(package + '/system.d/%s@.service' % self.name).read()
        with open(units + '/hades-probe@.service', 'w') as f:
            for line, its in (('ExecStart', '/usr/bin/python3 -B /usr/share/hades-test/probe.py'), ('MemoryMax', '128M'), ('StandardError', 'null'), ('TasksMax', '16')):
                service, n = re.subn(r'(?m)^%s=.*' % line, '%s=%s' % (line, its), service)
                assert n == 1, line
            f.write(service)
        with open(units + '/hades-probe.socket', 'w') as f:
            f.write('[Socket]\nListenStream=/run/hades-probe.sock\nAccept=yes\n')

        disk = self.work + '/root.squashfs'
        if os.path.exists(disk):
            os.unlink(disk)
        subprocess.run([self.build + '/toolchain/bin/mksquashfs', root, disk, '-comp', 'zstd', '-Xcompression-level', '1', '-all-root', '-no-progress',
                        '-processors', '4'], check=True, stdout=subprocess.DEVNULL)
        shutil.rmtree(root)
        with open(self.work + '/first.cpio', 'wb') as f:
            f.write(cpio('hades-test-init', FIRST, 0o100755) + cpio('TRAILER!!!', b'', 0))

    def start(self, devices=()):
        """devices: more of QEMU's; the sockets of the test are in its folder, by their names alone, for they may have few letters"""
        os.chdir(self.work)
        if os.path.exists('test.sock'):
            os.unlink('test.sock')
        control = socket.socket(socket.AF_UNIX)
        control.bind('test.sock')
        control.listen(1)
        kernel = [d for d in os.listdir(self.build + '/build') if re.match(r'linux-\d', d)][0]
        self.log = open(self.work + '/console.log', 'wb')
        self.machine = subprocess.Popen(
            ['qemu-system-x86_64', '-enable-kvm', '-machine', 'q35', '-cpu', 'host', '-m', '1024', '-smp', '2', '-nodefaults', '-no-user-config',
             '-display', 'none', '-no-reboot', '-nic', 'none', '-name', self.name + '-test',
             '-kernel', self.build + '/build/' + kernel + '/arch/x86/boot/bzImage',
             '-initrd', self.work + '/first.cpio', '-append', 'rdinit=/hades-test-init systemd.unit=hades-test.target '
             'console=hvc0 panic=-1 systemd.show_status=1 loglevel=4',
             '-drive', 'file=%s/root.squashfs,format=raw,if=virtio,readonly=on' % self.work,
             '-device', 'virtio-serial-pci,id=serial', '-chardev', 'stdio,id=console,signal=off', '-device', 'virtconsole,chardev=console',
             '-chardev', 'socket,id=test,path=test.sock', '-device', 'virtserialport,chardev=test,name=hades.test,nr=2'] + list(devices),
            stdin=subprocess.DEVNULL, stdout=self.log, stderr=self.log)
        try:
            control.settimeout(60)
            self.end, _ = control.accept()
            self.end.settimeout(90)
            self.answers = self.end.makefile('rb')
            json.loads(self.answers.readline())
        except BaseException:
            self.stop()
            raise

    def stop(self):
        self.machine.kill()
        self.machine.wait()
        self.log.close()

    def guest(self, do, **more):
        self.end.sendall(json.dumps(dict(more, do=do)).encode() + b'\n')
        line = self.answers.readline()
        if not line:
            raise EOFError('the machine is gone')
        return json.loads(line)

    def run(self, what):
        return self.guest('run', what=what).get('ok', '')

    def nobody(self, seconds=5):
        """waits for every instance of the program to have ended"""
        until = time.monotonic() + seconds
        while time.monotonic() < until:
            if self.run("systemctl list-units --no-legend --plain '%s@*' | wc -l; pidof %s" % (self.name, self.name)).split() == ['0']:
                return True
            time.sleep(0.1)
        return False

    def probe(self):
        """what probe.py says from the program's own unit"""
        if self.run('systemctl start hades-probe.socket && systemctl is-active hades-probe.socket').strip() != 'active':
            raise RuntimeError('The test socket did not start')
        probe = Remote(self, '/run/hades-probe.sock')
        if probe.failed or probe.greeting != 'probe':
            raise RuntimeError('The test helper did not send its greeting')
        said = {}
        while True:
            line = probe.hear()
            if not line:
                raise RuntimeError('The test helper stopped before the end of its report')
            if line == 'end':
                break
            said[line.split('=')[0]] = line.partition('=')[2]
        probe.close()
        print('  (%s)' % '; '.join('%s: %s' % i for i in said.items()))
        return said

    def journal(self):
        """what the journal has against the program or its units"""
        return [line for line in self.run('(journalctl -b --no-pager 2>/dev/null; dmesg) | grep ' + self.name).splitlines() if
                re.search('fail|error|segfault|audit|unknown', line, re.I)]


class Remote:
    """the program there, as the player has it"""

    def __init__(self, machine, to):
        machine.count += 1
        self.machine, self.name = machine, str(machine.count)
        self.failed = machine.guest('connect', name=self.name, to=to).get('failed')
        self.greeting = self.hear() if not self.failed else ''

    def hear(self):
        return self.machine.guest('hear', name=self.name).get('ok', '')

    def say(self, line):
        return self.machine.guest('say', name=self.name, line=line)

    def ask(self, line):
        return '' if self.say(line).get('failed') else self.hear()

    def close(self):
        self.machine.guest('close', name=self.name)
