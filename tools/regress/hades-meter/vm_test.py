# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# hades-meter as it is in the image: in a virtual machine (lib/image_vm.py), with a fake meter plugged into its USB
# (usbredir.py). Usage: vm_test.py BUILD-FOLDER PACKAGE PROGRAM WORK [short | LINE]
# (short: only who may open a meter, and what its unit lets it reach; LINE: a line of the shell to look at something)
import os
import re
import sys
import time

import physics
from bench import Checks, Screen
from fake_meters import METERS, Faulty
from usbredir import Plug

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here + '/../lib')
import image_vm  # noqa: E402

short = sys.argv[5:] == ['short']
build, package, program, work = (os.path.abspath(a) for a in sys.argv[1:5])
check = Checks()
machine = image_vm.Machine(build, package, 'hades-meter', program, work, [here + '/probe.py'])
run, guest, nobody = machine.run, machine.guest, machine.nobody
user, group = machine.user, machine.group
os.chdir(work)
if os.path.exists('usb.sock'):
    os.unlink('usb.sock')
plug = Plug('usb.sock')
plug.start()


class Remote(image_vm.Remote):
    """hades-meter there, as the player has it"""

    def __init__(self):
        super().__init__(machine, '/run/hades-meter/meter.sock')

    def xyz(self, line='read'):
        answer = self.ask(line)
        return [float(v) for v in answer.split()[1:-1]] if answer.startswith(('xyz ', 'lux ')) else answer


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


machine.start(['-device', 'qemu-xhci,id=usb', '-chardev', 'socket,id=meter,path=usb.sock', '-device', 'usb-redir,chardev=meter,id=meter,bus=usb.0'])
try:
    plug.ready.wait(30)
    print('  (%s)' % run('uname -r; systemctl --version | head -1').replace('\n', ' '))

    if sys.argv[5:] and not short:
        plug.plug(METERS['i1d3-b'](Screen(physics.Display('oled', peak=100.0))))
        there()
        print(run(sys.argv[5]))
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
    said = machine.probe()
    may = [k for k, v in said.items() if v.startswith('done')]
    check('its unit lets it reach nothing but the meter', may == [], may)
    check('of what is for everybody in /dev, too', said.get('devices-for-all', '') != '', said)
    check('of the devices of USB, one', said.get('usb-may') == '1' and int(said.get('usb-may-not', '0')) >= 2, said)
    check('as its user, for ever', said.get('who', '').startswith('%s %s' % (user[1], group[1])) and
          said.get('caps') == '0000000000000000 0000000000000000 1', said)
    check('nothing was asked of USB that is not known here', plug.wrong == [], plug.wrong)
    bad = machine.journal()
    check('the journal has nothing against it', bad == [], bad[:5])
finally:
    machine.stop()
check.end()
