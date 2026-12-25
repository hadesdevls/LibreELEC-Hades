# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The key with which one phone that nobody let in before gets to see why the TV shows nothing: how the init takes it from
# the boot partition (hades_key_take, of packages/sysutils/busybox/scripts/init), who counts its time (packages/mediacenter/
# hades-web/scripts/rescue-key) and who answers that phone (hades-rescue key). A key that is spent, that ended, that somebody
# copied, that is badly written or that cannot be taken away; two phones at once; what a phone that is in asks for and is
# not of its list; and noise.
# Usage: key_test.py <hades-rescue, test build> <rescue-key> <init> <busybox of the image> <work folder>
import atexit
import base64
import json
import os
import random
import re
import socket
import struct
import subprocess
import sys
import threading
import time

import phone as P
from phone import Line, Phone, Refused
from rescue_parts import System, check, edid, ends, news, output, put, root, state

program, script, init, busybox, work = sys.argv[1:6]
FOLDER = root + '/storage/.hades-key'
LOCK = FOLDER + '/lock'
FIRST = 'hades-key 1\n'
BB = root + '/bb'
os.makedirs(BB)
for name in subprocess.run([busybox, '--list'], stdout=subprocess.PIPE, text=True, check=True).stdout.split():
    os.symlink(os.path.abspath(busybox), BB + '/' + name)


def code():
    """A key as somebody makes it: the letters, and the bytes that they are"""
    secret = os.urandom(16)
    return base64.urlsafe_b64encode(secret).decode().rstrip('='), secret


def read(path):
    with open(path, 'rb') as f:
        return f.read().decode('utf-8', 'replace')


# =============================================================================== the init, up to the seal
MOVED = [('/dev/kmsg', root + '/kmsg'), ('/proc/mounts', root + '/proc/mounts'), ('/sysroot/flash', root + '/sysroot/flash'),
         (' /flash', ' ' + root + '/flash'), ('=/storage', '=' + root + '/storage')]
text = open(init, encoding='utf-8').read()
take = []
for name in ('HADES_KEY', 'HADES_KEY_LASTS'):
    take += re.findall('^%s=.*$' % name, text, re.M)
for name in ('hades_confirm_flash', 'hades_flash_open', 'hades_key_say', 'hades_key_code', 'hades_key_from', 'hades_key_take'):
    take += re.findall(r'^%s\(\) \{\n.*?^\}$' % name, text, re.M | re.S)
check(len(take) == 8, 'init: %d parts of 8 are there' % len(take))
take = '\n'.join(take)
bare = re.sub(r'^ *#.*$', '', take, flags=re.M)
for name, there in MOVED:
    check(name in bare, 'init: %s is not in it' % name)
    bare = bare.replace(name, there)
steps = re.search(r'for BOOT_STEP in(.*?); do', text, re.S).group(1).replace('\\\n', ' ').split()
check(max(map(steps.index, ('mount_storage', 'hades_first_start'))) < steps.index('hades_key_take') < steps.index('prepare_sysroot'),
      'init: with a storage, and once it is known whether it is made again')
check(text.count('\nhades_seal_prepare\n') == 1 and text.index('for BOOT_STEP in') < text.index('\nhades_seal_prepare\n'), 'init: before the seal')


def start(files, before='', variables='HADES_INSTALLER=no HADES_FIRST_START=no', fails=(), keep=False):
    """One start with those files on the boot partition. \\return what is left there, and what the kernel log says"""
    if not keep:
        subprocess.run(['rm', '-rf', root + '/flash', root + '/storage', root + '/beside'], check=True)
        os.makedirs(root + '/flash')
        os.makedirs(root + '/beside')
        os.makedirs(root + '/storage')
    for name, data in files.items():
        with open(root + '/flash/' + name, 'wb') as f:
            f.write(data if isinstance(data, bytes) else data.encode())
        # (the same file by another name: what is left of it once it was deleted)
        if os.path.exists(root + '/beside/' + name):
            os.unlink(root + '/beside/' + name)
        os.link(root + '/flash/' + name, root + '/beside/' + name)
    put('/kmsg', '')
    put('/proc/mounts', '/dev/sda1 %s/flash vfat ro,noatime 0 0\n' % root)
    put('/run.sh', '''%s
mount() { echo "$*" >>%s/mounts; case " %s " in *" mount "*) return 1 ;; esac; sed -i "s/ r[ow],/ ${2#remount,},/" %s/proc/mounts; }
sync() { echo sync >>%s/mounts; }
rm() { case " %s $*" in *" rm "*/flash/*) return 1 ;; esac; command rm "$@"; }
%s
%s
hades_key_take
echo "ends $?" >>%s/mounts
''' % ('\n'.join(variables.split()), root, ' '.join(fails), root, root, ' '.join(fails), bare, before, root))
    put('/mounts', '')
    r = subprocess.run([BB + '/sh', root + '/run.sh'], env={'PATH': BB}, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=20)
    check(not r.stdout and read(root + '/mounts').endswith('ends 0\n'), 'init: it says %r and ends with %r' % (r.stdout[:200], read(root + '/mounts')[-20:]))
    check('rw,' not in read(root + '/proc/mounts') or 'mount' in fails, 'init: the boot partition is left writable')
    return sorted(os.listdir(root + '/flash')), read(root + '/kmsg')


letters, _ = code()
line = 'key=%s' % letters
for what, name, data in (
        ('a line', 'hades-key.txt', line + '\n'), ('no end of line', 'hades-key.txt', line), ('of Windows', 'hades-key.txt', '# a key\r\n' + line + '\r\n'),
        ('with a mark before', 'hades-key.txt', b'\xef\xbb\xbf' + line.encode() + b'\r\n'), ('of two bytes', 'hades-key.txt', ('# x\r\n' + line + '\r\n').encode('utf-16')),
        ('of two bytes, the other way', 'hades-key.txt', b'\xfe\xff' + (line + '\r\n').encode('utf-16-be')),
        ('with spaces', 'hades-key.txt', '  Key = %s  \n' % letters), ('with the name twice', 'hades-key.txt.txt', line + '\n'),
        ('and other lines', 'hades-key.txt', '# key=AAAAAAAAAAAAAAAAAAAAAA\nother=1\n\n%s\nkey=%s\n' % (line, code()[0]))):
    left, said = start({name: data, 'KERNEL': 'x'})
    check(left == ['KERNEL'], 'take: %s: what is left on the boot partition: %s' % (what, left))
    check(os.path.exists(LOCK) and read(LOCK) == FIRST + 'key %s\n' % letters and read(FOLDER + '/left') == '86400\n', 'take: %s: it is in the storage' % what)
    check(os.path.exists(LOCK) and os.stat(FOLDER).st_mode & 0o777 == 0o700 and os.stat(LOCK).st_mode & 0o777 == 0o600, 'take: %s: others can read it' % what)
    check(letters not in said and 'hades-key: a key for one phone' in said, 'take: %s: the kernel log: %r' % (what, said))
    check(letters.encode() not in open(root + '/beside/' + name, 'rb').read().replace(b'\0', b''), 'take: %s: it can still be read where it was' % what)
order = read(root + '/mounts').split('\n')
check([x for x in order if x][0].startswith('-o remount,rw') and order.index('sync') > 0, 'take: %s' % order)
for what, data in (('nothing', ''), ('too short', 'key=' + letters[:-1]), ('too long', line + 'A'), ('all the same', 'key=' + 'A' * 22), ('the one of the instructions', 'key=xxxxxxxxxxxxxxxxxxxxxx'),
                   ('few letters', 'key=' + 'abcdefghi' * 2 + 'abcd'), ('only as a comment', '#' + line), ('as text', letters), ('with a sign', 'key=' + letters[:-1] + '+'),
                   ('far away', ' ' * 5000 + '\n' + line), ('an order', 'key=$(reboot)aaaabbbbccccd'), ('noise', os.urandom(3000).replace(b'=', b'x'))):
    left, said = start({'hades-key.txt': data})
    check(left == ['hades-key-not-read.txt'] and not os.path.exists(FOLDER), 'bad: %s: %s, %s' % (what, left, os.path.exists(FOLDER)))
    check('has no key that can be used' in said, 'bad: %s: the kernel log: %r' % (what, said))
# one that is there already goes when there is a new one, and stays when there is none, or one that cannot be read
start({'hades-key.txt': line})
again, _ = code()
start({'hades-key.txt': 'key=' + again}, keep=True)
check(read(LOCK) == FIRST + 'key %s\n' % again, 'take: a second key in the place of the first')
start({}, keep=True)
start({'hades-key.txt': 'x'}, keep=True)
check(os.path.exists(LOCK) and read(LOCK) == FIRST + 'key %s\n' % again, 'take: one that was there goes with no new one')
for what, args, wanted, words in (
        ('with none', dict(files={'other.txt': line}), ['other.txt'], ''), ('of the installer', dict(files={'hades-key.txt': line}, variables='HADES_INSTALLER=yes HADES_FIRST_START=no'), ['hades-key.txt'], ''),
        ('the first one', dict(files={'hades-key.txt': line}, variables='HADES_INSTALLER=no HADES_FIRST_START=yes'), ['hades-key.txt'], ''),
        ('that cannot write', dict(files={'hades-key.txt': line}, fails=['mount']), ['hades-key.txt'], 'cannot be written'),
        ('that cannot delete', dict(files={'hades-key.txt': line}, fails=['rm']), ['hades-key.txt'], 'could not be taken away'),
        ('with a full storage', dict(files={'hades-key.txt': line}, before='mkdir() { return 1; }'), ['hades-key.txt'], 'could not be written in the storage')):
    left, said = start(**args)
    check(left == wanted and not os.path.exists(FOLDER), 'start: %s: %s, %s' % (what, left, os.path.exists(FOLDER)))
    check(words in said and bool(said) == bool(words) and letters not in said, 'start: %s: the kernel log: %r' % (what, said))
    if not words:
        check('remount' not in read(root + '/mounts'), 'start: %s: the boot partition is written: %r' % (what, read(root + '/mounts')))

# =============================================================================== its time
text = open(script).read()
for name in ('/storage/.hades-key', '/run/hades-key', '/proc/uptime'):
    check(name in text, 'time: %s is not in rescue-key' % name)
    text = text.replace(name, root + name)
# (a time that passes at once: what is done at each step is in "during")
put('/rescue-key', '''sleep() {
  echo "sleep $1" >>%(r)s/steps
  . %(r)s/during
  read -r at x <%(r)s/proc/uptime; echo "$((${at%%.*} + $1)).25 1.0" >%(r)s/proc/uptime
}
systemctl() { echo "$*" >>%(r)s/steps; [ ! -e %(r)s/systemctl-fails ]; }
''' % dict(r=root) + text)


def runs(during='', up=100, lock=None, left='86400\n', fails=False):
    """\\return its status, the seconds that it waited, what it asked systemd for, and whether the key is there after"""
    os.makedirs(root + '/run/hades-key', exist_ok=True)
    os.makedirs(FOLDER, exist_ok=True)
    if lock is not None:
        put('/storage/.hades-key/lock', lock, 0o600)
    if left is not None:
        put('/storage/.hades-key/left', left)
    put('/during', during + '\n')
    put('/steps', '')
    put('/proc/uptime', '%d.50 1.0\n' % up)
    if fails:
        put('/systemctl-fails', '')
    r = subprocess.run([BB + '/sh', root + '/rescue-key'], env={'PATH': BB}, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=60)
    if fails:
        os.unlink(root + '/systemctl-fails')
    did = read(root + '/steps').split('\n')[:-1]
    waited = [int(x.split()[1]) for x in did if x.startswith('sleep')]
    return r.returncode, waited, [x for x in did if not x.startswith('sleep')], os.path.exists(FOLDER), r.stdout


KEY = FIRST + 'key %s\n' % letters
START = ['--no-block start hades-key-web.socket']
status, waited, asked, there, said = runs(lock=KEY)
check(status == 0 and sum(waited) == 86400 and asked == START and not there, 'time: a day and it goes: %s' % ((status, sum(waited), asked, there),))
check(read(root + '/run/hades-key/until') == '86500\n', 'time: up to when: %r' % read(root + '/run/hades-key/until'))
check(letters not in said and '8421' in said, 'time: what it says: %r' % said)
# a PC that is turned off meanwhile
status, waited, asked, there, said = runs('[ "$(grep -c sleep %s/steps)" -lt 3 ] || exit 9' % root, lock=KEY)
check(status == 9 and there and read(LOCK) == KEY and int(read(FOLDER + '/left')) == 86400 - 900, 'time: turned off after 10 minutes, and 5 more are gone: %s' % read(FOLDER + '/left'))
total = 0
for _ in range(400):
    status, waited, asked, there, said = runs('exit 9', left=None)
    total += 1
    if not there:
        break
check(not there and total == (86400 - 900) // 300 + 1, 'time: turned off at once each time, it lasts %d starts' % total)
status, waited, asked, there, said = runs(up=50, lock=KEY, left='700\n')
check(waited == [300, 300, 100] and asked == START and not there, 'time: what is left of it: %s' % waited)
for left in ('', 'x', '-5', '0', '86401', '999999999999', '10 20', '$(reboot)'):
    status, waited, asked, there, said = runs(lock=KEY, left=left)
    check(status == 0 and not waited and not asked and not there, 'time: with %r left: %s' % (left, (status, waited[:3], asked, there)))
OF_KODI = 'hades-web 1\n'
PHONE = FIRST + OF_KODI + 'key %s\nphone %s 0 1 1 A phone\n' % ('ab' * 32, 'cd' * 32)
status, waited, asked, there, said = runs(lock=PHONE, left='300\n')
check(waited == [300] and asked == START and not there, 'time: with the phone in: %s' % ((waited, asked, there),))
for what, lock in (('no phone any more', FIRST + OF_KODI + 'key %s\n' % ('ab' * 32)), ('nothing', ''), ('a short one', FIRST + 'key abc\n')):
    status, waited, asked, there, said = runs(lock=lock)
    check(status == 0 and not waited and not asked and not there, 'time: with %s: %s' % (what, (status, waited[:3], asked, there)))
status, waited, asked, there, said = runs('[ "$(grep -c sleep %s/steps)" -lt 2 ] || rm %s' % (root, LOCK), lock=KEY)
check(status == 0 and waited == [300, 300] and not there, 'time: it was taken away at the TV: %s' % ((status, waited, there),))
status, waited, asked, there, said = runs('rm %s; kill -TERM $$' % LOCK, lock=KEY)
check(status == 0 and waited == [300] and not there, 'time: taken away, and stopped: %s' % ((status, waited, there),))
status, waited, asked, there, said = runs('kill -TERM $$', lock=KEY)
check(status == 0 and waited == [300] and read(LOCK) == KEY and int(read(FOLDER + '/left')) == 86100, 'time: only stopped: %s' % ((status, waited, there),))
status, waited, asked, there, said = runs(lock=KEY, fails=True)
check(status == 1 and there and not waited and int(read(FOLDER + '/left')) == 86100, 'time: systemd does not start its door: %s' % ((status, there),))
subprocess.run(['rm', '-rf', FOLDER], check=True)
os.makedirs(root + '/else')
put('/else/lock', KEY)
os.symlink(root + '/else', FOLDER)
status, waited, asked, there, said = runs(left=None)
check(status == 0 and not asked and not there and os.path.exists(root + '/else/lock'), 'time: a folder that is a link: %s' % ((status, asked, there),))

# =============================================================================== who answers the phone
given = os.path.join(work, 'given')
os.makedirs(given)
os.makedirs(FOLDER, exist_ok=True)


class Rescue:
    """The program, started as systemd starts it: its socket as descriptor 3, and the file of the key as 4"""

    def __init__(self, lock=None, until=80000, readonly=False, before=None):
        self.path = os.path.join(work, 'rescue.sock')
        if os.path.exists(self.path):
            os.unlink(self.path)
        self.s = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        self.s.bind(self.path)
        self.s.listen(8)
        self.before = before and before(self.path)  # (what systemd starts it for is there when it starts)
        if lock is not None:
            put('/storage/.hades-key/lock', lock, 0o600)
        with open(os.path.join(given, 'until'), 'w') as f:
            f.write('%s\n' % until)
        lock_ = os.open(LOCK, os.O_RDONLY if readonly else os.O_RDWR)
        make = ('import fcntl,os,sys; a=fcntl.fcntl(%d, fcntl.F_DUPFD, 20); b=fcntl.fcntl(%d, fcntl.F_DUPFD, 20); os.dup2(a, 3); os.dup2(b, 4); os.environ["LISTEN_FDS"]="2"; '
                'os.execv(sys.argv[1], sys.argv[1:])' % (self.s.fileno(), lock_))
        self.log = open(os.path.join(work, 'rescue.log'), 'ab')
        self.p = subprocess.Popen([sys.executable, '-c', make, program, 'key'], pass_fds=[self.s.fileno(), lock_], stderr=self.log,
                                  env=dict(os.environ, HADES_RESCUE_ROOT=root, CREDENTIALS_DIRECTORY=given))
        os.close(lock_)
        atexit.register(self.p.kill)

    def ended(self, seconds=5):
        try:
            return self.p.wait(seconds)
        except subprocess.TimeoutExpired:
            return None

    def stop(self):
        self.p.terminate()
        return self.ended()


def refused(f, *args):
    try:
        f(*args)
        return 'taken'
    except Refused as e:
        return str(e)


def knock(line, box):
    """Something for a program that may be gone already"""
    try:
        line.send(1, box)
    except OSError:
        pass


def comes(phone, secret, seconds=5):
    """The whole of what a phone with the key does. \\return the permission that it was given"""
    phone.meet(secret)
    phone.compare()
    return phone.wait_in(seconds)


system = System('/run/hades-key/do.sock')
state(started=940)
output('card0-HDMI-A-1', 'connected', 'enabled', 'On', edid(b'LG'))
letters, secret = code()
KEY = FIRST + 'key %s\n' % letters
# ------------------------------------------------------------------------------- somebody who waits already
def waits(path):
    """The first message of a phone, there before the program is"""
    line = Line(path)
    phone = Phone(line, 'First')
    taken = threading.Thread(target=lambda: came.append(refused(phone.meet, secret)), daemon=True)
    taken.start()
    return taken


came = []
rescue = Rescue(KEY, before=waits)
rescue.before.join(10)
check(came == ['taken'], 'first: a phone that waits when it starts: %s' % came)
rescue.stop()

rescue = Rescue(KEY)
line = Line(rescue.path)

# ------------------------------------------------------------------------------- who gets in
stranger = Phone(line, 'Stranger')
stranger.kodi = P.raw(P.X25519PrivateKey.generate().public_key())
check(refused(stranger.hello) == 'unknown', 'in: a phone that nobody let in')
check(refused(stranger.meet) == 'closed', 'in: one with the address and no key')
check(refused(stranger.meet, os.urandom(16)) in ('form', 'closed'), 'in: one with another key')
almost = bytearray(secret)
almost[15] ^= 1
check(refused(stranger.meet, bytes(almost)) in ('form', 'closed'), 'in: one with a key that is almost the same')
check(read(LOCK) == KEY, 'in: the key is spent by who did not have it')
# one that has it and is lost on the way: all that it has to say, but that it listens
lost = Phone(line, 'Lost')
lost.meet(secret)
check(lost.opened(lost.answer(lost.way.call(lost.seal(5, b'\xF0' + os.urandom(32))), 21), 21, 1)[:1] == b'n', 'in: the numbers of the one that is lost')
check(refused(Phone(line).meet, secret) == 'closed', 'two: another one with the key while the first comes in')
time.sleep(1)
check(read(LOCK) == KEY, 'in: the key is spent before the phone is there to hear it')
mine = Phone(line, 'My phone')
end = time.monotonic() + 40
while time.monotonic() < end:
    time.sleep(1)
    if rescue.p.poll() is not None:  # (nobody listened: it went, and systemd starts it again when somebody comes)
        rescue = Rescue()
        line = mine.way = stranger.way = Line(rescue.path)
    try:
        if refused(mine.meet, secret) == 'taken':
            break
    except OSError:  # (it went in this very moment)
        pass
mine.compare()
check(mine.wait_in() == 0, 'in: the phone with the key: %s' % mine.state)
now = read(LOCK)
check(letters not in now and now.startswith(FIRST) and now.count('\nphone ') == 1 and now.endswith(' My phone\n'), 'in: what is written: %r' % now)
check(os.stat(LOCK).st_mode & 0o777 == 0o600, 'in: others can read it')
second = Phone(line, 'Second')
check(refused(second.meet, secret) == 'closed' and refused(second.meet) == 'closed', 'spent: the same key again')
mine.hello()
mine.listen()
got = news(mine, 'rescue')
check(got == {'state': 'runs', 'key': 22}, 'state: a Kodi that runs, and how long the key lasts: %s' % mine.state)
check(news(mine, 'me').get('level') == 0 and set(mine.state) <= {'rescue', 'me', 'pc', 'in', 'asked'}, 'told: %s' % mine.state)
state(running=False, started=990, failed_=4)
got = news(mine, 'rescue', lambda v: v['state'] == 'failing')
check(got == {'state': 'failing', 'n': 4, 'key': 22}, 'state: a Kodi that stops at every start: %s' % got)
state(started=940)

# ------------------------------------------------------------------------------- nothing but its list
system.says['part 1\n'] = b'ok\nabc'
LIST = {87: 'safe\n', 162: 'report\n', 163: 'part 1\n', 187: None}
wrong = []
for op in range(1, 256):
    if op in (0xF0, 0xF1, 65, 67):
        continue
    said = None
    try:
        said = mine.order(op, 1 if op in P.NUMBERS else 'x' if op in P.TEXTS else ('a.b', 'x') if op in P.NAMED else (0, b'x') if op == 66 else None)
    except Refused as e:
        said = str(e)
    if op == 162:
        time.sleep(0.3)
    words = system.took()
    if op in LIST:
        good = words == ([LIST[op]] if LIST[op] else []) and (isinstance(said, bytes) and said if op in (163, 187) else said == 'done')
    else:
        good = not words and said in ('level', 'form')
    if not good:
        wrong.append((op, said, words))
check(not wrong, 'list: %s' % wrong)
for op, number in ((87, 0), (87, 2)):
    said, words = mine.order(op, number), system.took()
    check(said == 'nothing' and not words, 'list: %d with %d: %s %s' % (op, number, said, words))
check(news(mine, 'pc', lambda v: v['report']['state'] == 'failed') is not None, 'list: what came of the report')
for action in ('off', 'suspend', 'home', 'moment-2'):
    said = line.say(P.act('lamps123', os.urandom(32), action))
    check(said == 'no' and not system.took(), 'list: a key for home automation, %s: %s' % (action, said))
check(json.loads(mine.order(187)) == {'displays': [{'out': 'HDMI-A-1', 'name': 'LG', 'on': True, 'used': True, 'sleeps': False}]}, 'list: the screens')

# ------------------------------------------------------------------------------- noise
random.seed(11)
hello = mine.hello_box()
for i in range(4000):
    box = bytearray(random.choice((hello, mine.seal(5, b'\xBB'), b'\x02' + os.urandom(48), os.urandom(random.randrange(0, 300)))))
    for _ in range(random.randrange(4)):
        if box:
            box[random.randrange(len(box))] = random.randrange(256)
    line.s.send(struct.pack('<BI', random.randrange(6), 1 << 20 | i) + bytes(box[:random.randrange(len(box) + 1)] if i % 3 else box))
check(rescue.p.poll() is None and read(LOCK).count('\nphone ') == 1, 'noise: it ended, or somebody else is in')
line.s.close()
time.sleep(4.1)

# ------------------------------------------------------------------------------- once more, with the phone in
check(rescue.stop() == 0, 'again: it ends when it is told to')
rescue = Rescue()
line = mine.way = second.way = Line(rescue.path)
mine.hello()
mine.listen()
check(news(mine, 'rescue') is not None and isinstance(mine.order(187), bytes), 'again: the phone that was in')
check(refused(second.meet, secret) == 'closed' and refused(second.meet, bytes(16)) == 'closed', 'spent: the same key again, in another start')
check(mine.order(0xF1) == 'done', 'leaves: by itself')
time.sleep(0.5)
check(read(LOCK).startswith(FIRST + OF_KODI + 'key ') and '\nphone' not in read(LOCK), 'leaves: what is written: %r' % read(LOCK))
check(refused(mine.hello) == 'unknown' and refused(second.meet, secret) == 'closed', 'leaves: and nobody is in')
rescue.stop()
rescue = Rescue()
late = Line(rescue.path)
knock(late, hello)
check(rescue.ended() == 1, 'leaves: there is nobody to answer any more')

# ------------------------------------------------------------------------------- two at once
rescue = Rescue(KEY)
line = Line(rescue.path)
came = {}


def try_in(n):
    phone = Phone(line, 'Phone %d' % n)
    try:
        came[n] = comes(phone, secret)
    except Refused as e:
        came[n] = str(e)


both = [threading.Thread(target=try_in, args=(n,)) for n in range(6)]
for one in both:
    one.start()
for one in both:
    one.join()
check(sorted(map(str, came.values())) == ['0'] + ['closed'] * 5, 'two: six at once: %s' % came)
check(read(LOCK).count('\nphone ') == 1, 'two: what is written: %r' % read(LOCK))
rescue.stop()

# ------------------------------------------------------------------------------- when it ends
rescue = Rescue(KEY, until=1000)
late = Line(rescue.path)
knock(late, b'\x02' + bytes(48))
check(rescue.ended() == 1, 'ended: a key of before: %s' % rescue.p.poll())
late.take(1, 2)
check(late.closed and not late.got, 'ended: the porter that waits')
rescue = Rescue(KEY, until=1003)
mine = Phone(Line(rescue.path), 'My phone')
check(comes(mine, secret) == 0, 'ended: in before the time is over')
mine.hello()
mine.listen()
news(mine, 'rescue')
state(up=1003, started=940)
why = None
end = time.monotonic() + 8
while time.monotonic() < end:
    told = mine.told(1)
    if told is False:
        break
    why = (told or {}).get('bye', why)
check(why == 'ended' and rescue.ended() == 0, 'ended: with the phone there it is told so: %s, %s' % (why, rescue.p.poll()))
state(started=940)
rescue = Rescue(KEY, until=1003)
mine = Phone(Line(rescue.path), 'My phone')
mine.meet(secret)
state(up=1003, started=940)
said = refused(mine.compare)
check(said in ('taken', 'form', 'closed', 'session') and (said != 'taken' or mine.wait_in(2) is None) and read(LOCK) == KEY, 'ended: while it came in: %s %s' % (said, mine.state))
rescue.ended()
state(started=940)

# ------------------------------------------------------------------------------- a file that is not a key
someone = PHONE.split('\n', 1)[1]
for what, lock in (('nothing', ''), ('only its first line', FIRST), ('a short key', FIRST + 'key %s\n' % letters[:-1]), ('one with no end', FIRST + 'key ' + letters),
                   ('the same letter', FIRST + 'key %s\n' % ('A' * 22)), ('another first line', 'hades-key 2\nkey %s\n' % letters), ('no phone', FIRST + OF_KODI + 'key %s\n' % ('ab' * 32)),
                   ('one that is a guest', PHONE.replace(' 0 1 1 ', ' 1 1 1 ')), ('one that administers', PHONE.replace(' 0 1 1 ', ' 4 1 1 ')),
                   ('two phones', PHONE + 'phone %s 0 1 1 Another\n' % ('ef' * 32)), ('the phones of Kodi', someone), ('a long one', PHONE + '#' * 5000 + '\n')):
    rescue = Rescue(lock)
    late = Line(rescue.path)
    knock(late, b'\x02' + bytes(48))
    check(rescue.ended() == 1 and read(LOCK) == lock, 'bad: %s: %s' % (what, rescue.p.poll()))
rescue = Rescue(PHONE)
check(rescue.ended(1) is None, 'bad: what is well is taken as bad')
rescue.stop()

# ------------------------------------------------------------------------------- a phone that cannot be written down
rescue = Rescue(KEY, readonly=True)
mine = Phone(Line(rescue.path), 'My phone')
try:
    came = comes(mine, secret, 3)
except Refused:
    came = None
check(came is None and rescue.ended() == 1 and read(LOCK) == KEY, 'write: it is told that it is in: %s, %s' % (came, rescue.p.poll()))
rescue = Rescue()
mine = Phone(Line(rescue.path), 'My phone')
check(comes(mine, secret) == 0, 'write: and the next time it is in')
check(rescue.ended(12) == 0, 'end: when nobody is there: %s' % rescue.p.poll())

said = open(os.path.join(work, 'rescue.log'), errors='replace').read()
check(letters not in said, 'log: the key is in it')
check('Sanitizer' not in said and 'runtime error' not in said, 'a sanitizer: ' + said[-900:])
ends()
