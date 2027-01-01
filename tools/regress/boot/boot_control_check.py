# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Compare two completed boot test logs. Never count a setup failure as a successful control."""
from pathlib import Path
import hashlib
import re
import sys


def roster(lines):
    if lines[-2:-1] != ['ALL PASSED'] or not re.fullmatch(r'== exit 0 after [0-9]+ s', lines[-1]):
        raise ValueError('the reference run did not pass')
    names = []
    # A drive check follows the two starts of each configuration.
    for mode, counts in (('crypt', (44, 41)), ('clear', (45, 42)), ('coded', (45, 42)), ('plain', (26, 23))):
        for turn, count in enumerate(counts, 1):
            prefix = f'ok: {mode}, start {turn}: '
            group = lines[len(names):len(names) + count]
            if (len(group) != count or any(not row.startswith(prefix) for row in group) or
                    not group[-1].startswith(prefix + 'the device of the storage is there at the end ') or
                    any('the guest is made:' in row for row in group)):
                raise ValueError(f'incomplete reference for {mode}, start {turn}')
            names.extend(row[4:] for row in group)
        names.append(f'{mode}: 5 the files are the same all along')
    if len(set(names)) != len(names) or lines[:-2] != ['ok: ' + name for name in names]:
        raise ValueError('missing, extra or duplicate reference checks')
    return names


def compare(reference, control):
    names = roster(reference)
    if len(control) != len(names) + 2:
        raise ValueError('incomplete control or unexpected output')
    failed = []
    for name, line in zip(names, control):
        if line == 'ok: ' + name:
            continue
        # Only the checks of the feature itself can distinguish the control.
        # In particular, losing a previous start invalidates the next one.
        expected = 'FAIL: ' + name
        if (not re.match(r'^[a-z]+, start [12]: [23] ', name) or
                not (line == expected or line.startswith(expected + ' '))):
            raise ValueError('unexpected result for ' + name)
        failed.append(name)
    if not failed:
        raise ValueError('nothing failed with this kernel')
    if control[-2] != f'FAILED: {len(failed)}' or not re.fullmatch(r'== exit 1 after [0-9]+ s', control[-1]):
        raise ValueError('inconsistent failure count or exit status')
    return failed


def paired(log, image):
    """Check the complete transcript, the exact image and both live controls on every start."""
    names = roster(Path(log).read_text().splitlines())
    digest = hashlib.sha256(('\n'.join(names) + '\n').encode()).hexdigest()
    if digest != '51ac0e844ac88202c9d2566c0a6fa1e660b81128694dcc413259d9042839f375':
        raise ValueError('unexpected boot test roster')
    parts = []
    for suffix in ('.kernel', '.system'):
        with open(image + suffix, 'rb') as f:
            parts.append(hashlib.file_digest(f, 'sha256').hexdigest())
    observed = Path(log + '.access').read_text(encoding='ascii').splitlines()
    expected = [f'{mode}, start {turn}: {action} allowed'
                for mode in ('crypt', 'clear', 'coded', 'plain') for turn in (1, 2)
                for action in ('read', 'write open')]
    if observed != [' '.join(parts)] + expected:
        raise ValueError('missing access control or mismatched image')
    return names, parts


def compare_pair(first_log, first_image, second_log, second_image):
    names, candidate = paired(first_log, first_image)
    other, baseline = paired(second_log, second_image)
    if names != other or candidate == baseline:
        raise ValueError('need different images with identical checks')
    if Path(first_log).samefile(second_log) or Path(first_log + '.access').samefile(second_log + '.access'):
        raise ValueError('reused boot evidence')


if __name__ == '__main__':
    try:
        if len(sys.argv) == 6 and sys.argv[1] == '--paired':
            compare_pair(*sys.argv[2:])
            print('Two images, 312 checks and 16 access controls each, eight complete starts each')
            sys.exit(0)
        if len(sys.argv) != 3:
            raise ValueError('expected two logs or two log and image pairs')
        failures = compare(*(Path(path).read_text().splitlines() for path in sys.argv[1:]))
    except (OSError, ValueError) as error:
        sys.exit(str(error))
    print(f'{len(failures)} expected checks rejected the control after eight complete starts')
