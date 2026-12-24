# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades (3.0): a copy of the settings with a password (hades_copy.py of LibreELEC-settings-9946), opened by System > Backup
# > Restore. The copies are made here with the openssl of this computer and as docs/settings-copy.md says, and the commands
# of that page are run on one of them. A copy that opens gives the same backup; another password, a byte changed anywhere,
# a cut, a header that is not one, too few or too many iterations: nothing is left; the password is in no command; and
# do_restore of system.py, with stand-ins for Kodi, puts the backup where the next start takes it, only then.
# usage: settings_copy_test.py <the add-on: its folder with resources/> <work folder> <docs/settings-copy.md>
import ast
import hashlib
import hmac
import os
import re
import shutil
import subprocess
import sys
import types

ADDON, WORK, DOC = sys.argv[1:4]
fails = 0
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(ADDON, 'resources', 'lib'))


def check(ok, text):
    global fails
    fails += 0 if ok else 1
    print(('ok:   ' if ok else 'FAIL: ') + text)


import hades_copy as hc  # noqa: E402

shutil.rmtree(WORK, ignore_errors=True)
os.makedirs(WORK)
PASSWORD = 'contraseña de "casa" = 1'
BACKUP = os.urandom(3 << 20) + b'the end'


def path(name):
    return os.path.join(WORK, name)


def made(backup, password=PASSWORD, iterations=600000, salt=bytes(range(16)), said=None):
    '''A copy as the installers make it.'''
    r, w = os.pipe()
    os.write(w, password.encode() + b'\n')
    os.close(w)
    body = subprocess.run(['openssl', 'enc', '-aes-256-cbc', '-pbkdf2', '-md', 'sha256', '-iter', str(iterations), '-pass', f'fd:{r}'],
                          input=backup, stdout=subprocess.PIPE, pass_fds=(r,), check=True).stdout
    os.close(r)
    mac = hmac.new(hashlib.pbkdf2_hmac('sha256', password.encode(), salt, iterations, 32), body, 'sha256').hexdigest()
    head = f'LibreELEC Hades settings copy 1\nwhat it is\niterations: {said or iterations}\nsalt: {salt.hex()}\nmac: {mac}\n'.encode()
    return head + b'\n' * (1024 - len(head)) + body


def opened(data, password=PASSWORD, **kw):
    '''What comes of that copy, and the backup that it leaves (None: none), with nothing else beside it.'''
    with open(path('copy'), 'wb') as f:
        f.write(data)
    for name in ('out', 'out.part'):
        if os.path.exists(path(name)):
            os.remove(path(name))
    try:
        came = hc.open_copy(path('copy'), path('out'), password, **{'openssl': 'openssl', **kw})
    except (OSError, hc.NotACopy) as e:
        came = type(e).__name__
    assert not os.path.exists(path('out.part')), 'a part is left'
    return came, open(path('out'), 'rb').read() if os.path.exists(path('out')) else None


copy = made(BACKUP)
steps = []
check(hc.is_copy(DOC) is False and hc.is_copy(path('none')) is False, 'a file of something else is none of these copies')
came = opened(copy, progress=steps.append)
check(came == ('opened', BACKUP) and hc.is_copy(path('copy')), 'the backup that was put in comes out')
check(os.stat(path('out')).st_mode & 0o777 == 0o600 and steps == sorted(steps) and steps[-1] == 100, 'root only, and how far it is, said')
check(opened(copy, 'contrasen\u0303a de "casa" = 1')[0] == 'opened', 'the same letters typed another way open it')
for what, password in (('another password', PASSWORD + '1'), ('an empty one', '')):
    check(opened(copy, password) == ('wrong', None), f'{what}: told, nothing left')
bad = []
for at in (1024, 1032, 1040, 1 << 20, len(copy) - 40, len(copy) - 1, copy.index(b'salt: ') + 6, copy.index(b'mac: ') + 5):
    changed = bytearray(copy)
    changed[at] = ord('0') if changed[at] != ord('0') else ord('1')
    if opened(bytes(changed)) != ('wrong', None):
        bad.append(at)
check(not bad, f'a byte changed anywhere: told, nothing left {bad}')
bad = [n for n in (1024, 1030, 1040, 4096, len(copy) - 16, len(copy) - 1) if opened(copy[:n]) != ('wrong', None)]
check(not bad and opened(copy + b'x' * 16) == ('wrong', None), f'one that is cut, or longer: told, nothing left {bad}')
bad = [n for n in (0, 10, 1023) if opened(copy[:n]) != ('NotACopy', None)]
check(not bad, f'one cut in its text is none {bad}')
for what, data in (('few iterations', made(BACKUP, iterations=1000)), ('too many', made(BACKUP, said='99999999999')),
                   ('a salt of another size', made(BACKUP, salt=b'12345678')),
                   ('one thing twice', copy.replace(b'what it is\n', b'mac: 00\nxx\n')),
                   ('another version', copy.replace(b'copy 1\n', b'copy 2\n'))):
    check(opened(data) == ('NotACopy', None), f'{what}: not taken')
check(opened(copy, stopped=lambda: len(steps) > 0) == ('stopped', None), 'the person stops it: nothing left')
with open(path('fake'), 'w') as f:
    f.write(f'#!/bin/sh\necho "$*" > {path("args")}\nexec openssl "$@"\n')
os.chmod(path('fake'), 0o755)
check(opened(copy, openssl=path('fake'))[0] == 'opened' and 'casa' not in open(path('args')).read() and '-pass fd:' in open(path('args')).read(),
      'the password is in no command')
with open(path('fake'), 'w') as f:
    f.write('#!/bin/sh\ncat > /dev/null\nexit 1\n')
check(opened(copy, openssl=path('fake')) == ('OSError', None), 'an openssl that fails: nothing left')
came = opened(copy, openssl=path('nothing'))
check(came[0] not in ('opened', 'wrong', 'stopped') and came[1] is None, f'no openssl: nothing left ({came[0]})')

# ---- the commands of the page
text = open(DOC, encoding='utf-8').read()
blocks = re.findall(r'```sh\n(.*?)```', text, re.S)
with open(path('my.hades-copy'), 'wb') as f:
    f.write(copy)
run = lambda script, stdin: subprocess.run(['bash', '-c', script], cwd=WORK, input=stdin, capture_output=True, text=True)
check(len(blocks) == 2, 'the page has its two commands')
first = run(blocks[0].replace(' -out ', ' -pass env:P -out ').replace('tail', f'export P={PASSWORD!r}; tail', 1), '')
check(first.returncode == 0 and open(path('settings.tar.gz'), 'rb').read() == BACKUP, f'the page: opened by hand {first.stderr[:200]}')
second = run(blocks[1], PASSWORD + '\n')
lines = second.stdout.split()
check(len(lines) == 2 and lines[0] == lines[1] and len(lines[0]) == 64, f'the page: checked by hand {second.stdout} {second.stderr[:200]}')

# ---- do_restore of system.py
calls, answers = [], {}


class Dialog:
    def create(self, *a):
        calls.append('opening')

    def update(self, *a):
        pass

    def close(self):
        pass

    def iscanceled(self):
        return answers.get('cancel', False)


log = types.SimpleNamespace(INFO=1, ERROR=3, WARNING=2, log=lambda t, *a: calls.append(('log', str(t))), log_function=lambda *a: (lambda f: f))
oe = types.SimpleNamespace(_=lambda i: f'#{i}', split_dialog_text=lambda t: ['', '', ''], dictModules={}, reboot_counter=lambda *a: 0,
                           copy_file=lambda a, b: shutil.copy(a, b))
dialog = types.SimpleNamespace(browse=lambda *a: answers['file'], input=lambda t: calls.append(('input', t)) or answers['password'],
                               ok=lambda *a: calls.append(('ok', a[1])), yesno=lambda *a: calls.append(('yesno',)) or answers.get('yes', 1))
tree = ast.parse(open(os.path.join(ADDON, 'resources', 'lib', 'modules', 'system.py'), encoding='utf-8').read())
cls = next(n for n in tree.body if isinstance(n, ast.ClassDef) and any(getattr(f, 'name', '') == 'do_restore' for f in n.body))
cls.body = [n for n in cls.body if getattr(n, 'name', '') in ('do_restore', 'open_copy')]
cls.bases = []
env = {'os': os, 'shutil': shutil, 'log': log, 'oe': oe, 'xbmcDialog': dialog, 'xbmcgui': types.SimpleNamespace(DialogProgress=Dialog), 'os_tools': None}
exec(compile(ast.Module([cls], []), 'system.py', 'exec'), env)
system = env[cls.name]()
system.BACKUP_DESTINATION, system.RESTORE_DIR = '/storage/backup/', path('restore/')
real = hc.open_copy
hc.open_copy = lambda *a: real(*a, openssl='openssl')


def restore(name, data, **kw):
    '''What do_restore leaves for the next start: {name: bytes}, an empty folder told apart from none, and what was asked and
    said.'''
    calls.clear()
    answers.clear()
    answers.update({'file': path(name), 'password': PASSWORD, **kw})
    shutil.rmtree(system.RESTORE_DIR, ignore_errors=True)
    with open(path(name), 'wb') as f:
        f.write(data)
    system.do_restore()
    d = system.RESTORE_DIR
    left = {n: open(os.path.join(d, n), 'rb').read() for n in os.listdir(d)} or {'an empty folder': b''} if os.path.isdir(d) else {}
    return left, [c for c in calls if c[0] != 'log' and c != 'opening']


check(restore('salon.hades-copy', copy) == ({'salon.tar.gz': BACKUP}, [('input', '#34804'), ('yesno',)]),
      'Restore: the backup that is inside, where the next start takes it, after its question')
check(PASSWORD not in str(calls), 'Restore: the password is not in the log')
check(restore('renamed.bin', copy)[0] == {'renamed.bin.tar.gz': BACKUP}, 'Restore: whatever the file is called')
check(restore('salon.hades-copy', copy, password='another') == ({}, [('input', '#34804'), ('ok', '#34806')]), 'Restore: another password: said, nothing left')
check(restore('salon.hades-copy', copy, password='') == ({}, [('input', '#34804')]), 'Restore: no password: nothing')
check(restore('salon.hades-copy', copy, cancel=True) == ({}, [('input', '#34804')]), 'Restore: stopped: nothing left')
check(restore('salon.hades-copy', copy[:2000]) == ({}, [('input', '#34804'), ('ok', '#34806')]), 'Restore: cut: said, nothing left')
check(restore('salon.hades-copy', copy, yes=0)[0] == {}, 'Restore: a no at its question leaves nothing')
check(restore('old.tar.zst', b'a backup') == ({'old.tar.zst': b'a backup'}, [('yesno',)]), 'Restore: a backup as always, with no password asked')
check(restore('photo.jpg', b'x') == ({}, [('ok', '#32374')]), 'Restore: a file that is none of them, as always')
shutil.rmtree(WORK, ignore_errors=True)
print('ALL PASSED' if not fails else f'FAILED ({fails})')
sys.exit(1 if fails else 0)
