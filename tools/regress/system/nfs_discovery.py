#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Build the image's NFS client on the host. Use only local datagram sockets."""

from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import re
import subprocess
import sys


def run(*args, **kw):
    return subprocess.run(args, check=True, timeout=kw.pop('timeout', 90), **kw)


def main(build, recipe, work):
    version = re.search(r'^PKG_VERSION="([0-9.]+)"$', (recipe / 'package.mk').read_text(), re.M)
    if not version:
        sys.exit('Missing libnfs version')
    src = build / 'build' / ('libnfs-' + version[1])
    patch, = (recipe / 'patches').glob('libnfs-9907-*.patch')
    config, = src.glob('.x86_64-*/config.h')
    # Use the target options except for the TLS transport, which is never
    # used for UDP. The host does not need a GnuTLS development package.
    (work / 'config.h').write_text(''.join(
        line for line in config.read_text().splitlines(True)
        if not line.startswith(('#define HAVE_TLS ', '#define HAVE_GNUTLS_'))))
    cc = ['gcc', '-std=gnu11', '-DHAVE_CONFIG_H', '-D_FILE_OFFSET_BITS=64',
          '-D_U_=__attribute__((unused))', '-O1', '-g1', '-fno-pie',
          '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
          '-fno-omit-frame-pointer', '-I' + str(work)]
    for name in 'include include/nfsc lib mount nfs nfs4 nlm nsm portmap rquota win32'.split():
        cc.append('-I' + str(src / name))

    def obj(path):
        output = work / (path.name + '.o')
        run(*cc, '-c', path, '-o', output)
        return output

    files = [src / 'lib' / (n + '.c') for n in
             'init krb5-wrapper libnfs libnfs-sync libnfs-zdr multithreading nfs_v3 nfs_v4 pdu'.split()]
    files += [src / 'win32/win32_compat.c', src / 'nfs/nfsacl.c']
    for name in 'mount nfs nfs4 nlm nsm portmap rquota'.split():
        files += [src / name / (name + '.c'), src / name / ('libnfs-raw-' + name + '.c')]

    current = src / 'lib/socket.c'
    previous = work / 'previous.c'
    # Require the build and the recipe to match, even for the before case.
    run('patch', '--silent', '--force', '--fuzz=0', '--reverse', '-o', previous,
        current, '-i', patch, cwd=work)
    test = Path(__file__).resolve().with_suffix('.c')
    with ThreadPoolExecutor(max_workers=3) as pool:
        common = list(pool.map(obj, files))

    def binary(label, source):
        exe = work / label
        run(*cc, '-Wall', '-Wextra', '-Werror', '-no-pie', test, *common, obj(source),
            '-Wl,--wrap=sendto,--wrap=recvmsg', '-o', exe)
        return exe

    before = binary('before', previous)
    for kind, args in [('broadcast', []), ('unicast', ['unicast'])]:
        p = subprocess.run([before, *args], capture_output=True, text=True, timeout=10)
        expected = 'FAIL: request still current after ' + kind + ' reply\n'
        if p.returncode != 12 or p.stderr != expected:
            sys.exit(f'Unexpected {kind} control: {p.returncode}, {p.stdout!r}, {p.stderr!r}')
        print('control:', kind, 'reproduced')
    after = binary('after', current)
    result = run(after, capture_output=True, text=True, timeout=10)
    expected = [
        'ok broadcast, 0 answers, 1 cancellations',
        'ok broadcast, 1 answers, 1 cancellations',
        'ok broadcast, 3 answers, 1 cancellations',
        'ok unicast, 0 answers, 1 cancellations',
        'ok unicast, 1 answers, 0 cancellations',
        'PASS: 5 local NFS discovery cases',
    ]
    if result.stdout.splitlines() != expected or result.stderr:
        sys.exit(f'Unexpected reply trace: {result.stdout!r}, {result.stderr!r}')
    print(result.stdout, end='')


if __name__ == '__main__':
    main(*(Path(arg).resolve() for arg in sys.argv[1:]))
