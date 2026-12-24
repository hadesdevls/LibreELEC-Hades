# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# What the porter of the page for a phone could still do if somebody took it over (confine_probe.c): each thing is
# tried in a process of its own, that the kernel has to end with SIGSYS. Inside unshare -rn.
# Usage: confine_test.py <confine_probe, built> <phone_stand_in> <page folder> <work folder>
import os
import re
import signal
import socket
import subprocess
import sys

from phone import Kodi

program, stand_in, page, work = sys.argv[1:5]
failed = checks = 0
source = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'confine_probe.c')).read()
probes = re.findall(r'TRY\("([a-z0-9_-]+)", ', source)
subprocess.run('ip link set lo up; ip link add web0 type dummy; ip addr add 192.168.77.1/24 dev web0; ip link set web0 up', shell=True, check=True)
listening = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
listening.bind(('0.0.0.0', 8420))
listening.listen(5)
kodi = Kodi(stand_in, os.path.join(work, 'kodi.sock'))
for probe in ['none'] + probes:
    code = ('import os,sys; os.dup2(%d, 3); os.set_inheritable(3, True); os.environ["LISTEN_FDS"]="1"; '
            'os.execv(sys.argv[1], sys.argv[1:])' % listening.fileno())
    p = subprocess.Popen([sys.executable, '-c', code, program, kodi.path, page, kodi.path + '.no'], pass_fds=[listening.fileno()], stderr=subprocess.PIPE,
                         env=dict(os.environ, PROBE=probe), text=True, start_new_session=True)
    try:
        said = p.communicate(timeout=1 if probe == 'none' else 5)[1]
        ended = p.returncode
    except subprocess.TimeoutExpired:
        os.killpg(p.pid, signal.SIGKILL)
        said, ended = p.communicate()[1], None
    checks += 1
    good = ended is None if probe == 'none' else ended == -signal.SIGSYS and 'REACHED' not in said
    if not good:
        failed += 1
        print('FAIL: %s: ended with %s; %s' % (probe, ended, said.strip()), flush=True)
kodi.quit()
print(('PASSED' if not failed else 'FAILED') + ': %d failed of %d checks' % (failed, checks))
sys.exit(failed != 0)
