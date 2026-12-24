# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# What the program that answers the phones while Kodi does not could still do if somebody took it over (rescue_probe.cpp):
# each thing is tried in a process of its own, that the kernel has to end with SIGSYS; and what it needs, it can do. With the
# phones that Kodi let in, and with a key. Inside unshare -rn.
# Usage: rescue_confine_test.py <rescue_probe, built> <work folder>
import os
import re
import signal
import socket
import subprocess
import sys

program, work = sys.argv[1:3]
failed = checks = 0
source = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'rescue_probe.cpp')).read()
probes = re.findall(r'^  (TRY|ONLY|MAY)\("([a-z0-9_-]+)", ', source, re.M)
assert len(probes) > 40
with open(os.path.join(work, 'phones'), 'w') as f:
    f.write('hades-web 1\nkey %s\nphone %s 4 1 1 A phone\n' % ('ab' * 32, 'cd' * 32))
with open(os.path.join(work, 'until'), 'w') as f:
    f.write('100000000000\n')
for mode in ('', 'key'):
    for kind, probe in [('NONE', 'none')] + probes:
        path = os.path.join(work, 'x.sock')
        if os.path.exists(path):
            os.unlink(path)
        listening = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        listening.bind(path)
        listening.listen(1)
        with open(os.path.join(work, 'lock'), 'w') as f:
            f.write('hades-key 1\nkey ABCDEFGHIJKLMNOPQRSTUV\n')
        lock = os.open(os.path.join(work, 'lock'), os.O_RDWR)
        code = ('import fcntl,os,sys; a=fcntl.fcntl(%d, fcntl.F_DUPFD, 20); b=fcntl.fcntl(%d, fcntl.F_DUPFD, 20); os.dup2(a, 3); os.dup2(b, 4); '
                'os.environ["LISTEN_FDS"]="%d"; os.execv(sys.argv[1], sys.argv[1:])' % (listening.fileno(), lock, 2 if mode else 1))
        p = subprocess.Popen([sys.executable, '-c', code, program] + ([mode] if mode else []), pass_fds=[listening.fileno(), lock], stderr=subprocess.PIPE,
                             env=dict(os.environ, PROBE=probe, CREDENTIALS_DIRECTORY=work), text=True, start_new_session=True)
        try:
            said = p.communicate(timeout=1.5 if probe == 'none' else 5)[1]
            ended = p.returncode
        except subprocess.TimeoutExpired:
            os.killpg(p.pid, signal.SIGKILL)
            said, ended = p.communicate()[1], None
        listening.close()
        os.close(lock)
        checks += 1
        if probe == 'none':
            good = ended is None and not said
            if not good:
                sys.exit('FAIL: none: it does not start: %s' % said.strip())
        elif kind == 'MAY':
            good = ended == 0 and 'MAY ' + probe in said
        elif kind == 'ONLY' and mode:
            good = ended == 0 and 'REACHED ' + probe in said
        else:
            good = ended == -signal.SIGSYS and 'REACHED' not in said
        if not good:
            failed += 1
            print('FAIL: %s%s: ended with %s; %s' % (probe, ' (key)' if mode else '', ended, said.strip()[-300:]), flush=True)
print(('PASSED' if not failed else 'FAILED') + ': %d failed of %d checks' % (failed, checks))
sys.exit(failed != 0)
