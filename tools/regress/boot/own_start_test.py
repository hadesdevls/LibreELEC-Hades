#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
"""own_start_test.py <tree> <build folder> <folder of uml_kernels.sh> <work folder> <folder with the init of 2.0.1>
                  [<group or mutation>...]

(3.0) What a start does with what the person has and with what the person chose: the init of the tree, whole, in
User-Mode Linux, as system_start_test.py has it. The groups:
  asitcomes  nobody touched anything: add-ons, scripts, units and rules as an update finds them. Nothing is asked, said or
             changed, with Secure Boot and without, at that start and at the next one
  tell       something new that starts by itself: said once, by its name, on the screen and to the settings; so is one
             that changed; one that went is not; "notices off", which needs a yes here
  ask        "ask on": what is there counts as seen; what is new does not start without a yes here, nothing of it is
             deleted, and it is not asked about again; with a yes it does. A list that is damaged. "ask off" needs a yes
  unseen     what is new cannot be looked at: said once, on the screen and to the settings, and again when something
             changes; tried in three starts while all of it is the same; and once it can be, what is new since is told
  off        every protection off: with a yes here, and from then on nothing checks, asks or says a word: the system of
             another build, the scripts of the boot partition, what starts by itself, a key that is gone, an update
             placed by hand. Taken back without a question, and then everything is as it was
  forged     that choice written from another system, or damaged in both copies
  clean      a clean start asked for in the settings, by a file or a folder on the boot partition, and after three starts
             without the interface: nothing of the person's runs, nothing is deleted, and the next start is as always
  build      another build on a drive prepared for Secure Boot: with it off, installed as on any other drive, its key kept;
             with it on, a second question, signed for this computer, and the key erased; without a yes, nothing changes
Then each mutation (MUTANTS) must fail a check of its group. The last line: ALL PASSED, or N FAILED."""
import os
import re
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import system_start_test as base  # noqa: E402
from system_start_test import SCRIPTS, World, decision, questions, ran, sealed, where  # noqa: E402
from uml_pc import Release, get, sha  # noqa: E402

LATE = base.LATE + '''busybox.lab dmesg | busybox.lab sed -n 's/^.*hades-seal: /SEAL /p'
echo "PROTECTION $(cat /dev/.hades_protection 2>/dev/null)"
[ -f /dev/.hades_autorun ] && busybox.lab sed 's/^/AUTORUN /' /dev/.hades_autorun
echo "CLEAN $(cat /dev/.hades_clean 2>/dev/null | busybox.lab tr '\\n' ' ')"
echo "HOME $(ls -A /storage | busybox.lab tr '\\n' ' ')"
busybox.lab sed -n 's,^[^ ]* \\(/storage[^ ]*\\) \\([^ ]*\\) \\([^ ]*\\) .*,MOUNT \\1 \\2 \\3,p' /proc/mounts
for f in /storage /storage/your-storage; do
  [ -x $f/.config/autostart.sh ] && $f/.config/autostart.sh
done
[ -x /usr/bin/python3 ] && /usr/bin/python3 -I -c '
import hashlib, os
top = "/storage/your-storage" if os.path.isdir("/storage/your-storage") else "/storage"
for d, ds, fs in os.walk(top):
    for f in fs:
        p = os.path.join(d, f)
        what = os.readlink(p) if os.path.islink(p) else hashlib.md5(open(p, "rb").read()).hexdigest()
        print("FILE " + what + "  ./" + os.path.relpath(p, top))
'
'''
UNIT = b'[Service]\nExecStart=/storage/%s\n[Install]\nWantedBy=multi-user.target\n'
SERVICE = b'<addon id="%s" name="%s" version="1.0.0"><extension point="xbmc.service" library="s.py"/></addon>'
ADDON = '.kodi/addons/service.weather.lamp/'
# (what somebody has: a script, a unit turned on, a rule, a shared folder that runs a command, an add-on with a service)
HAS = {'.config/autostart.sh': b'#!/usr/bin/busybox.lab sh\necho "RUNS autostart $PWD" >/dev/console\n',
       '.config/system.d/lamp.service': UNIT % b'lamp', '.config/udev.rules.d/99-lamp.rules': b'ACTION=="add", RUN+="/storage/lamp"\n',
       '.config/samba.conf': b'[global]\npreexec = /storage/lamp\n', ADDON + 'addon.xml': SERVICE % (b'service.weather.lamp', b'Lamp'),
       ADDON + 's.py': b'pass\n', '.kodi/userdata/guisettings.xml': b'<settings/>\n'}
KEPT = 'hades-autorun', 'hades-autorun.2'
AS_IT_COMES = 'level=parts seal=on notices=on ask=off entry=on'
NEW = '.config/system.d/night-light.service'
# (what a start itself writes in the storage)
OURS = re.compile(r'\./(\.hades-(secureboot|requests|starts)|\.cache/|\.update)')


def starts(pc):
    """What the screen says before the names of what is new and starts by itself"""
    return pc.lab.texts[34662].replace('%s', '')


def said(pc, word):
    return [s.strip() for s in re.findall(r'^%s ?(.*)$' % word, pc.log, re.M)]


def files(pc):
    """Every file of the storage of the drive, with its sum, but those that a start writes itself."""
    return sorted(f for f in said(pc, 'FILE') if not OURS.search(f))


def told(pc):
    """How it went, and the names that the settings get."""
    a = said(pc, 'AUTORUN')
    return a[0] + ': ' + ', '.join(re.findall(r'"name": "([^"]*)"', ' '.join(a[1:]))) if a else 'nothing'


def result(pc):
    return ' / '.join(said(pc, 'RESULT'))


def protection(pc):
    return ' '.join(said(pc, 'PROTECTION'))


def runs(pc):
    return [s.split(' ')[0] for s in said(pc, 'RUNS')]


def kept(pc, *names):
    return [n for n in pc.names() if n in (names or KEPT)]


def owner(g, sb=False, **kw):
    """A computer in use, with what somebody has, after the start that saw it all."""
    pc = g.pc(kw.pop('release', g.w.a), sb=sb, storage={**HAS, **kw.pop('storage', {})}, **kw)
    pc.runs('.config/autostart.sh')
    pc.start()
    return pc


def request(pc, name, text):
    pc.store('.hades-requests/' + name, text.encode() + b'\n')


def asitcomes(g):
    for sb in False, True:
        how = 'Secure Boot' if sb else 'no Secure Boot'
        pc = g.pc(g.w.a, sb=sb, storage=HAS)
        pc.runs('.config/autostart.sh')
        g.check(f'{how}, the first start with this release: nothing asked or said', ('started A', 'build | asked nothing', 0, 'nothing', False),
                (pc.start(), where(pc), questions(pc), told(pc), starts(pc) in pc.said))
        g.check(f'{how}, ... sealed, with everything as it comes', ('sealed', AS_IT_COMES), (sealed(pc), protection(pc)))
        g.check(f'{how}, ... what there was starts', ['autostart'], runs(pc))
        first = files(pc)
        want = sorted(f'{base.md5(d)}  ./{n}' for n, d in HAS.items())
        g.check(f'{how}, ... every file of the storage as it was', want, first)
        g.check(f'{how}, ... kept in two copies', list(KEPT), kept(pc))
        g.check(f'{how}, the next one: the same', ('started A', 0, 'nothing', False, ['autostart'], first),
                (pc.start(), questions(pc), told(pc), starts(pc) in pc.said, runs(pc), files(pc)))


def tell(g):
    pc = owner(g)
    pc.store(NEW, UNIT % b'light')
    g.check('a new unit: said here by its name, and once to the settings', ('started A', 'told: ' + NEW, True, 0),
            (pc.start(), told(pc), starts(pc) + NEW in pc.said, questions(pc)))
    g.check('... and it is there', True, any(f.endswith('./' + NEW) for f in files(pc)))
    g.check('... the next start says nothing', ('started A', 'nothing', False), (pc.start(), told(pc), starts(pc) in pc.said))
    pc.store('.config/autostart.sh', HAS['.config/autostart.sh'] + b'# more\n')
    g.check('one that changed', ('started A', 'told: .config/autostart.sh'), (pc.start(), told(pc)))
    pc.store(NEW, None)
    g.check('one that went: nothing', ('started A', 'nothing'), (pc.start(), told(pc)))
    pc.store(NEW, UNIT % b'light')
    g.check('... and came back as it was: nothing', ('started A', 'nothing'), (pc.start(), told(pc)))
    # (the settings set the count of the starts to 0 once the interface is up)
    pc.store('.hades-starts', b'0\n')
    pc.store(NEW, UNIT % b'a lighter')
    g.check('told in a start whose interface never came up: told again in the next one', [('started A', 'told: ' + NEW)] * 2, [(pc.start(), told(pc)) for n in range(2)])
    pc.store('.hades-starts', b'0\n')
    g.check('... and not once it did', ('started A', 'nothing'), (pc.start(), told(pc)))
    pc.store(NEW, None)
    pc.start()
    pc.store('.hades-starts', b'0\n')
    pc.store('.config/samba.conf', b'[global]\nworkgroup = HOME\n')
    pc.store('notes.txt', b'hello\n')
    g.check('two together with a file that runs nothing: the one that can', ('started A', 'told: .config/samba.conf'), (pc.start(), told(pc)))
    request(pc, 'protect', 'notices=off')
    g.check('"notices off", nobody there: as it was', ('started A', 'protect: not allowed (nobody allowed it at the computer)', AS_IT_COMES, 1),
            (pc.start(), result(pc), protection(pc), questions(pc)))
    request(pc, 'protect', 'notices=off')
    g.check('... with a yes: in force, and no list is kept', ('started A', 'protect: done', AS_IT_COMES.replace('notices=on', 'notices=off'), []),
            (pc.start('power'), result(pc), protection(pc), kept(pc)))
    pc.store(NEW, UNIT % b'light')
    g.check('... and nothing is said', ('started A', 'nothing', False, []), (pc.start(), told(pc), starts(pc) in pc.said, kept(pc)))
    request(pc, 'protect', 'notices=on')
    g.check('"notices on": nothing asked, and what is there counts as seen', ('started A', 'protect: done', AS_IT_COMES, 0, 'nothing', list(KEPT)),
            (pc.start(), result(pc), protection(pc), questions(pc), told(pc), kept(pc)))
    for n in KEPT:
        pc.write(n, pc.read(n)[:-9])
    pc.store(NEW, UNIT % b'another light')
    g.check('a list damaged in both copies: it starts, and what is there counts as seen', ('started A', 'nothing', 0), (pc.start(), told(pc), questions(pc)))


def ask(g):
    for sb in False, True:
        how = 'Secure Boot' if sb else 'no Secure Boot'
        pc = owner(g, sb)
        request(pc, 'protect', 'ask=on')
        g.check(f'{how}, "ask on": without a question, and what is there counts as seen',
                ('started A', 'protect: done', AS_IT_COMES.replace('ask=off', 'ask=on'), 0, 'nothing'),
                (pc.start(), result(pc), protection(pc), questions(pc), told(pc)))
        pc.store(NEW, UNIT % b'light')
        g.check(f'{how}, new, nobody there: turned off, and it starts', ('started A', 1, 'refused: ' + NEW), (pc.start(), questions(pc), told(pc)))
        g.check(f'{how}, ... nothing of it deleted', [f'{base.md5(UNIT % b"light")}  ./{NEW}.off'], [f for f in files(pc) if NEW in f])
        g.check(f'{how}, ... what there was as it was', (['autostart'], len(HAS) + 1), (runs(pc), len(files(pc))))
        g.check(f'{how}, ... and not asked about again', ('started A', 0, 'nothing'), (pc.start(), questions(pc), told(pc)))
        pc.store(NEW, UNIT % b'a better light')
        g.check(f'{how}, new, with a yes: it stays', ('started A', 1, 'allowed: ' + NEW, 2),
                (pc.start('power'), questions(pc), told(pc), len([f for f in files(pc) if NEW in f])))
        g.check(f'{how}, ... and not asked about again', ('started A', 0, 'nothing'), (pc.start(), questions(pc), told(pc)))
    for n in KEPT:
        pc.write(n, pc.read(n)[:-9])
    g.check('a list damaged in both copies: one question for all of it', ('started A', 1, 'allowed'), (pc.start('power'), questions(pc), told(pc).split(':')[0]))
    g.check('... and not again', ('started A', 0, 'nothing'), (pc.start(), questions(pc), told(pc)))
    request(pc, 'protect', 'ask=off')
    g.check('"ask off", nobody there: it stays', ('started A', 1, AS_IT_COMES.replace('ask=off', 'ask=on')), (pc.start(), questions(pc), protection(pc)))
    request(pc, 'protect', 'ask=off')
    g.check('... with a yes', ('started A', 1, AS_IT_COMES), (pc.start('power'), questions(pc), protection(pc)))
    pc = owner(g)
    request(pc, 'protect', 'notices=off')
    pc.start('power')
    request(pc, 'protect', 'ask=on')
    g.check('"ask on" with no list, the notices off until then: what is there counts as seen', ('started A', 'protect: done', 0, 'nothing', list(KEPT)),
            (pc.start(), result(pc), questions(pc), told(pc), kept(pc)))
    pc = owner(g, release=g.w.f)
    request(pc, 'protect', 'ask=on')
    g.check('what is new cannot be looked at: it starts, and in every start the settings say so', [('started F', 'failed: ', 0)] * 2,
            [(pc.start(), told(pc), questions(pc)) for n in range(2)])
    pc = owner(g)
    for bad in 'ask=maybe', 'none ask=on', '', 'seal=on;reboot':
        request(pc, 'protect', bad)
        g.check(f'a request that is none ({bad!r}): nothing', ('started A', 0, 'protect: not a request (taken as nothing)', AS_IT_COMES),
                (pc.start(), questions(pc), result(pc), protection(pc)))


def unseen(g):
    w = g.w

    def start(pc):
        """The release, what the settings are told, whether the screen said it, and how many times it was looked at in vain"""
        return pc.start(), told(pc), pc.lab.texts[34691] in pc.said, len([s for s in said(pc, 'SEAL') if 'what starts by itself could not be looked at' in s])

    def update(pc, release):
        pc.conf = 'LAB_UPDATE=yes\n'
        pc.update(g.release(release))
        pc.start()
        pc.conf = ''

    pc = owner(g)
    before = files(pc)
    update(pc, w.h)
    g.check('nothing changed: nobody looks', ('started H', 'nothing', False, 0), start(pc))
    pc.store(NEW, UNIT % b'light')
    g.check('something new: said once, here and to the settings', [('started H', 'unseen: ', True, 1)] + [('started H', 'nothing', False, 1)] * 2, [start(pc) for n in range(3)])
    g.check('... while nothing changes, no more is tried', ('started H', 'nothing', False, 0), start(pc))
    pc.store('.config/samba.conf', None)
    g.check('... something changes: said again, once', [('started H', 'unseen: ', True, 1), ('started H', 'nothing', False, 1)], [start(pc) for n in range(2)])
    g.check('... with everything there as it was', (['autostart'], len(before)), (runs(pc), len(files(pc))))
    update(pc, w.a)
    g.check('... and once it can be looked at, what is new since is told', ('started A', 'told: ' + NEW), (pc.start(), told(pc)))
    pc = g.pc(w.h, storage=HAS)
    g.check('the first look of all fails', ('started H', 'unseen: ', True, 1), start(pc))
    update(pc, w.a)
    g.check('... then what is there at the next one counts as seen', ('started A', 'nothing', False), (pc.start(), told(pc), starts(pc) in pc.said))
    pc.store(NEW, UNIT % b'light')
    g.check('... and what comes after it is told', ('started A', 'told: ' + NEW), (pc.start(), told(pc)))
    pc = g.pc(w.h, storage=HAS)
    pc.start()
    request(pc, 'protect', 'ask=on')
    g.check('... the same, and "ask on" before any look ended: said in every start', [('started H', 'failed: ', False, 1)] * 2, [start(pc) for n in range(2)])
    update(pc, w.a)
    g.check('... then one question for all of it', ('started A', 1, 'allowed'), (pc.start('power'), questions(pc), told(pc).split(':')[0]))
    pc = g.pc(w.f, storage=HAS)
    g.check('nor can anybody tell whether something changed: said once, and every start tries', [('started F', 'unseen: ', True, 1)] + [('started F', 'nothing', False, 1)] * 4,
            [start(pc) for n in range(5)])


def off(g):
    w = g.w
    none = 'level=none seal=off notices=off ask=off entry=off'
    for sb in False, True:
        how = 'Secure Boot' if sb else 'no Secure Boot'
        pc = owner(g, sb, flash=SCRIPTS if sb else {})
        request(pc, 'protect', 'none')
        g.check(f'{how}, nobody there: as it was', ('started A', 'protect: not allowed (nobody allowed it at the computer)', AS_IT_COMES, 'sealed'),
                (pc.start(), result(pc), protection(pc), sealed(pc)))
        request(pc, 'protect', 'none')
        g.check(f'{how}, one question for all of it, and a yes', ('started A', 'protect: done', none, 'not sealed', 1),
                (pc.start('power'), result(pc), protection(pc), sealed(pc), questions(pc)))
        # everything that a check of Hades would ask or tell about, at once
        pc.write('SYSTEM', w.b.system)
        for n, d in SCRIPTS.items():
            pc.write(n, d + b'\n')
        pc.store(NEW, UNIT % b'light')
        pc.store('.config/autostart.sh', HAS['.config/autostart.sh'] + b'# more\n')
        pc.runs('.config/autostart.sh')
        pc.store('.hades-secureboot/key', get(w.lab.path('empty.slot')))
        pc.store('.hades-secureboot/drive', None)
        pc.store('.hades-starts', b'3\n')
        before = sha(pc.read('SYSTEM'))
        g.check(f'{how}, the system of another build, changed scripts, new units, no key, three starts without the interface: nothing is asked',
                ('started B', 0, [], ' '.join(SCRIPTS), ['autostart'], 'nothing', 'not sealed'),
                (pc.start(), questions(pc), pc.asked, ran(pc), runs(pc), told(pc), sealed(pc)))
        g.check(f'{how}, ... nor said on the screen', [], re.findall(re.escape(starts(pc)) + '|cannot be checked|not allowed|Clean start', pc.said))
        g.check(f'{how}, ... and nothing is turned off or kept', (0, [], before),
                (len([f for f in files(pc) if '.off' in f]), kept(pc), sha(pc.read('SYSTEM'))))
        pc.write('SYSTEM', w.a.system)
        pc.store('.hades-secureboot/key', get(w.lab.path('pc.slot' if sb else 'empty.slot')))
        # (the settings, which ask for what follows, write it once the interface is up)
        pc.store('.hades-starts', b'0\n')
        pc.conf = 'LAB_UPDATE=placed\n'
        pc.update(w.b)
        g.check(f'{how}, an update placed by hand is installed, unasked', ('restarts', 0, 'started B', ('B', 'B')),
                (pc.start(), questions(pc), pc.start(), pc.on_flash()))
        g.check(f'{how}, ... and starts without a word', (0, []), (questions(pc), pc.asked))
        pc.conf = ''
        request(pc, 'protect', 'seal=on notices=on ask=off dma=off')
        g.check(f'{how}, as it comes again: nothing asked for that', ('started B', 'protect: done', AS_IT_COMES, 'sealed', 0),
                (pc.start(), result(pc), protection(pc), sealed(pc), questions(pc)))
        g.check(f'{how}, ... and the scripts are asked about again' if sb else f'{how}, ... and the scripts run as always',
                ('started B', *((3, 'none') if sb else (0, ' '.join(SCRIPTS)))), (pc.start(), questions(pc), ran(pc)))
    pc = owner(g, True)
    pc.conf = 'LAB_UPDATE=placed\n'
    pc.update(w.b)
    g.check('as it comes, the same update placed by hand waits for the settings', ('started A', ('A', 'A')), (pc.start(), pc.on_flash()))
    pc = owner(g)
    request(pc, 'protect', 'none')
    g.check('all of it off, and then the protection back without a word of the entry with the internal disks', ('started A', none), (pc.start('power'), protection(pc)))
    request(pc, 'protect', 'seal=on notices=on ask=off')
    g.check('... which is asked about again', ('started A', 'protect: done', AS_IT_COMES), (pc.start(), result(pc), protection(pc)))


def forged(g):
    none = decision('hades-protection', 'level none\n')
    names = 'hades-protection', 'hades-protection.2'
    for person, want, asked_ in (('', AS_IT_COMES, 1), ('power', 'level=none seal=off notices=off ask=off entry=off', 1)):
        pc = owner(g, True)
        for n in names:
            pc.write(n, none)
        g.check(f'Secure Boot, written without the signature, {"a yes" if person else "nobody there"}: asked once', ('started A', want, asked_),
                (pc.start(person), protection(pc), questions(pc)))
        g.check('... and not again', ('started A', want, 0), (pc.start(), protection(pc), questions(pc)))
    pc = owner(g)
    for n in names:
        pc.write(n, none[:-9])
    g.check('damaged in both copies: sealed, and what is new is asked about', ('started A', 'sealed', AS_IT_COMES.replace('ask=off', 'ask=on')),
            (pc.start(), sealed(pc), protection(pc)))


def clean(g):
    for sb in False, True:
        how = 'Secure Boot' if sb else 'no Secure Boot'
        lang = '.kodi/addons/resource.language.es_es/'
        pc = owner(g, sb, storage={lang + 'addon.xml': b'<addon id="resource.language.es_es"><extension point="kodi.resource.language"/></addon>',
                                   lang + 'resources/strings.po': b'msgid ""\n',
                                   '.kodi/userdata/guisettings.xml': b'<settings><setting id="locale.language">resource.language.es_es</setting></settings>\n'})
        before, seen = files(pc), [pc.read(n) for n in KEPT]
        request(pc, 'clean', 'once')
        g.check(f'{how}, asked for in the settings: nothing asked here, sealed', ('started A', 0, 'sealed', ['asked es_es']),
                (pc.start(), questions(pc), sealed(pc), said(pc, 'CLEAN')))
        g.check(f'{how}, ... nothing of the person runs', [], runs(pc))
        g.check(f'{how}, ... and the list of what was seen before is as it was', [True, True], [pc.read(n) == s for n, s in zip(KEPT, seen)])
        g.check(f'{how}, ... every file is there, as it was', before, files(pc))
        g.check(f'{how}, ... in a folder from which no program runs', [True, True, True],
                [w in next((m for m in said(pc, 'MOUNT') if m.startswith('/storage/your-storage ')), '').split(' ')[-1].split(',') for w in ('nosuid', 'nodev', 'noexec')])
        g.check(f'{how}, ... and the storage of the system is a new one', ('.kodi', 'tmpfs'),
                (' '.join(h for h in said(pc, 'HOME')[0].split(' ') if h not in ('your-storage', '.cache', '.config')),
                 next((m.split(' ')[1] for m in said(pc, 'MOUNT') if m.startswith('/storage ')), '')))
        g.check(f'{how}, ... which is said', True, 'Clean start: running without your add-ons and settings.' in pc.said)
        g.check(f'{how}, the next start is as always', ('started A', ['autostart'], before, [''], 'nothing'),
                (pc.start(), runs(pc), files(pc), said(pc, 'CLEAN'), told(pc)))
    for name in 'clean-start', 'CLEAN-START.TXT':
        pc.write(name, b'x')
        g.check(f'{name} on the boot partition', ('started A', [], ['file es_es'], before), (pc.start(), runs(pc), said(pc, 'CLEAN'), files(pc)))
        g.check('... used up: the next start is as always', ('started A', ['autostart'], False), (pc.start(), runs(pc), any(n.lower().startswith('clean') for n in pc.names())))
    pc.folder('clean-start')
    g.check('an empty folder of that name', ('started A', [], ['file es_es']), (pc.start(), runs(pc), said(pc, 'CLEAN')))
    g.check('... used up', ('started A', ['autostart'], False), (pc.start(), runs(pc), any(n.lower().startswith('clean') for n in pc.names())))
    pc.store('.hades-requests/clean', b'always\n')
    g.check('a request that is none: as always, and said', ('started A', ['autostart'], 'clean: not a request (taken as nothing)'), (pc.start(), runs(pc), result(pc)))
    # the interface that does not come up
    for n in range(4):
        got = pc.start()
    g.check('no count of starts (the interface never came up here): never offered', ('started A', 0, ['autostart']), (got, questions(pc), runs(pc)))
    for person, want in ('', ([''], ['autostart'])), ('power', (['offered es_es'], [])):
        pc.store('.hades-starts', b'0\n')
        seen = [(pc.start(), questions(pc)) for n in range(3)]
        g.check('three starts without the interface', [('started A', 0)] * 3, seen)
        g.check(f'the fourth asks, {"a yes" if person else "nobody there"}', ('started A', 1, *want), (pc.start(person), questions(pc), said(pc, 'CLEAN'), runs(pc)))
        g.check('... and the next one does not', ('started A', 0, ['autostart']), (pc.start(), questions(pc), runs(pc)))


def build(g):
    w = g.w
    slot = lambda pc: b'BEGIN PRIVATE KEY' in pc.stored('.hades-secureboot/key')
    marks = 'hades-sb-key', 'hades-sb-key.2'

    def prepared(who=''):
        pc = g.pc(w.a, sb=True, storage=HAS)
        pc.runs('.config/autostart.sh')
        pc.start()
        pc.conf = 'LAB_UPDATE=other\n'
        pc.another(w.x)
        return pc
    pc = prepared()
    before = sha(pc.read('KERNEL'))
    g.check('Secure Boot, nobody there: not installed, and it starts as it was', ('started A', ('A', 'A'), before, True, 1),
            (pc.start(), pc.on_flash(), sha(pc.read('KERNEL')), slot(pc), questions(pc)))
    pc = prepared()
    g.check('Secure Boot, a yes: installed', ('restarts', 2, ('X', 'X')), (pc.start('power'), questions(pc), pc.on_flash()))
    g.check('... its kernel signed for this computer', True, w.lab.signed_by(pc.read('KERNEL')))
    g.check('... the key of this computer erased from the drive', (False, []), (slot(pc), kept(pc, *marks)))
    g.check('... what follows was said before the yes', True, 'updates of this build' in pc.said or 'its own updates' in pc.said)
    pc.conf = ''
    g.check('... and it starts, with Secure Boot', 'started X', pc.start())
    pc = prepared()
    g.check('the drive is prepared, and Secure Boot is off: installed as on any other, with no second question', ('restarts', 1, ('X', 'X')),
            (pc.start('power', secureboot=False), questions(pc), pc.on_flash()))
    g.check('... its kernel as it came, and the key kept', (False, True), (w.lab.signed_by(pc.read('KERNEL')), slot(pc)))
    pc.conf = ''
    g.check('... and it starts', 'started X', pc.start(secureboot=False))


GROUPS = {f.__name__: f for f in (asitcomes, tell, ask, unseen, off, forged, clean, build)}
I = 'init'
# (its name, the file, the group that must fail, what is wrong, the text and what is in its place)
MUTANTS = (
    ('O1', I, 'asitcomes', 'what was there on the day of the update is told as new', '    how=first kept=""', '    how=damaged kept=""'),
    ('O2', I, 'tell', 'what was seen is not kept', '|| sync\n  hades_decision_keep hades-autorun <$d/list\n', '|| sync\n'),
    ('O24', I, 'tell', 'what nobody could read is not told again', 'in 2 | 3 | asked) how=again look=yes ;; esac', 'in x) ;; esac'),
    ('O3', I, 'tell', 'told with the notices off', '  if [ "$HADES_NOTICES" != yes ] && [ "$HADES_ASK" != yes ]; then\n    # (nothing is told', '  if false; then\n    # (nothing is told'),
    ('O4', I, 'ask', 'nobody is asked', '    if ! hades_confirm autorun "$(cat $d/names)"; then', '    if false; then'),
    ('O5', I, 'ask', 'what was there when asking was turned on is asked about', '  elif [ "$HADES_ASK" = yes ] && [ -z "$HADES_ASK_NEW" ]; then', '  elif [ "$HADES_ASK" = yes ]; then'),
    ('O6', I, 'ask', 'with a damaged list, what is there counts as seen', '    how=damaged kept=""', '    how=first kept=""'),
    ('O23', I, 'ask', 'nobody is told that nothing was asked', "      printf 'failed\\n[]\\n' >/dev/.hades_autorun\n", '      :\n'),
    ('O25', I, 'unseen', 'nobody is told', '      if [ -z "$n" ] || [ "$n" = 0 ]; then\n', '      if false; then\n'),
    ('O26', I, 'unseen', 'told in every start', '      if [ -z "$n" ] || [ "$n" = 0 ]; then\n', '      if true; then\n'),
    ('O27', I, 'unseen', 'tried in every start', '      [ "$n" != 3 ] || [ "$sum" = none ] || return 0\n', ''),
    ('O28', I, 'unseen', 'not tried where nobody can tell what changed', '[ "$n" != 3 ] || [ "$sum" = none ] || return 0', '[ "$n" != 3 ] || return 0'),
    ('O29', I, 'unseen', 'what was seen before is lost', "        grep -v '^sum \\|^failed ' $d/kept; } >$d/list\n", '        true; } >$d/list\n'),
    ('O30', I, 'unseen', 'what nobody could look at counts as seen for who chose to be asked', '      how=damaged look=yes\n', '      :\n'),
    ('O7', I, 'ask', 'less protection without a question', '  if [ -n "$facts" ]; then\n    rm -f "$f"', '  if false; then\n    rm -f "$f"'),
    ('O8', I, 'ask', 'a request with other words is taken', '      *) bad=yes ;;\n    esac\n  done\n  if [ -z "$line" ] ||', '      *) ;;\n    esac\n  done\n  if [ -z "$line" ] ||'),
    ('O9', I, 'off', 'with every protection off, new things are told', '    HADES_LEVEL=none HADES_NOTICES=no HADES_ENTRY=no\n    return 0', '    HADES_LEVEL=none HADES_ENTRY=no\n    return 0'),
    ('O31', I, 'off', 'the entry with the disks goes on unasked when the protection comes back', '    [ "$HADES_LEVEL" != none ] || HADES_ENTRY=yes\n', ''),
    ('O10', I, 'off', '... a clean start is offered', '&& [ ! -L "$f" ] && ! hades_off &&', '&& [ ! -L "$f" ] &&'),
    ('O11', I, 'off', '... the scripts wait for a yes', '  hades_off && return 0\n  hades_drive_setup', '  hades_drive_setup'),
    ('O12', I, 'off', '... an update placed by hand waits', '  if hades_off; then\n    hades_update_say "an update placed', '  if false; then\n    hades_update_say "an update placed'),
    ('O13', I, 'off', '... the start is sealed', '    if hades_off; then\n      HADES_UNSEALED_IS=yes', '    if false; then\n      HADES_UNSEALED_IS=yes'),
    ('O14', I, 'forged', 'a choice that is not signed is in force', """hades_protection_set "$(echo "$t" | grep -x 'ask on')\"""", 'hades_protection_set "$t"'),
    ('O15', I, 'forged', 'a damaged choice asks nothing', '    2)\n      HADES_ASK=yes\n', '    2)\n'),
    ('O16', I, 'clean', 'a program runs from the storage of the drive', '  mount -o remount,bind,nosuid,nodev,noexec $HADES_STORE ||', '  true ||'),
    ('O17', I, 'clean', 'offered again after a "no"', '        n=asked\n', ''),
    ('O18', I, 'clean', 'the file on the boot partition stays', '      hades_flash_open rm -f "$f"\n    fi\n    if [ -e "$f" ]; then', '      :\n    fi\n    if false; then'),
    ('O19', I, 'clean', 'the list of what was seen is made of a clean start', '      [ -n "$HADES_CLEAN" ] || hades_autorun\n', '      hades_autorun\n'),
    ('O20', I, 'build', 'signed for this computer without the second question', '    if ! hades_confirm othersb "$(hades_sb_build)" "$facts"; then', '    if false; then'),
    ('O21', I, 'build', 'the key stays with a build that does not sign', '    [ $own = yes ] || HADES_SB_KEY_GOES=yes\n', ''),
    ('O22', I, 'build', 'refused on a prepared drive with Secure Boot off', '  if [ "$HADES_DRIVE_SB" != yes ] && { [ "$HADES_OTHER" = yes ] || [ $own = no ]; }; then', '  if false; then'),
)


class Own(World):
    def __init__(self, tree, build_, uml, work, old):
        super().__init__(tree, build_, uml, work, LATE)
        # (a build that is not of Hades: nothing in it signs, asks or checks)
        self.x = Release(self.lab, 'X', 'b', get(os.path.join(old, 'init')).decode(),
                         self.lab.make_system('sys-x', 'LibreELEC Hades X', (('lab-late.sh', LATE),)), verity=False)
        # (a system whose hades-autorun cannot work)
        self.f = Release(self.lab, 'F', 'a', self.init, self.lab.make_system('sys-f', 'LibreELEC Hades F', (
            ('lab-late.sh', LATE), ('usr/lib/libreelec/hades-autorun.table', b'')), python=True))
        # (one where only the sum of all of it can be made)
        self.h = Release(self.lab, 'H', 'a', self.init, self.lab.make_system('sys-h', 'LibreELEC Hades H', (
            ('lab-late.sh', LATE), ('usr/lib/libreelec/hades-autorun', b'raise SystemExit("broken")\n', 0o755)), python=True))


if __name__ == '__main__':
    base.main(Own(*sys.argv[1:6]), sys.argv[6:], GROUPS, MUTANTS)
