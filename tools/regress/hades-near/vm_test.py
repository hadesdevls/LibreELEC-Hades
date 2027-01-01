# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# hades-near as it is in the image: in a virtual machine (lib/image_vm.py) that has a home of its own with a receiver of
# each brand in it (vm_home.py). Usage: vm_test.py BUILD-FOLDER PACKAGE PROGRAM WORK [LINE]
# (LINE: a line of the shell to look at something)
import os
import re
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here + '/../lib')
import image_vm  # noqa: E402

build, package, program, work = (os.path.abspath(a) for a in sys.argv[1:5])
bad = checks = 0


def check(what, good, got=''):
    global bad, checks
    checks += 1
    bad += not good
    print('%s: %s%s' % ('ok' if good else 'FAIL', what, '' if good or got == '' else ': %s' % (got,)), flush=True)


SAYS = {
    'denon': ['said Atmos/TrueHD', 'mode Dolby Atmos', 'heard on truehd-atmos 48000 7.1.0 0.0.0 FL,FR,FC,LFE,SL,SR,BL,BR 2'],
    'onkyo': ['said Dolby Atmos/Dolby TrueHD', 'mode Dolby Atmos', 'heard on truehd-atmos 48000 7.1.0 5.1.4 - 0'],
    'yamaha': ['said Dolby Atmos/TrueHD', 'heard on truehd-atmos 48000 0.0.0 0.0.0 - 0'],
    'sonos': ['heard on truehd-atmos 0 7.1.4 0.0.0 - 0'],
    'anthem': ['said Atmos', 'mode Dolby Surround', 'heard on atmos 48000 7.1.0 0.0.0 - 0'],
    'arcam': ['said Dolby Atmos', 'mode Dolby Surround', 'heard on atmos 48000 7.1.0 0.0.0 - 0'],
}
machine = image_vm.Machine(build, package, 'hades-near', program, work, [here + '/' + f for f in ('probe.py', 'vm_home.py', 'receivers.py')])
run = machine.run


class Remote(image_vm.Remote):
    def __init__(self):
        super().__init__(machine, '/run/hades-near/near.sock')

    def all(self):
        """what it says until it ends"""
        lines = []
        while line := self.hear():
            lines.append(line)
        self.close()
        return lines


machine.start()
try:
    print('  (%s)' % run('uname -r; systemctl --version | head -1').replace('\n', ' '))
    run('cd /usr/share/hades-test; python3 -B vm_home.py > /run/home.log 2>&1 & for i in $(seq 50); do grep -q ready /run/home.log && break; sleep 0.1; done')
    if run('cat /run/home.log').strip() != 'ready':
        raise RuntimeError('there is no home: ' + run('cat /run/home.log'))
    if sys.argv[5:]:
        print(run(sys.argv[5]))
        sys.exit(0)

    # ---- nothing runs for it
    wrong = run('systemd-analyze verify hades-near.socket hades-near@x.service 2>&1 | grep -i hades-near')
    check('the units are right', wrong == '', wrong)
    check('it listens', run('systemctl is-active hades-near.socket').strip() == 'active', run('systemctl status hades-near.socket'))
    check('and nothing runs', machine.nobody())
    check('only root can ask', re.match(r'srw------- +1 root +root', run('ls -l /run/hades-near/near.sock')) and
          'drwx------' in run('ls -ld /run/hades-near'), run('ls -la /run/hades-near'))

    # ---- each brand, with the image's own kernel and its unit's network
    for n, (brand, says) in enumerate(SAYS.items(), 10):
        p = Remote()
        p.say('ask %s 192.168.77.%d' % (brand, n))
        got = [p.greeting] + p.all()
        check('%s says what it hears' % brand, got == ['hades-near 1'] + says, got)
    check('and nothing is left running', machine.nobody())
    p = Remote()
    p.say('ask denon 192.168.77.10')
    p.close()
    check('the player goes away, and it ends', machine.nobody())
    p = Remote()
    p.say('seek 1500')
    got = p.all()
    check('it finds who there is', got == ['found onkyo 192.168.77.11 TX-NR696', 'ok'], got)

    # ---- as what it runs, while it hears a receiver
    p = Remote()
    p.say('ask denon 192.168.77.16')
    status = run('sleep 0.3; cat /proc/$(pidof hades-near)/status')

    def field(name):
        found = re.search(r'^%s:\s*(.*)$' % name, status, re.M)
        return found.group(1) if found else ''
    user, group = machine.user[1], machine.group[1]
    check('it is its own user', field('Uid').split() == [user] * 4 and field('Gid').split() == [group] * 4 and field('Groups').split() in ([], [group]), status)
    check('with no privileges, and a filter', field('CapEff') == field('CapBnd') == '0' * 16 and field('NoNewPrivs') == '1' and field('Seccomp') == '2', status)
    print('  (it takes %s of memory)' % field('VmRSS'))
    p.close()

    # ---- what its unit alone would let it reach, before its filter
    said = machine.probe()
    may = [k for k, v in said.items() if v.startswith('done')]
    check('its unit lets it reach the home', [k for k in may if k.startswith('may-')] == ['may-home', 'may-ask-all'], said)
    # (one by one, so that it can be seen which)
    for name, what in (('internet', 'the Internet'), ('tell-internet', 'the Internet, not even to say something'), ('this-pc', 'what only this PC reaches'), ('storage', "the player's files")):
        check('it does not reach ' + what, said.get(name, '').startswith('no '), said.get(name))
    rest = [k for k in may if not k.startswith('may-') and k not in ('internet', 'tell-internet', 'this-pc', 'storage')]
    check('nor anything else', rest == [] and len(said) >= 25, rest or said)
    check('as its user, for ever', said.get('who', '').startswith('%s %s' % (user, group)) and said.get('caps') == '0' * 16 + ' ' + '0' * 16 + ' 1', said)
    against = machine.journal()
    check('the journal has nothing against it', against == [], against[:5])
finally:
    machine.stop()
print('%s: %d failed of %d checks' % ('FAILED' if bad else 'PASSED', bad, checks))
sys.exit(1 if bad else 0)
