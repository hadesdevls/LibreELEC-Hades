#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""projector_panel_test.py: the projector's own controls (xbmc/network/ProjectorPanel.cpp and ProjectorCommands.h)
against projectors that answer as the documents of JVC and Epson say (projector_sims.py), and as they should not: late,
half an answer, the answer to something else, nothing, a connection that ends, and models that lack what others have.

usage: projector_panel_test.py <projector_panel_cli>
Prints "ok: ..." or "FAIL: ..." for each check and "PROJECTOR-PANEL PASSED" or "PROJECTOR-PANEL FAILED (n)".
"""
import os
import subprocess
import sys
import threading
import time
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import projector_sims
from projector_sims import Adcp, EpsonOfManual, JVC_MODELS, JvcOfManual, free_port

CLI = sys.argv[1]
LOCK = threading.Lock()


def check(cond, what):
    with LOCK:
        projector_sims.check(cond, what)


class Said:
    def __init__(self, out):
        self.puts, self.told, self.ran, self.logs, self.diary, self.turned = [], [], [], [], [], None
        for line in out.splitlines():
            head, _, rest = line.partition(' ')
            if head == 'PUT':
                self.puts.append(rest.partition(' ')[2])
            elif head == 'RAN':
                self.ran.append(float(rest))
            elif head == 'LOG':
                self.logs.append(rest)
            elif head == 'DIARY':
                self.diary.append(rest)
            elif head == 'TURNED':
                self.turned = int(rest)
            elif head == 'TOLD':
                key, _, value = rest.partition('=')
                if key == 'power':
                    self.told.append({'items': {}, 'refused': [], 'last': '', 'wanted': {}, 'lately': [], 'shown': {}})
                self.told[-1][key] = value
            elif head == 'ITEM':
                key, _, value = rest.partition(' ')
                self.told[-1]['items'][key] = value
            elif head == 'REFUSED':
                self.told[-1]['refused'].append(rest)
            elif head in ('WANTED', 'SHOWN'):
                key, _, value = rest.partition(' ')
                self.told[-1][head.lower()][key] = value
            elif head == 'LATELY':
                self.told[-1]['lately'].append(rest)
            elif head == 'LAST':
                self.told[-1]['last'] = rest


def panel(kind, port, *ops):
    p = subprocess.run([CLI, kind, str(port)] + list(ops), capture_output=True, encoding='utf-8', errors='backslashreplace', timeout=180)
    if p.returncode != 0:
        check(False, 'projector_panel_cli exits 0 (exit %d): %s' % (p.returncode, p.stderr[-600:]))
    return Said(p.stdout)


def refs(sim):
    return [c[1] for c in sim.commands if c[0] == 'ref']


def ops(sim):
    return [c[1] for c in sim.commands if c[0] == 'op']


# ---- each model is asked only what its document has, and all of what Hades shows of it
ITEMS = {'PMPM': 'mode', 'PMLP': 'light', 'PMCV': 'laser', 'PMDC': 'dynamic', 'PMDI': 'aperture', 'PMBK': 'black',
         'PMAN': 'clearblack', 'PMGT': 'gamma', 'PMGC': 'gammabase', 'PMCL': 'temperature', 'PMPR': 'profile',
         'PMHL': 'hdrlevel', 'PMHP': 'hdrprocess', 'PMCT': 'content', 'PMTM': 'tonemapping', 'PMNM': 'optimizer',
         'PMNL': 'optimizerlevel', 'PMUS': 'eshift', 'PMGM': 'graphic', 'PMCM': 'motion', 'PMLL': 'latency',
         'ISIL': 'inputlevel', 'ISMA': 'mask', 'INVS': 'anamorphic', 'INLL': 'lenslock', 'INIP': 'pattern', 'IS3D': 'stereo',
         'IFLT': 'hours', 'PMLA': 'iris', 'IFIS': 'source', 'IFRH': 'width', 'IFRV': 'height', 'IFFV': 'rate',
         'IFDC': 'depth', 'IFXV': 'space', 'IFCM': 'colorimetry', 'IFHR': 'hdr', 'IFLR': 'link', 'IFMC': 'maxcll',
         'IFMF': 'maxfall', 'IFSV': 'version', 'INMA': 'name10', **{'INM%d' % n: 'name%d' % n for n in range(1, 10)}}
# (the document of 2024 contradicts itself in the values of Clear Motion Drive: it is not asked there; and a model that is
# in none of them is asked only what the four give alike)
NOT_ASKED = {'D8A2': {'PMCM'}, 'E9A1': {'INM%s' % n for n in '6789A'}}
def looks(model):
    table = JVC_MODELS[model]
    s = JvcOfManual(model=model)
    a = panel('jvc', s.port, 'look=1', 'run=20', 'told')
    s.stop()
    asked = [r for r in refs(s) if r not in ('PW', 'MD')]
    want = {k for k in table if k not in NOT_ASKED.get(model, ())}
    check(set(asked) <= set(table), '%s: asked nothing that its document does not have (%s)' % (model, sorted(set(asked) - set(table))))
    check(set(asked) == want, '%s: asked all that Hades knows of it (missing %s)' % (model, sorted(want - set(asked))))
    check(len(asked) == len(set(asked)), '%s: once each' % model)
    t = a.told[0]
    check(t['power'] == 'on' and t['model'] == model and t['reading'] == '0', '%s: on, its model known, all asked (%s)' % (model, t))
    check(t['items'] == {ITEMS[k]: table[k][0].rstrip() if k.startswith('INM') else table[k][0] for k in want},
          '%s: each value as the projector says it' % model)
    check(ops(s) == [], '%s: nothing is changed by looking' % model)
    check(s.connections == 1, '%s: in one connection (%d)' % (model, s.connections))


def scenario_1():
    # set, read back, and what is not in the list of the model goes nowhere
    s = JvcOfManual(model='B8A2')
    a = panel('jvc', s.port, 'look=1', 'run=20', 'set=gamma:08', 'run=5', 'told', 'set=gamma:10', 'set=gamma:99', 'set=hdrprocess:0',
              'set=aperture:1', 'set=laser:006C', 'set=laser:00DC', 'set=hours:0001', 'set=mode:06', 'run=2', 'set=laser:00C8', 'run=5', 'told')
    s.stop()
    check(a.puts[0] == 'waits' and 'PMGT08' in ops(s), 'gamma 2.4 of an NZ800 is PMGT08 (%s)' % ops(s))
    check(a.told[0]['items']['gamma'] == '08' and a.told[0]['last'] == '1 done', 'and it is read back (%s)' % a.told[0]['last'])
    check(refs(s).count('PMGT') == 2, 'read before and after')
    check(a.puts[1:9] == ['not that'] * 8, 'THX, a number that is none, "HDR10+" that is only said, the aperture of a lamp, the laser under low '
          'and over high, the hours and the mode THX are refused here (%s)' % a.puts[1:9])
    check(ops(s) == ['PMGT08', 'PMCV00C8'], 'none of them reaches the projector (%s)' % ops(s))
    check(a.told[1]['items']['laser'] == '00C8', 'the laser at 200')


def scenario_2():
    # a finger that slides, and too much at once
    s = JvcOfManual(model='B8A2')
    a = panel('jvc', s.port, 'look=1', 'run=20', *['set=laser:%04X' % n for n in range(120, 200, 4)], 'run=5', 'told',
              *['memory=%d' % (n % 10 + 1) for n in range(14)], 'run=8', 'told')
    s.stop()
    check(ops(s)[0] == 'PMCV00C4' and [o for o in ops(s) if o.startswith('PMCV')] == ['PMCV00C4'], 'only the last value of a slider goes out (%s)' % ops(s)[:3])
    check(a.puts[20:] == ['waits'] * 12 + ['busy'] * 2, 'twelve wait, more do not (%s)' % a.puts[20:])
    check(ops(s)[1:] == ['INML%X' % (n % 10) for n in range(12)], 'the lens memories in their order (%s)' % ops(s)[1:])


def scenario_3():
    # memories by the model
    s = JvcOfManual(model='D8A2')
    a = panel('jvc', s.port, 'look=1', 'run=20', 'memory=5', 'memory=6', 'memory=0', 'run=3', 'told')
    s.stop()
    check(a.puts == ['waits', 'not that', 'not that'] and ops(s) == ['INML4'], 'an NZ500 has five memories (%s %s)' % (a.puts, ops(s)))


def scenario_4():
    # a refused value: said, remembered until the picture mode is another, and nothing else is lost
    s = JvcOfManual(model='B8A2', refuse=('PMPR26',))
    a = panel('jvc', s.port, 'look=1', 'run=20', 'set=profile:26', 'run=8', 'told', 'set=gamma:09', 'run=5', 'told', 'set=mode:01', 'run=8', 'told')
    s.stop()
    check(a.told[0]['last'] == '1 refused' and a.told[0]['refused'] == ['profile 26'], 'silence to a value is a refusal, and it is remembered (%s)' % a.told[0])
    check(a.told[0]['items']['profile'] == '24' and a.told[0]['power'] == 'on', 'the value is still the one before, and the projector is on')
    check(a.told[1]['last'] == '2 done' and a.told[1]['items']['gamma'] == '09', 'the next one is done')
    check(a.told[2]['last'] == '3 done' and a.told[2]['refused'] == [], 'another picture mode: it may be taken now')
    check(refs(s).count('PMPR') == 3 and refs(s).count('IFSV') == 1, 'and what goes with a picture mode is read again, not all of it')


def scenario_5():
    # an answer that comes late is nobody else's
    s = JvcOfManual(model='B8A2', late={'PMGC': 2.6})
    a = panel('jvc', s.port, 'look=1', 'for=9', 'told')
    s.stop()
    t = a.told[0]
    check(t['items'].get('gammabase') == '09' and t['items'].get('temperature') == '0C' and t['power'] == 'on',
          'late once: asked again, and no other has its answer (%s)' % t['items'])
    check(s.connections == 2 and refs(s).count('PMGC') == 2, 'in a connection of its own (%d, %d)' % (s.connections, refs(s).count('PMGC')))
    s = JvcOfManual(model='B8A2', late={'PMGC': 2.6}, late_times=9)
    a = panel('jvc', s.port, 'look=1', 'for=14', 'told')
    s.stop()
    t = a.told[0]
    check('gammabase' not in t['items'] and len(t['items']) == len(JVC_MODELS['B8A2']) - 1 and refs(s).count('PMGC') == 2,
          'late each time: not shown, nor asked a third time; the rest is (%d)' % len(t['items']))


def scenario_6():
    # what the model says nothing to, though its document has it
    s = JvcOfManual(model='B8A2', silent=('PMDC', 'IFLT'))
    a = panel('jvc', s.port, 'look=1', 'for=15', 'told', 'skip=100', 'run=6', 'skip=600', 'for=2')
    s.stop()
    t = a.told[0]
    check('dynamic' not in t['items'] and 'hours' not in t['items'] and t['items'].get('black') == '0' and t['power'] == 'on',
          'silent about two things: they are not shown, and all else is')
    check(refs(s).count('PMDC') == 3, 'asked twice, not again with the rest, and once more after ten minutes (%d)' % refs(s).count('PMDC'))


def scenario_7():
    # half an answer, and that of something else
    s = JvcOfManual(model='B8A2', cut=('PMGT',), other=('PMCL',))
    a = panel('jvc', s.port, 'look=1', 'for=12', 'told')
    s.stop()
    t = a.told[0]
    check('gamma' not in t['items'] and 'temperature' not in t['items'] and t['items'].get('profile') == '24' and t['power'] == 'on',
          'half an answer, or that of something else, is no value of anything (%s)' % sorted(t['items']))


def scenario_8():
    # off, on, warming up
    s = JvcOfManual(model='B8A2', power='0', warm=3)
    a = panel('jvc', s.port, 'look=1', 'run=2', 'told', 'set=gamma:08', 'memory=1', 'power=1', 'for=2', 'told', 'set=gamma:08', 'skip=6', 'for=1.5',
              'skip=6', 'run=20', 'told', 'power=1', 'power=0', 'for=1', 'told', 'skip=6', 'for=1', 'told')
    s.stop()
    check(a.told[0]['power'] == 'standby' and a.told[0]['items'] == {}, 'in standby it is only asked how it is')
    check(a.puts[:3] == ['off', 'off', 'waits'], 'nothing but turning it on is taken (%s)' % a.puts[:3])
    check(a.told[1]['power'] == 'warming up' and a.puts[3] == 'changing', 'warming up: nothing is taken (%s, %s)' % (a.told[1]['power'], a.puts[3]))
    before_on = s.commands[:next(i for i, c in enumerate(s.commands) if c == ('ref', 'PMPM'))]
    check(set(c[1] for c in before_on if c[0] != 'auth') == {'PW', 'MD', 'PW1'}, 'until it is on, only PW, MD and PW1 (%s)' % before_on)
    check(a.told[2]['power'] == 'on' and len(a.told[2]['items']) == len(JVC_MODELS['B8A2']), 'then all of it is asked')
    check(ops(s) == ['PW1', 'PW0'], 'one that is on is not turned on again (%s)' % ops(s))
    check(a.told[4]['power'] in ('cooling down', 'standby') and a.turned == 0, 'and off (%s)' % a.told[4]['power'])


def scenario_9():
    # the lens by hand
    s = JvcOfManual(model='B8A2')
    a = panel('jvc', s.port, 'look=1', 'run=20', 'lens=up', 'unlock=1', 'lens=up', 'lens=tele', 'run=3', 'told', 'skip=119', 'lens=near', 'run=3',
              'skip=100', 'lens=far', 'skip=121', 'run=20', 'lens=left', 'unlock=1', 'unlock=0', 'lens=right', 'run=2', 'told')
    s.stop()
    check(a.puts == ['locked', 'waits', 'waits', 'waits', 'waits', 'locked', 'locked'], 'locked until it is unlocked, for two minutes after the last step (%s)' % a.puts)
    check(ops(s) == ['IN1U', 'IN1T', 'IN1N', 'IN1F'], 'each step by its command (%s)' % ops(s))
    check(a.told[0]['lens'] == '1' and a.told[1]['lens'] == '0', 'and it is told')


def scenario_14():
    # what a row of the TV shows: what was asked for, at once; what became of each; and what it has where it was not taken
    s = JvcOfManual(model='B8A2', refuse=('PMPR26',))
    a = panel('jvc', s.port, 'look=1', 'run=20', 'told', 'set=gamma:08', 'set=profile:26', 'set=laser:0078', 'told', 'run=9', 'told',
              *['set=gamma:0%d' % (n % 2 + 8) for n in range(10)], 'run=8', 'memory=1', 'run=2', *(['set=gamma:08', 'run=1', 'set=gamma:09', 'run=1'] * 4), 'told')
    s.stop()
    before, asked, done, many = a.told
    check(before['wanted'] == {} and before['shown'] == {'gamma': '15', 'profile': '24', 'laser': '00A0'} and before['lately'] == [],
          'nothing asked: what the projector says (%s)' % before['shown'])
    check(asked['wanted'] == {'gamma': '08', 'profile': '26', 'laser': '0078'} == asked['shown'] and asked['items']['gamma'] == '15',
          'asked: it is shown at once, and what the projector says is still that (%s)' % asked['shown'])
    check(done['wanted'] == {} and done['shown'] == {'gamma': '08', 'profile': '24', 'laser': '0078'},
          'done: what it has; the one that it did not take, as it was (%s)' % done['shown'])
    check(done['lately'] == ['1 gamma done', '2 profile refused', '3 laser done'], 'what became of each, in their order (%s)' % done['lately'])
    check(len(many['lately']) == 8 and many['lately'][-1] == '%s gamma done' % many['last'].split()[0] and many['shown']['gamma'] == '09',
          'the last eight of them (%s)' % many['lately'])
    # (and it stops answering while one waits: that one is not shown as if the projector had it)
    a = panel('jvc', free_port(), 'look=1', 'for=1', 'set=mode:01', 'told', 'for=1', 'told')
    check(a.told[0]['wanted'] == {'mode': '01'} and a.told[1]['wanted'] == {} and a.told[1]['lately'] == ['1 mode silent'],
          'one that does not answer: what was asked is not left in sight (%s, %s)' % (a.told[0]['wanted'], a.told[1]))


def scenario_15():
    # a button that is held: the lens stops when it is released
    s = JvcOfManual(model='B8A2')
    a = panel('jvc', s.port, 'look=1', 'run=20', 'unlock=1', *['lens=up'] * 30, 'lens=down', *['lens=up'] * 5, 'run=5')
    s.stop()
    check(set(a.puts) == {'waits'} and ops(s) == ['IN1U', 'IN1U', 'IN1D'], 'no more than two steps to a side wait (%s)' % ops(s))


def scenario_16():
    # whoever answers at that address chooses what it says: it is kept, shown and written all the same
    s = JvcOfManual(model='B8A2', says={'MD': projector_sims.NASTY})
    a = panel('jvc', s.port, 'look=1', 'for=12', 'told')
    s.stop()
    check(a.told[0]['model'] == '(COLOR red)X(/COLOR)INFO(System.', 'the model (%r)' % a.told[0]['model'])
    check(len(a.diary) >= 2 and all(projector_sims.shown_safely(d, 900) for d in a.diary), 'what is written of it (%s)' % a.diary)
    check(all(projector_sims.shown_safely(l, 460) for l in a.logs), 'and what it says, byte by byte')
    # (another, with a model that is known: only that one is asked for all of these)
    s = JvcOfManual(model='B8A2', says={'INM1': b'[B]{0}$\x01\xffJV', 'INM2': b'\x1b\xff$', 'PMHP': b'\x01\xff', 'PMCT': b'[]', 'PMGT': b'$',
                                       'IFRH': b'FFFF', 'IFLT': b'8000', 'PMPM': b'0B'})
    a = panel('jvc', s.port, 'look=1', 'for=12', 'told')
    s.stop()
    t = a.told[0]
    check({'PMHP', 'PMCT', 'PMGT', 'IFRH', 'IFLT', 'INM1', 'INM2'} <= set(refs(s)), 'it was asked for them (%s)' % sorted(set(refs(s))))
    check(t['items'].get('name1') == '(B)(0)JV' and t['items'].get('name2') == '' and t['items'].get('mode') == '0B',
          'the name of a lens memory (%r, %r)' % (t['items'].get('name1'), t['items'].get('name2')))
    check(not {'hdrprocess', 'content', 'gamma', 'width', 'hours'} & set(t['items']), 'a value that is no code, and a number under 0, are none (%s)' % t['items'])
    check(len(a.diary) >= 2 and all(projector_sims.shown_safely(d, 900) for d in a.diary), 'what is written (%s)' % a.diary)
    check(all(projector_sims.shown_safely(l, 460) for l in a.logs), 'and what it says, byte by byte')


def scenario_10():
    # nobody looks: nothing is sent, and the connection is closed for others
    s = JvcOfManual(model='B8A2')
    panel('jvc', s.port, 'for=2')
    check(s.connections == 0, 'nobody looks: not a connection (%d)' % s.connections)
    a = panel('jvc', s.port, 'for=1', 'look=1', 'run=20', 'look=0', 'skip=13', 'for=1')
    n = len(s.commands)
    b = panel('jvc', s.port, 'look=1', 'run=20', 'skip=6', 'for=0.5', 'skip=6', 'for=0.5')
    s.stop()
    check(s.connections == 2 and all(r <= 1.1 for r in a.ran[:1]), 'without anybody, nothing (%d connections)' % s.connections)
    check('connected' in ' '.join(a.logs) or n > 40, 'and with somebody, all')
    more = refs(s)[n - 1:]
    # (three with the two leaps of the clock; once more for each five seconds that a busy PC took for it)
    late = int(sum(b.ran) // 5)
    check(3 <= more.count('PW') <= 3 + late, 'while somebody looks it is asked how it is every five seconds (%d, %d late)' % (more.count('PW'), late))
    check(refs(s).count('PMPM') == 2, 'and not all of it each time')


def scenario_11():
    # it goes away, and comes back
    s = JvcOfManual(model='B8A2', gone=('PMGT',))
    a = panel('jvc', s.port, 'look=1', 'for=3', 'told')
    s.stop()
    check(a.told[0]['items'].get('mode') == '0B', 'a connection that ends in the middle leaves what was known')
    port = free_port()
    a = panel('jvc', port, 'look=1', 'set=mode:01', 'for=2', 'told', 'memory=1', 'for=1', 'told')
    check(a.told[0]['power'] == 'unknown' and a.told[0]['problem'] == 'no connection', 'nobody there: said (%s)' % a.told[0])
    check(a.told[1]['last'] == '2 silent' and a.told[1]['reading'] == '0', 'and what was asked is not kept for later (%s)' % a.told[1])


def scenario_12():
    # Epson, and Sony
    s = EpsonOfManual()
    a = panel('epson', s.port, 'look=1', 'run=5', 'told', 'set=light:01', 'set=mode:15', 'set=light:07', 'set=gamma:00', 'run=5', 'told',
              'lens=up', 'power=0', 'run=3', 'told')
    s.stop()
    lines = [c[1] for c in s.commands if c[0] == 'cmd']
    check(a.told[0]['items'] == {'mode': '06', 'light': '00', 'hours': '1234'}, 'Epson: its mode, its light and its hours (%s)' % a.told[0]['items'])
    check(a.puts == ['waits', 'waits', 'not that', 'not that', 'not that', 'waits'], 'Epson: only what its guide has (%s)' % a.puts)
    check('LUMINANCE 01' in lines and 'CMODE 15' in lines and a.told[1]['items']['light'] == '01' and a.told[1]['items']['mode'] == '15',
          'Epson: set and read back')
    check('PWR OFF' in lines and a.turned == 0, 'Epson: turned off')
    s = EpsonOfManual(refuse_lines=('LUMINANCE?', 'LAMP?'))
    a = panel('epson', s.port, 'look=1', 'run=5', 'told')
    s.stop()
    check(a.told[0]['items'] == {'mode': '06'} and a.told[0]['power'] == 'on', 'Epson: what it answers ERR to is not shown')
    s = EpsonOfManual(power='04', slow_power=20)
    a = panel('epson', s.port, 'look=1', 'run=2', 'power=1', 'for=2.5', 'told')
    check(a.turned == 1, 'Epson: turned on, though it says so only much later')
    s.running = False

    s = Adcp()
    a = panel('adcp', s.port, 'look=1', 'run=4', 'told', 'power=0', 'set=light:0', 'set=mode:3', 'memory=2', 'memory=8', 'run=5', 'told')
    s.stop()
    check(a.puts == ['not that', 'not that', 'waits', 'waits', 'not that'], 'Sony: the modes and the lens memories only (%s)' % a.puts)
    check(('cmd', 'picture_mode "reference"') in s.commands and ('cmd', 'pic_pos_sel "2.35_1"') in s.commands, 'Sony: by the commands that it had')
    check(a.told[1]['items'] == {'mode': '3'}, 'Sony: the mode that was set is shown (%s)' % a.told[1]['items'])


def once_all_is_read(sim, change):
    """does it to the projector, as its own remote control would, once all of it was asked for the first time"""
    def wait():
        while 'INMA' not in refs(sim):
            time.sleep(0.02)
        change()
    threading.Thread(target=wait, daemon=True).start()


def scenario_13():
    # the log: what was done, and what is not as it was
    s = JvcOfManual(model='B8A2', refuse=('PMPR26',), silent=('PMDC',))
    once_all_is_read(s, lambda: s.state.update(PMGT='09', PMLA='0011'))
    a = panel('jvc', s.port, 'look=1', 'for=12', 'skip=100', 'run=8', 'skip=100', 'run=8', 'set=profile:26', 'run=6', 'set=gamma:08', 'for=3',
              'unlock=1', 'lens=up', 'lens=up', 'run=1', 'lens=up', 'for=3', 'set=laser:0078', 'run=3', 'set=laser:0079', 'run=3', 'set=laser:007A', 'for=3',
              'skip=100', 'run=8')
    s.stop()
    d = a.diary
    check(d[0] == 'it is on, B8A2' and d[1].startswith('it says mode=0B light=') and 'name1="' in d[1], 'first what it is and all that it has, in a line each (%s)' % d[:2])
    check(d[2] == 'it says nothing of dynamic', 'and what it says nothing of, once (%s)' % d[2:3])
    check(d[3] == 'it says gamma=09 iris=0011', 'then only what is another (%s)' % d[3:4])
    check(d[4:] == ['by hand: profile=26: not taken', 'by hand: gamma=08: done', 'by hand: lens up, 3 times: done',
                    'by hand: laser=007A, the last of 3: done'], 'and what was done by hand, the same thing once (%s)' % d[4:])
    check(len(a.logs) > 200, 'of %d lines' % len(a.logs))
    port = free_port()
    a = panel('jvc', port, 'look=1', 'for=2', 'set=mode:01', 'for=1')
    check(a.diary == ['it does not answer: no connection: Connection refused', 'by hand: mode=01: no answer'],
          'nobody there: said once, however often it is tried (%s)' % a.diary)
    a = panel('jvc', port, 'for=1')
    check(a.diary == [], 'nobody looks: nothing (%s)' % a.diary)


# (each with a projector and a process of its own, all at once: most of it is waiting)
with ThreadPoolExecutor(16) as pool:
    for done in [pool.submit(looks, model) for model in JVC_MODELS] + [
            pool.submit(run) for name, run in sorted(globals().items()) if name.startswith('scenario_')]:
        done.result()

print('%d checks' % projector_sims.CHECKS)
print('PROJECTOR-PANEL PASSED' if projector_sims.FAILS == 0 else 'PROJECTOR-PANEL FAILED (%d)' % projector_sims.FAILS)
sys.exit(1 if projector_sims.FAILS else 0)
