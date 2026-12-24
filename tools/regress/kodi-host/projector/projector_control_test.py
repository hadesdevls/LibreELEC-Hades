#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""projector_control_test.py: the control of the projector (xbmc/network/ProjectorControl.cpp, built as it is with
projector_control_stub.py) against the projectors of projector_sims.py: what is sent to it and when, with what goes
wrong. A PC that goes off tells it first and never waits long; nothing is sent that nobody chose; the thread of the
interface never waits for it.

usage: projector_control_test.py <projector_control_cli>
Prints "ok: ..." or "FAIL: ..." for each check and "PROJECTOR-CONTROL PASSED" or "PROJECTOR-CONTROL FAILED (n)".
"""
import itertools
import os
import re
import subprocess
import sys
import tempfile
import threading
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import projector_sims
from projector_sims import EpsonOfManual, JvcOfManual

CLI = sys.argv[1]
LOCK = threading.Lock()
HOSTS = itertools.count(2)
# (the port is that of the protocol: the addresses are of this process, so that another run at the same time has its own)
NET = '127.%d.%d' % (1 + os.getpid() // 250 % 250, 1 + os.getpid() % 250)
MEMORY = 'hades-projector.txt'
JVC_PORT, EPSON_PORT = 20554, 3629


def check(cond, what):
    with LOCK:
        projector_sims.check(cond, what)


def jvc(**opts):
    opts.setdefault('model', 'B8A2')
    return JvcOfManual(host=NET + '.%d' % next(HOSTS), port=JVC_PORT, **opts)


def boot():
    with open('/proc/sys/kernel/random/boot_id', encoding='ascii') as f:
        return f.read().strip()


def run(host, *ops, brand=1, memory=None):
    """the control with a projector at that address: what it said, and its file afterwards"""
    with tempfile.TemporaryDirectory() as folder:
        if memory:
            with open(folder + '/' + MEMORY, 'w', encoding='ascii') as f:
                f.write(memory + '\n')
        p = subprocess.run([CLI, folder, 'set==%d' % brand, 'set=address=' + host, 'set=confirmed=' + host, *ops],
                           capture_output=True, text=True, timeout=240)
        if p.returncode != 0:
            check(False, 'projector_control_cli exits 0 (exit %d): %s' % (p.returncode, p.stderr[-900:]))
        out = p.stdout.splitlines()
        try:
            with open(folder + '/' + MEMORY, encoding='ascii') as f:
                kept = f.read().split()
        except OSError:
            kept = []
    slow = [line for line in out if line.startswith('SLOW')]
    check(not slow, 'the interface never waits for the projector (%s)' % slow)
    return out, kept


def ops_of(sim):
    return [c[1] for c in sim.commands if c[0] == 'op']


def went(out):
    """the seconds that the PC waited for each time it went"""
    return [float(line.split()[2]) for line in out if line.startswith('WENT')]


def said(out, head):
    return [line[len(head) + 1:] for line in out if line.startswith(head + ' ')]


OFF = 'set=poweroff=true'
ON = 'set=poweron=true'
MINE = '1 %s 1 0 -1 0 0'
OTHERS = '1 %s 0 0 -1 0 0'


def as_it_comes():
    s = jvc()
    out, kept = run(s.host, 'start', 'for=3', 'woke', 'for=2', 'goes=off', 'for=1', 'restarts', 'for=1')
    s.stop()
    check(s.connections == 0, 'with a projector chosen and nothing else, nothing is sent to it, on, off or asleep (%d)' % s.connections)
    check(len(went(out)) == 1 and went(out)[0] < 0.2, 'and the PC goes at once (%s)' % went(out))
    s = jvc()
    out, kept = run(s.host, 'set==0', ON, OFF, 'set=hours=true', 'set=kinds=sdr.light=1', 'feed=sdr', 'start', 'for=5', 'goes=off', 'for=1')
    s.stop()
    check(s.connections == 0 and len(went(out)) == 1 and went(out)[0] < 0.2, 'nor with none chosen, whatever else is set')
    s = jvc()
    out, kept = run(s.host, 'set=confirmed=', ON, OFF, 'set=kinds=sdr.light=1', 'feed=sdr', 'start', 'look=1', 'for=5', 'goes=off', 'for=1')
    s.stop()
    check(s.connections == 0 and went(out) and went(out)[0] < 0.2, 'nor to an address that is not of the home and nobody confirmed')


def off_mine():
    s = jvc()
    out, kept = run(s.host, OFF, 'start', 'for=1', 'goes=off', 'for=5', memory=MINE % boot())
    s.stop()
    check(ops_of(s) == ['PW0'], 'one that Hades turned on goes off with the PC (%s)' % ops_of(s))
    check(len(went(out)) == 1 and 0.0 < went(out)[0] < 3.0, 'and then the PC goes (%s)' % went(out))
    check(not said(out, 'QUESTION') and kept[2:4] == ['0', '0'], 'nothing is asked, and it is no longer its own (%s)' % kept)


def off_of_others():
    s = jvc()
    out, kept = run(s.host, OFF, 'start', 'for=1', 'goes=off', 'for=20', memory=OTHERS % boot())
    s.stop()
    check(ops_of(s) == [] and len(said(out, 'QUESTION')) == 1, 'one that somebody else turned on: asked at the TV, and with no answer it stays on (%s)' % ops_of(s))
    check(len(went(out)) == 1 and 14.0 < went(out)[0] < 19.0, 'and the PC goes when the question does (%s)' % went(out))


def off_yes():
    s = jvc()
    out, kept = run(s.host, OFF, 'start', 'for=1', 'answer=1', 'goes=off', 'for=6', memory=OTHERS % boot())
    s.stop()
    check(ops_of(s) == ['PW0'] and len(went(out)) == 1 and went(out)[0] < 5.0, 'yes: it is turned off, and the PC goes (%s, %s)' % (ops_of(s), went(out)))


def off_no():
    s = jvc()
    out, kept = run(s.host, OFF, 'start', 'for=1', 'answer=-1', 'goes=suspend', 'for=4', memory=OTHERS % boot())
    s.stop()
    check(ops_of(s) == [] and len(went(out)) == 1 and went(out)[0] < 3.0, 'no: it stays on, and the PC sleeps (%s, %s)' % (ops_of(s), went(out)))


def off_already():
    s = jvc(power='0')
    out, kept = run(s.host, OFF, 'start', 'for=1', 'goes=off', 'for=4', memory=MINE % boot())
    s.stop()
    check(ops_of(s) == [] and not said(out, 'QUESTION') and len(went(out)) == 1 and went(out)[0] < 3.0, 'one that is off already: nothing (%s)' % ops_of(s))


def off_mute():
    s = jvc(silent=(), mute=True)
    s.serve = lambda conn: s.recv_until(conn, b'never')
    out, kept = run(s.host, OFF, 'start', 'for=1', 'goes=off', 'for=12', memory=MINE % boot())
    s.running = False
    check(len(went(out)) == 1 and went(out)[0] < 8.0, 'one that says nothing: the PC goes in a few seconds (%s)' % went(out))


def off_nobody():
    out, kept = run(NET + '.250', OFF, 'start', 'for=1', 'goes=off', 'for=8', memory=MINE % boot())
    check(len(went(out)) == 1 and went(out)[0] < 5.0, 'nobody there: the PC goes (%s)' % went(out))


def off_twice():
    s = jvc()
    out, kept = run(s.host, OFF, 'start', 'for=1', 'goes=off', 'goes=off', 'for=6', 'goes=suspend', 'for=4', memory=MINE % boot())
    s.stop()
    check(ops_of(s) == ['PW0'], 'asked twice to go, it is told once (%s)' % ops_of(s))
    check(1 <= len(went(out)) <= 3, 'and the PC goes (%s)' % went(out))


class MovesSlowly(JvcOfManual):
    """a lens that takes a minute to get there: acknowledged when it has"""

    def serve(self, conn):
        send = conn.sendall

        class Slow:
            def __getattr__(self, name):
                return getattr(conn, name)

            def sendall(_, data):
                if self.commands[-1] == ('op', 'INML1'):
                    self.moving.wait(60)
                send(data)
        super().serve(Slow())


def off_while_the_lens_moves():
    s = MovesSlowly.__new__(MovesSlowly)
    s.moving = threading.Event()
    MovesSlowly.__init__(s, model='B8A2', host=NET + '.%d' % next(HOSTS), port=JVC_PORT)
    timer = threading.Timer(30, s.moving.set)
    timer.start()
    out, kept = run(s.host, OFF, 'start', 'look=1', 'for=4', 'askmemory=2', 'for=1.5', 'goes=off', 'for=28', memory=MINE % boot())
    s.moving.set()
    s.running = False
    check('INML1' in ops_of(s), 'the lens is on its way (%s)' % ops_of(s))
    check(len(went(out)) == 1 and went(out)[0] < 8.5, 'the PC does not wait until a lens gets there (%s)' % went(out))


def on_with_the_pc():
    s = jvc(power='0', warm=2)
    out, kept = run(s.host, ON, 'start', 'for=6')
    s.stop()
    check(ops_of(s) == ['PW1'] and kept[1:3] == [boot(), '1'], 'the first start of Kodi since the PC was turned on turns it on (%s, %s)' % (ops_of(s), kept))
    s = jvc(power='0')
    out, kept = run(s.host, ON, 'start', 'for=3', memory=MINE % boot())
    s.stop()
    check(s.connections == 0, 'another start of Kodi alone does not (%d)' % s.connections)
    s = jvc()
    out, kept = run(s.host, ON, 'start', 'for=3', memory=MINE % 'another')
    s.stop()
    check(ops_of(s) == [] and kept[2] == '0', 'one that is on already is left as it is, and is not its own (%s, %s)' % (ops_of(s), kept))
    s = jvc(power='0')
    out, kept = run(s.host, 'start', 'for=3', memory='1 another 1 1 -1 0 0')
    s.stop()
    check(s.connections == 0 and kept[1:4] == [boot(), '1', '0'], 'and after a restart from here it still is (%s)' % kept)


def on_when_it_wakes():
    s = jvc(power='0')
    out, kept = run(s.host, ON, 'start', 'for=2', 'woke', 'for=3', memory=OTHERS % boot())
    s.stop()
    check(ops_of(s) == ['PW1'] and kept[2] == '1', 'the PC wakes: it is turned on (%s)' % ops_of(s))


def on_with_a_late_network():
    host = NET + '.%d' % next(HOSTS)
    later = []
    timer = threading.Timer(4, lambda: later.append(JvcOfManual(model='B8A2', power='0', host=host, port=JVC_PORT)))
    timer.start()
    out, kept = run(host, ON, 'start', 'for=13')
    later[0].stop()
    check(ops_of(later[0]) == ['PW1'], 'a network that comes up later: tried again (%s)' % ops_of(later[0]))


def restarts_keep_it():
    s = jvc()
    out, kept = run(s.host, OFF, 'start', 'for=1', 'restarts', 'for=1', memory=MINE % boot())
    s.stop()
    check(ops_of(s) == [] and kept[2:4] == ['1', '1'], 'a restart turns nothing off, and is written (%s)' % kept)


# (a picture of 2.40:1 the whole time)
LENS = ('set=lens=true', 'set=lensnarrow=1', 'set=lenswide=4', 'shape=2.4')
KINDS = 'set=kinds=hdr10.light=1 hdr10.gamma=15 hdr10.aperture=1 sdr.light=0'


def what_goes_with_a_film():
    s = jvc()
    out, kept = run(s.host, KINDS, 'set=modehdr10=4', 'play=1', 'feed=hdr10', 'start', 'for=8', 'feed=sdr', 'for=7')
    s.stop()
    check(ops_of(s) == ['PMPM04', 'PMLP1', 'PMGT15', 'PMLP0'], 'HDR10: its picture mode, then its light and its gamma; SDR: its light (%s)' % ops_of(s))
    check(not said(out, 'NOTICE'), 'what this model does not have is left out, with no notice (%s)' % said(out, 'NOTICE'))


def what_is_refused():
    s = jvc(refuse=('PMLP1',))
    # (the lens has somewhere to go once it was refused for the first time)
    out, kept = run(s.host, KINDS, *LENS[:-1], 'play=1', 'feed=hdr10', 'start', 'for=4', LENS[-1], 'for=32', 'feed=sdr', 'for=6',
                    'feed=hdr10', 'for=6')
    s.stop()
    sent = ops_of(s)
    lens = sent.index('INML3') if 'INML3' in sent else -1
    check(sent[:1] == ['PMLP1'] and lens > 0 and sent[lens + 1:].count('PMLP1') >= 2 and sent.count('PMLP1') == 4,
          'refused: the lens does not wait for it, and it is tried four times (%s)' % sent)
    check(sent[-3:] == ['PMGT15', 'PMLP0', 'PMGT15'], 'the rest is sent all the same, and the next film does not wait for it again')
    check(len(said(out, 'NOTICE')) == 1, 'and it is said once (%s)' % said(out, 'NOTICE'))


def a_film_before_who_looks():
    s = jvc()
    out, kept = run(s.host, KINDS, 'set=modehdr10=4', 'start', 'look=1', 'for=5', 'play=1', 'feed=hdr10', 'for=9', 'ask=gamma:08', 'for=4')
    s.stop()
    check(ops_of(s) == ['PMPM04', 'PMLP1', 'PMGT15', 'PMGT08'], 'while somebody looks, a film has what goes with it, and what they ask is done (%s)' % ops_of(s))
    check('ASKED waits' in out, 'asked')


def goes_away():
    s = jvc(late={'PMGC': 4}, late_times=99)
    out, kept = run(s.host, 'start', 'look=1', 'for=4', 'stop')
    s.running = False
    stopped = [float(x) for x in said(out, 'STOPPED')]
    check(stopped and stopped[0] < 900, 'Kodi ends while a projector is being waited for: at once (%s ms)' % stopped)


def the_log():
    s = jvc()
    out, kept = run(s.host, 'start', 'look=1', 'for=9', 'ask=gamma:08', 'for=9', 'look=0', 'for=14')
    s.stop()
    log, rest = said(out, 'LOG'), said(out, 'DEBUG')
    asked = [line for line in rest if 'sent: ?' in line]
    check(len(asked) > 40 and not [line for line in log if 'sent: ' in line or 'received: ' in line],
          'somebody looks for a while: the questions are for the debug level (%d, %s)' % (len(asked), log))
    check([line.split(': ', 2)[2][:24] for line in log[1:]] == ['it is on, B8A2', 'it says mode=0B light=2 ', 'by hand: gamma=08: done'],
          'and in the log there are what it is, what it has and what was changed (%s)' % log)
    s = jvc()
    out, kept = run(s.host, KINDS, 'set=modehdr10=4', 'play=1', 'feed=hdr10', 'start', 'for=8', 'test')
    s.stop()
    log = said(out, 'LOG')
    test = next((i for i, line in enumerate(log) if 'test of the connection' in line), len(log))
    film = [line for line in log[:test] if 'sent: ' in line or 'connected' in line or line.endswith('closed')]
    check(len(film) == 5 and 'connected to' in film[0] and all('sent: !' in line for line in film[1:4]) and film[4].endswith('closed'),
          'a film: the connection and what is changed, not what is asked (%s)' % film)
    check(sum('sent: ?' in line for line in log[test:]) == 2 and sum('received: ' in line for line in log[test:]) == 6,
          'the test of the connection: all of it (%s)' % log[test:])
    s = jvc(power='0')
    out, kept = run(s.host, KINDS, 'play=1', 'feed=hdr10', 'start', 'for=20')
    s.stop()
    log, rest = said(out, 'LOG'), said(out, 'DEBUG')
    check(s.connections >= 2 and sum('it is standby' in line for line in log) == 1 and sum('it is standby' in line for line in rest) >= 1 and
          sum('connected to' in line for line in log) == 1, 'one that is off, asked again and again: said once (%d, %s)' % (s.connections, log))


def the_hours():
    s = jvc()
    out, kept = run(s.host, 'set=hours=true', 'set=hourslimit=1300', 'start', 'for=34', memory='1 %s 0 0 5 1300 0' % boot())
    s.stop()
    check(len(said(out, 'NOTICE')) == 1 and said(out, 'NOTICE')[0].startswith('66418 1234 1300'), 'less than 100 h to the limit that was written: said once (%s)' % said(out, 'NOTICE'))
    check(kept[4:] == ['10', '1300', '1'] and ops_of(s) == [], 'and kept (%s)' % kept)


def epson():
    s = EpsonOfManual(host=NET + '.%d' % next(HOSTS), port=EPSON_PORT, slow_power=30)
    out, kept = run(s.host, OFF, 'start', 'for=1', 'goes=off', 'for=9', brand=4, memory=MINE % boot())
    s.running = False
    check(('cmd', 'PWR OFF') in s.commands and len(went(out)) == 1 and went(out)[0] < 8.0, 'an Epson is told, and says so only once it is off: the PC does not wait for it (%s)' % went(out))


with ThreadPoolExecutor(32) as pool:
    for done in [pool.submit(f) for f in (
            as_it_comes, off_mine, off_of_others, off_yes, off_no, off_already, off_mute, off_nobody, off_twice,
            off_while_the_lens_moves, on_with_the_pc, on_when_it_wakes, on_with_a_late_network, restarts_keep_it,
            what_goes_with_a_film, what_is_refused, a_film_before_who_looks, goes_away, the_log, the_hours, epson)]:
        done.result()
check(re.fullmatch(r'[0-9a-f-]{36}', boot()) is not None, 'the kernel says which start this is')

print('%d checks' % projector_sims.CHECKS)
print('PROJECTOR-CONTROL PASSED' if projector_sims.FAILS == 0 else 'PROJECTOR-CONTROL FAILED (%d)' % projector_sims.FAILS)
sys.exit(1 if projector_sims.FAILS else 0)
