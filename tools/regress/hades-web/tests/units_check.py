# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The units of a phone that comes with a key (hades-key-*, of packages/mediacenter/hades-web/system.d) against those of the
# page that they are copies of: what one can do is what the other can, but for what is written here. And that all of them,
# the page, the init and the script speak of the same port, folder and user.
# Usage: units_check.py <packages/mediacenter/hades-web>
import os
import re
import sys

folder = sys.argv[1]
failed = checks = 0


def check(good, what):
    global failed, checks
    checks += 1
    if not good:
        failed += 1
        print('FAIL: ' + what)


def read(name):
    with open(os.path.join(folder, name), encoding='utf-8') as f:
        return f.read()


def lines(name):
    return [x for x in read('system.d/' + name).split('\n') if x and not x.startswith('#')]


# (the names of each one: hades-web is hades-key-web, and hades-rescue is hades-key-rescue)
def named(line):
    line = re.sub(r'hades-(web|rescue)\.(socket|service)', r'hades-key-\1.\2', line)
    return line.replace('hades-rescue-do.socket', 'hades-key-do.socket').replace('User=hadesrescue', 'User=hadeskey').replace('Group=hadesrescue', 'Group=hadeskey')


PAIRS = {
    ('hades-web.service', 'hades-key-web.service'): (
        ['ExecStart=/usr/lib/hades-web/hades-web', 'BindReadOnlyPaths=/run/hades-web'],
        ['ExecStart=/usr/lib/hades-web/hades-web key', 'BindReadOnlyPaths=/run/hades-key']),
    ('hades-rescue.service', 'hades-key-rescue.service'): (
        ['ExecStart=/usr/lib/hades-web/hades-rescue', 'LoadCredential=phones:/storage/.cache/hades-web/phones', 'SetCredential=phones:none',
         'BindReadOnlyPaths=/run/hades-rescue /run/kodi-failed-notice'],
        ['ExecStart=/usr/lib/hades-web/hades-rescue key', 'OpenFile=/storage/.hades-key/lock:lock', 'LoadCredential=until:/run/hades-key/until', 'SetCredential=until:0',
         'BindReadOnlyPaths=/run/hades-key /run/kodi-failed-notice']),
    ('hades-rescue-do@.service', 'hades-key-do@.service'): (
        ['ExecStart=/bin/sh /usr/lib/hades-web/rescue-do'], ['ExecStart=/bin/sh /usr/lib/hades-web/rescue-do key']),
}
for (one, other), (less, more) in PAIRS.items():
    a, b = [named(x) for x in lines(one) if not x.startswith('Description=')], [x for x in lines(other) if not x.startswith('Description=')]
    gone, new = [x for x in a if a.count(x) > b.count(x)], [x for x in b if b.count(x) > a.count(x)]
    check(sorted(gone) == sorted(less) and sorted(new) == sorted(more), 'same: %s is not %s: without %s, with %s' % (
        other, one, sorted(set(gone) - set(less)), sorted(set(new) - set(more))))


# (the sockets of the system are in /run, and most of them let anybody in: what these programs see of it is what is said above)
for name in ('hades-web', 'hades-rescue', 'hades-key-web', 'hades-key-rescue'):
    hides = [y for x in lines(name + '.service') if x.startswith('TemporaryFileSystem=') for y in x.split('=', 1)[1].split()]
    check(set(hides) == {'/storage:ro', '/flash:ro', '/var:ro', '/run:ro', '/media:ro'}, 'files: %s does not hide %s' % (name, hides))
    # (NoExecPaths=/ is of what is mounted when it is applied: the /dev/shm that PrivateDevices= makes, and a /tmp of its own, are apart)
    check('InaccessiblePaths=-/sys/firmware -/dev/shm -/dev/mqueue' in lines(name + '.service'), 'files: %s sees the variables of the firmware or the shared memory' % name)
    check({'NoExecPaths=/ /tmp -/var/tmp', 'ExecPaths=/usr'} <= set(lines(name + '.service')), 'files: %s could run what it writes' % name)


def part(name, section):
    text = '\n'.join(lines(name))
    return sorted(text[text.index('[%s]' % section):].split('\n[')[0].split('\n')[1:])


of_page, of_key = part('hades-web.socket', 'Socket'), part('hades-key-web.socket', 'Socket')
port = [x for x in of_key if x.startswith('ListenStream=')]
check(port == ['ListenStream=0.0.0.0:8421'] and [x for x in of_page if x not in of_key] == ['ListenStream=0.0.0.0:8420'] and
      [x for x in of_key if x not in of_page] == port, 'port: %s and %s' % (of_page, of_key))
check("location.port === '8421'" in read('page/link.js'), 'port: the page does not know that it is of a key')
check('SocketMode=0600' in lines('hades-key-do.socket') and 'SocketUser=hadeskey' in lines('hades-key-do.socket'), 'do: who may ask the system for something')
check('SocketGroup=hadesweb' in lines('hades-key-rescue.socket') and 'SocketMode=0660' in lines('hades-key-rescue.socket'), 'rescue: who gets to it')
ids = re.findall(r'add_(?:user|group) (\w+) (?:x )?(\d+)', read('package.mk'))
check(('hadeskey', '971') in ids and len(set(ids)) == 3 and len({n for _, n in ids}) == 3, 'users: %s' % ids)
check('KEY=/storage/.hades-key\n' in read('scripts/rescue-key'), 'folder: that of the script')
print(('PASSED' if not failed else 'FAILED') + ': %d failed of %d checks' % (failed, checks))
sys.exit(failed != 0)
