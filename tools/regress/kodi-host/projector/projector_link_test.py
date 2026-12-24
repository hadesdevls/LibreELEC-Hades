#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""projector_link_test.py: the protocols of the projector control of Hades (xbmc/network/ProjectorLink.cpp) against a
simulator of each projector: JVC D-ILA, Sony ADCP, Sony SDCP and Epson ESC/VP.net. Each simulator is a small TCP
server on 127.0.0.1 that does the handshake of its protocol and answers the commands that Hades sends, as their public
descriptions give them (the sources are named in ProjectorLink.h); what it receives is kept, and each scenario checks
both what the client says and the bytes that reached the "projector". Nothing leaves the host.

usage: projector_link_test.py <projector_cli>       (built from ProjectorLink.cpp and projector_cli.cpp)
Prints "ok: ..." or "FAIL: ..." for each check and "PROJECTOR-LINK PASSED" or "PROJECTOR-LINK FAILED (n)".
"""
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import projector_sims
from projector_sims import Adcp, Epson, EpsonOfManual, Jvc, JvcOfManual, Sdcp, check, free_port, sha

CLI = sys.argv[1]


def cli(kind, port, password, *ops):
    p = subprocess.run([CLI, kind, str(port), password or '-'] + list(ops), capture_output=True, encoding='utf-8', errors='backslashreplace', timeout=120)
    out = p.stdout
    results = [l[7:] for l in out.splitlines() if l.startswith('RESULT ')]
    values = dict(l[6:].split(' ', 1) for l in out.splitlines() if l.startswith('VALUE '))
    logs = [l[4:] for l in out.splitlines() if l.startswith('LOG ')]
    if p.returncode != 0:
        check(False, '%s exits 0 (exit %d): %s' % (CLI, p.returncode, p.stderr[-300:]))
    return results, values, logs, out


def failure(result):
    """'lens done' -> 'done'; 'open the password was refused | PJNAK' -> 'the password was refused'"""
    return result.split(' ', 1)[1].split(' | ')[0]


# ---------------------------------------------------------------------------------------------------- JVC
s = Jvc()
r, v, logs, out = cli('jvc', s.port, '', 'open', 'power', 'model', 'lens=2', 'mode=12')
s.stop()
check([failure(x) for x in r] == ['done'] * 5, 'JVC without a password: open, power, model, lens, mode done (%s)' % r)
check(v.get('power') == 'on' and v.get('model') == 'B8A2', 'JVC: power on and model B8A2 read (%s)' % v)
check(s.commands[0] == ('auth', b'(none)'), 'JVC: PJREQ without a password (%s)' % (s.commands[:1],))
check(('op', 'INML1') in s.commands, 'JVC: lens memory 2 is INML1 (%s)' % s.commands)
check(('op', 'PMPM0C') in s.commands, 'JVC: picture mode User 1 is PMPM0C')
check(b'!\x89\x01INML1\n' in s.got() and b'?\x89\x01PW\n' in s.got(), 'JVC: the bytes of an operation and a reference')
check(s.connections == 1, 'JVC: one connection for the session (%d)' % s.connections)
check('SHA256-SELFTEST ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad' in out,
      'the test\'s SHA-256 gives the FIPS 180-4 value of "abc"')

s = Jvc(auth='plain', password='secret12')
r, v, logs, out = cli('jvc', s.port, 'secret12', 'open', 'power')
s.stop()
check([failure(x) for x in r] == ['done', 'done'], 'JVC, password in plain: let in (%s)' % r)
check(s.commands[0] == ('auth', b'_(plain)'), 'JVC: "PJREQ_" and the password padded to 16 bytes')
check('HASHED no' in out, 'JVC: the plain form was the one let in')
check(not any('secret12' in l for l in logs), 'JVC: the password is in no line of the log')

s = Jvc(auth='hash', password='secret12')
r, v, logs, out = cli('jvc', s.port, 'secret12', 'open', 'power')
s.stop()
check([failure(x) for x in r] == ['done', 'done'], 'JVC of 2024 on: the hashed password after a PJNAK (%s)' % r)
check([c[1] for c in s.commands if c[0] == 'auth'] == [b'_(plain)', b'_(hash)'],
      'JVC: the plain form, then sha256(password + "JVCKWPJ") in hexadecimal on the same connection')
check(s.connections == 1, 'JVC: on the same connection (%d)' % s.connections)
check('HASHED yes' in out, 'JVC: the hashed form is known for the next session')
hashed = sha('secret12JVCKWPJ')
check(not any('secret12' in l or hashed in l for l in logs), 'JVC: neither the password nor its hash in the log')

s = Jvc(auth='hash', password='secret12')
r, v, logs, out = cli('jvc', s.port, 'secret12', 'hash', 'open')
s.stop()
check([c[1] for c in s.commands if c[0] == 'auth'] == [b'_(hash)'], 'JVC: the form let in before is tried first')

s = Jvc(auth='both', password='secret12')
r, v, logs, out = cli('jvc', s.port, 'wrong', 'open', 'power')
s.stop()
check(failure(r[0]) == 'the password was refused', 'JVC: a wrong password is refused (%s)' % r[0])
check(failure(r[1]) == 'no connection', 'JVC: nothing more is sent after it (%s)' % r[1])

s = Jvc(auth='plain', password='secret12')
r, v, logs, out = cli('jvc', s.port, '', 'open')
s.stop()
check(failure(r[0]) == 'a password is needed', 'JVC: a projector that wants a password, none set (%s)' % r[0])

s = Jvc(busy=True)
r, v, logs, out = cli('jvc', s.port, '', 'open')
s.stop()
check(failure(r[0]) == 'busy with another connection', 'JVC: PJ_NG is busy (%s)' % r[0])

s = Jvc(power='0')
r, v, logs, out = cli('jvc', s.port, '', 'open', 'power')
s.stop()
check(v.get('power') == 'standby', 'JVC: power 0 is standby (%s)' % v)

s = Jvc(lens_delay=1.5)
t0 = time.monotonic()
r, v, logs, out = cli('jvc', s.port, '', 'open', 'lens=1')
check(failure(r[1]) == 'done' and time.monotonic() - t0 >= 1.4,
      'JVC: a lens memory is answered once the lens has moved, and waited for (%s)' % r[1])
r, v, logs, out = cli('jvc', s.port, '', 'lens-ms=500', 'open', 'lens=3')
s.stop()
check(failure(r[1]) == 'no answer in time', 'JVC: a lens that does not answer within its timeout (%s)' % r[1])

s = Jvc(mute=True)
t0 = time.monotonic()
r, v, logs, out = cli('jvc', s.port, '', 'mode-ms=700', 'open', 'mode=0')
s.stop()
check(failure(r[1]) == 'no answer in time' and time.monotonic() - t0 < 5,
      'JVC: a mode without an acknowledgement ends at its timeout (%s)' % r[1])

r, v, logs, out = cli('jvc', free_port(), '', 'open')
check(failure(r[0]) == 'no connection', 'JVC: a port where nothing listens is no connection (%s)' % r[0])

s = Jvc()
r, v, logs, out = cli('jvc', s.port, '', 'open', 'lens=11', 'mode=200')
s.stop()
check([failure(x) for x in r[1:]] == ['not available with this protocol'] * 2 and
      not any(c[0] == 'op' for c in s.commands), 'JVC: a memory or a mode it has not is not sent (%s)' % r)

# Hades 1.2.3: the anamorphic mode, INVS of JVC's External Command Communication Specification (NZ800/NZ900 Ver. 2.0,
# table 4-58): "0" Off, "1" A, "2" B, "3" C, "4" D; after a lens memory in the same talk, as the control sends it
s = Jvc()
r, v, logs, out = cli('jvc', s.port, '', 'open', 'lens=2', 'anamorphic=1', 'anamorphic=0', 'anamorphic=4')
s.stop()
check([failure(x) for x in r] == ['done'] * 5, 'JVC: open, a lens memory, then anamorphic A, Off and D, done (%s)' % r)
check([c[1] for c in s.commands if c[0] == 'op'] == ['INML1', 'INVS1', 'INVS0', 'INVS4'],
      'JVC: INML1, then INVS1, INVS0 and INVS4 (%s)' % s.commands)
check(b'!\x89\x01INVS1\n' in s.got() and s.connections == 1, 'JVC: the bytes of INVS1, on the one connection')
s = Jvc()
r, v, logs, out = cli('jvc', s.port, '', 'open', 'anamorphic=5', 'anamorphic=-1')
s.stop()
check([failure(x) for x in r[1:]] == ['not available with this protocol'] * 2 and
      not any(c[0] == 'op' for c in s.commands), 'JVC: a value past D, or none, is not sent (%s)' % r)
for kind, sim in (('adcp', Adcp), ('sdcp', Sdcp), ('epson', Epson)):
    s = sim()
    r, v, logs, out = cli(kind, s.port, '', 'open', 'anamorphic=1')
    s.stop()
    sent = [c for c in s.commands if c[0] in ('cmd', 'req') and 'power' not in str(c) and c[2:3] != (0x0102,)]
    check(failure(r[-1]) == 'not available with this protocol' and not sent,
          '%s: no anamorphic command, nothing sent for it (%s)' % (kind, r[-1]))

# ---------------------------------------------------------------------------------------------- Sony ADCP
s = Adcp()
r, v, logs, out = cli('adcp', s.port, '', 'open', 'power', 'model', 'lens=2', 'mode=1')
s.stop()
check([failure(x) for x in r] == ['done'] * 5, 'ADCP without a password (NOKEY): all done (%s)' % r)
check(v.get('model') == 'VPL-XW5000' and v.get('power') == 'on', 'ADCP: model and power read (%s)' % v)
check(('cmd', 'pic_pos_sel "2.35_1"') in s.commands, 'ADCP: memory 2 is the picture position 2.35:1')
check(('cmd', 'picture_mode "cinema_film1"') in s.commands, 'ADCP: mode 1 is cinema_film1')
check(b'pic_pos_sel "2.35_1"\r\n' in s.got(), 'ADCP: a command ends in \\r\\n')

s = Adcp(password='Projector')
r, v, logs, out = cli('adcp', s.port, 'Projector', 'open', 'lens=1')
s.stop()
check([failure(x) for x in r] == ['done', 'done'] and ('auth', 'ok') in s.commands,
      'ADCP: sha256(challenge + password) in hexadecimal lets it in (%s)' % r)
check(not any('Projector' in l for l in logs), 'ADCP: the password is in no line of the log')

s = Adcp(password='Projector')
r, v, logs, out = cli('adcp', s.port, 'wrong', 'open')
s.stop()
check(failure(r[0]) == 'the password was refused', 'ADCP: err_auth is a refused password (%s)' % r[0])

s = Adcp(password='Projector')
r, v, logs, out = cli('adcp', s.port, '', 'open')
s.stop()
check(failure(r[0]) == 'a password is needed' and len(s.received) == 0,
      'ADCP: a challenge with no password set: nothing is sent (%s)' % r[0])

s = Adcp(refuse=('user3',))
r, v, logs, out = cli('adcp', s.port, '', 'open', 'mode=12')
s.stop()
check(failure(r[1]) == 'the command was refused' and 'err_val' in r[1], 'ADCP: err_val is a refusal (%s)' % r[1])

s = Adcp(power='standby')
r, v, logs, out = cli('adcp', s.port, '', 'open', 'power')
s.stop()
check(v.get('power') == 'standby', 'ADCP: "standby" (%s)' % v)

# ---------------------------------------------------------------------------------------------- Sony SDCP
s = Sdcp()
r, v, logs, out = cli('sdcp', s.port, '', 'open', 'power', 'model', 'lens=2', 'mode=0')
s.stop()
check([failure(x) for x in r] == ['done', 'done', 'not available with this protocol', 'done', 'done'],
      'SDCP: open, power, (no model), lens, mode (%s)' % r)
reqs = [c for c in s.commands if c[0] == 'req']
check((1, 0x0102, b'', 'SONY') in [c[1:] for c in reqs], 'SDCP: power read with the community SONY')
check((0, 0x0066, b'\x00\x01', 'SONY') in [c[1:] for c in reqs], 'SDCP: memory 2 is picture position 1 (2.35:1)')
check((0, 0x0002, b'\x00\x00', 'SONY') in [c[1:] for c in reqs], 'SDCP: mode 0 is the calibration preset Cinema Film 1')
check(b'\x02\x0aSONY\x00\x00\x66\x02\x00\x01' in s.got(), 'SDCP: the bytes of a request that sets')

s = Sdcp(community='ABCD')
r, v, logs, out = cli('sdcp', s.port, 'ABCD', 'power')
s.stop()
check(failure(r[0]) == 'done' and not any('ABCD' in l for l in logs), 'SDCP: a community of its own, not in the log')

s = Sdcp(community='ABCD')
r, v, logs, out = cli('sdcp', s.port, '', 'power')
s.stop()
check(failure(r[0]) == 'the password was refused', 'SDCP: a community not its own (%s)' % r[0])

# the projector says the community back in the header of its answer: an answer that is not of the protocol, or
# that comes only in part, is said in the detail of its failure (kodi.log, the notice of the test) without it
s = Sdcp(community='ABCD', other_item=True)
r, v, logs, out = cli('sdcp', s.port, 'ABCD', 'power')
s.stop()
check(failure(r[0]) == 'an answer that is not of its protocol' and '(community)' in r[0] and
      not any('ABCD' in x for x in r + logs), 'SDCP: an answer of another item, the community not in its detail (%s)' % r)
s = Sdcp(community='ABCD', cut=7)
r, v, logs, out = cli('sdcp', s.port, 'ABCD', 'power')
s.stop()
check(failure(r[0]) == 'no answer in time' and 'closed the connection' in r[0] and '(community)' in r[0] and
      not any('ABCD' in x for x in r + logs), 'SDCP: an answer closed in its header, the community not said (%s)' % r)
s = Sdcp(community='ABCD', cut=8, hold=1.5)
r, v, logs, out = cli('sdcp', s.port, 'ABCD', 'answer-ms=500', 'power')
s.stop()
check(failure(r[0]) == 'no answer in time' and 'cut short' in r[0] and '(community)' in r[0] and
      not any('ABCD' in x for x in r + logs), 'SDCP: an answer cut short in its header, the community not said (%s)' % r)

s = Sdcp(refuse=(7,))
r, v, logs, out = cli('sdcp', s.port, '', 'mode=7')
s.stop()
check(failure(r[0]) == 'the command was refused' and '0x0103' in r[0], 'SDCP: a preset refused, with its code (%s)' % r[0])

s = Sdcp(power=0)
r, v, logs, out = cli('sdcp', s.port, '', 'power')
s.stop()
check(v.get('power') == 'standby', 'SDCP: power 0 is standby (%s)' % v)

# ---------------------------------------------------------------------------------------------------- Epson
s = Epson()
r, v, logs, out = cli('epson', s.port, '', 'open', 'power', 'lens=3', 'mode=21')
s.stop()
check([failure(x) for x in r] == ['done'] * 4, 'Epson without a password: all done (%s)' % r)
check(s.commands[0] == ('connect', 0x20, None), 'Epson: ESC/VP.net connect, no password header')
check(('cmd', 'POPLP 03') in s.commands and ('cmd', 'CMODE 15') in s.commands,
      'Epson: lens memory 3 is POPLP 03, mode 0x15 (Cinema) is CMODE 15 (%s)' % s.commands)
check(s.got().startswith(b'ESC/VP.net\x10\x03\x00\x00\x00\x00'), 'Epson: the 16 bytes of the connect request')

s = Epson(password='pw1234')
r, v, logs, out = cli('epson', s.port, 'pw1234', 'open', 'power')
s.stop()
check([failure(x) for x in r] == ['done', 'done'] and s.commands[0] == ('connect', 0x20, 'pw1234'),
      'Epson: the password header (0x01, 0x01, 16 bytes) lets it in (%s)' % r)
check(not any('pw1234' in l for l in logs), 'Epson: the password is in no line of the log')

s = Epson(password='pw1234')
r, v, logs, out = cli('epson', s.port, '', 'open')
s.stop()
check(failure(r[0]) == 'a password is needed', 'Epson: status 0x41 (%s)' % r[0])

s = Epson(password='pw1234')
r, v, logs, out = cli('epson', s.port, 'nope', 'open')
s.stop()
check(failure(r[0]) == 'the password was refused', 'Epson: status 0x43 (%s)' % r[0])

s = Epson(refuse=('22',))
r, v, logs, out = cli('epson', s.port, '', 'open', 'mode=34')
s.stop()
check(failure(r[1]) == 'the command was refused', 'Epson: ERR is a refusal (%s)' % r[1])

s = Epson(power='04')
r, v, logs, out = cli('epson', s.port, '', 'open', 'power')
s.stop()
check(v.get('power') == 'standby', 'Epson: PWR=04 is standby (%s)' % v)

# ---------------------------------------------------------------------------------------------- the power
s = JvcOfManual(model='B8A2', power='0', warm=30)
r, v, logs, out = cli('jvc', s.port, '', 'open', 'on', 'power')
s.stop()
check(('op', 'PW1') in s.commands and v.get('power') == 'warming up', 'JVC: PW1 turns it on (%s)' % v)
s = JvcOfManual(model='B8A2')
r, v, logs, out = cli('jvc', s.port, '', 'open', 'off', 'power')
s.stop()
check(('op', 'PW0') in s.commands and v.get('power') == 'cooling down', 'JVC: PW0 turns it off (%s)' % v)
s = EpsonOfManual(slow_power=4)
r, v, logs, out = cli('epson', s.port, '', 'answer-ms=500', 'open', 'off')
s.running = False
check(failure(r[1]) == 'done' and ('cmd', 'PWR OFF') in s.commands, 'Epson: PWR OFF, answered once it is off: taken (%s)' % r)
s = Adcp()
r, v, logs, out = cli('adcp', s.port, '', 'open', 'off')
s.stop()
check(failure(r[1]) not in ('done', 'no answer') and not any('off' in str(c[1]) for c in s.commands), 'Sony: not turned off from here (%s)' % r)
# (the PC that goes waits no longer than it said, whatever the projector does)
s = Jvc(mute=True)
t0 = time.monotonic()
r, v, logs, out = cli('jvc', s.port, '', 'endby=1200', 'open', 'off', 'power')
took = time.monotonic() - t0
s.stop()
check(took < 2.5 and failure(r[1]) != 'done', 'a talk that ends by a moment does, with one that says nothing (%.1f s, %s)' % (took, r))

# ---- (3.0) what each line of the log is of: a change and its answer are told from what is only asked
def kinds(kind, sim, *ops):
    r, v, logs, out = cli(kind, sim.port, '', *ops)
    sim.stop()
    return [k + ' ' + l for l, k in zip(logs, [l[5:] for l in out.splitlines() if l.startswith('KIND ')])]


for kind, sim, mode, changes in (
        ('jvc', Jvc(), 'mode=12', ('INML1', 'PMPM0C')), ('adcp', Adcp(), 'mode=1', ('pic_pos_sel', 'picture_mode')),
        ('sdcp', Sdcp(), 'mode=0', ('\\x00\\x00f', '\\x00\\x00\\x02')), ('epson', Epson(), 'mode=21', ('POPLP', 'CMODE'))):
    said = kinds(kind, sim, 'open', 'power', 'lens=2', mode, 'close')
    sent = [l for l in said if l.startswith('C sent: ')]
    check(len(sent) == 2 and changes[0] in sent[0] and changes[1] in sent[1] and sum(l.startswith('C received: ') for l in said) == 2,
          '%s: what changes something, and its answers (%s)' % (kind, [l for l in said if l[0] == 'C']))
    check(all(l[0] == 'L' for l in said if 'connected to' in l or l.endswith(' closed')) and
          all('connected to' in l or l.endswith(' closed') for l in said if l[0] == 'L') and any(l[0] == 'Q' for l in said),
          '%s: the connection, and the rest is asked' % kind)

# ---- (3.0) whoever answers at that address chooses what it says: it is shown and written all the same
s = Adcp(says={'modelname ?': b'"' + projector_sims.NASTY + b'A' * 900 + b'"', 'pic_pos_sel "1.85_1"': b'err_' + projector_sims.NASTY * 12})
r, v, logs, out = cli('adcp', s.port, '', 'open', 'model', 'lens=1')
s.stop()
check(v.get('model') == '(COLOR red)X(/COLOR)INFO(System.', 'Sony: of a model that is anything, the letters that can be shown, 32 at most (%r)' % v.get('model'))
check(failure(r[2]) == 'the command was refused' and projector_sims.shown_safely(r[2], 460), 'Sony: and the reason of a failure (%r)' % r[2])
check(len(logs) > 6 and all(projector_sims.shown_safely(l, 460) for l in logs), 'and each line of the log (%s)' % [l for l in logs if not projector_sims.shown_safely(l, 460)])
check(any('bytes)' in l and '\\x5BCOLOR red\\x5D' in l and '\\xC3(' in l for l in logs), 'which says what it was, and how long')
s = JvcOfManual(model='B8A2', says={'MD': projector_sims.NASTY})
r, v, logs, out = cli('jvc', s.port, '', 'open', 'model', 'power')
s.stop()
check(v.get('model') == '(COLOR red)X(/COLOR)INFO(System.' and v.get('power') == 'on', 'JVC: the same (%r)' % v)
s = JvcOfManual(model='B8A2', says={'MD': b' \x01$ '})
r, v, logs, out = cli('jvc', s.port, '', 'open', 'model')
s.stop()
check(v.get('model', '') == '' and failure(r[1]) == 'done', 'JVC: one with no letter has no name (%r)' % v)

print('%d checks' % projector_sims.CHECKS)
print('PROJECTOR-LINK PASSED' if projector_sims.FAILS == 0 else 'PROJECTOR-LINK FAILED (%d)' % projector_sims.FAILS)
sys.exit(1 if projector_sims.FAILS else 0)
