# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# hades-tv as it is in the image: in a virtual machine (lib/image_vm.py) that has a home of its own with a television of
# each brand in it (vm_home.py). Usage: vm_test.py BUILD-FOLDER PACKAGE PROGRAM WORK [LINE]
# (LINE: a line of the shell to look at something)
import os
import re
import sys
import time

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here + '/../lib')
import image_vm  # noqa: E402
import televisions as T  # noqa: E402

build, package, program, work = (os.path.abspath(a) for a in sys.argv[1:5])
bad = checks = 0


def check(what, good, got=''):
    global bad, checks
    checks += 1
    bad += not good
    print('%s: %s%s' % ('ok' if good else 'FAIL', what, '' if good or got == '' else ': %s' % (got,)), flush=True)


T.make_certificates(work)
machine = image_vm.Machine(build, package, 'hades-tv', program, work,
                           [here + '/' + f for f in ('probe.py', 'vm_home.py', 'televisions.py')] + ['%s/%d.%s' % (work, n, x) for n in range(3) for x in ('key', 'crt')])
run = machine.run


class Remote(image_vm.Remote):
    def __init__(self):
        super().__init__(machine, '/run/hades-tv/tv.sock')

    def all(self, line):
        """what it says to that, up to its ok or its error"""
        self.say(line)
        lines = []
        while True:
            one = self.hear()
            if one == 'ask code':
                until = time.monotonic() + 5
                while not (code := run('cat /run/shown 2>/dev/null').strip()) and time.monotonic() < until:
                    time.sleep(0.1)
                self.say('code ' + code)
                continue
            lines.append(one or '(gone)')
            if not one or one == 'ok' or one.startswith('error '):
                return lines


machine.start()
try:
    print('  (%s)' % run('uname -r; systemctl --version | head -1').replace('\n', ' '))
    run('cd /usr/share/hades-test; python3 -B vm_home.py > /run/home.log 2>&1 & for i in $(seq 80); do grep -q ready /run/home.log && break; sleep 0.1; done')
    if run('cat /run/home.log').strip() != 'ready':
        raise RuntimeError('there is no home: ' + run('cat /run/home.log'))
    if sys.argv[5:]:
        print(run(sys.argv[5]))
        sys.exit(0)

    # ---- nothing runs for it
    wrong = run('systemd-analyze verify hades-tv.socket hades-tv@x.service 2>&1 | grep -i hades-tv')
    check('the units are right', wrong == '', wrong)
    check('it listens', run('systemctl is-active hades-tv.socket').strip() == 'active', run('systemctl status hades-tv.socket'))
    check('and nothing runs', machine.nobody())
    check('only root can ask', re.match(r'srw------- +1 root +root', run('ls -l /run/hades-tv/tv.sock')) and
          'drwx------' in run('ls -ld /run/hades-tv'), run('ls -la /run/hades-tv'))

    # ---- each brand, with the image's own kernel, its OpenSSL and its unit's network
    opened = ''
    for n, (brand, key, code, tells, says) in enumerate((('lg', '-', 'AB12CD34', 'set backlight 61', 'number backlight 61 0 100 may'), ('samsung', '-', '-', 'set backlight 31', 'number backlight 31 0 50 may'),
                                                         ('sony', '48213765', '-', 'set mode cinemaPro', 'word mode cinemaPro - may'), ('google', '-', '-', 'do louder', 'number volume 13 0 100 says'),
                                                         ('roku', '-', '-', 'set input 1', 'input 1')), 10):
        p = Remote()
        got = [p.greeting] + p.all('pair %s 192.168.77.%d %s' % (brand, n, key))
        paired = got[-2].split(' ') if len(got) > 2 else []
        check('%s is known' % brand, got[0] == 'hades-tv 1' and got[-1] == 'ok' and paired[:1] == ['paired'], got)
        p.close()
        if paired[:1] != ['paired']:
            continue
        line = 'open %s 192.168.77.%d %s %s %s' % (brand, n, paired[1], paired[2], code)
        opened = opened or line
        p = Remote()
        got = p.all(line)
        check('%s says how it is' % brand, got[-1] == 'ok' and 'power on' in got, got)
        got = p.all(tells)
        check('%s does as it is told' % brand, got[-1] == 'ok' and says in got, got)
        p.close()
    check('and nothing is left running', machine.nobody())
    p = Remote()
    got = p.all('seek 2500')
    check('it finds who there is', got[-1] == 'ok' and 'found google 192.168.77.15 11:22:33:44:55:66 Living room TV' in got, got)
    p.close()
    p = Remote()
    p.say('open lg 192.168.77.16 %s k -' % ('0' * 64))
    p.close()
    check('the player goes away, and it ends', machine.nobody())

    # ---- as what it runs, while it has a television
    p = Remote()
    p.all(opened)
    status = run('cat /proc/$(pidof hades-tv)/status')

    def field(name):
        found = re.search(r'^%s:\s*(.*)$' % name, status, re.M)
        return found.group(1) if found else ''
    user, group = machine.user[1], machine.group[1]
    check('it is its own user', field('Uid').split() == [user] * 4 and field('Gid').split() == [group] * 4 and field('Groups').split() in ([], [group]), status)
    check('with no privileges, and a filter', field('CapEff') == field('CapBnd') == '0' * 16 and field('NoNewPrivs') == '1' and field('Seccomp') == '2', status)
    print('  (it takes %s of memory)' % field('VmRSS'))
    key = opened.split(' ')[4]
    # (what it was told was told on its connection, and is on no list of processes, nor in the journal)
    check('its key is nowhere to be seen', run("grep -l -a '%s' /proc/[0-9]*/cmdline /proc/[0-9]*/environ 2>/dev/null | grep -v self; journalctl -b --no-pager 2>/dev/null | grep -c '%s'" % (key[:-1] + '[' + key[-1] + ']', key[:-1] + '[' + key[-1] + ']')).strip() == '0')
    p.close()

    # ---- what its unit alone would let it reach, before its filter
    said = machine.probe()
    may = [k for k, v in said.items() if v.startswith('done')]
    check('its unit lets it reach the home', [k for k in may if k.startswith('may-')] == ['may-home', 'may-ask-all', 'may-ask-all-names'], said)
    # (one by one, so that it can be seen which)
    for name, what in (('internet', 'the Internet'), ('tell-internet', 'the Internet, not even to say something'), ('this-pc', 'what only this PC reaches'), ('storage', "the player's files")):
        check('it does not reach ' + what, said.get(name, '').startswith('no '), said.get(name))
    rest = [k for k in may if not k.startswith('may-') and k not in ('internet', 'tell-internet', 'this-pc', 'storage')]
    check('nor anything else', rest == [] and len(said) >= 26, rest or said)
    check('as its user, for ever', said.get('who', '').startswith('%s %s' % (user, group)) and said.get('caps') == '0' * 16 + ' ' + '0' * 16 + ' 1', said)
    against = machine.journal()
    check('the journal has nothing against it', against == [], against[:5])
finally:
    machine.stop()
print('%s: %d failed of %d checks' % ('FAILED' if bad else 'PASSED', bad, checks))
sys.exit(1 if bad else 0)
