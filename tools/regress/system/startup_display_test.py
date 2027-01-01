# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Check startup markers on the target shell, without collecting anything from this computer."""
from pathlib import Path
import subprocess
import sys
import tempfile


def check(ok, message):
    if not ok:
        raise RuntimeError(message)


def services(system, text):
    tools = system / 'usr/bin'
    start = text.index('\nstartup_services() {')
    fragment = text[start:text.index('\n}', start) + 2]
    check(text.count('\n  startup_services\n') == 1, 'missing service times')
    expected = ('systemctl show --no-pager -p Id -p NRestarts -p InactiveExitTimestampMonotonic '
                '-p ExecMainStartTimestampMonotonic -p ExecMainExitTimestampMonotonic '
                'hades-boot-picture.service hades-picture.service kodi-waitonnetwork.service kodi.service')

    def collect(data, blocked=False):
        # Only serve the synthetic data for the exact read-only query. No host manager or bus.
        mock = 'lim() { [ "$*" = "' + expected + '" ] && cat; }\n'
        clean = 'clean() { cat >/dev/null; }' if blocked else "clean() { sed 's/^/filtered /'; }"
        run = subprocess.run([tools / 'sh', '-c', mock + clean + fragment + '\nstartup_services'],
                             input=data.encode(), capture_output=True, timeout=10,
                             env={'PATH': str(tools), 'LC_ALL': 'C'}, check=True)
        check(not run.stderr, 'unexpected service diagnostic: '+repr(run.stderr))
        return run.stdout.decode()

    a = ('ExecMainExitTimestampMonotonic=5111222\nNRestarts=0\nId=hades-boot-picture.service\n'
         'InactiveExitTimestampMonotonic=5100888\nExecMainStartTimestampMonotonic=5100555\n')
    b = ('Id=kodi.service\nExecMainStartTimestampMonotonic=11223344\n'
         'InactiveExitTimestampMonotonic=11120553\nNRestarts=2\nExecMainExitTimestampMonotonic=0\n')
    first = ('filtered hades-boot-picture.service inactive_exit_ms=5100 main_start_ms=5100 '
             'main_exit_ms=5111 restarts=0\n')
    last = 'filtered kodi.service inactive_exit_ms=11120 main_start_ms=11223 main_exit_ms=unknown restarts=2\n'
    check(collect(a + '\n' + b) == first + last, 'overlapping startup or running service')
    check(collect(a + '\n' + a) == first, 'duplicate service')
    check(not collect(a, True) and not collect(''), 'service filter or missing input')
    for bad in (a[:-1], a + b, b.replace('NRestarts=2\n', ''), b.replace('NRestarts=2', 'Id=kodi.service'),
                b.replace('kodi.service', 'other.service'), b.replace('NRestarts=2', 'NRestarts=2x'),
                b.replace('kodi.service', 'kodi.service\x00more'), b.replace('11223344', '0'),
                a.replace('5111222', '5100554'), b.replace('NRestarts=2', 'NRestarts=4294967296')):
        check(not collect(bad), 'invalid service record')
    check(collect(a + '\n' + b.replace('NRestarts=2\n', '')) == first, 'stale service data')
    check(collect('secret\n\n' + b) == last, 'unrelated text in the service report')
    print('Service startup markers passed')

def test(system, script, folder):
    tools = system / 'usr/bin'
    text = script.read_text()
    start = text.index('\nstartup_display() {')
    fragment = text[start:text.index('\n}', start) + 2]
    check(text.count('startup_display /storage/.kodi/temp/kodi.log') == 1, 'missing in the report')
    prefix = '2026-01-01 00:01:02.000 T:101     info <general>: Startup display: monotonic_ms='
    mode = '340 mode=3840x2160@23.976 setup=true black_requested=false'
    flags = ' active=true mode_committed=true buffer_taken=true request_refused='
    early = '511 splash unconfirmed' + flags + 'true'
    ready = '512 splash accepted' + flags + 'false'
    shown = '677 GUI accepted' + flags + 'false'
    rows = [mode, early, ready, shown]
    data = ''.join(prefix + x + '\n' for x in rows).encode()
    want = ''.join('filtered monotonic_ms=' + x + '\n' for x in rows).encode()
    log = folder / 'kodi.log'

    def collect(body, blocked=False):
        log.write_bytes(body)
        clean = 'clean() { cat >/dev/null; }' if blocked else "clean() { sed 's/^/filtered /'; }"
        run = subprocess.run([tools / 'sh', '-c', clean + fragment + '\nstartup_display "$1"', 'test', log],
                             stdin=subprocess.DEVNULL, capture_output=True, timeout=10,
                             env={'PATH': str(tools), 'LC_ALL': 'C'}, check=True)
        check(not run.stderr, 'unexpected diagnostic')
        return run.stdout

    padding = (b'X' * 127 + b'\n') * 8192
    check(collect(data + padding * 9) == want, 'markers before a long tail')
    check(not collect(data, True), 'filter output was ignored')
    check(not collect(padding + data), 'read past the prefix')
    line = (prefix + mode).encode()
    check(not collect(line), 'partial final record')
    check(not collect(b'X' * (len(padding) - len(line) - 1) + b'\n' + line + b' fragment\n'),
          'record cut at prefix')
    for extra in (b' suffix', b'\x00tail', b' ', b'\r'):
        check(not collect(line + extra + b'\n'), 'trailing input was accepted')
        check(collect(line + extra + b'\n' + data) == want, 'did not recover after trailing input')
    check(not collect(data.replace(b'info <general>', b'info <other>')), 'unrelated source')
    check(collect(data.replace(b' GUI accepted', b' GUI unconfirmed') + data) == want,
          'inconsistent confirmation or repeated marker')
    check(collect(data + data) == want, 'duplicate records')
    services(system, text)
    print('STARTUP DISPLAY PASSED')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as work:
        test(Path(sys.argv[1]).absolute(), Path(sys.argv[2]), Path(work))
