#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Exercise the bridge's actual table requests, delivery and shutdown in isolation."""
from pathlib import Path
import subprocess
import sys
import tempfile


def interval(text, first, last):
    if text.count(first) != 1:
        raise ValueError(first)
    i = text.index(first)
    return text[i:text.index(last, i)]


def extract(text):
    return (interval(text, 'struct gamut_job {', '/* Hades: everything that a render') +
            '#include "gamut_fixture.h"\n' +
            interval(text, 'static pthread_mutex_t gamut_lock ',
                     '/* Hades: the mapping of a plain picture'))


# Exact output includes every failure expected for each broken version.
FORM = 'different form, copied format'
CASES = [
    ('positive', '', '', []),
    ('params', 'pl_gamut_map_params_equal(&job->table.params, &table->params)',
     'true', [FORM, FORM]),
    ('format', 'job->fmt.type == table->fmt->type', 'true', [FORM]),
    ('depth', 'job->fmt.component_depth[0] == table->fmt->component_depth[0]', 'true', [FORM]),
    ('superseded', 'if (waiting)', 'if (false && waiting)',
     ['skip obsolete request', 'no superseded calculation']),
    ('timing', '.ahead = !needed_here', '.ahead = true',
     ['foreground and shared delivery']),
    ('release', '    return data;\n}', '    free(data);\n    return NULL;\n}',
     ['release table outside lock']),
]


def exercise(text, work):
    here = Path(__file__).resolve().parent
    for name, find, replace, failures in CASES:
        with tempfile.TemporaryDirectory(dir=work) as folder:
            run = Path(folder)
            if find and text.count(find) != 1:
                raise ValueError(name + ': missing or ambiguous edit')
            (run / 'gamut.inc').write_text(text.replace(find, replace) if find else text,
                                           encoding='utf-8')
            exe = run / 'test'
            subprocess.run(['gcc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-Wshadow', '-O1',
                            '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                            '-fno-omit-frame-pointer', '-pthread', '-I', str(run), '-I', str(here),
                            str(here / 'gamut.c'), '-o', str(exe)], check=True, timeout=60)
            result = subprocess.run([str(exe)], capture_output=True, timeout=30, text=True)
            expected = ['12 targets, 1 workers, 2 fills, 1 peak']
            expected.extend('FAIL: ' + reason for reason in failures)
            expected.append(f'79 checks, {len(failures)} failures')
            if (result.returncode != int(bool(failures)) or result.stderr or
                    result.stdout.splitlines() != expected):
                raise RuntimeError(f'{name} exit {result.returncode}\n{result.stdout}{result.stderr}')
            print(f'{name} matched {len(failures)} expected failures', flush=True)
    print('GAMUT QUEUE PASSED')


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit('usage: queue.py DVBRIDGE_RENDER_C WORK_DIR')
    exercise(extract(Path(sys.argv[1]).read_text(encoding='utf-8')), Path(sys.argv[2]).resolve())
