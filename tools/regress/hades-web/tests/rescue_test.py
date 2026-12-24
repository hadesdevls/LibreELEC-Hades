# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Who answers the page for a phone while Kodi does not: the program (xbmc/network/hadesweb/rescue of Kodi) with the
# phones that Kodi's service let in, and what it can have done to the system (packages/mediacenter/hades-web/scripts/
# rescue-do), with stand-ins of the programs that it runs. That nothing but its list is carried out, whatever a phone
# may do and sends; who may what; two phones at once; what it says of Kodi and of the screens; how it begins and ends; and the
# door that Kodi and it have between them.
# Usage: rescue_test.py <phone_stand_in> <hades-rescue, test build> <rescue-do> <busybox of the image> <work folder>
import atexit
import json
import os
import random
import signal
import socket
import struct
import subprocess
import sys
import threading
import time

import phone as P
from phone import Kodi, Line, Phone, Refused

stand_in, program, script, busybox, work = sys.argv[1:6]
root = os.path.join(work, 'root')
failed = checks = 0


def check(good, what):
    global failed, checks
    checks += 1
    if not good:
        failed += 1
        print('FAIL: ' + what, flush=True)


def put(path, text, mode=0o644):
    path = root + path
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(text if isinstance(text, bytes) else text.encode())
    os.chmod(path, mode)


def let_in(kodi, way, level, name):
    p = Phone(way, name)
    p.meet(kodi.window())
    p.compare()
    serial = kodi.expect('ask').split()[0]
    check(p.told() == {'asked': True}, 'in: %s is asked about' % name)
    kodi.do('answer %s %d' % (serial, level))
    check(p.wait_in() == level, 'in: %s' % name)
    return p


# ------------------------------------------------------------------------------- the phones, as Kodi lets them in
kodi = Kodi(stand_in, os.path.join(work, 'kodi.sock'))
line = Line(kodi.path)
phones = {level: let_in(kodi, line, level, 'Level %d' % level) for level in (1, 2, 3, 4)}
secret = os.urandom(32)
check(kodi.ask('key lamps123 %s off,suspend,pause,play,toggle,stop,home,mute,louder,softer,moment-2 Lamps' % secret.hex(), 'made') is not None, 'in: a key')
kept = kodi.ask('phones', 'phones').split(' ', 1)[1].replace('|', '\n')
kodi.quit()
os.makedirs(os.path.join(work, 'given'))


# ------------------------------------------------------------------------------- what it asks the system for
class System:
    """In the place of hades-rescue-do.socket: the words that come, and what each one is answered"""

    def __init__(self):
        path = root + '/run/hades-rescue/do.sock'
        os.makedirs(os.path.dirname(path), exist_ok=True)
        self.s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.s.bind(path)
        self.s.listen(8)
        self.path, self.words, self.says, self.wait = path, [], {}, 0
        threading.Thread(target=self.reads, daemon=True).start()

    def reads(self):
        while True:
            try:
                c, _ = self.s.accept()
            except OSError:
                return
            threading.Thread(target=self.one, args=(c,), daemon=True).start()

    def one(self, c):
        got = b''
        while not got.endswith(b'\n'):
            more = c.recv(1000)
            if not more:
                break
            got += more
        word = got.decode()
        self.words.append(word)
        time.sleep(self.wait)
        try:
            c.sendall(self.says.get(word, b'ok\n'))
        except OSError:
            pass
        c.close()

    def took(self):
        out, self.words[:] = list(self.words), []
        return out


class Rescue:
    """The program, started as systemd starts it: its socket as descriptor 3"""

    def __init__(self, text=kept):
        self.path = os.path.join(work, 'rescue.sock')
        if os.path.exists(self.path):
            os.unlink(self.path)
        self.s = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        self.s.bind(self.path)
        self.s.listen(8)
        with open(os.path.join(work, 'given/phones'), 'w') as f:
            f.write(text)
        code = ('import os,sys; os.dup2(%d, 3); os.set_inheritable(3, True); os.environ["LISTEN_FDS"]="1"; '
                'os.execv(sys.argv[1], sys.argv[1:])' % self.s.fileno())
        self.log = open(os.path.join(work, 'rescue.log'), 'ab')
        self.p = subprocess.Popen([sys.executable, '-c', code, program], pass_fds=[self.s.fileno()], stderr=self.log,
                                  env=dict(os.environ, HADES_RESCUE_ROOT=root, CREDENTIALS_DIRECTORY=os.path.join(work, 'given')))
        atexit.register(self.p.kill)  # (one that does not end by itself does not stay after the test)

    def ended(self, seconds=5):
        try:
            return self.p.wait(seconds)
        except subprocess.TimeoutExpired:
            return None


def state(running=True, up=1000, started=None, failed_=None):
    put('/sys/fs/cgroup/system.slice/kodi.service/cgroup.events', 'populated %d\nfrozen 0\n' % running)
    put('/proc/uptime', '%d.55 100.00\n' % up)
    for name, value in (('start', started), ('count', failed_)):
        path = '/run/kodi-failed-notice.' + name
        if value is None:
            if os.path.exists(root + path):
                os.unlink(root + path)
        else:
            put(path, '%d\n' % value)


def edid(name):
    out = bytearray(b'\0\xff\xff\xff\xff\xff\xff\0' + bytes(120))
    out[54:72] = b'\0\0\0\xfc\0' + name.ljust(13)[:13]
    return bytes(out)


def output(name, status, enabled, dpms, data=b''):
    for what, value in (('status', status), ('enabled', enabled), ('dpms', dpms)):
        put('/sys/class/drm/%s/%s' % (name, what), value + '\n')
    put('/sys/class/drm/%s/edid' % name, data)


def news(p, name, wanted=lambda v: True, seconds=6):
    """What it is told of that section, once it is what is wanted"""
    end = time.monotonic() + seconds
    while not (name in p.state and wanted(p.state[name])) and time.monotonic() < end:
        if p.told(1) is False:
            break
    return p.state.get(name)


system = System()
state(started=940)
output('card0-HDMI-A-1', 'connected', 'enabled', 'On', edid(b'LG "TV"\\\x01\n'))
output('card0-DP-2', 'connected', 'disabled', 'Off', b'\0' * 256)
output('card1-HDMI-A-2', 'disconnected', 'enabled', 'Off')
output('card1-Writeback-1', 'unknown', 'disabled', 'Off')
put('/sys/class/drm/version', 'drm 1.1.0\n')
rescue = Rescue()
line = Line(rescue.path)
for p in phones.values():
    p.way = line
    p.hello()
admin, picture, remote, guest = (phones[n] for n in (4, 3, 2, 1))

# ------------------------------------------------------------------------------- who gets in
stranger = Phone(line)
stranger.kodi = admin.kodi
for what, f, why in (('a phone that Kodi did not let in', stranger.hello, 'unknown'), ('one that wants to be, with the address', stranger.meet, 'closed'),
                     ('one that wants to be, with a code', lambda: stranger.meet(os.urandom(16)), 'closed')):
    try:
        f()
        check(False, 'in: %s is taken' % what)
    except Refused as e:
        check(str(e) == why, 'in: %s: %s' % (what, e))

# ------------------------------------------------------------------------------- what it says of Kodi and of the screens
guest.listen()
check(news(guest, 'rescue') == {'state': 'silent'}, 'state: a Kodi that runs and does not answer: %s' % guest.state)
guest.told(1.5)
check('pc' not in guest.state and set(guest.state) <= {'rescue', 'me', 'asked', 'in'}, 'told: a guest gets %s' % sorted(guest.state))
for what, args, wanted in (('starts', dict(started=980), {'state': 'starting'}), ('stops at every start', dict(running=False, started=990, failed_=4), {'state': 'failing', 'n': 4}),
                           ('started again after that', dict(started=998, failed_=4), {'state': 'failing', 'n': 4}),
                           ('ended just now', dict(running=False, started=100), {'state': 'starting'})):
    state(**args)
    got = news(guest, 'rescue', lambda v: v == wanted)
    check(got == wanted, 'state: a Kodi that %s: %s' % (what, got))
state(running=False, started=100)
check(news(guest, 'rescue', lambda v: v == {'state': 'stopped'}, 20) == {'state': 'stopped'}, 'state: a Kodi that does not run')
state(started=940)
remote.hello()  # (one that does not listen is not waited for all that time)
said = json.loads(remote.order(187))
check(said == {'displays': [{'out': 'DP-2', 'name': '', 'on': True, 'used': False, 'sleeps': False},
                            {'out': 'HDMI-A-1', 'name': 'LG "TV"\\', 'on': True, 'used': True, 'sleeps': False},
                            {'out': 'HDMI-A-2', 'name': '', 'on': False, 'used': True, 'sleeps': True}]}, 'screens: %s' % said)
check(guest.order(187) == 'level', 'screens: for a guest')

# ------------------------------------------------------------------------------- nothing but its list, whoever asks
system.says['log wrong\n'] = system.says['log all\n'] = b'ok\nwhat went wrong\n'
system.says['part 1\n'] = b'ok\nabc'
LIST = {4: {87: 'safe\n', 105: 'restart\n', 161: 'log all\n', 162: 'report\n', 163: 'part 1\n', 187: None, 192: 'kodi\n', 193: 'clean\n'},
        3: {87: 'safe\n', 187: None, 192: 'kodi\n'}, 2: {187: None, 192: 'kodi\n'}, 1: {}}
for level, p in phones.items():
    wrong = []
    if p is not guest:
        time.sleep(1.1)
        p.hello()
    for code in range(1, 256):
        if code in (0xF0, 0xF1, 65, 66):
            continue
        try:
            said = p.order(code, 1 if code in P.NUMBERS else 'x' if code in P.TEXTS else ('a.b', 'x') if code in P.NAMED else None)
        except Refused as e:
            said = str(e)
        if code == 162:
            time.sleep(0.3)
        words, mine = system.took(), LIST[level].get(code, 'none')
        good = words == [mine] and (isinstance(said, bytes) and said if code in (161, 163) else said == 'done') if mine not in (None, 'none') else \
            not words and (isinstance(said, bytes) and said if mine is None else said in ('level', 'form', 'nothing'))
        if not good:
            wrong.append((code, said, words))
    check(not wrong, 'list: with level %d: %s' % (level, wrong))
for code, number, word in ((87, 0, None), (87, 2, None), (105, 2, None), (193, 0, 'kodi\n'), (161, 0, 'log wrong\n')):
    said, words = admin.order(code, number), system.took()
    check(words == ([word] if word else []) and (said == 'nothing') == (word is None), 'list: %d with %d: %s %s' % (code, number, said, words))
for code, number in ((87, 3), (87, -1), (105, 0), (163, -1), (163, 4097), (193, 2)):
    try:
        said = admin.order(code, number)
    except Refused as e:
        said = str(e)
    check(said in ('form', 'not') and not system.took(), 'list: %d with %d is taken: %s' % (code, number, said))
for action in ('off', 'suspend', 'pause', 'play', 'toggle', 'stop', 'home', 'mute', 'louder', 'softer', 'moment-2'):
    said = line.say(P.act('lamps123', secret, action))
    check(said in ('nothing', 'level') and not system.took(), 'list: a key for home automation, %s: %s' % (action, said))
check(line.say(P.act('lamps123', os.urandom(32), 'off')) == 'no', 'list: a key that is not one')
check(news(guest, 'rescue', lambda v: v.get('safe')) == {'state': 'silent', 'safe': True}, 'state: that the safe picture was asked for')

# ------------------------------------------------------------------------------- what the system answers, or does not
admin.listen()
check(admin.order(161, 1) == b'what went wrong\n', 'log: %r' % admin.order(161, 1))
big = os.urandom(1 << 20)
system.says['part 7\n'] = b'ok\n' + big
check(admin.order(163, 7) == big, 'report: a piece of 1 MiB')
system.says['part 7\n'] = b'ok\n' + big + b'x'
check(admin.order(163, 7) == 'nothing', 'report: a piece that is longer')
for said in (b'no\n', b'', b'ok', b'ok\n', b'yes\nx'):
    system.says['log all\n'] = said
    check(admin.order(161, 1) == 'nothing', 'log: the system says %r' % said)
for said, wanted in ((b'ok\t12\t3000\thades-report "1".zip\n', {'state': 'ready', 'files': 12, 'bytes': 3000, 'part': 1 << 20, 'name': 'hades-report "1".zip'}),
                     (b'no 12\n', {'state': 'failed', 'why': 'room'}), (b'no 13\n', {'state': 'failed', 'why': 'memory'}),
                     (b'no 15\n', {'state': 'failed', 'why': 'busy'}), (b'no\n', {'state': 'failed', 'why': 'other'}), (b'', {'state': 'failed', 'why': 'other'}),
                     (b'ok\t1,"x":2\t3\tz\n', {'state': 'failed', 'why': 'other'}), (b'ok\t1\t-3\tz\n', {'state': 'failed', 'why': 'other'})):
    system.says['report\n'] = said
    system.wait = 2.5
    check(admin.order(162) == 'done' and news(admin, 'pc', lambda v: v['report']['state'] == 'making')['report']['state'] == 'making',
          'report: that it is being made (%r)' % said)
    got = news(admin, 'pc', lambda v: v['report']['state'] != 'making')
    check(got == {'report': wanted}, 'report: the system says %r: %s' % (said, got))
system.wait = 0
for said in (b'no\n', b'', b'ok', b'ok\nmore\n'):
    system.says['kodi\n'] = said
    check(remote.order(192) == 'nothing', 'words: Kodi again, and the system says %r' % said)
system.says.pop('kodi\n')
system.took()

# ------------------------------------------------------------------------------- two at once
system.says['log all\n'] = b'ok\nslow\n'
system.wait = 1.5
said = {}
remote.hello()
first = threading.Thread(target=lambda: said.update(first=admin.order(161, 1)))
first.start()
time.sleep(0.5)
begun = time.monotonic()
said['second'] = remote.order(192)
check(said['second'] == 'busy' and time.monotonic() - begun < 1, 'two: another one while the first waits: %s' % said)
check(isinstance(remote.order(187), bytes), 'two: what does not go to the system goes on')
first.join()
check(said['first'] == b'slow\n' and system.took() == ['log all\n'], 'two: the first one: %s' % said)
system.wait = 0
check(remote.order(192) == 'done', 'two: and then it is taken')
system.s.close()
os.unlink(system.path)
check(remote.order(192) == 'nothing' and admin.order(161, 1) == 'nothing', 'nobody: the system does not answer')

# ------------------------------------------------------------------------------- noise, and a porter that comes again
random.seed(7)
hello = admin.hello_box()
for i in range(4000):
    box = bytearray(random.choice((hello, admin.seal(5, b'\xC0'), os.urandom(random.randrange(0, 300)))))
    for _ in range(random.randrange(4)):
        if box:
            box[random.randrange(len(box))] = random.randrange(256)
    line.s.send(struct.pack('<BI', random.randrange(6), 1 << 20 | i) + bytes(box[:random.randrange(len(box) + 1)] if i % 3 else box))
check(rescue.p.poll() is None, 'noise: it ended')
line.s.close()
line = Line(rescue.path)
for p in phones.values():
    p.way = line
time.sleep(4.1)
remote.hello()
picture.hello()
check(isinstance(remote.order(187), bytes), 'noise: and after it')

# ------------------------------------------------------------------------------- how it ends, and begins
check(picture.order(0xF1) == 'done' and open(os.path.join(work, 'given/phones')).read() == kept, 'end: a phone that leaves here is left in the list of Kodi')
remote.listen()
end = time.monotonic() + 9
while time.monotonic() < end:
    remote.told(1)
check(rescue.p.poll() is None, 'end: while somebody listens')
other = Rescue()
time.sleep(1)
other.p.send_signal(signal.SIGTERM)
check(other.ended(2) == 0, 'end: at once, when the system says so: %s' % other.p.poll())
remote.stream.close()
check(rescue.ended(12) == 0, 'end: when nobody does: %s' % rescue.p.poll())
for what, text in (('no phones', ''), ('a file that is not whole', kept[:-9]), ('a file of a Kodi that let nobody in', '')):
    rescue = Rescue(text)
    late = Line(rescue.path)
    late.send(1, hello)
    check(rescue.ended() == 1, 'begin: with %s: %s' % (what, rescue.p.poll()))
    late.take(1, 2)
    check(late.closed and not late.got, 'begin: the porter that waits, with %s' % what)

# ------------------------------------------------------------------------------- the door of Kodi's service
kodi = Kodi(stand_in, os.path.join(work, 'kodi.sock'), os.path.join(work, 'given/phones'))
with open(os.path.join(work, 'given/phones'), 'w') as f:
    f.write(kept)
kodi.do('off')
kodi.lines[:] = []
kodi.do('later 1500 ' + os.path.join(work, 'given/phones'))
check(not os.path.exists(kodi.path), 'door: Kodi is there before its time')
check(kodi.expect('door', 3) is not None and os.path.exists(kodi.path), 'door: Kodi comes to it')
kodi.do('off')
check(not os.path.exists(kodi.path), 'door: Kodi leaves it when it ends')
kodi.do('later 600000 ' + os.path.join(work, 'given/phones'))
check(not os.path.exists(kodi.path), 'door: much before its time')
kodi.do('come')
check(kodi.expect('door', 2) is not None and os.path.exists(kodi.path), 'door: Kodi comes when somebody at the TV wants a phone in')
line = Line(kodi.path)
admin.way = line
admin.hello()
admin.listen()
admin.told()
kodi.do('freeze')
time.sleep(17)
check(not line.closed and admin.order('up') == 'done', 'stuck: before its time')
end = time.monotonic() + 8
while not line.closed and time.monotonic() < end:
    time.sleep(0.1)
check(line.closed and not os.path.exists(kodi.path), 'stuck: a Kodi that does not move leaves the door')
kodi.lines[:] = []
kodi.do('thaw')
check(kodi.expect('door', 3) is not None and os.path.exists(kodi.path), 'stuck: one that moves again is back')
line = Line(kodi.path)
admin.way = line
check(admin.order('up') == 'done', 'stuck: and the phones go on where they were')
check(kodi.quit() == 0 and not os.path.exists(kodi.path), 'door: how Kodi ends')

# ------------------------------------------------------------------------------- the words, with the system in a folder
text = open(script).read()
for name in ('/run/hades-rescue', '/usr/lib/hades-diag', '/usr/lib/kodi', '/storage'):
    check(name in text, 'words: %s is not in rescue-do' % name)
    text = text.replace(name, root + name)
put('/rescue-do', text)
RAN = root + '/ran'
for name, does in (('systemctl', 'case "$*" in "stop kodi.service") [ -e %s/ends ] && sh %s/usr/lib/kodi/kodi-safe-mode ;; esac; true' % (root, root)),
                   ('journalctl', 'echo of the journal'), ('reboot', '')):
    put('/bin/' + name, '#!/bin/sh\necho "%s $*" >> %s\n%s\n' % (name, RAN, does), 0o755)
put('/usr/lib/hades-diag/redact.sh', 'sed s/secret/MARK/g')
put('/usr/lib/kodi/kodi-safe-mode', 'echo "safe-mode" >> %s; mv $HOME/.kodi $HOME/.kodi.FAILED' % RAN)
put('/storage/.kodi/temp/kodi.log', '2026-12-22 10:00:00.000 T:1     info <general>: secret one\n'
    '2026-12-22 10:00:00.000 T:1    error <general>: secret two\n')
zip_ = root + '/storage/logfiles/hades-report-1.zip'
put('/storage/logfiles/hades-report-1.zip', big + b'the end')
put('/usr/lib/hades-diag/report.sh', '[ "$*" = now ] || exit 2\nprintf "%s\\t5\\t%d\\n"' % (zip_, len(big) + 7))


# (the shell and the programs of the image, and none of this machine)
os.makedirs(root + '/bb')
for name in subprocess.run([busybox, '--list'], stdout=subprocess.PIPE, text=True, check=True).stdout.split():
    os.symlink(os.path.abspath(busybox), root + '/bb/' + name)


def word(line_, raw_=False):
    if os.path.exists(RAN):
        os.unlink(RAN)
    r = subprocess.run([root + '/bb/sh', root + '/rescue-do'], input=line_ if raw_ else line_.encode() + b'\n', stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                       env={'PATH': root + '/bin:' + root + '/bb'}, timeout=20)
    ran = open(RAN).read().split('\n')[:-1] if os.path.exists(RAN) else []
    return r.stdout, ran


AGAIN = ['systemctl reset-failed kodi.service', 'systemctl --no-block restart kodi.service']
got = word('kodi')
check(got == (b'ok\n', AGAIN), 'words: kodi: %s' % (got,))
got = word('restart')
check(got == (b'ok\n', ['systemctl --no-block reboot']), 'words: restart: %s' % (got,))
os.unlink(RAN)
goes = subprocess.Popen([root + '/bb/sh', root + '/rescue-do'], stdin=subprocess.PIPE, stdout=subprocess.PIPE, env={'PATH': root + '/bin:' + root + '/bb'})
goes.stdin.write(b'restart\n')
goes.stdin.close()
check(goes.stdout.read() == b'ok\n' and not os.path.exists(RAN), 'words: restart, before the answer is there')
check(goes.wait(20) == 0 and os.path.exists(RAN), 'words: restart, after it')
got = word('safe')
check(got == (b'ok\n', AGAIN) and os.path.exists(root + '/run/hades-rescue/safe'), 'words: safe: %s' % (got,))
got = word('log all')
check(got[0].startswith(b'ok\n') and got[0].count(b'MARK') == 2 and b'secret' not in got[0], 'words: log all: %s' % (got,))
got = word('log wrong')
check(got[0].startswith(b'ok\nof the journal\n') and got[0].count(b'MARK') == 1 and b'secret' not in got[0] and b' info ' not in got[0], 'words: log wrong: %s' % (got,))
check(word('part 0') == (b'no\n', []), 'words: a piece with no report')
got = word('report')
check(got == (b'ok\t5\t%d\thades-report-1.zip\n' % (len(big) + 7), []), 'words: report: %s' % (got,))
check(word('part 0')[0] == b'ok\n' + big and word('part 1')[0] == b'ok\nthe end' and word('part 2')[0] == b'ok\n', 'words: the pieces')
check(os.stat(root + '/run/hades-rescue/report').st_mode & 0o77 == 0, 'words: where the report is, for others')
for bad in ('', 'KODI', 'kodi ', ' kodi', 'kodi x', 'kodi;reboot', 'log', 'log wrong x', 'log $(reboot)', 'part', 'part ', 'part -1', 'part 1x', 'part 1 2', 'part 12345',
            'part ../..', 'part *', 'safe\\', 'clean now', '`reboot`', '$(reboot)', 'off', 'x' * 100000):
    got = word(bad)
    check(got == (b'no\n', []), 'words: %.20r does something: %s' % (bad, got))
check(word(b'\0kodi\0;reboot\n', True)[1] in ([], AGAIN), 'words: what is not text')
check(word(b'kodi', True)[1] == [], 'words: a line that is not whole')
put('/usr/lib/hades-diag/redact.sh', 'cat; exit 1')
check(word('log all') == (b'no\n', []) and word('log wrong')[0] == b'no\n', 'words: the log with a filter that fails')
os.unlink(root + '/usr/lib/hades-diag/redact.sh')
check(word('log all') == (b'no\n', []), 'words: the log with no filter')
check(not [x for x in os.listdir(root + '/run/hades-rescue') if x.startswith('log')], 'words: a log is left behind')
for does, said in (('exit 12', b'no 12\n'), ('exit 10', b'no 10\n'), ('printf "/etc/shadow\\t1\\t1\\n"', b'no\n'), ('printf "%s\\t5\\t9\\n"' % (zip_ + 'x'), b'no\n')):
    put('/usr/lib/hades-diag/report.sh', does)
    check(word('report')[0] == said, 'words: report.sh does %s' % does)
put('/ends', '')
got = word('clean')
check(got == (b'ok\n', ['systemctl stop kodi.service', 'safe-mode']) and open(root + '/storage/.config/boot.status').read() == 'SAFE\n', 'words: clean: %s' % (got,))
got = word('clean')
check(got == (b'no\n', []), 'words: clean, when it is so already: %s' % (got,))
os.rename(root + '/storage/.kodi.FAILED', root + '/storage/.kodi')
os.unlink(root + '/ends')
got = word('clean')
check(got == (b'ok\n', ['systemctl stop kodi.service', 'safe-mode']), 'words: clean, with a Kodi that did not run: %s' % (got,))

said = open(os.path.join(work, 'rescue.log'), errors='replace').read()
check('Sanitizer' not in said and 'runtime error' not in said, 'a sanitizer: ' + said[-900:])
print(('PASSED' if not failed else 'FAILED') + ': %d failed of %d checks' % (failed, checks))
sys.exit(failed != 0)
