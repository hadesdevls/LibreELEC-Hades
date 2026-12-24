# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# hades-meter as it is in the image: its kernel, its systemd and udev, the package's units, rule and user, and the
# program built with its compiler, in a virtual machine without a network or a disk of its own; a fake meter is plugged
# into its USB (usbredir.py). Usage: vm_test.py BUILD-FOLDER PACKAGE PROGRAM WORK [short | LINE]
# (short: only who may open a meter, and what its unit lets it reach; LINE: a line of the shell to look at something)
import json
import os
import re
import shutil
import socket
import subprocess
import sys
import time

import physics
from bench import Checks, Screen
from fake_meters import METERS, Faulty
from usbredir import Plug

short = sys.argv[5:] == ['short']
build, package, program, work = (os.path.abspath(a) for a in sys.argv[1:5])
here = os.path.dirname(os.path.abspath(__file__))
image = build + '/image/system'
check = Checks()

# ---- the machine's files: the image's, without what is large and of no use here
HEAVY = re.compile(r'^(usr/lib/(kernel-overlays|kodi|hades-bdj|dri|firmware|gconv|pulseaudio|samba|libnvidia|libcuda|libnvcuvid|'
                   r'libnvoptix|libLLVM|libgallium|libav|libsw|libvulkan|gbm|nvidia|python3.14/test)|usr/share|usr/cache|usr/config)')
root = work + '/root'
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
for unit in ('hades-bdj.socket', 'hades-bdj-net.socket', 'hades-meter.socket'):
    if os.path.lexists(units + '/sockets.target.wants/' + unit):
        os.unlink(units + '/sockets.target.wants/' + unit)

# what the build system does with the package
recipe = open(package + '/package.mk').read()
for f in os.listdir(package + '/system.d'):
    shutil.copy(package + '/system.d/' + f, units)
for f in os.listdir(package + '/udev.d'):
    shutil.copy(package + '/udev.d/' + f, root + '/usr/lib/udev/rules.d')
os.makedirs(root + '/usr/lib/hades-meter', exist_ok=True)
shutil.copy(program, root + '/usr/lib/hades-meter/hades-meter')
group = re.search(r'add_group (\w+) (\d+)', recipe).groups()
user = re.search(r'add_user (\w+) x (\d+) (\d+) "([^"]*)" "([^"]*)" "([^"]*)"', recipe).groups()
with open(root + '/etc/group', 'a') as f:
    f.write('%s:x:%s:\n' % group)
with open(root + '/etc/passwd', 'a') as f:
    f.write('%s:x:%s:%s:%s:%s:%s\n' % user)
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
os.makedirs(root + '/usr/share/hades-test')
for f in ('guest.py', 'probe.py'):
    shutil.copy(here + '/' + f, root + '/usr/share/hades-test/')
with open(units + '/hades-test.service', 'w') as f:
    f.write('[Unit]\nAfter=systemd-udev-trigger.service sockets.target\n[Service]\nStandardOutput=journal+console\n'
            'ExecStart=/usr/bin/python3 -B /usr/share/hades-test/guest.py /dev/vport0p2\n')
with open(units + '/hades-test.target', 'w') as f:
    f.write('[Unit]\nRequires=basic.target\nWants=hades-test.service systemd-udevd.service systemd-udev-trigger.service\nAfter=basic.target\n'
            'AllowIsolate=yes\n')
service = open(package + '/system.d/hades-meter@.service').read()
with open(units + '/hades-probe@.service', 'w') as f:
    f.write(re.sub(r'ExecStart=.*', 'ExecStart=/usr/bin/python3 -B /usr/share/hades-test/probe.py', service)
            .replace('MemoryMax=32M', 'MemoryMax=128M').replace('StandardError=journal', 'StandardError=null').replace('TasksMax=4', 'TasksMax=16'))
with open(units + '/hades-probe.socket', 'w') as f:
    f.write('[Socket]\nListenStream=/run/hades-probe.sock\nAccept=yes\n')

disk = work + '/root.squashfs'
if os.path.exists(disk):
    os.unlink(disk)
subprocess.run([build + '/toolchain/bin/mksquashfs', root, disk, '-comp', 'zstd', '-Xcompression-level', '1', '-all-root', '-no-progress',
                '-processors', '4'], check=True, stdout=subprocess.DEVNULL)
shutil.rmtree(root)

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


with open(work + '/first.cpio', 'wb') as f:
    f.write(cpio('hades-test-init', FIRST, 0o100755) + cpio('TRAILER!!!', b'', 0))

# ---- the machine
for name in ('usb.sock', 'test.sock'):
    if os.path.exists(work + '/' + name):
        os.unlink(work + '/' + name)
plug = Plug(work + '/usb.sock')
plug.start()
control = socket.socket(socket.AF_UNIX)
control.bind(work + '/test.sock')
control.listen(1)
kernel = [d for d in os.listdir(build + '/build') if re.match(r'linux-\d', d)][0]
log = open(work + '/console.log', 'wb')
machine = subprocess.Popen(
    ['qemu-system-x86_64', '-enable-kvm', '-machine', 'q35', '-cpu', 'host', '-m', '1024', '-smp', '2', '-nodefaults', '-no-user-config',
     '-display', 'none', '-no-reboot', '-nic', 'none', '-name', 'hades-meter-test',
     '-kernel', build + '/build/' + kernel + '/arch/x86/boot/bzImage',
     '-initrd', work + '/first.cpio', '-append', 'rdinit=/hades-test-init systemd.unit=hades-test.target '
                'console=hvc0 panic=-1 systemd.show_status=1 loglevel=4',
     '-drive', 'file=%s,format=raw,if=virtio,readonly=on' % disk,
     '-device', 'virtio-serial-pci,id=serial', '-chardev', 'stdio,id=console,signal=off', '-device', 'virtconsole,chardev=console',
     '-chardev', 'socket,id=test,path=%s/test.sock' % work, '-device', 'virtserialport,chardev=test,name=hades.test,nr=2',
     '-device', 'qemu-xhci,id=usb', '-chardev', 'socket,id=meter,path=%s/usb.sock' % work, '-device', 'usb-redir,chardev=meter,id=meter,bus=usb.0'],
    stdin=subprocess.DEVNULL, stdout=log, stderr=log)


def stop(*_):
    machine.kill()
    machine.wait()
    log.close()


control.settimeout(60)
end, _ = control.accept()
end.settimeout(90)
answers = end.makefile('rb')


def guest(do, **more):
    end.sendall(json.dumps(dict(more, do=do)).encode() + b'\n')
    line = answers.readline()
    if not line:
        raise EOFError('the machine is gone')
    return json.loads(line)


def run(what):
    return guest('run', what=what).get('ok', '')


class Remote:
    """hades-meter there, as the player has it"""
    count = 0

    def __init__(self, to='/run/hades-meter/meter.sock'):
        Remote.count += 1
        self.name = str(Remote.count)
        self.failed = guest('connect', name=self.name, to=to).get('failed')
        self.greeting = self.hear() if not self.failed else ''

    def hear(self):
        got = guest('hear', name=self.name)
        return got.get('ok', '')

    def ask(self, line):
        if guest('say', name=self.name, line=line).get('failed'):
            return ''
        return self.hear()

    def xyz(self, line='read'):
        answer = self.ask(line)
        return [float(v) for v in answer.split()[1:-1]] if answer.startswith(('xyz ', 'lux ')) else answer

    def close(self):
        guest('close', name=self.name)


def there(seconds=15):
    """waits for udev to have given the meter to its user"""
    until = time.monotonic() + seconds
    while time.monotonic() < until:
        got = run("udevadm settle -t 5; ls -l $(for d in /sys/bus/usb/devices/*-*; do case $d in *:*) ;; *) . $d/uevent 2>/dev/null; "
                  "[ -n \"$DEVNAME\" ] && echo /dev/$DEVNAME;; esac; done) 2>/dev/null")
        if '/dev/bus/usb' in got:
            return got
        time.sleep(0.2)
    return ''


def nobody(seconds=5):
    """waits for every instance to have ended"""
    until = time.monotonic() + seconds
    while time.monotonic() < until:
        got = run("systemctl list-units --no-legend --plain 'hades-meter@*' | wc -l; pidof hades-meter")
        if got.split() == ['0']:
            return True
        time.sleep(0.1)
    return False


try:
    json.loads(answers.readline())
    plug.ready.wait(30)
    print('  (%s)' % run('uname -r; systemctl --version | head -1').replace('\n', ' '))

    if sys.argv[5:] and not short:
        plug.plug(METERS['i1d3-b'](Screen(physics.Display('oled', peak=100.0))))
        there()
        print(run(sys.argv[5]))
        stop()
        sys.exit(0)

    # ---- nothing runs for it
    check('the units are right', run('systemd-analyze verify hades-meter.socket hades-meter@x.service 2>&1 | grep -i hades-meter') == '',
          run('systemd-analyze verify hades-meter.socket hades-meter@x.service 2>&1 | grep -i hades-meter'))
    check('the rule is right', 'Success: 1' in run('udevadm verify /usr/lib/udev/rules.d/70-hades-meter.rules 2>&1'),
          run('udevadm verify /usr/lib/udev/rules.d/70-hades-meter.rules 2>&1'))
    check('it listens', run('systemctl is-active hades-meter.socket').strip() == 'active', run('systemctl status hades-meter.socket'))
    check('and nothing runs', nobody())
    check('only root can ask', re.match(r'srw------- +1 root +root', run('ls -l /run/hades-meter/meter.sock')) and
          'drwx------' in run('ls -ld /run/hades-meter'), run('ls -la /run/hades-meter'))

    p = Remote()
    check('with no meter, it says so', p.greeting == 'hades-meter 1' and p.ask('open') == 'error none', (p.failed, p.greeting))
    p.close()
    check('and it ends', nobody())

    # ---- each meter, with the image's own controller, kernel and drivers of USB
    for name in ('i1d3-b',) if short else ('i1d3', 'i1d3-b', 'spyder3', 'spyder4', 'spyder5', 'spyderx', 'spyderx2', 'spyder2024', 'colorhug', 'colorhug2'):
        # (a Spyder 3 reads as they are the displays that its maker had)
        screen = Screen(physics.Display('lcd' if name == 'spyder3' else 'oled', peak=100.0))
        plug.plug(METERS[name](screen))
        node = there()
        check('%s: is given to its user, and to nobody else' % name, re.match(r'crw-rw---- +1 root +hadesmeter ', node), node)
        p = Remote()
        opened = p.ask('open')
        check('%s: is opened' % name, opened.startswith('ok model='), opened)
        if 'black=must' in opened or 'black=may' in opened:
            screen.covered = True
            check('%s: takes its black' % name, p.ask('black') == 'ok')
            screen.covered = False
        if 'lights=1' in opened:
            p.ask('type 4')
        worst, slowest = 0.0, 0.0
        for rgb in ((1, 1, 1), (1, 0, 0), (0, 1, 0), (0, 0, 1), (.05, .05, .05)):
            screen.display.rgb = rgb
            start = time.monotonic()
            true, got = physics.xyz(screen.display.light()), p.xyz()
            slowest = max(slowest, time.monotonic() - start)
            worst = max(worst, 9.9 if isinstance(got, str) else max(abs(g - t) for g, t in zip(got, true)) / (true[1] + 2.0))
        check('%s: reads the light that there is' % name, worst < (0.04 if name in ('spyder4', 'spyder5') else 0.02), worst)
        if name in ('i1d3', 'i1d3-b', 'spyder5', 'spyderx'):
            screen.display.rgb = (0, 0, 0)
            start = time.monotonic()
            got = p.xyz()
            print('  (%s: %.1f s at the most for a colour, %.1f s for black)' % (name, slowest, time.monotonic() - start))
            check('%s: reads black' % name, not isinstance(got, str) and abs(got[1]) < 0.02, got)
        if name == 'i1d3-b':
            pid = run('pidof hades-meter').strip()
            status = run('cat /proc/%s/status' % pid)
            field = lambda f: re.search(r'^%s:\s*(.*)$' % f, status, re.M).group(1)
            check('it is its own user', field('Uid').split() == [user[1]] * 4 and field('Gid').split() == [group[1]] * 4 and
                  field('Groups').split() in ([], [group[1]]), status)
            check('with no privileges, and a filter', int(field('CapEff'), 16) == 0 and int(field('CapBnd'), 16) == 0 and
                  field('NoNewPrivs') == '1' and field('Seccomp') == '2', status)
            check('of one device open, and nothing else', re.findall(r'-> (\S+)', run('ls -l /proc/%s/fd' % pid)) and
                  sorted(re.sub(r'\[\d+\]|/\d+', '', x) for x in re.findall(r'-> (\S+)', run('ls -l /proc/%s/fd' % pid))) ==
                  ['/dev/bus/usb', 'socket:', 'socket:', 'socket:'], run('ls -l /proc/%s/fd' % pid))
            print('  (it takes %s of memory)' % field('VmRSS'))
            other = Remote()
            check('another cannot have it at the same time', other.ask('open') == 'error busy', (other.greeting, other.failed))
            third = Remote()
            check('nor a third even ask', third.greeting == '', (third.greeting, third.failed))
            for one in (other, third):
                if not one.failed:
                    one.close()
            check('and the first goes on', isinstance(p.xyz(), list))
        if short:
            p.close()
            plug.unplug()
            break
        # it is unplugged, and it is asked again
        screen.display.rgb = (1, 1, 1)
        plug.unplug()
        time.sleep(0.5)
        got = p.ask('read')
        check('%s: is unplugged, and it says so' % name, got == 'error gone', got)
        p.close()
        check('%s: and it ends' % name, nobody())

    if not short:
        # ---- unplugged in the middle of a reading, plugged in again
        screen = Screen(physics.Display('oled', peak=100.0))
        plug.plug(Faulty(METERS['i1d3-b'](screen), 'gone', at=1, only=(0x04,)))
        there()
        p = Remote()
        p.ask('open')
        first, second = p.xyz(), p.ask('read')
        check('it is pulled out in the middle of a reading', isinstance(first, list) and second == 'error gone', (first, second))
        p.close()
        plug.plug(METERS['i1d3-b'](screen))
        there()
        p = Remote()
        check('it is back, and reads', p.ask('open').startswith('ok ') and isinstance(p.xyz(), list))
        # the player goes away with a reading in the air
        guest('say', name=p.name, line='read')
        p.close()
        check('the player goes away in the middle, and it ends', nobody())

        # ---- a Spyder 5, which cannot be told to stop: in the dark, for as long as it reads
        plug.unplug()
        plug.plug(METERS['spyder5'](screen))
        there()
        p = Remote()
        p.ask('open')
        screen.display.rgb = (0, 0, 0)
        guest('say', name=p.name, line='read')
        time.sleep(4)
        p.close()
        screen.display.rgb = (1, 1, 1)
        start = time.monotonic()
        p = Remote()
        opened, true, got = p.ask('open'), physics.xyz(screen.display.light()), p.xyz()
        print('  (it was back after %.1f s)' % (time.monotonic() - start))
        check('the player comes back while it ends what it read: it waits, and what it reads next is right', opened.startswith('ok ') and
              isinstance(got, list) and max(abs(g - t) for g, t in zip(got, true)) < 0.05 * true[1], (opened, got, true))
        p.close()

        # ---- what does not answer
        plug.unplug()
        plug.plug(Faulty(METERS['spyderx2'](screen), 'silent', at=3))
        there()
        p = Remote()
        got = p.ask('open'), p.ask('read')
        check('one that stops answering', 'error silent' in got, got)
        p.close()
        plug.unplug()

    # ---- what its unit alone would let it reach, before its filter
    screen = Screen(physics.Display('oled', peak=100.0))
    plug.plug(METERS['i1d3-b'](screen))
    there()
    run('systemctl start hades-probe.socket')
    probe = Remote('/run/hades-probe.sock')
    said = {}
    while True:
        line = probe.hear()
        if line in ('end', ''):
            break
        said[line.split('=')[0]] = line.partition('=')[2]
    print('  (%s)' % '; '.join('%s: %s' % i for i in said.items()))
    may = [k for k, v in said.items() if v.startswith('done')]
    check('its unit lets it reach nothing but the meter', line == 'end' and may == [], may or line)
    check('of what is for everybody in /dev, too', said.get('devices-for-all', '') != '', said)
    check('of the devices of USB, one', said.get('usb-may') == '1' and int(said.get('usb-may-not', '0')) >= 2, said)
    check('as its user, for ever', said.get('who', '').startswith('%s %s' % (user[1], group[1])) and
          said.get('caps') == '0000000000000000 0000000000000000 1', said)
    probe.close()
    check('nothing was asked of USB that is not known here', plug.wrong == [], plug.wrong)
    bad = [l for l in run('(journalctl -b --no-pager 2>/dev/null; dmesg) | grep hades-meter').splitlines() if
           re.search('fail|error|segfault|audit|unknown', l, re.I)]
    check('the journal has nothing against it', bad == [], bad[:5])
finally:
    stop()
check.end()
