#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
"""The screens of the installer of the image (/usr/bin/installer and hades-installer-screen), all of them, as a person goes
through them: the functions of the installer itself, in the shell of the image, on a console of its own (a pseudo terminal),
with a program that takes the scenes in the place of hades-picture, a list of made up disks in the place of hades-beside,
and steps that write nothing in the place of the ones that install. No disk of this computer is looked at.

 - every way through the installer: each screen and what comes after each of its answers; that Enter alone never erases,
   removes or installs anything; that the disk is there on every screen with its model, its size, its serial number, how
   it is connected and what it holds, and the systems of it in the title of the first question
 - the lists of disks: first the ones with nothing on them, then those with data or that could not be read, and those that have
   a system at the end, which say so in the colour of a warning; and which row is chosen when the list opens: a disk that is
   known to be empty, or "back". The same drawn, in the windows of the language of the person and in the ones in English,
   where the installation is on a whole disk, beside another system, and where one is removed; for each kind of disk, alone
   and with others, where nothing is known of them, and where the drive that the installer runs from is among them
 - that a key held down answers one screen and no more, that Esc goes back, and that keys of the screen before are lost
 - where nothing can be drawn, or the program that draws ends in the middle: the same question in a window of whiptail, in
   the language of the person where the console can write it, or in English, word by word as it was before there were
   screens; and an answer is never made up
 - the progress: whoever shows it is ended, or stopped without reading, at each step: the steps go on to their end, and
   what comes next is shown; how far it is, by what the disk took
 - every one of those screens drawn (screens-test), in every language of the kit and with the longest words, at 1920x1080,
   1024x768 and 1280x720: no text is cut
 - each of the changes of MUTANTS must fail a check

usage: installer_screens_test.py <tree> <kit> <screens-test> <busybox> <work folder> [<case>...]
The last line: installer screens: N checks passed, M failed
"""
import fcntl
import importlib.machinery
import importlib.util
import json
import os
import pty
import re
import select
import shutil
import signal
import struct
import subprocess
import sys
import termios
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from functools import partial

TREE, KIT, DRAWS, BUSYBOX, WORK = (os.path.abspath(p) for p in sys.argv[1:6])
ONLY = sys.argv[6:]
SCRIPTS = os.path.join(TREE, 'packages/tools/installer/scripts')
INSTALLER = open(os.path.join(SCRIPTS, 'installer'), encoding='utf-8').read()
SCREEN = open(os.path.join(SCRIPTS, 'hades-installer-screen'), encoding='utf-8').read()
LIBRARY = open(os.path.join(TREE, 'projects/Generic/filesystem/usr/lib/libreelec/hades_screen.py'), encoding='utf-8').read()
GB = 10 ** 9


def beside():
    '''hades-beside itself, for the kind that it gives to a disk'''
    d = os.path.join(WORK, 'beside')
    os.makedirs(d, exist_ok=True)
    for name, path in (('hades-beside', os.path.join(SCRIPTS, 'hades-beside')),
                       ('hades-installer-linux.py', os.path.join(TREE, 'tools/hades-installer-linux/LibreELEC-Hades-Installer.py'))):
        with open(path, 'rb') as f, open(os.path.join(d, name), 'wb') as g:
            g.write(f.read())
    loader = importlib.machinery.SourceFileLoader('hades_beside', os.path.join(d, 'hades-beside'))
    m = importlib.util.module_from_spec(importlib.util.spec_from_loader('hades_beside', loader))
    loader.exec_module(m)
    return m


def kinds_of(disks):
    '''the file of the kinds, as hades-beside writes it'''
    found = [{**d, 'path': k, 'refused': tuple(d['refused']) if d['refused'] else None} for k, d in disks.items()]
    return ''.join('|'.join(x) + '\n' for x in PROGRAM.kinds(found))


PROGRAM = None    # hades-beside
lock = threading.Lock()
counted = {}
drawn = {}        # every scene that was shown, for the drawing
windowed = set()  # what the windows of whiptail said


def check(case, what, ok, more=''):
    with lock:
        counted.setdefault(case, []).append(bool(ok))
        if ok:
            print(f'ok   {case}: {what}', flush=True)
        else:
            print(f'FAIL {case}: {what}: {more}', flush=True)
    return ok


def texts(lang):
    with open(os.path.join(KIT, 'texts', lang), encoding='utf-8') as f:
        return {int(line.split(' ', 1)[0]): line.rstrip('\n').split(' ', 1)[1] for line in f}


ENGLISH, SPANISH = texts('en_gb'), {**texts('en_gb'), **texts('es_es')}


# ------------------------------------------------------------------------------------------------------------ the disks

# (names that no computer that builds has: nothing here opens them, and nobody but root could)
NVME, SATA, USB, BOOT, LOCKED, BIG, FILMS = ('/dev/nvme7n1', '/dev/nvme8n1', '/dev/mmcblk7', '/dev/mmcblk8', '/dev/nvme6n1', '/dev/nvme5n1',
                                             '/dev/nvme4n1')
DISKS = {
    BOOT: {'model': 'Kingston DataTraveler 3.0', 'serial': 'E0D55EA574B7', 'size': 31 * GB, 'dark': 0, 'systems': ['LibreELEC Hades'],
           'link': 'usb', 'parts': [[1, GB, 'SYSTEM'], [2, 30 * GB, 'STORAGE']], 'refused': [35028]},
    NVME: {'model': 'Samsung SSD 980 PRO 2TB', 'serial': 'S6B0NL0W123456A', 'size': 2000398934016, 'dark': 0, 'systems': ['Windows'],
           'link': 'inside', 'parts': [[1, 105 * 10 ** 6, 'EFI'], [2, 16777216, ''], [3, 1999 * GB, 'Windows'], [4, 786 * 10 ** 6, 'NTFS']],
           'refused': None, 'state': 'no', 'why': [35137]},
    SATA: {'model': 'ATA Crucial CT1000MX500SSD1', 'serial': '2135E5C1A7B2', 'size': 1000204886016, 'dark': 0, 'systems': ['Ubuntu'],
           'link': 'inside', 'parts': [[1, 1100 * 10 ** 6, 'EFI'], [2, 480 * GB, 'ext4']], 'refused': None, 'state': 'free',
           'free': 519 * GB, 'beside': ['Ubuntu'], 'others': 2, 'map': [['kept', 1100 * 10 ** 6], ['kept', 480 * GB], ['gap', 519 * GB]]},
    USB: {'model': 'KIOXIA-EXCERIA SATA SSD', 'serial': '', 'size': 480103981056, 'dark': 0, 'systems': [], 'link': 'usb', 'parts': [],
          'refused': None, 'state': 'empty', 'why': [35139]},
    LOCKED: {'model': 'WDC WD10EZEX-08WN4A0', 'serial': 'WD-WCC6Y4XU1234', 'size': 1000204886016, 'dark': 2, 'systems': [], 'link': 'inside',
             'parts': [[1, 1000 * GB, 'BitLocker']], 'refused': None, 'state': 'no', 'why': [35023]},
    BIG: {'model': 'HGST HUH721212AL4200', 'serial': '8CKABCDE', 'size': 12000138625024, 'dark': 0, 'systems': [], 'link': 'inside', 'parts': [],
          'refused': [35031, 4096], 'state': 'no', 'why': [35140]},
    FILMS: {'model': 'ST2000DM008-2FR102', 'serial': 'ZFL3K9QX', 'size': 2000398934016, 'dark': 0, 'systems': [], 'link': 'inside',
            'parts': [[1, 2000 * GB, 'Films']], 'refused': None, 'state': 'full', 'why': [35138, '11 GB']},
}
EMPTY, WESTERN, SEAGATE, SAMSUNG, CRUCIAL = ('KIOXIA-EXCERIA SATA SSD    480 GB', 'WDC WD10EZEX-08WN4A0    1 TB', 'ST2000DM008-2FR102    2 TB',
                                             'Samsung SSD 980 PRO 2TB    2 TB', 'Crucial CT1000MX500SSD1    1 TB')


def shown_of(path, t):
    '''what every screen with that disk has to say of it'''
    d = DISKS[path]
    size = {2000398934016: '2 TB', 1000204886016: '1 TB', 480103981056: '480 GB', 31 * GB: '31 GB', 12000138625024: '12 TB'}[d['size']]
    link = t[{'inside': 35015, 'usb': 35016, 'card': 35017}[d['link']]]
    return [d['model'].removeprefix('ATA '), size, t[35013].replace('{0}', d['serial']) if d['serial'] else t[35014], link]


# ------------------------------------------------------------------------------------------------------------ the world

PICTURE = r'''#!/usr/bin/python3 -ISB
import json, os, signal, sys, time
W = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
def tell(**x):
    with open(W + '/scenes', 'a') as f:
        f.write(json.dumps({'at': time.monotonic(), 'pid': os.getpid(), **x}) + '\n')
how = open(W + '/picture').read().split()          # never | dies <n> | stops <n> | well
if sys.argv[1:] != ['screen', '-'] or how[0] == 'never':
    tell(ran=sys.argv[1:])
    sys.exit(1 if how[0] == 'never' else 0)
n, scene = 0, []
for line in sys.stdin:
    if line.startswith('end '):
        tell(end=line.split()[1:])
        sys.exit(0)
    if line != 'show\n':
        scene.append(line.rstrip('\n').split('\t'))
        continue
    n += 1
    tell(scene=scene)
    scene = []
    if n == 1:
        print('up', flush=True)
    if how[0] == 'dies' and n >= int(how[1]):
        os._exit(9)
    if how[0] == 'stops' and n >= int(how[1]):
        os.kill(os.getpid(), signal.SIGSTOP)
tell(end=['text', 'the end of the scenes'])
'''

WHIPTAIL = r'''#!/usr/bin/python3 -ISB
import json, os, sys, time
W = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
a = sys.argv[1:]
with open(W + '/scenes', 'a') as f:
    f.write(json.dumps({'at': time.monotonic(), 'window': a}) + '\n')
if '--gauge' in a:
    with open(W + '/gauge', 'a') as f:
        for line in sys.stdin:
            f.write(line)
            f.flush()
    sys.exit(0)
# (the answers of the windows: a status, and what is written; "DEFAULT": what is chosen when it opens)
try:
    left = json.load(open(W + '/answers'))
except OSError:
    left = []
status, said = left.pop(0) if left else (1, '')
json.dump(left, open(W + '/answers', 'w'))
sys.stderr.write(a[a.index('--default-item') + 1] if said == 'DEFAULT' else said)
sys.exit(status)
'''

BESIDE = r'''#!/usr/bin/python3 -ISB
import json, os, sys
W = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
disks = json.load(open(W + '/disks'))
does = json.load(open(W + '/beside'))
word, args = sys.argv[1], sys.argv[2:]
with open(W + '/ran', 'a') as f:
    f.write('beside ' + ' '.join(sys.argv[1:]) + '\n')
if word in ('list', 'serials'):
    # (no facts: of nothing; later: only the first time; those: of these alone)
    first = not os.path.exists(W + '/asked')
    open(W + '/asked', 'w').close()
    if args and not does.get('no facts') and (first or not does.get('later')):
        left = does.get('those', list(disks))
        json.dump([{'path': k, **v} for k, v in disks.items() if k in left], open(args[0], 'w'))
        with open(args[0] + '.kinds', 'w') as f:
            f.writelines(x for x in open(W + '/kinds') if x.split('|')[0] in left)
    for k, v in disks.items():
        if v['refused'] == [35028]:
            continue
        print(f"{k}|3|{v['state']}|{v['model']}" if word == 'list' else f"{k}|{v['serial']}|{v['model']}|{v['size']}")
    sys.exit(0)
status, said, text = does.get(word, (0, [], 'said of ' + word))
if said:
    open(os.environ['HADES_SAID'], 'w').write('\t'.join(map(str, said)) + '\n')
print(text)
sys.exit(status)
'''

SHELL = r'''
BACKTITLE=B PRODUCT_NAME="LibreELEC Hades" TMPDIR=@T@/tmp LOGFILE=@T@/tmp/install.log DIALOG_OPTIONS=
LOGBACKUP=@T@/flash/logs/20261223.log
IMAGE_KERNEL=KERNEL IMAGE_SYSTEM=SYSTEM
HADES_TAB=$(printf '\t')
export HADES_TMP="$TMPDIR" HADES_SAID="$TMPDIR/said" HADES_SCREEN_LIBRARY=@T@/lib
clear() { :; }
mount() { :; }
do_reboot() { echo reboot >> @T@/ran; exit 0; }
do_poweroff() { echo poweroff >> @T@/ran; exit 0; }
get_device_unmount() { DEVICES="$(cat @T@/offered)"; [ -n "$DEVICES" ]; }
parted() { :; }
hades_prepare_boot() { [ ! -e @T@/unready ]; }
hades_disk_id() {
  # (another disk in its place, once it was listed)
  if [ -e @T@/changed ] && [ -e "$TMPDIR/listed" ]; then echo 9:1; else echo 3:1; fi
  : > "$TMPDIR/listed"
}
hades_same_disk() { :; }
do_steps() { . @T@/steps; }
n=0
while [ $n -lt 40 ]; do n=$((n + 1)); @WHAT@; done
'''


class World:
    '''A computer that starts the installer: what is drawn, what is asked and what is done are written down.'''

    def __init__(self, name, case, lang='es_es', disks=DISKS, offered=(NVME, SATA, USB, LOCKED, BIG, FILMS), can=True, picture='well', beside=None,
                 steps=None, installer=None, screen=None, files=(), what='menu_main', answers=(), kit=KIT, size=(80, 25)):
        self.case, self.lang, self.size = case, lang, size
        self.t = {**ENGLISH, **texts(lang)}
        self.dir = os.path.join(WORK, re.sub(r'\W+', '-', name))
        shutil.rmtree(self.dir, ignore_errors=True)
        for d in ('bin', 'lib', 'tmp', 'flash', 'sys', 'efi'):
            os.makedirs(os.path.join(self.dir, d))
        for a in ('sh', 'cat', 'grep', 'sed', 'cut', 'head', 'tail', 'tr', 'echo', 'printf', 'rm', 'cp', 'mkdir', 'rmdir', 'dirname', 'date', 'sort',
                  'stat', 'sleep', 'pkill', 'kill', 'wc', 'sync', 'awk', 'usleep'):
            os.symlink(BUSYBOX, os.path.join(self.dir, 'bin', a))
        for n, text in (('hades-picture', PICTURE), ('whiptail', WHIPTAIL), ('beside', BESIDE), ('screen', screen or SCREEN)):
            self.put('bin/' + n, text, 0o755)
        self.put('lib/hades_screen.py', LIBRARY.replace("'/usr/bin/hades-picture'", repr(self.dir + '/bin/hades-picture'))
                 .replace("'/usr/share/hades-picture'", repr(kit)).replace("'/usr/lib/libreelec/functions'", repr(self.dir + '/functions'))
                 .replace("'/bin/sh'", repr(self.dir + '/bin/sh')))
        self.put('functions', f'screen_can() {{ {"true" if can else "false"}; }}\nscreen_lang() {{ echo {lang}; }}\n')
        self.put('picture', picture)
        self.put('disks', json.dumps(disks))
        self.put('kinds', kinds_of(disks))
        self.put('offered', ' '.join(offered))
        self.put('beside', json.dumps(beside or {}))
        self.put('answers', json.dumps(list(answers)))
        self.put('steps', steps or 'echo "$INSTALL_DEVICE $BACKUP_UNPACK" > "$TMPDIR/did"\nmsg_progress_install 1 "Get all partitions"\n: > "$TMPDIR/install_written"\nmsg_progress_install 60 "Kernel"\n'
                                   'msg_progress_install 80 "Setup"\necho done > "$TMPDIR/install_done"')
        self.put('scenes', '')
        self.put('ran', '')
        for f in files:
            self.put(f, 'x')
        for d in (*disks, *offered):
            q = os.path.join('sys', os.path.basename(d), 'queue')
            os.makedirs(os.path.join(self.dir, q), exist_ok=True)
            self.put(q + '/logical_block_size', '4096' if d == BIG else '512')
            self.put(os.path.join('sys', os.path.basename(d), 'size'), str(disks.get(d, {'size': GB})['size'] // 512))
        text = (installer or INSTALLER).split('# setup needed variables')[0]
        text = re.sub(r'(?m)^\[ -f /etc/installer\.conf \].*$', '', text)
        # (nothing that writes to a disk is left in it)
        a, b = '    # remove all partitions\n', '    # every step done\n    echo done > "$TMPDIR/install_done"\n'
        text = text[:text.index(a)] + '    do_steps\n' + text[text.index(b) + len(b):]
        a, b = '    msg_progress_install "1" "Preparing the free space', '    msg_progress_install "100" "Done"\n'
        text = text[:text.index(a)] + '    do_steps "$how" "$plan" "$mb"\n' + text[text.index(b) + len(b):]
        text = text.replace('/usr/lib/libreelec/hades-installer-screen', self.dir + '/bin/screen').replace('/usr/lib/libreelec/hades-beside', self.dir + '/bin/beside')
        text = text.replace('/sys/firmware/efi', self.dir + '/efi').replace('/sys/block', self.dir + '/sys').replace('/flash', self.dir + '/flash')
        for word in (' dd ', 'mkfs', 'mke2fs', 'mklabel', 'syslinux -i', '> $INSTALL_DEVICE'):
            assert word not in re.sub(r'(?m)^\s*#.*$', '', text), word
        text += SHELL.replace('@WHAT@', what).replace('@T@', self.dir)
        self.put('run.sh', text)
        self.pid = self.fd = None
        self.seen, self.said, self.entered = 0, b'', []

    def put(self, name, text, mode=0o644):
        path = os.path.join(self.dir, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'w', encoding='utf-8') as f:
            f.write(text)
        os.chmod(path, mode)

    def read(self, name):
        try:
            with open(os.path.join(self.dir, name), encoding='utf-8', errors='replace') as f:
                return f.read()
        except OSError:
            return ''

    def start(self):
        self.pid, self.fd = pty.fork()
        if not self.pid:
            fcntl.ioctl(0, termios.TIOCSWINSZ, struct.pack('4H', self.size[1], self.size[0], 0, 0))
            os.environ.clear()
            os.environ.update({'PATH': self.dir + '/bin', 'TERM': 'linux', 'LC_ALL': 'C.UTF-8'})
            os.execv(self.dir + '/bin/sh', ['sh', self.dir + '/run.sh'])
        return self

    def events(self):
        return [json.loads(x) for x in self.read('scenes').splitlines() if x.endswith('}')]

    def pump(self, seconds=0.0):
        until = time.monotonic() + seconds
        while True:
            left = max(0, until - time.monotonic())
            if select.select([self.fd], [], [], min(left, 0.05))[0]:
                try:
                    self.said += os.read(self.fd, 65536)
                except OSError:
                    return False
            if left <= 0:
                return True

    def next(self, seconds=20.0, kinds=('scene', 'window')):
        '''what the installer shows next: a Shown, or None'''
        until, there_is_more = time.monotonic() + seconds, True
        while time.monotonic() < until and there_is_more:
            there_is_more = self.pump(0.03)
            there = self.events()
            while self.seen < len(there):
                e = there[self.seen]
                self.seen += 1
                if 'scene' in e and 'scene' in kinds:
                    with lock:
                        drawn.setdefault(json.dumps(e['scene']), self.case)
                    return Shown(e['scene'], self)
                if 'window' in e and 'window' in kinds:
                    return Window(e['window'], self)
        return None

    def press(self, *keys, wait=0.6):
        time.sleep(wait)
        for k in keys:
            os.write(self.fd, {'enter': b'\r', 'down': b'\x1b[B', 'up': b'\x1b[A', 'esc': b'\x1b', 'end': b'\x1b[4~', 'tab': b'\t'}[k])
            time.sleep(0.02)

    def choose(self, scene, title):
        '''goes to the row of that title with the arrows, and presses Enter; the scenes in between are drawn too'''
        for _ in range(20):
            if scene is None or scene.chosen == title:
                break
            rows = [r for r, *_ in scene.rows()]
            above = rows.index(title) < rows.index(scene.chosen) if title in rows else ['more', 'up'] in scene.lines
            self.press('up' if above else 'down', wait=0.05)
            scene = self.next()
        if scene is None or scene.chosen != title:
            raise AssertionError(f'no row {title!r}: {scene and scene.lines}')
        self.entered.append(scene)
        self.press('enter')
        return self

    def end(self):
        if self.pid:
            try:
                os.killpg(self.pid, signal.SIGKILL)
            except OSError:
                pass
            for e in self.events():
                if 'pid' in e:
                    try:
                        with open(f"/proc/{e['pid']}/cmdline", 'rb') as f:
                            if self.dir.encode() in f.read():
                                os.kill(e['pid'], signal.SIGKILL)
                    except OSError:
                        pass
            os.close(self.fd)
            os.waitpid(self.pid, 0)
            self.pid = None

    def ran(self):
        return self.read('ran').splitlines()


class Shown:
    def __init__(self, lines, world):
        self.lines, self.w = lines, world
        self.head = {x[0]: x[1] for x in lines if x[0] in ('layout', 'lang')}
        self.title = next((x[1][1:] for x in lines if x[0] == 'title'), '')
        self.said = [x[1][1:] for x in lines if x[0] == 'line']
        self.chosen = next((r for r, on, _ in self.rows() if on), None)

    def cards(self):
        out = []
        for x in self.lines:
            if x[0] in ('card', 'more'):
                out.append([x])
            elif out and x[0] in ('cardtitle', 'cardline', 'cardwarning', 'bar', 'code'):
                out[-1].append(x)
        return out

    def rows(self):
        '''(title, whether it is chosen, its lines) of every card'''
        return [(c[1][1][1:], c[0][2] == 'on', [x[1][1:] for x in c[2:] if x[0] in ('cardline', 'cardwarning')]) for c in self.cards()
                if c[0][0] == 'card' and len(c) > 1 and c[1][0] == 'cardtitle']

    def warned(self):
        '''what is written in the colour of a warning: {title of its card: line}'''
        return {c[1][1][1:]: x[1][1:] for c in self.cards() for x in c if x[0] == 'cardwarning'}

    def icon(self, title):
        return next((c[0][1] for c in self.cards() if len(c) > 1 and c[1][1][1:] == title), None)

    def text(self):
        return '\n'.join('\t'.join(x) for x in self.lines)


class Window:
    '''a window of whiptail'''

    def __init__(self, args, world):
        windowed.add('\n'.join(args))
        self.args, self.w, self.title = args, world, args[args.index('--title') + 1] if '--title' in args else ''


def number(shown, *numbers):
    '''which of those texts is the title'''
    return next((n for n in numbers if shown is not None and shown.title == shown.w.t[n]), None)


# ------------------------------------------------------------------------------------------------------------ the ways

def holds(w, scene, path, *more):
    text = scene.text() if scene else ''
    return [x for x in [*shown_of(path, w.t), *more] if x not in text]


def whole(case, **k):
    '''"Install on a whole disk", to its end; k: the program and the installer of a mutation, and the language'''
    w = World(case, case, files=('flash/backup.zip',), **k).start()
    t = w.t
    try:
        s = w.next()
        check(case, 'the first screen, in the language of the person', number(s, 35000) and s.head['lang'] == w.lang and s.chosen == t[35001], s and s.text())
        check(case, 'the first screen has all that the menu of before had', [r for r, *_ in s.rows()] ==
              [t[n] for n in (35001, 35003, 35005, 35006, 35007, 35008, 35009)], s.rows())
        w.press('enter')
        s = w.next()
        rows = dict((r, x) for r, _, x in s.rows())
        check(case, 'the disks, four at once, and "back": first the one with nothing on it, which is chosen, and those with a system after the others',
              number(s, 35011) and s.chosen == EMPTY and ['more', 'down'] in s.lines and ['more', 'up'] not in s.lines and
              list(rows) == [EMPTY, WESTERN, SEAGATE, SAMSUNG, t[35010]], s.text())
        check(case, 'each disk with what tells it from another, and what it holds', not holds(w, s, NVME, t[35019].replace('{0}', 'Windows').replace('{1}', '4')) and
              not holds(w, s, USB, t[35018]) and not holds(w, s, LOCKED, t[35023]), s.text())
        check(case, 'the system of a disk is said in the colour of a warning, and nothing else is', s.warned() ==
              {SAMSUNG: t[35019].replace('{0}', 'Windows').replace('{1}', '4')}, s.warned())
        check(case, 'a disk of which nothing is known is not said to be empty', t[35023] in rows[WESTERN] and
              t[35018] not in rows[WESTERN], rows)
        check(case, 'the disks that are not offered, and why', any('Kingston' in x and t[35028] in x for x in s.said) and
              any('HGST' in x and t[35031].replace('{0}', '4096') in x for x in s.said), s.said)
        w.press('end')
        s = w.next()
        check(case, 'the last row is "back"', s.chosen == t[35010], s.text())
        w.press('up')
        s = w.next()
        check(case, 'and before it, the last of the disks with a system', s.chosen == CRUCIAL and not holds(w, s, SATA, t[35019].replace('{0}', 'Ubuntu').replace('{1}', '2')) and
              set(s.warned()) == {SAMSUNG, CRUCIAL}, s.text())
        w.choose(s, SAMSUNG)
        s = w.next()
        check(case, 'whether to restore the backup of the drive: "no" is chosen', number(s, 35033) and s.chosen == t[35035] and 'backup.zip' in s.text(), s and s.text())
        w.choose(s, t[35036])
        s = w.next()
        check(case, 'the first question names what would be lost, in its title', s.title == t[35037].replace('{0}', 'Windows') and t[35040] in s.said, s.text())
        check(case, '... the disk, and each partition of it', not holds(w, s, NVME, NVME, t[35042], t[35043].replace('{0}', '1').replace('{1}', '105 MB').replace('{2}', 'EFI'),
              t[35044].replace('{0}', '2').replace('{1}', '17 MB'), t[35043].replace('{0}', '4').replace('{1}', '786 MB').replace('{2}', 'NTFS')), s.text())
        check(case, '... and "back" is chosen', s.chosen == t[35010], s.chosen)
        w.choose(s, t[35041])
        s = w.next()
        check(case, 'the last question, with the disk again, and "no" is chosen', number(s, 35046) and not holds(w, s, NVME, NVME, t[35042]) and s.chosen == t[35048], s and s.text())
        check(case, '... and the one that erases has the sign of a warning', s.icon(t[35050]) == 'warn' and 'check' not in [x[1] for x in s.lines if x[0] == 'card'], s.text())
        check(case, 'nothing was begun before the last answer', not os.path.exists(w.dir + '/tmp/steps') and not os.path.exists(w.dir + '/tmp/install_written'))
        w.choose(s, t[35050])
        s = w.next()
        steps = [x for x in s.lines if x[0] == 'step']
        check(case, 'the progress: the disk, its steps, and how far it is', number(s, 35051) and t[35052] in s.said and not holds(w, s, NVME) and
              [x[2][1:] for x in steps] == [t[n] for n in (35053, 34720, 35055, 35057)] and any(x[0] == 'percent' for x in s.lines), s.text())
        while s and number(s, 35051):
            s = w.next()
        check(case, 'the end, with the disk', number(s, 35058) and t[35059] in s.said and not holds(w, s, NVME), s and s.text())
        check(case, 'it was installed on the disk that was chosen, with the backup', w.read('tmp/did') == NVME + ' 1\n', w.read('tmp/did'))
        w.choose(s, t[35008])
        w.pump(1.5)
        check(case, '"restart" restarts', w.ran()[-1] == 'reboot', w.ran())
        check(case, 'not once was a window of whiptail needed', not any('window' in e for e in w.events()), w.read('tmp/install.log')[-600:])
        check(case, 'the console has the same words under the drawing', t[35011] in w.said.decode('utf-8', 'replace') and 'Samsung' in w.said.decode('utf-8', 'replace'))
    finally:
        w.end()


def go(case, what, w, want, *answers):
    '''goes from the first screen of "what" on: each answer a row, or keys; the numbers of the titles that came'''
    came = []
    s = w.next()
    for a in answers:
        came.append(s)
        if s is None:
            break
        if isinstance(a, tuple):
            w.press(*a)
        else:
            w.choose(s, w.t[a] if isinstance(a, int) else a)
        s = w.next()
        while s is not None and number(s, 35051) and a != 'stay':
            s = w.next()
    came.append(s)
    # (a screen again with another row chosen is the same one)
    titles = [x.title if x else None for x in came]
    check(case, what, titles == [w.t[n] if isinstance(n, int) else n for n in want], titles)
    return came


def ways(case):
    '''every other way through the screens'''
    MIB_SIZES = '16000|16 GB|\n32000|32 GB|*\n64000|64 GB|\n128000|128 GB|\n519000|All of it (519 GB)|'
    free = {'sizes': (0, [], MIB_SIZES), 'confirm': (0, [35094, '32 GB'], 'planid\ntext of it'), 'has-entry': (1, [], ''),
            'finish': (0, [35101, 'F11'], 'done'), 'remove': (0, [], ''), 'make-room': (0, [35147, '11 GB'], 'room')}

    def state(path, name, **k):
        return {**DISKS, path: {**DISKS[path], 'state': name, **k}}

    BESIDE_STEPS = 'cp /dev/null "$TMPDIR/install_done.said"; msg_progress_install 12 "a"; echo done > "$TMPDIR/install_done"; printf "35101\\tF11\\n" > "$TMPDIR/install_done.said"'
    jobs = []

    def one(name, **k):
        def deco(f):
            def run():
                w = World(f'{case}-{name}', case, **k).start()
                try:
                    f(w, partial(go, case, name, w))
                except (AssertionError, IndexError, AttributeError, TypeError) as e:
                    check(case, name, False, f'{type(e).__name__}: {e}: {w.said[-300:]!r}')
                finally:
                    w.end()
            jobs.append(run)
            return f
        return deco

    @one('back from every screen of the whole disk leaves nothing done')
    def _(w, go):
        t = w.t
        s = w.next(); w.press('enter'); s = w.next(); w.press('esc'); s = w.next()
        check(case, 'Esc goes back from the disks', number(s, 35000), s and s.title)
        w.press('enter'); s = w.next(); w.choose(s, SAMSUNG); s = w.next()
        check(case, 'the first question', s.title == t[35037].replace('{0}', 'Windows'), s.title)
        w.press('enter'); s = w.next()
        check(case, 'Enter alone does not erase: it goes back', number(s, 35000), s and s.title)
        w.press('enter'); s = w.next(); w.choose(s, SAMSUNG); s = w.next(); w.choose(s, t[35041]); s = w.next()
        w.press('enter'); s = w.next()
        check(case, '... nor at the last question', number(s, 35000) and not os.path.exists(w.dir + '/tmp/steps'), s and s.title)
        w.press('enter'); s = w.next(); w.choose(s, SAMSUNG); s = w.next(); w.choose(s, t[35041]); s = w.next(); w.press('esc'); s = w.next()
        check(case, '... and Esc is no', number(s, 35000) and not os.path.exists(w.dir + '/tmp/steps'), s and s.title)
        w.press('esc')
        check(case, 'Esc does nothing on the first screen', w.next(1.2) is None)

    @one('no disk to install on', offered=())
    def _(w, go):
        go([35000, 35075, 35000], 35001, 35010)

    @one('the disk was changed while the list was there', files=('changed',), offered=(NVME,))
    def _(w, go):
        s = go([35000, 35011, 35077, 35000], 35001, SAMSUNG, 35010)
        check(case, '... and it says so', w.t[35064] in s[2].said and w.t[35070] in s[2].said, s[2].text())

    @one('a drive without its boot menus', files=('unready',))
    def _(w, go):
        go([35000, 35011, 35073, 35000], 35001, ('enter',), 35010)

    @one('the steps fail before the first write', steps='hades_fail "The disk is no longer" 35064; exit 1')
    def _(w, go):
        s = go([35000, 35011, w.t[35037].replace('{0}', 'Windows'), 35046, 35063, 35000], 35001, SAMSUNG, 35041, 35050, 35062)
        check(case, '... why, and that nothing was written', w.t[35064] in s[4].said and w.t[35070] in s[4].said and ['code'] in s[4].lines, s[4].text())

    @one('the steps fail after it', steps=': > "$TMPDIR/install_written"; hades_fail "The system could not be copied." 35067; exit 1')
    def _(w, go):
        s = go([35000, 35011, w.t[35037].replace('{0}', 'Windows'), 35046, 35063], 35001, SAMSUNG, 35041, 35050)
        check(case, '... why, and that the disk does not start yet', w.t[35067] in s[4].said and w.t[35071] in s[4].said and s[4].chosen == w.t[35062], s[4].text())
        w.choose(s[4], w.t[35072])
        s = w.next()
        check(case, '... and its log', isinstance(s, Window) and '--textbox' in s.args and any(e.get('end') == ['text'] for e in w.events()), s and s.title)

    @one('the backup fails', steps=': > "$TMPDIR/install_written"; hades_fail "The backup could not be restored." 35069; exit 1')
    def _(w, go):
        s = go([35000, 35011, w.t[35037].replace('{0}', 'Windows'), 35046, 35063], 35001, SAMSUNG, 35041, 35050)
        check(case, '... it is not said that the disk does not start', s[4].said == [w.t[35069]], s[4].said)

    @one('the steps end without a word', steps='exit 1')
    def _(w, go):
        s = go([35000, 35011, w.t[35037].replace('{0}', 'Windows'), 35046, 35063], 35001, SAMSUNG, 35041, 35050)
        check(case, '... is no success', w.t[35141] in s[4].said, s[4].text())

    @one('the notes of an installation', steps='hades_note "syslinux" 35060; hades_note "look" 35061; hades_note "look" 35061; echo d > "$TMPDIR/install_done"')
    def _(w, go):
        s = go([35000, 35011, w.t[35037].replace('{0}', 'Windows'), 35046, 35058, 35000], 35001, SAMSUNG, 35041, 35050, 35062)
        check(case, '... are at its end, each once', s[4].said == [w.t[35059], w.t[35060], w.t[35061]], s[4].said)

    @one('a disk of which nothing is known', offered=(LOCKED,))
    def _(w, go):
        s = go([35000, 35011, 35038, 35000], 35001, WESTERN, 35010)
        check(case, '... says so in the question, with its partition', w.t[35023] in s[2].text() and 'BitLocker' in s[2].text(), s[2].text())

    @one('a disk without partitions, and without a serial number', offered=(USB,))
    def _(w, go):
        s = go([35000, 35011, 35039, 35000], 35001, ('enter',), 35010)
        check(case, '... says both', w.t[35018] in s[2].text() and w.t[35014] in s[2].text(), s[2].text())

    @one('nothing is known of any disk', offered=(NVME,), beside={'no facts': 1})
    def _(w, go):
        s = go([35000, 35011, 35038, 35000], 35001, NVME, 35010)
        check(case, '... the disks are there all the same, by their names', NVME in s[1].text() and w.t[35023] in s[1].text(), s[1].text())

    @one('beside another system', beside=free, steps=BESIDE_STEPS)
    def _(w, go):
        t = w.t
        s = go([35000, 35011, 35086, t[35090].replace('{0}', 'Ubuntu'), 35097, 35058, 35000], 35003, CRUCIAL, ('enter',), 35041, 35099, 35062)
        check(case, '... the free space of each disk, or why not', t[35080].replace('{0}', '519 GB') in w.entered[1].text(), w.entered[1].text())
        size = s[2]
        bars = [x[1:3] for x in size.lines if x[0] == 'bar']
        check(case, '... how much: 32 GB is chosen, and the bar shows it', size.chosen == '32 GB' and bars == [['kept', '481100'], ['ours', '32000'], ['free', '487000']], size.text())
        check(case, '... the first question: what stays, and what is added', t[35092].replace('{0}', 'Ubuntu') in s[3].said and t[35095] in s[3].said and
              t[35094].replace('{0}', '32 GB') in s[3].text() and s[3].chosen == t[35010] and not holds(w, s[3], SATA), s[3].text())
        check(case, '... the last one', s[4].chosen == t[35048] and not holds(w, s[4], SATA), s[4].text())
        check(case, '... how to start it', t[35100] in s[5].said and t[35101].replace('{0}', 'F11') in s[5].said and t[35103] in s[5].said, s[5].said)
        check(case, '... the size that was chosen is what is confirmed', any(x == f'beside confirm {SATA} 32000' for x in w.ran()), w.ran())

    @one('beside another system: Enter alone installs nothing', beside=free)
    def _(w, go):
        s = go([35000, 35011, 35086, w.t[35090].replace('{0}', 'Ubuntu'), 35000], 35003, CRUCIAL, ('enter',), ('enter',))
        check(case, '... nothing was begun', not os.path.exists(w.dir + '/tmp/steps') and s[-1].title == w.t[35000])

    @one('beside another system, more of it', beside=free, disks=state(SATA, 'free', beside=['SteamOS'], systems=['SteamOS']))
    def _(w, go):
        s = go([35000, 35011, 35086], 35003, CRUCIAL)
        for _ in range(3):
            w.press('down', wait=0.05); x = w.next()
        check(case, '... all of the space is the last size, and the list goes on under the first ones', x.chosen == w.t[35088].replace('{0}', '519 GB') and
              ['more', 'up'] in x.lines and [y[1:3] for y in x.lines if y[0] == 'bar'] == [['kept', '481100'], ['ours', '519000']], x.text())
        w.press('enter'); x = w.next()
        check(case, '... and SteamOS has a word of its own', w.t[35096] in x.said, x.text())

    @one('beside another system: not on this disk', beside={'look': (0, [35137], 'Windows is on this disk')})
    def _(w, go):
        s = go([35000, 35011, 35077, 35000], 35003, SAMSUNG, 35010)
        check(case, '... why', w.t[35137] in s[2].said and not holds(w, s[2], NVME), s[2].text())

    @one('beside another system: no room for it', beside={'look': (0, [35138, '11 GB'], 'no room')}, disks=state(SATA, 'full'))
    def _(w, go):
        s = go([35000, 35011, 35077, 35000], 35003, CRUCIAL, 35010)
        check(case, '... how much it needs', w.t[35138].replace('{0}', '11 GB') in s[2].said and w.t[35081] in w.entered[1].text(), s[2].text())

    @one('beside another system, from a start by BIOS')
    def _(w, go):
        os.rmdir(w.dir + '/efi')
        go([35000, 35135, 35000], 35003, 35010)

    @one('beside another system, and it fails', beside=free, disks=DISKS, steps='hades_beside begin x; hades_fail "$BESIDE_SAID"; exit 1')
    def _(w, go):
        s = go([35000, 35011, 35086, w.t[35090].replace('{0}', 'Ubuntu'), 35097, 35063, 35000], 35003, CRUCIAL, ('enter',), 35041, 35099, 35062)
        check(case, '... the other system is not affected', w.t[35106] in s[5].said and w.t[35141] in s[5].said, s[5].text())

    unfinished = state(SATA, 'unfinished', map=[['kept', 481 * GB], ['ours', GB], ['ours', 31 * GB], ['gap', 487 * GB]])
    said = {**free, 'remove': (0, [35131], 'kept its entry')}

    @one('an installation that was not finished: Enter alone does nothing', beside=said, disks=unfinished)
    def _(w, go):
        s = go([35000, 35011, 35110, 35000], 35003, CRUCIAL, ('enter',))
        check(case, '... "back" is the one chosen', s[2].chosen == w.t[35010] and w.t[35082] in w.entered[1].text(), s[2].text())

    @one('... finished', beside=said, disks=unfinished, steps='echo "$1" > "$TMPDIR/how"; ' + BESIDE_STEPS)
    def _(w, go):
        go([35000, 35011, 35110, 35058, 35000], 35003, CRUCIAL, 35111, 35062)
        check(case, '... from where it was', w.read('tmp/how') == 'resume\n', w.read('tmp/how'))

    @one('... fails again, and what was begun is removed', beside=said, disks=unfinished, steps='hades_fail "no" 35066; exit 1')
    def _(w, go):
        s = go([35000, 35011, 35110, 35063, 35125, 35127, 35129, 35000], 35003, CRUCIAL, 35111, 35109, 35041, 35112, 35062)
        check(case, '... to leave it is the one chosen', s[3].chosen == w.t[35107] and w.t[35108] in s[3].text(), s[3].text())
        check(case, '... both questions to remove it have "back" chosen, and the disk', [x.chosen for x in s[4:6]] == [w.t[35010], w.t[35048]] and
              not holds(w, s[4], SATA) and not holds(w, s[5], SATA), s[5].text())
        check(case, '... and that the other system stays, before it is asked', w.t[35092].replace('{0}', 'Ubuntu') in s[4].said and w.t[35130] not in s[4].said, s[4].said)
        check(case, '... and what the PC kept is said', w.t[35131] in s[6].said and w.t[35130] in s[6].said, s[6].said)

    @one('... fails again, and it is left', beside=said, disks=unfinished, steps='hades_fail "no" 35066; exit 1')
    def _(w, go):
        go([35000, 35011, 35110, 35063, 35000], 35003, CRUCIAL, 35111, ('enter',))
        check(case, '... nothing was removed', not any(' remove ' in x for x in w.ran()), w.ran())

    @one('... removed at once', beside={**said, 'remove': (1, [35065], 'failed')}, disks=unfinished)
    def _(w, go):
        s = go([35000, 35011, 35110, 35125, 35127, 35132, 35000], 35003, CRUCIAL, 35112, 35041, 35112, 35062)
        check(case, '... why it was not', w.t[35065] in s[5].said, s[5].text())

    @one('a change that was interrupted', beside={'repair': (0, [], '')}, disks=state(SATA, 'cut'))
    def _(w, go):
        s = go([35000, 35011, 35113, 35000, 35011, 35113, 35116, 35000], 35003, CRUCIAL, ('enter',), 35003,
               CRUCIAL, 35115, 35010)
        check(case, '... Enter alone changes nothing', s[2].chosen == w.t[35010] and sum(' repair ' in x for x in w.ran()) == 1, w.ran())

    @one('it is there already, with its entry', beside={'has-entry': (0, [], '')}, disks=state(SATA, 'installed'))
    def _(w, go):
        s = go([35000, 35011, 35118, 35000], 35003, CRUCIAL, 35010)
        check(case, '... how to update it', w.t[35119] in s[2].said and w.t[35084] in w.entered[1].text(), s[2].text())

    @one('it is there already, without it', beside={'has-entry': (1, [], ''), 'entry': (0, [35104], 'no')}, disks=state(SATA, 'installed'))
    def _(w, go):
        s = go([35000, 35011, 35118, 35118, 35000], 35003, CRUCIAL, 35121, 35062)
        check(case, '... the PC may not take it', w.t[35104] in s[3].said and w.t[35105] in s[3].said and w.t[35100] not in s[3].said, s[3].text())

    @one('to remove it', beside=free, disks={**state(SATA, 'installed')})
    def _(w, go):
        s = go([35000, 35123, 35125, 35127, 35129, 35000], 35005, CRUCIAL, 35041, 35112, 35062)
        check(case, '... only from the disks that have it', len(s[1].rows()) == 2 and not holds(w, s[1], SATA), s[1].text())
        check(case, '... and nothing else is said', s[4].said == [w.t[35130]], s[4].said)

    @one('there is none to remove')
    def _(w, go):
        go([35000, 35133, 35000], 35005, 35010)

    @one('how to make room', beside=free)
    def _(w, go):
        s = go([35000, 35006, 35000], 35006, 35010)
        check(case, '... how much', w.t[35147].replace('{0}', '11 GB') in s[1].text() and w.t[35054] in s[1].text(), s[1].text())

    @one('the log', files=('tmp/x',))
    def _(w, go):
        go([35000, 35007, 35007, 35000, 35007], 35007, 35148, 35010, 35007)
        check(case, '... is kept on the drive', os.path.exists(w.dir + '/flash/logs/20261223.log'))

    @one('to turn it off')
    def _(w, go):
        s = w.next(); w.choose(s, w.t[35009]); w.pump(1.5)
        check(case, '... turns it off', w.ran()[-1:] == ['poweroff'], w.ran())

    @one('in English where the language has no texts', lang='en_gb', offered=(NVME,))
    def _(w, go):
        s = go([35000, 35011, 'This disk has Windows. Erase all of it?'], 35001, SAMSUNG)
        check(case, '... with a point in the numbers', '2 TB' in s[1].text() and 'Serial number S6B0NL0W123456A' in s[1].text(), s[1].text())

    with ThreadPoolExecutor(JOBS) as pool:
        for f in [pool.submit(j) for j in jobs]:
            f.result()


def lists(case, names=None, **k):
    '''the lists of disks, each in its three forms: drawn, in a window in the language of the person, and in one in English.
    names: only these of them'''
    HGST = 'HGST HUH721212AL4200    12 TB'
    TITLES = {USB: EMPTY, LOCKED: WESTERN, FILMS: SEAGATE, NVME: SAMSUNG, SATA: CRUCIAL, BIG: HGST}
    back = 'back'
    left = {**DISKS, USB: {**DISKS[USB], 'dark': 1}}
    dead = {**DISKS, FILMS: {**DISKS[FILMS], 'dark': 2, 'parts': []}}
    hades = {**DISKS, SATA: {**DISKS[SATA], 'systems': ['LibreELEC Hades', 'Ubuntu'], 'dark': 1, 'state': 'installed'}}
    everything = (NVME, FILMS, SATA, USB, LOCKED)
    # what there is: (the entry of the first screen, the disks as the kernel has them, the rows in their order, which one is
    # chosen when it opens, those that have a system and say it as a warning, more)
    LISTS = {
        'every kind of disk': (35001, everything, (USB, FILMS, LOCKED, NVME, SATA, back), USB, (NVME, SATA), {}),
        'all of them have a system': (35001, (NVME, SATA), (back, NVME, SATA), back, (NVME, SATA), {}),
        'all of them have something': (35001, (SATA, FILMS, NVME, LOCKED), (back, FILMS, LOCKED, SATA, NVME), back, (NVME, SATA), {}),
        'one alone, with Windows': (35001, (NVME,), (back, NVME), back, (NVME,), {}),
        'one alone, with nothing on it': (35001, (USB,), (USB, back), USB, (), {}),
        'one alone, with BitLocker': (35001, (LOCKED,), (back, LOCKED), back, (), {}),
        'one alone, with partitions and no system that is known': (35001, (FILMS,), (back, FILMS), back, (), {}),
        'one that could not be read, and an empty one': (35001, (NVME, FILMS, USB), (USB, FILMS, NVME, back), USB, (NVME,), {'disks': dead}),
        'one that could not be read, alone': (35001, (FILMS,), (back, FILMS), back, (), {'disks': dead}),
        'no partitions, but something is left on it': (35001, (NVME, USB), (back, USB, NVME), back, (NVME,), {'disks': left}),
        'a disk that it cannot be installed on is not the one chosen': (35001, (NVME, BIG, USB), (BIG, USB, NVME, back), USB, (NVME,), {}),
        'only one that it cannot be installed on is empty': (35001, (NVME, BIG), (back, BIG, NVME), back, (NVME,), {}),
        'the drive that the installer runs from is no row': (35001, (BOOT, NVME, USB), (USB, NVME, back), USB, (NVME,), {}),
        'nor where it is among disks that all have something': (35001, (BOOT, NVME), (back, NVME), back, (NVME,), {}),
        'nothing is known of any disk': (35001, (NVME, USB), (back, NVME, USB), back, (), {'beside': {'no facts': 1}}),
        'nothing is known of one of them': (35001, (USB, NVME, SATA), (USB, NVME, SATA, back), USB, (SATA,), {'beside': {'those': [USB, SATA]}}),
        'another Hades beside Ubuntu, with something that is not known': (35001, (SATA, FILMS), (back, FILMS, SATA), back, (SATA,), {'disks': hades}),
        'beside another system': (35003, None, (USB, BIG, LOCKED, FILMS, NVME, SATA, back), USB, (NVME, SATA), {}),
        'beside another system, and no disk is empty': (35003, None, (back, LOCKED, NVME, SATA), back, (NVME, SATA), {'disks': {x: DISKS[x] for x in (BOOT, NVME, SATA, LOCKED)}}),
        'where one is removed, Enter alone goes back': (35005, None, (back, SATA), back, (SATA,), {'disks': hades}),
    }

    def one(name, lang, can):
        entry, offered, rows, marked, systems, more = LISTS[name]
        how = f'{name}, ' + ('drawn' if can else 'in a window' if lang != 'en_gb' else 'in English')
        disks = more.get('disks', DISKS)
        if offered:
            disks = {x: y for x, y in disks.items() if x == BOOT or x in offered}
        unknown = [x for x in rows if x != back and x not in (more.get('beside') or {}).get('those', () if more.get('beside') else rows)]
        w = World(f'{case}-{how}', case, lang=lang, can=can, **{'offered': offered or (), **more, 'disks': disks, **k},
                  answers=[(0, {35001: '1', 35003: '2', 35005: '3'}[entry]), (0, 'DEFAULT'), (255, ''), (255, ''), (255, '')]).start()
        t = w.t
        try:
            # (a disk that cannot be installed on is said above the rows, and is a row only in English)
            rows = [x for x in rows if x != BIG or lang == 'en_gb' and not can]
            s = w.next()
            if can:
                w.choose(s, t[entry])
                s = w.next()
                got = s.rows()
                want = [t[35010] if x == back else x if x in unknown else TITLES[x] for x in rows]
                # (four disks at once, fewer where much is said above them)
                seen = [r for r, *_ in got]
                check(case, f'{how}: their order', seen == (want[:len(seen)] if marked == back else want[:len(seen) - 1] + want[-1:]) and len(seen) > min(3, len(want) - 1) and
                      (['more', 'down'] in s.lines) == (len(seen) < len(want)) and ['more', 'up'] not in s.lines, (want, s.text()))
                check(case, f'{how}: which one is chosen', s.chosen == (t[35010] if marked == back else TITLES[marked]), s.chosen)
                check(case, f'{how}: the systems are said as a warning, and nothing else is', {x: y.split('    ')[0] for x, y in s.warned().items()} ==
                      {TITLES[x]: (t[35019] if len(disks[x]['parts']) > 1 else t[35020]).replace('{0}', ', '.join(disks[x]['systems'])).replace('{1}', str(len(disks[x]['parts'])))
                       for x in systems if TITLES[x] in seen}, s.warned())
                check(case, f'{how}: what is not known is said', all(t[35023] in dict((r, x) for r, _, x in got)[y if y in unknown else TITLES[y]]
                                                                    for y in rows if y != back and (y in unknown or disks[y]['dark'] == 2) and
                                                                    (y if y in unknown else TITLES[y]) in seen), s.text())
                w.press('enter')
                s = w.next()
                if marked == back:
                    check(case, f'{how}: Enter alone goes back', number(s, 35000), s and s.title)
                elif entry == 35001:
                    check(case, f'{how}: Enter alone asks about the empty one, with "back" chosen', number(s, 35039) and s.chosen == t[35010] and DISKS[marked]['model'] in s.text(), s and s.text())
                    w.press('enter')
                    check(case, f'{how}: and Enter again goes back', number(w.next(), 35000))
            else:
                a = w.next().args
                at = a.index('--menu')
                listed = dict(zip(a[at + 5::2], a[at + 6::2]))
                name_of = 'Back' if lang == 'en_gb' else 'no'
                want = [name_of if x == back else x for x in rows if x != back or marked == back or lang != 'en_gb']
                check(case, f'{how}: their order', list(listed) == want, (want, a))
                check(case, f'{how}: which one is chosen', a[a.index('--default-item') + 1] == (name_of if marked == back else marked), a)
                text = a[at + 1] if lang == 'en_gb' else ' '.join(a[at + 1].split())
                if lang == 'en_gb':
                    said = {'With a system: ': [f"{x} ({', '.join(disks[x]['systems'])})" for x in rows if x in systems],
                            'Without partitions: ': [x for x in rows if x != back and x not in unknown and not (disks[x]['dark'] or disks[x]['parts'] or disks[x]['systems'])],
                            'With data: ': [x + (' (it is not known what it holds)' if x in unknown or disks[x]['dark'] == 2 else ' (it is not known what some of it holds)'
                                                 if disks[x]['dark'] else '') for x in rows if x != back and x not in systems and
                                            (x in unknown or disks[x]['dark'] or disks[x]['parts'])]}
                    check(case, f'{how}: what they have is said above the rows', all((f"\\n{x}{', '.join(y)}\\n" in text) if y else x not in text for x, y in said.items()), text)
                else:
                    check(case, f'{how}: their systems and what is not known are said', all(', '.join(disks[x]['systems']) in listed[x] + text for x in systems) and
                          all(t[35023] in listed[x] + text for x in rows if x != back and (x in unknown or disks[x]['dark'] == 2)), a)
                s = w.next()
                if marked == back:
                    check(case, f'{how}: Enter alone goes back', s.title in ('MAIN MENU', t[35000]), s.title)
                elif entry == 35001:
                    check(case, f'{how}: Enter alone asks about the empty one, with "no" chosen', s.title in ('Confirmation before installing', t[35039]) and
                          ('--defaultno' in s.args or s.args[s.args.index('--default-item') + 1] == 'no'), s.args)
            check(case, f'{how}: nothing was begun', not os.path.exists(w.dir + '/tmp/steps') and not os.path.exists(w.dir + '/tmp/did'))
        except (AssertionError, IndexError, AttributeError, TypeError, KeyError, ValueError) as e:
            check(case, how, False, f'{type(e).__name__}: {e}: {w.said[-300:]!r}')
        finally:
            w.end()

    def twice():
        '''the list again, when nothing is found of the disks any more: it does not go by what was found before'''
        for lang, can in (('es_es', True), ('en_gb', False)):
            w = World(f'{case}-twice-{lang}', case, lang=lang, can=can, offered=(NVME, USB), beside={'later': 1}, answers=[(0, '1'), (255, ''), (0, '1'), (0, 'DEFAULT'), (255, '')], **k).start()
            came = []
            try:
                for i in range(4):
                    came.append(w.next())
                    if can and i < 3:
                        w.press('esc' if i == 1 else 'enter')
                a, b = came[1], came[3]
                if can:
                    ok = a.chosen == EMPTY and b.chosen == w.t[35010] and [r for r, *_ in b.rows()] == [w.t[35010], NVME, USB]
                else:
                    ok = [x.args[x.args.index('--default-item') + 1] for x in (a, b)] == [USB, 'Back'] and 'With a system' not in ' '.join(b.args)
                check(case, f'what was found before is not taken for what is there now, {lang}', ok, [getattr(x, 'lines', None) or x.args for x in (a, b)])
            except (IndexError, AttributeError, ValueError) as e:
                check(case, f'what was found before, {lang}', False, f'{type(e).__name__}: {e}')
            finally:
                w.end()

    def left_over():
        '''a disk without partitions where something is left: its question says that it is not known'''
        w = World(f'{case}-left-over', case, offered=(USB,), disks=left, **k).start()
        try:
            s = go(case, 'what is left on a disk without partitions', w, [35000, 35011, 35038, 35000], 35001, EMPTY, 35010)
            check(case, '... is said in the list and in the question', all(w.t[35018] + '    ' + w.t[35024] in x.text() for x in s[1:3]), s[1].text())
        except (AssertionError, IndexError, AttributeError) as e:
            check(case, 'what is left on a disk without partitions', False, f'{type(e).__name__}: {e}')
        finally:
            w.end()

    # whatever a question says that is to be chosen, it is no disk with something on it
    m = program(k.get('screen'))
    path = os.path.join(WORK, 'guard.json')
    with open(path, 'w', encoding='utf-8') as f:
        json.dump([{**d, 'path': p} for p, d in DISKS.items()], f)
    t = m.Texts('es_es', KIT)
    for said in (f'\ndefault|{NVME}', f'\ndefault|{FILMS}', '', '\ndefault|/dev/none'):
        q = m.Question(f'title|35011\ndisks|whole|{NVME}|{FILMS}|{USB}\noption|no|left|35010{said}'.replace('|', '\t'), t, m.Disks(t, path))
        check(case, f'a question that asks for {said[9:] or "no row"} opens on "back"', q.all[q.at].answer == 'no', q.all[q.at].answer)
    q = m.Question(f'title|35011\ndisks|whole|{NVME}|{USB}\noption|no|left|35010\ndefault|{USB}'.replace('|', '\t'), t, m.Disks(t, path))
    check(case, 'and on an empty disk where it asks for that one', q.all[q.at].answer == USB, q.all[q.at].answer)
    q = m.Question(f'title|35011\ndisks|whole|{BOOT}|{USB}\noption|no|left|35010'.replace('|', '\t'), t, m.Disks(t, path))
    check(case, 'the drive that the installer runs from is no row, whoever asks for it', [r.answer for r in q.all] == [USB, 'no'], [r.answer for r in q.all])

    with ThreadPoolExecutor(JOBS) as pool:
        for f in [pool.submit(one, n, *x) for n in LISTS if names is None or n in names for x in (('es_es', True), ('es_es', False), ('en_gb', False))] + \
                [pool.submit(f) for f in (twice, left_over) if names is None or f.__name__ in names]:
            f.result()


def keys(case, **k):
    '''what the keys do'''
    w = World(case, case, offered=(NVME, SATA), **k).start()
    try:
        s = w.next()
        # Enter held down: as a keyboard sends it, first once, then thirty times in each second
        w.press('enter')
        time.sleep(0.25)
        for _ in range(60):
            os.write(w.fd, b'\r')
            w.pump(0.033)
        s = w.next()
        there = [e for e in w.events() if 'scene' in e]
        check(case, 'a key held down answers one screen, and no more', number(s, 35011) and len(there) == 2, [dict(map(lambda x: (x[0], x[1]), e['scene'])).get('title') for e in there])
        w.press('down')
        s = w.next()
        w.press('enter')
        s = w.next()
        check(case, '... and let go and pressed again, the next one', s is not None and s.title == w.t[35037].replace('{0}', 'Windows'), s and s.title)
        w.press('down', 'enter', wait=0)
        s = w.next()
        check(case, 'an arrow counts at once', s and s.chosen == w.t[35041], s and s.chosen)
        check(case, 'Enter does not count in the first moment of a screen', w.next(1.0) is None)
        w.press('up', 'tab', 'up')
        for _ in range(3):
            s = w.next()
        check(case, 'the tab goes down, and there is nothing above the first row', s.chosen == w.t[35010], s.chosen)
        os.write(w.fd, b'\x1b[3~\x1b[15~xq\x1bx')
        check(case, 'keys that are not of the screen do nothing', w.next(1.0) is None)
        w.press('esc')
        s = w.next()
        check(case, 'Esc is "back"', number(s, 35000), s and s.title)
        # (typed while the next screen was not there yet)
        os.write(w.fd, b'\r')
        check(case, 'what was pressed before a screen is not for it', w.next(1.0) is None)
        mode = termios.tcgetattr(w.fd)
        check(case, 'keys are read one by one, and not written', not mode[3] & (termios.ICANON | termios.ECHO))
    finally:
        w.end()


def windows(case, **k):
    '''where nothing can be drawn'''
    def run(name, lang, can, picture, answers, what='menu_main', **more):
        w = World(f'{case}-{name}', case, lang=lang, can=can, picture=picture, answers=answers, what=what, **{'offered': (NVME, SATA), **k, **more}).start()
        until = time.monotonic() + 25
        while time.monotonic() < until and not (json.loads(w.read('answers') or '[1]') == [] or w.ran()[-1:] in (['reboot'], ['poweroff'])):
            w.pump(0.2)
        w.pump(1.5)
        out = [Window(e['window'], w) for e in w.events() if 'window' in e]
        w.end()
        return w, out

    # English, as it was before the screens: the menu, the disk, the two questions, the bar and the end
    steps = [(0, '1'), (0, NVME), (0, ''), (0, ''), (0, ''), (1, '')]
    for name, can, picture in (('no-screen', False, 'well'), ('no-drawing', True, 'never')):
        w, out = run(name, 'en_gb', can, picture, steps)
        titles = [x.title for x in out]
        check(case, f'{name}: the windows of before, in English, and their answers', titles[:7] == ['MAIN MENU', 'QUICK INSTALL MENU', 'Confirmation before installing',
              'Confirmation before installing', '', 'LibreELEC Hades Install Complete', 'MAIN MENU'] and '--gauge' in out[4].args, titles)
        a = out[1].args
        check(case, f'{name}: the window with the disks opens on "Back", says which system each one has, and has all that it said', a[a.index('--default-item') + 1] == 'Back' and
              a[-6:] == ['Back', 'To the menu', NVME, ',_serial_S6B0NL0W123456A', SATA, ',_serial_2135E5C1A7B2'] and
              f'\\n\\nWith a system: {NVME} (Windows), {SATA} (Ubuntu)\\n\\nPlease select' in a[a.index('--menu') + 1], a)
        check(case, f'{name}: "no" is chosen in both questions', all('--defaultno' in x.args for x in out[2:4]))
        check(case, f'{name}: the last answer, "Close", restarts', w.ran()[-1] == 'reboot', w.ran())
        check(case, f'{name}: the bar has the steps', 'Kernel ...' in w.read('gauge') and '\n60\n' in w.read('gauge') and '@' not in w.read('gauge'), w.read('gauge'))
        check(case, f'{name}: Esc turns it off', run(name + '-esc', 'en_gb', can, picture, [(255, '')])[0].ran()[-1:] == ['poweroff'])
    w, out = run('no-screen-no', 'en_gb', False, 'well', [(0, '1'), (0, NVME), (0, ''), (1, ''), (1, '')])
    check(case, 'a "no" to the last question writes nothing', [x.title for x in out][-1] == 'MAIN MENU' and not os.path.exists(w.dir + '/tmp/steps'), [x.title for x in out])
    w, out = run('no-screen-esc', 'en_gb', False, 'well', [(0, '1'), (0, NVME), (0, ''), (255, ''), (1, '')])
    check(case, '... nor does Esc', not os.path.exists(w.dir + '/tmp/steps'), [x.title for x in out])

    # the language of the person, which the console can write
    w, out = run('spanish', 'es_es', False, 'well', [(0, '1'), (0, NVME), (0, 'yes'), (0, 'yes'), (0, 'restart')])
    # (the console has no accented capital U: it is written without the accent, and not in English for that)
    check(case, 'a title of these has a letter that the console lacks', '\u00da' in SPANISH[35046])
    t = {n: x.replace('\u00da', 'U') for n, x in SPANISH.items()}
    check(case, 'the windows are in the language of the person', [x.title for x in out if '--menu' in x.args] == [t[35000], t[35011], t[35037].replace('{0}', 'Windows'), t[35046], t[35058]] and
          w.ran()[-1] == 'reboot', [x.title for x in out])
    q = out[3].args if len(out) > 3 else []
    check(case, '... with the disk, and "no" chosen', q and all(x in ' '.join(q) for x in ('Samsung SSD 980 PRO 2TB', 'S6B0NL0W123456A', t[35042])) and
          q[q.index('--default-item') + 1] == 'no' and q[-4:] == ['no', f'{t[35048]}: {t[35049]}', 'yes', t[35050]], q)
    check(case, '... and the bar too', any('--gauge' in x.args and t[35051] in x.args[x.args.index('--gauge') + 1] for x in out) and t[34720] in w.read('gauge'), w.read('gauge'))
    # (nothing of a disk is cut: it is in its row, or above the rows with the number of that row; and what there is has room)
    for cols, lines, name in ((80, 25, 'a small console'), (128, 48, '1024x768'), (240, 67, '1920x1080')):
        w, out = run(f'spanish-{cols}', 'es_es', False, 'well', [(0, '1'), (0, 'no'), (0, '7')], size=(cols, lines), offered=(NVME, SATA, USB, LOCKED, FILMS))
        q = out[1].args
        i = q.index('--menu')
        text, high, wide, listed, rows = q[i + 1], *map(int, q[i + 2:i + 5]), dict(zip(q[i + 5::2], q[i + 6::2]))
        check(case, f'... in the order of the drawing, with the empty one chosen, on {name}', list(rows) == [USB, LOCKED, FILMS, NVME, SATA, 'no'] and
              q[q.index('--default-item') + 1] == USB, q)
        for n, (d, more) in enumerate(((USB, t[35018]), (LOCKED, t[35023]), (FILMS, None), (NVME, t[35019].replace('{0}', 'Windows').replace('{1}', '4')),
                                       (SATA, t[35019].replace('{0}', 'Ubuntu').replace('{1}', '2'))), 1):
            has = ' '.join([rows[d]] + [' '.join(x.split('\n')) for x in re.split(r'\n(?=\d+\. )', text) if x.startswith(f'{n}. ')])
            check(case, f'... all of the disk {n} is in the list, on {name}', all(x.replace('    ', ', ') in has for x in [*shown_of(d, t), *([more] if more else [])]) and
                  (rows[d].startswith(f'{n}. ') or f'\n{n}. ' not in text), (rows[d], text))
        check(case, f'... and there is room for all of it, on {name}', high <= lines - 1 and wide <= cols - 3 and text.count('\n') + 1 + listed + 6 <= high and
              max(map(len, rows.values())) <= wide - 11 and max(map(len, text.split('\n'))) <= wide - 8, (high, wide, listed, rows, text))
    w, out = run('spanish-no', 'es_es', False, 'well', [(0, '1'), (0, NVME), (0, 'yes'), (0, 'no'), (0, '7')])
    check(case, '... whose "no" is no', not os.path.exists(w.dir + '/tmp/steps') and w.ran()[-1] == 'reboot', [x.title for x in out])
    w, out = run('spanish-odd', 'es_es', False, 'well', [(0, '1'), (0, NVME), (0, 'yes'), (0, 'perhaps'), (1, ''), (0, '7')])
    check(case, '... and an answer that is none asks again, in the window of before', not os.path.exists(w.dir + '/tmp/steps') and
          out[4].title == 'Confirmation before installing', [x.title for x in out])
    w, out = run('spanish-esc', 'es_es', False, 'well', [(255, ''), (0, '1'), (255, ''), (0, '7')])
    check(case, '... Esc on the first one asks again, and goes back from the next', [x.title for x in out] == [t[35000], t[35000], t[35011], t[35000]], [x.title for x in out])
    # (every text of the installer, in the languages that lack no more than a capital with its accent, or have quotation marks)
    plain = {'__name__': 'plain'}
    exec(re.search(r'^PLAIN = .*?\n(?=def text_again|def console)', k.get('screen', SCREEN), re.S | re.M).group(0), plain)
    for lang in ('af_za', 'de_de', 'es_ar', 'es_es', 'es_mx', 'eu_es', 'fi_fi', 'fr_ca', 'fr_fr', 'it_it', 'sq_al', 'sv_se'):
        with open(os.path.join(KIT, 'texts', lang), encoding='utf-8') as f:
            own = [x.rstrip('\n').partition(' ')[2] for x in f if x.startswith(('350', '351', '34720 '))]
        lost = [x for x in own if not plain['writable'](x)]
        check(case, f'the console writes the installer in {lang}', len(own) > 100 and not lost, lost[:3])
    # (Russian letters for all of it, and a Dutch that lacks one text)
    kit = os.path.join(WORK, f'{case}-kit'.replace(' ', '-'))
    os.makedirs(kit + '/texts', exist_ok=True)
    for lang, own in (('en_gb', ENGLISH), ('ru_ru', {n: '\u0436 ' + x for n, x in ENGLISH.items()}), ('nl_nl', {n: 'Nederlands ' + x for n, x in ENGLISH.items() if n != 35148})):
        with open(f'{kit}/texts/{lang}', 'w', encoding='utf-8') as f:
            f.writelines(f'{n} {x}\n' for n, x in own.items())
    for lang, what in (('ru_ru', 'a language that the console cannot write'), ('nl_nl', 'a language that lacks a text')):
        w, out = run(lang, lang, False, 'well', [(1, '')], kit=kit)
        check(case, f'{what}: the windows of before, in English', out and out[0].title == 'MAIN MENU', [x.title for x in out])
    w = World(f'{case}-lacks', case, lang='nl_nl', kit=kit, **k).start()
    s = w.next()
    w.end()
    check(case, '... and drawn, all of it in English', s and s.head['lang'] == 'en_gb' and 'Nederlands' not in s.text(), s and s.text())

    # a program that ends by itself, or never begins, answers nothing
    w = World(f'{case}-dies', case, lang='en_gb', picture='dies 2', offered=(NVME, SATA), answers=[(0, NVME), (1, ''), (1, '')], **k).start()
    s = w.next(); w.press('enter'); s = w.next(); w.press('down')
    s = w.next()
    s = w.next(kinds=('window',))
    check(case, 'the drawing ends in the middle of the list: the window asks for the disk', s and s.title == 'QUICK INSTALL MENU', s and s.title)
    s = w.next()
    check(case, '... and the next question is drawn again', isinstance(s, Shown) and 'Windows' in s.title, s and s.title)
    w.end()
    for how in ('raise RuntimeError("x")', 'sys.exit(0)', 'sys.exit(1)', 'os.kill(os.getpid(), 9)'):
        broken = (k.get('screen') or SCREEN).replace("    if argv[:1] == ['ask'] and len(argv) == 3:\n", f'    if 1:\n        {how}\n    if argv[:1] == [\'ask\'] and len(argv) == 3:\n')
        w, out = run('broken' + str(len(how)), 'en_gb', True, 'well', [(0, '1'), (0, NVME), (1, ''), (1, '')], screen=broken)
        check(case, f'the program of the screens fails ({how}): the windows ask, and it is no answer', [x.title for x in out] ==
              ['MAIN MENU', 'QUICK INSTALL MENU', 'Confirmation before installing', 'MAIN MENU'], [x.title for x in out])


STEPS = '''i=0
while [ $i -lt 24 ]; do i=$((i + 1)); echo "XXX
$((i * 4))
step $i ...
XXX"; echo $i >> @T@/did; sleep .1; done
echo done > "$TMPDIR/install_done"'''


def progress(case, **k):
    '''whoever shows the progress is ended, or stopped, at each step: the steps end all the same'''
    def one(name, act, at, lang='es_es', **more):
        w = World(f'{case}-{name}-{at}', case, lang=lang, steps=STEPS, what='hades_begin; INSTALL_DEVICE=' + NVME + '; $BESIDE list "$TMPDIR/disks.json" > /dev/null; ' +
                  "hades_q title 35051; hades_q line 35052; hades_q disk $INSTALL_DEVICE short; hades_q step 0 35053; hades_q step 60 34720; hades_progress 'Please wait'; "
                  '( do_steps ) >> "$TMPDIR/steps"; hades_progress_end; echo "after $(wc -l < ' + '@T@/did)" >> @T@/ran; hades_q title 35058; hades_q option no left 35062; '
                  'hades_ask "no no no" whiptail --title after --msgbox x 7 52; exit 0', **{**k, **more})
        w.put('steps', STEPS.replace('@T@', w.dir))
        began = time.monotonic()
        w.start()
        try:
            until, acted = time.monotonic() + 25, False
            while time.monotonic() < until and not any(x.startswith('after') for x in w.ran()):
                done = len(w.read('did').splitlines())
                if act and not acted and done >= at:
                    acted = act(w)
                w.pump(0.02)
            took = time.monotonic() - began
            s = w.next()
            while s is not None and s.title == w.t[35051] or isinstance(s, Window) and '--gauge' in s.args:
                s = w.next()
            pids = [e['pid'] for e in w.events() if 'pid' in e][:1]
            left = [p for p in pids if act and os.path.exists(f'/proc/{p}') and 'Z' not in open(f'/proc/{p}/stat').read().split(')')[1][:3]]
            return w, w.ran(), took, s, left
        finally:
            w.end()

    def pid_of(w, what):
        '''of the program that draws, or of the one that reads the steps'''
        if what == 'draws':
            return next((e['pid'] for e in reversed(w.events()) if 'scene' in e), None)
        return int((w.read('tmp/progress.pids').split() or [0])[0]) or None

    def act(what, sig):
        def do(w):
            p = pid_of(w, what)
            if p:
                os.kill(p, sig)
            return bool(p)
        return do

    cases = [('untouched', None, 0), ('draws-killed', act('draws', signal.SIGKILL), 1), ('draws-killed', act('draws', signal.SIGKILL), 9), ('draws-killed', act('draws', signal.SIGKILL), 23),
             ('draws-stopped', act('draws', signal.SIGSTOP), 2), ('draws-stopped', act('draws', signal.SIGSTOP), 20), ('reads-killed', act('reads', signal.SIGKILL), 3),
             ('reads-killed', act('reads', signal.SIGKILL), 18), ('reads-stopped', act('reads', signal.SIGSTOP), 2), ('reads-stopped', act('reads', signal.SIGSTOP), 21)]
    with ThreadPoolExecutor(JOBS) as pool:
        for (name, a, at), f in [(c, pool.submit(one, *c)) for c in cases]:
            w, ran, took, s, left = f.result()
            check(case, f'{name} at step {at}: every step was done', ran == ['beside list ' + w.dir + '/tmp/disks.json', 'after 24'], ran)
            check(case, f'{name} at step {at}: and the end is shown after it', isinstance(s, Shown) and s.title == w.t[35058], s and (s.title, getattr(s, 'args', '')))
            check(case, f'{name} at step {at}: in time ({took:.1f} s), and nothing of it is left', took < 14 and not left, left)
            if name == 'draws-killed' and at == 1:
                check(case, f'{name}: the bar goes on, in the same language', w.t[34720] in w.read('gauge'), w.read('gauge')[-200:])
            if name == 'reads-killed' and at == 3:
                check(case, f'{name}: the bar of the shell goes on', 'step 24 ...' in w.read('gauge') and 'step 1 ...' in w.read('gauge'), w.read('gauge')[-200:])
            if name == 'untouched':
                per = [int(x[1]) for e in w.events() if 'scene' in e for x in e['scene'] if x[0] == 'percent']
                check(case, 'how far it is only grows, and gets to where the steps are', per == sorted(per) and len(set(per)) > 10 and per[-1] >= 92, per)
                check(case, 'the light is over the step that is being done', any(['step', 'done', '=' + w.t[35053]] in e['scene'] and ['step', 'now', '=' + w.t[34720]] in e['scene']
                      for e in w.events() if 'scene' in e))
    # how far it is by what the disk took
    out = subprocess.run([sys.executable, '-I', '-B', '-c', BYTES, os.path.join(WORK, 'bytes'), WORLD_LIB(), KIT], input=(k.get('screen') or SCREEN), capture_output=True, text=True, check=False)
    check(case, 'the copy of the system goes by what the disk took of it', out.stdout.split() == ['65', '65', '72', '78', '78', '80'], out.stdout + out.stderr[-300:])


def WORLD_LIB():
    d = os.path.join(WORK, 'lib')
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, 'hades_screen.py'), 'w', encoding='utf-8') as f:
        f.write(LIBRARY)
    return d


BYTES = r'''
import os, sys
os.environ['HADES_SCREEN_LIBRARY'] = sys.argv[2]
g = {'__name__': 'x'}
exec(compile(sys.stdin.read(), 'screen', 'exec'), g)
d = sys.argv[1]; os.makedirs(d + '/nvme7n1', exist_ok=True)
def took(n):
    open(d + '/nvme7n1/stat', 'w').write(f'   1 0 8 0 5 0 {n // 512} 0 0 0 0\n')
took(10 * 2 ** 20)
f = open(d + '/steps', 'w')
def put(x): f.write(x); f.flush()
s = g['Steps'](d + '/steps', d)
put('XXX\n65\nInstalling System ...\nXXX\n@bytes /dev/nvme7n1 1000000 79\n'); print(s.look().percent)
print(s.look().percent)
took(10 * 2 ** 20 + 512000); print(s.look().percent)
took(10 * 2 ** 20 + 5120000); print(s.look().percent)
put('XXX\n8'); print(s.look().percent)
put('0\nSetup ...\nXXX\n'); print(s.look().percent)
'''


# --------------------------------------------------------------------------------------------------------- the drawings

# the longest words that a person may see, in the languages whose words are long, until the catalogs have them; and the
# longest names of a disk
LONG = {
    'de_de': {35046: 'Die letzte Frage: diese Festplatte vollständig löschen?', 35047: 'Alles auf ihr wird endgültig gelöscht, und LibreELEC Hades wird installiert.',
              35042: 'Was sich jetzt darauf befindet und gelöscht wird:', 35048: 'Nein, zurückgehen', 35049: 'Bisher wurde noch nichts geschrieben.',
              35050: 'Festplatte löschen und LibreELEC Hades installieren', 35013: 'Seriennummer {0}', 35015: 'Im Computer eingebaut', 35043: 'Partition {0}: {1}, {2}',
              35045: 'und {0} weitere Partitionen', 35037: 'Auf dieser Festplatte befindet sich {0}. Vollständig löschen?', 35040: 'Alles darauf wird endgültig gelöscht.'},
    'nl_nl': {35046: 'De laatste vraag: deze schijf helemaal wissen?', 35047: 'Alles erop wordt voorgoed gewist en LibreELEC Hades wordt geïnstalleerd.',
              35042: 'Wat er nu op staat en wordt gewist:', 35048: 'Nee, ga terug', 35049: 'Er is nog niets naar de schijf geschreven.',
              35050: 'De schijf wissen en LibreELEC Hades installeren', 35013: 'Serienummer {0}', 35015: 'In de computer ingebouwd', 35043: 'Partitie {0}: {1}, {2}',
              35045: 'en nog {0} partities', 35037: 'Op deze schijf staat {0}. Alles ervan wissen?', 35040: 'Alles erop wordt voorgoed gewist.'},
    'el_gr': {35046: 'Η τελευταία ερώτηση: να διαγραφεί ολόκληρος αυτός ο δίσκος;', 35047: 'Διαγράφονται οριστικά όλα τα περιεχόμενά του και εγκαθίσταται το LibreELEC Hades.',
              35042: 'Τι περιέχει τώρα και θα διαγραφεί:', 35048: 'Όχι, επιστροφή στην προηγούμενη οθόνη', 35049: 'Δεν έχει γραφτεί ακόμη τίποτα στον δίσκο.',
              35050: 'Διαγραφή του δίσκου και εγκατάσταση', 35013: 'Σειριακός αριθμός {0}', 35015: 'Εσωτερικά στον υπολογιστή', 35043: 'Διαμέρισμα {0}: {1}, {2}',
              35045: 'και άλλα {0} διαμερίσματα', 35037: 'Αυτός ο δίσκος περιέχει {0}. Να διαγραφεί ολόκληρος;', 35040: 'Διαγράφονται οριστικά όλα τα περιεχόμενά του.'},
}
LONGEST = {'path': '/dev/nvme10n1', 'model': 'Western Digital WD_BLACK SN850X HEATSINK 8000GB', 'serial': '24180Z4A08121234567W', 'size': 8001563222016, 'dark': 1,
           'systems': ['Windows', 'openSUSE Tumbleweed', 'Linux Mint'], 'link': 'inside', 'refused': None, 'state': 'free', 'free': 1234 * GB,
           'beside': ['openSUSE Tumbleweed', 'Linux Mint'], 'map': [['kept', 105 * 10 ** 6], ['free', 3 * GB], ['kept', 3000 * GB], ['gap', 1234 * GB], ['kept', 3700 * GB]] * 2,
           'parts': [[i, 987 * GB, f'Eine lange Partition Nr. {i} abcdef'] for i in range(1, 13)]}
SIZES = ((1920, 1080), (1024, 768), (1280, 720))


def program(screen=None):
    '''the program of the screens as a module, with the texts of the kit'''
    import types
    m = types.ModuleType('hades_installer_screen')
    os.environ['HADES_SCREEN_LIBRARY'] = WORLD_LIB()
    exec(compile(screen or SCREEN, 'hades-installer-screen', 'exec'), m.__dict__)
    m.hades_screen.KIT = KIT
    return m


QUESTIONS = {
    'list': 'title|35011\nline|35012\ndisks|whole|{0}|{1}|{2}|{3}|{4}\noption|no|left|35010\nshow|4',
    'back': 'title|35011\nline|35012\noption|no|left|35010\ndisks|whole|{0}|{1}|{2}|{3}|{4}\ndefault|no\nshow|4',
    'first': 'title|holds|{0}\nline|35040\ndisk|{0}|erased\noption|no|left|35010\noption|yes|right|35041',
    'last': 'title|35046\nline|35047\ndisk|{0}|erased\noption|no|left|35048\noptionline|35049\noption|yes|warn|35050',
    'confirm': 'title|beside|{0}\nstays|{0}\ndisk|{0}|short\nbar|{0}|512000\ncard|add\ncardtitle|35093\ncardline|35094|512 GB\nline|35095\nsteam|{0}\n'
               'option|no|left|35010\noption|yes|right|35041',
    'sizes': 'title|35086\nfree|35087|{0}\ndisk|{0}|short\nbar|{0}\noption|32000|drive|=32 GB\noption|64000|drive|=64 GB\noption|128000|drive|=128 GB\n'
             'option|256000|drive|=256 GB\noption|519000|drive|free|35088|{0}\noption|no|left|35010\ndefault|128000\nshow|4',
    'others': 'title|35011\nline|35012\ndisks|whole|{7}|{10}\noption|no|left|35010\nshow|4',
    'beside': 'title|35011\ndisks|beside|{7}|{10}\noption|no|left|35010\nshow|4',
    'alone': 'title|beside|{7}\nstays|{7}\ndisk|{7}|short\noption|no|left|35010\noption|yes|right|35041',
    'refused': 'title|35077\nline|35031|4096\nline|35078\noption|no|left|35010',
    'not-beside': 'title|35077\nline|35139\nline|35140\ndisk|{7}|kept\noption|no|left|35010',
    'no-menu': 'title|35063\nline|35068\nline|35071\ndisk|{7}|short\nhelp\noption|no|left|35062\noption|log|report|35072',
    'done': 'title|35058\nline|35100\nline|35102\nline|35103\ndisk|{0}|short\noption|no|left|35062\noption|restart|again|35008',
    'failed': 'title|35063\nline|35067\nline|35071\ndisk|{0}|short\nhelp\noption|no|left|35062\noption|log|report|35072',
}


def colours(case, m):
    '''the warnings as they are drawn: the colour of a disk with a system, dark on the white plate, and the sign of what erases'''
    t = m.Texts('es_es', KIT)
    path = os.path.join(WORK, 'colours.json')
    with open(path, 'w', encoding='utf-8') as f:
        json.dump([{**d, 'path': p} for p, d in DISKS.items()], f)
    d = m.Disks(t, path)

    def pixels(name, question, at, change=lambda s: s):
        q = m.Question(question.replace('|', '\t'), t, d)
        q.move(at)
        scene = change('layout\tside\nlang\tes_es\n' + '\n'.join('\t'.join(m.hades_screen.word(f) for f in x) for x in q.scene()))
        subprocess.run([DRAWS, KIT, WORK], input=f'## {name} 1920 1080 0 -1 picture\n{scene}\n', capture_output=True, text=True, check=True)
        with open(os.path.join(WORK, name + '.ppm'), 'rb') as f:
            data = f.read()
        data = data[len(data) - 1920 * 1080 * 3:]
        return tuple(sum(1 for i in range(0, len(data), 3) if data[i:i + 3] == c) for c in (b'\xf2\xa2\x3c', b'\x9a\x5b\x00'))
    both = f'title|35011\noption|no|left|35010\ndisks|whole|{NVME}\ndefault|no'
    on, dark = pixels('warned', both, 0)
    check(case, 'the system of a disk is written in the orange of a warning', on > 300 and not dark, (on, dark))
    check(case, '... which is not there without it (spoiled)', pixels('plain', both, 0, lambda s: s.replace('cardwarning', 'cardline')) == (0, 0))
    on, dark = pixels('warned-on', both, 1)
    check(case, '... and in a darker one on the plate of the row that is chosen', dark > 300 and not on, (on, dark))
    check(case, 'a disk of which nothing is known, one with data and an empty one have none', pixels('others', f'title|35011\ndisks|whole|{USB}|{LOCKED}|{FILMS}\noption|no|left|35010', 0) == (0, 0))
    last = 'title|35046\noption|no|left|35048\noption|yes|warn|35050'
    on, dark = pixels('erases', last, 0)
    check(case, 'the sign of what erases is of that colour', on > 100 and not dark, (on, dark))
    on, dark = pixels('erases-on', last, 1)
    check(case, '... on the plate too', dark > 100 and not on, (on, dark))
    check(case, '... which the one of before was not (spoiled)', pixels('erased', last, 0, lambda s: s.replace('\twarn\t', '\tcheck\t')) == (0, 0))


def drawings(case, screen=None, scenes=None):
    '''all that was shown, and the longest questions, drawn: no text is cut'''
    m = program(screen)
    langs = sorted(os.listdir(os.path.join(KIT, 'texts')))
    want = []
    for i, x in enumerate(scenes if scenes is not None else drawn):
        want.append((f'way{i}', '\n'.join('\t'.join(f) for f in json.loads(x))))
    disks = [LONGEST] + [{**LONGEST, 'path': f'/dev/nvme1{i}n1', 'serial': f'24180Z4A0812123456{i}Q'} for i in range(1, 5)] + \
            [{**DISKS[p], 'path': p} for p in (BOOT, BIG)] + \
            [{**DISKS[FILMS], 'path': f'/dev/mmcblk{i}', 'link': 'card', 'parts': [[1, GB, 'one'], [2, 900 * GB, 'two']], 'beside': [], 'state': state, 'why': [why], 'refused': refused}
             for i, state, why, refused in ((3, 'empty', 35139, None), (4, 'no', 35029, [35029]), (5, 'no', 35030, [35030]), (6, 'no', 35140, None),
                                            *((n, 'no', 35029, [35029]) for n in range(10, 16)))]
    path = os.path.join(WORK, 'longest.json')
    with open(path, 'w', encoding='utf-8') as f:
        json.dump(disks, f)
    for lang in langs:
        t = m.Texts(lang, KIT)
        if lang in LONG and t.lang == 'en_gb':
            t.own, t.lang = {**t.english, **LONG[lang]}, lang
        d = m.Disks(t, path)
        for name, q in QUESTIONS.items():
            q = m.Question(q.replace('|', '\t').format(*(x['path'] for x in disks)), t, d)
            for _ in range(len(q.all) if lang == 'en_gb' else 1):
                want.append((f'{name}-{lang}-{q.at}', f'layout\tside\nlang\t{lang}\n' + '\n'.join('\t'.join(m.hades_screen.word(f) for f in x) for x in q.scene())))
                q.move(1)
    feed = [f'## {n}~{w}x{h} {w} {h} -1 -\n{s}\n' for n, s in want for w, h in SIZES]
    size = max(1, len(feed) // JOBS + 1)

    def draw(part):
        r = subprocess.run([DRAWS, KIT, WORK], input=''.join(part), capture_output=True, text=True, check=False)
        return r.returncode, r.stdout.splitlines(), r.stderr
    with ThreadPoolExecutor(JOBS) as pool:
        got = list(pool.map(draw, [feed[i:i + size] for i in range(0, len(feed), size)]))
    lines = [x for g in got for x in g[1]]
    lost = [x.split(' ')[0] for x in lines if ' lost 0 ' not in x]
    colours(case, m)
    check(case, f'{len(want)} screens in {len(langs)} languages, on {len(SIZES)} sizes: each is one', all(g[0] == 0 for g in got) and len(lines) == len(feed), [g[2] for g in got])
    check(case, 'no text of them is cut', not lost, lost[:12])
    # (each text of the installer is on one of them, or in a window)
    if not ONLY:
        said = {x for _, s in want for line in s.split('\n') for x in line.split('\t') if x.startswith('=')} | windowed
        said = '\n'.join(said)
        kinds = [dict(line.rstrip('\n').split(' ', 1) for line in open(os.path.join(KIT, 'texts', x), encoding='utf-8')) for x in ('en_gb', 'es_es')]
        left = [n for n in range(35000, 35150) if not any(re.search(re.sub(r'\\\{\d\\\}', '.*', re.escape(k[str(n)])), said) for k in kinds)]
        check(case, 'every text of the installer is on a screen of this test', not left, [(n, kinds[1][str(n)]) for n in left])


# ------------------------------------------------------------------------------------------------------------ mutations

def swap(text, *pairs):
    for a, b in pairs:
        assert text.count(a) == 1, (text.count(a), a)
        text = text.replace(a, b)
    return text


MUTANTS = {
    # name: (the case that must fail, what is changed: the program or the installer, and how)
    'held': (keys, 'screen', ("good, self.pressed = not late and now - self.pressed >= QUIET, now", "good, self.pressed = True, now")),
    'before': (keys, 'screen', ("        self.rest, self.pressed = b'', self.clock()\n", "        self.rest, self.pressed = b'', 0\n")),
    'dies-yes': (windows, 'screen', ("    if got is None:\n        return NOBODY\n", "    if got is None:\n        got = q.all[-1]\n")),
    'dies-back': (windows, 'installer', ('      11|12) HADES_ANSWER=no;;', '      1|11|12) HADES_ANSWER=no;;')),
    'other-disk': (whole, 'screen', ("            out.append(('cardline', '=' + t(35042)))\n", "            out.append(('cardline', '=' + t(35042)))\n            out[1] = ('cardtitle', '=Seagate')\n")),
    'not-known': (whole, 'screen', ("        if d['dark'] == 2:\n            return t(35023)\n", "")),
    'title': (whole, 'installer', ('  hades_q title holds $INSTALL_DEVICE\n', '  hades_q title 35039\n')),
    'yes-first': (whole, 'installer', ('  hades_q option no left 35048\n  hades_q optionline 35049\n  hades_q option yes warn 35050\n',
                                       '  hades_q option yes warn 35050\n  hades_q option no left 35048\n  hades_q optionline 35049\n')),
    'any-answer': (windows, 'screen', ("        if run.returncode == 0:\n            return next((r for r in q.all if r.answer == said), None)\n",
                                       "        if run.returncode == 0:\n            return next((r for r in q.all if r.answer == said), q.all[-1])\n")),
    'capital': (windows, 'screen', ("        text.translate(PLAIN).encode('cp437')\n", "        text.encode('cp437')\n")),
    'letter-lost': (windows, 'screen', ("*(x.translate(PLAIN) for x in args)", "*args")),
    'cut': (windows, 'screen', ("            above += wrap(f'{i}. ' + ', '.join(lines[n:]), wide - 8)\n", "")),
    'sign': (whole, 'installer', ('  hades_q option yes warn 35050\n', '  hades_q option yes check 35050\n')),
    'order': (partial(lists, names=('every kind of disk', 'beside another system')), 'installer', ('  HADES_ORDER=$(echo $empty $data $system)\n', '  HADES_ORDER=$(echo "$@")\n')),
    'data-first': (partial(lists, names=('every kind of disk',)), 'installer', ('  HADES_ORDER=$(echo $empty $data $system)\n', '  HADES_ORDER=$(echo $empty $system $data)\n')),
    'unknown-is-empty': (partial(lists, names=('nothing is known of any disk', 'nothing is known of one of them')), 'installer', ('kind="$dev|data|it is not known what it holds"', 'kind="$dev|empty|"')),
    'mark-any': (partial(lists, names=('only one that it cannot be installed on is empty',)), 'installer', ('      no) empty="$empty $dev";;\n', '      no) empty="$empty $dev"; [ -n "$HADES_MARK" ] || HADES_MARK=$dev;;\n')),
    'mark-first': (partial(lists, names=('one alone, with Windows',)), 'installer', ('  HADES_HELD=""\n  [ -n "$empty" ]', '  HADES_HELD=""; HADES_MARK=${HADES_ORDER%% *}\n  [ -n "$empty" ]')),
    'medium': (partial(lists, names=('nor where it is among disks that all have something',)), 'installer', ('      medium) echo "$dev is not offered: this installer runs from it" >> $LOGFILE;;\n', '      medium) data="$data $dev";;\n')),
    'medium-drawn': (partial(lists, names=()), 'screen', ("why[0] in (35028, 35031) else None", "why[0] == 35031 else None")),
    'old-facts': (partial(lists, names=('twice',)), 'installer', ('  rm -f "$TMPDIR/disks.json" "$TMPDIR/disks.json.kinds"\n  HADES_SERIALS=', '  HADES_SERIALS=')),
    'nameless': (partial(lists, names=('every kind of disk',)), 'installer', ('${DEVICE_NAME:-model_not_known}', '$DEVICE_NAME')),
    'guard': (partial(lists, names=()), 'screen', ("            self.at = self.all.index(self.back)\n", "            pass\n")),
    'no-colour': (partial(lists, names=('all of them have a system',)), 'screen', ("'cardwarning' if x == r.warning else 'cardline'", "'cardline'")),
    'all-colour': (partial(lists, names=('one alone, with BitLocker',)), 'screen', ("d.holds(x) if x['systems'] else None", "d.holds(x)")),
    'left-over': (partial(lists, names=('left_over',)), 'screen', ("        if d['dark'] == 2 or d['dark'] and not d['parts']:\n", "        if d['dark'] == 2:\n")),
    'pipe': (progress, 'installer', ('      hades_steps | whiptail', '      false | whiptail')),
    'waits': (progress, 'installer', ('  while [ ! -e "$TMPDIR/progress.over" ] && [ $i -lt 50 ]; do\n', '  while [ ! -e "$TMPDIR/progress.over" ]; do\n')),
}


def mutant(name):
    f, kind, *pairs = MUTANTS[name]
    text = swap(SCREEN if kind == 'screen' else INSTALLER, *pairs)
    case = 'mutant ' + name
    shown = dict(drawn)
    try:
        f(case, **{kind: text})
    except (AssertionError, IndexError, AttributeError, TypeError, KeyError) as e:
        counted.setdefault(case, []).append(False)
        print(f'     {case}: {type(e).__name__}: {e}')
    # (what a mutation shows is not drawn)
    with lock:
        for x in [x for x in drawn if x not in shown]:
            del drawn[x]
    failed = counted.pop(case).count(False)
    check('mutants', f'{name}: {failed} checks of it failed', failed)


JOBS = int(os.environ.get('REGRESS_JOBS', '6'))


def main():
    shutil.rmtree(WORK, ignore_errors=True)
    os.makedirs(WORK)
    global PROGRAM
    PROGRAM = beside()
    cases = {'whole': lambda: whole('whole'), 'ways': lambda: ways('ways'), 'lists': lambda: lists('lists'), 'keys': lambda: keys('keys'), 'windows': lambda: windows('windows'),
             'progress': lambda: progress('progress'), 'drawings': lambda: drawings('drawings'), 'mutants': lambda: [mutant(n) for n in MUTANTS]}
    for name, f in cases.items():
        if ONLY and name not in [x.split(':')[0] for x in ONLY]:
            continue
        only = [x.split(':')[1] for x in ONLY if x.startswith(name + ':')]
        if name == 'mutants' and only:
            [mutant(n) for n in only]
        else:
            f()
    good = sum(x.count(True) for x in counted.values())
    bad = sum(x.count(False) for x in counted.values())
    print(f'installer screens: {good} checks passed, {bad} failed')
    return 1 if bad or not good else 0


if __name__ == '__main__':
    sys.exit(main())
